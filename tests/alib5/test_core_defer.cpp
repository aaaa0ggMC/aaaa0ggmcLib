/**
 * @file test_core_defer.cpp
 * @brief alib5 defer 分区回移测试（alib6 core:defer 行为对齐）
 *
 * 覆盖：
 *  - LIFO 析构执行顺序
 *  - clear() 丢弃未执行回调
 *  - PMR 内存注入与彻底归还
 *  - 析构中的异常不会逃逸
 *  - alib5::DeferManager 与 alib5::misc::DeferManager 为同一类型
 */
#include <gtest/gtest.h>
#include "pmr_tracker.h"
#include <alib5/autil.h>
#include <vector>

static_assert(std::is_same_v<alib5::DeferManager, alib5::misc::DeferManager>);

TEST(CoreDeferTest, ExecutionOrderLIFO) {
    std::vector<int> execution_log;

    {
        alib5::DeferManager dm;
        dm.defer([&]() { execution_log.push_back(1); });
        dm.defer([&]() { execution_log.push_back(2); });
        dm.defer([&]() { execution_log.push_back(3); });
        EXPECT_TRUE(execution_log.empty());
    }

    ASSERT_EQ(execution_log.size(), 3u);
    EXPECT_EQ(execution_log[0], 3);
    EXPECT_EQ(execution_log[1], 2);
    EXPECT_EQ(execution_log[2], 1);
}

TEST(CoreDeferTest, Clear) {
    bool executed = false;
    {
        alib5::DeferManager dm;
        dm.defer([&]() { executed = true; });
        dm.clear(); // 显式清空，析构时不应执行
    }
    EXPECT_FALSE(executed);
}

TEST(CoreDeferTest, ExceptionInsideCallbackDoesNotEscape) {
    int survived = 0;
    {
        alib5::DeferManager dm;
        dm.defer([&]() { ++survived; });
        dm.defer([]() { throw std::runtime_error("boom"); });
    }
    // 抛异常的回调被吞掉，其余回调依旧按 LIFO 执行
    EXPECT_EQ(survived, 1);
}

// ==================== PMR 内存池隔离与泄漏检测 ====================
TEST(CoreDeferTest, PMRMemoryIsolationAndLeakCheck) {
    alib5::test::CountingMemoryResource tracker;

    {
        alib5::DeferManager dm(&tracker);
        for (int i = 0; i < 50; ++i) {
            dm.defer([i]() {
                [[maybe_unused]] volatile int x = i * 2;
            });
        }
        EXPECT_GT(tracker.allocated_bytes(), 0u);
    }

    EXPECT_FALSE(tracker.has_leak());
    EXPECT_EQ(tracker.live_bytes(), 0u);
}
