/**
 * @file test_core_storage.cpp
 * @brief alib5 core storage 分区回移测试（alib6 core:storage 行为对齐）
 *
 * 覆盖：
 *  - MonoBitSet 的 set/get/reset/count/find/遍历/fill/none 与 get_word_count
 *  - MonoticBitSet 历史别名
 *  - FreelistLinearStorage 槽位复用、reset、d_cleanup、clear、occupied_count
 *  - const for_each
 *  - remove 的 release 安全越界检查
 *  - PMR 内存池隔离与泄漏检测
 */
#include <gtest/gtest.h>
#include "pmr_tracker.h"
#include <alib5/astorage.h>
#include <string>
#include <vector>

using alib5::storage::MonoBitSet;
static_assert(std::is_same_v<alib5::storage::MonoticBitSet, MonoBitSet>);

TEST(CoreStorageTest, MonoBitSetOperations) {
    MonoBitSet bs;
    EXPECT_TRUE(bs.none());
    EXPECT_EQ(bs.count_1(), 0u);

    bs.set(5);
    bs.set(63);
    bs.set(64); // 跨 64 位 word
    bs.set(130);

    EXPECT_FALSE(bs.none());
    EXPECT_TRUE(bs.get(5));
    EXPECT_TRUE(bs.get(63));
    EXPECT_TRUE(bs.get(64));
    EXPECT_TRUE(bs.get(130));
    EXPECT_FALSE(bs.get(6));
    EXPECT_FALSE(bs.get(100));
    EXPECT_TRUE(bs.test(5));

    EXPECT_EQ(bs.count_1(), 4u);

    // get_word_count（位计数语义）/ get_ecount（索引语义，旧 API）
    EXPECT_EQ(MonoBitSet::get_word_count(0), 0u);
    EXPECT_EQ(MonoBitSet::get_word_count(63), 1u);
    EXPECT_EQ(MonoBitSet::get_word_count(64), 1u);
    EXPECT_EQ(MonoBitSet::get_word_count(65), 2u);
    EXPECT_EQ(bs.get_ecount(64), 2u);

    // find_next_1
    EXPECT_EQ(bs.find_next_1(0), 5u);
    EXPECT_EQ(bs.find_next_1(6), 63u);
    EXPECT_EQ(bs.find_next_1(64), 64u);
    EXPECT_EQ(bs.find_next_1(65), 130u);
    EXPECT_EQ(bs.find_next_1(131), std::nullopt);

    // for_each_1
    std::vector<size_t> ones;
    bs.for_each_1([&](size_t pos) { ones.push_back(pos); });
    ASSERT_EQ(ones.size(), 4u);
    EXPECT_EQ(ones[0], 5u);
    EXPECT_EQ(ones[1], 63u);
    EXPECT_EQ(ones[2], 64u);
    EXPECT_EQ(ones[3], 130u);

    // for_each_0 / for_each_all（受已分配的 word 数约束）
    const size_t capacity = bs.mask.size() * MonoBitSet::data_size;
    size_t zeros = 0;
    bs.for_each_0([&](size_t) { ++zeros; }, capacity);
    EXPECT_EQ(zeros, capacity - 4u);

    size_t all = 0;
    bs.for_each_all([&](size_t, bool) { ++all; }, capacity);
    EXPECT_EQ(all, capacity);

    bs.reset(63);
    EXPECT_FALSE(bs.get(63));
    EXPECT_EQ(bs.count_1(), 3u);

    // fill / none
    bs.fill(true);
    EXPECT_FALSE(bs.none());
    bs.fill(false);
    EXPECT_TRUE(bs.none());

    // bitwise_and / bitwise_or（alib6 parity）
    MonoBitSet a, b;
    a.set(1); a.set(2); a.set(100);
    b.set(2); b.set(3); b.set(100);
    auto anded = a;
    anded.bitwise_and(b);
    EXPECT_TRUE(anded.get(2));
    EXPECT_TRUE(anded.get(100));
    EXPECT_FALSE(anded.get(1));
    EXPECT_FALSE(anded.get(3));
    anded.bitwise_or(b);
    EXPECT_TRUE(anded.get(3));
    EXPECT_FALSE(anded.get(1));
}

struct TestCleanupItem {
    int id{0};
    static inline int cleanup_count{0};

    void d_cleanup() {
        ++cleanup_count;
    }
};

struct TestResetableItem {
    int id{0};
    std::string name;
    static inline int reset_count{0};

    TestResetableItem(int i, std::string n) : id(i), name(std::move(n)) {}

    void reset(int i, std::string n) {
        id = i;
        name = std::move(n);
        ++reset_count;
    }
};

TEST(CoreStorageTest, FreelistSlotReuseAndReset) {
    TestResetableItem::reset_count = 0;
    alib5::storage::FreelistLinearStorage<TestResetableItem> storage;

    bool is_new = false;
    size_t idx0 = 0, idx1 = 0, idx2 = 0;

    auto& item0 = storage.try_next_with_index(is_new, idx0, 100, "item0");
    EXPECT_TRUE(is_new);
    EXPECT_EQ(idx0, 0u);
    EXPECT_EQ(item0.id, 100);

    auto& item1 = storage.try_next_with_index(is_new, idx1, 200, "item1");
    EXPECT_TRUE(is_new);
    EXPECT_EQ(idx1, 1u);

    auto& item2 = storage.try_next_with_index(is_new, idx2, 300, "item2");
    EXPECT_TRUE(is_new);
    EXPECT_EQ(idx2, 2u);

    EXPECT_EQ(storage.occupied_count(), 3u);
    EXPECT_EQ(storage.free_count(), 0u);

    storage.remove(idx1);
    EXPECT_TRUE(storage.is_free(idx1));
    EXPECT_FALSE(storage.is_occupied(idx1));
    EXPECT_EQ(storage.occupied_count(), 2u);
    EXPECT_EQ(storage.free_count(), 1u);

    size_t reused_idx = 0;
    auto& reused_item = storage.try_next_with_index(is_new, reused_idx, 999, "reused_item");
    EXPECT_FALSE(is_new);
    EXPECT_EQ(reused_idx, 1u);
    EXPECT_EQ(reused_item.id, 999);
    EXPECT_EQ(reused_item.name, "reused_item");
    EXPECT_EQ(TestResetableItem::reset_count, 1);

    EXPECT_EQ(storage.occupied_count(), 3u);
    EXPECT_EQ(storage.free_count(), 0u);
}

TEST(CoreStorageTest, ForEachIterationAndCleanupHook) {
    TestCleanupItem::cleanup_count = 0;
    {
        alib5::storage::FreelistLinearStorage<TestCleanupItem> storage;
        storage.next(TestCleanupItem{.id = 1});
        storage.next(TestCleanupItem{.id = 2});
        storage.next(TestCleanupItem{.id = 3});

        storage.remove(1);
        EXPECT_EQ(TestCleanupItem::cleanup_count, 1);

        std::vector<int> visited_ids;
        std::vector<size_t> visited_indices;
        storage.for_each([&](size_t idx, TestCleanupItem& item) {
            visited_indices.push_back(idx);
            visited_ids.push_back(item.id);
        });

        ASSERT_EQ(visited_ids.size(), 2u);
        EXPECT_EQ(visited_indices[0], 0u);
        EXPECT_EQ(visited_ids[0], 1);
        EXPECT_EQ(visited_indices[1], 2u);
        EXPECT_EQ(visited_ids[1], 3);

        // const for_each（alib6 parity）
        const auto& const_storage = storage;
        size_t const_visited = 0;
        const_storage.for_each([&](const TestCleanupItem&) { ++const_visited; });
        EXPECT_EQ(const_visited, 2u);

        storage.clear();
        // clear 时对剩下的 0 和 2 执行 cleanup
        EXPECT_EQ(TestCleanupItem::cleanup_count, 3);
    }
}

TEST(CoreStorageTest, RemoveOutOfBoundsIsReleaseSafe) {
    alib5::storage::FreelistLinearStorage<int> storage;
    storage.next(1);
    storage.next(2);
    ASSERT_DEATH({
        storage.remove(5);
    }, "out of bounds");
}

TEST(CoreStorageTest, DoubleFreeIsIgnored) {
    alib5::storage::FreelistLinearStorage<int> storage;
    storage.next(1);
    storage.remove(0);
    // 重复释放不得把同一个索引再次压入空闲列表
    storage.remove(0);
    EXPECT_EQ(storage.free_count(), 1u);
}

// ==================== PMR 内存池隔离与泄漏检测 ====================
TEST(CoreStorageTest, PMRMemoryIsolationAndLeakCheck) {
    alib5::test::CountingMemoryResource tracker;

    {
        alib5::storage::FreelistLinearStorage<std::string> storage(10, &tracker);
        EXPECT_GT(tracker.allocated_bytes(), 0u);

        for (int i = 0; i < 50; ++i) {
            storage.next("Storage PMR element string with long payload...");
        }
        for (size_t i = 10; i < 40; ++i) {
            storage.remove(i);
        }
        for (int i = 0; i < 20; ++i) {
            bool is_new = false;
            storage.try_next(is_new, "Reused payload string");
        }
    }

    EXPECT_FALSE(tracker.has_leak());
    EXPECT_EQ(tracker.live_bytes(), 0u);

    // MonoBitSet 自身也走 PMR
    {
        MonoBitSet bs(128, &tracker);
        bs.set(3);
        EXPECT_EQ(bs.count_1(), 1u);
    }
    EXPECT_FALSE(tracker.has_leak());
    EXPECT_EQ(tracker.live_bytes(), 0u);
}
