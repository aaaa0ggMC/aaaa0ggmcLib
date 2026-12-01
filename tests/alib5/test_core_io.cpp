/**
 * @file test_core_io.cpp
 * @brief alib5 core io 分区回移测试（alib6 core:io 行为对齐）
 *
 * 覆盖：
 *  - write_all / read_all（模板版与 PMR 重载版）
 *  - FileEntry 的 allocator 感知构造与子目录扫描
 *  - load_entry 的 allocator 形参
 *  - traverse_files 的 allocator 形参与 try_get_relative 的 const 版本
 *  - path_sep 常量
 *  - PMR 内存池隔离与泄漏检测
 */
#include <gtest/gtest.h>
#include "pmr_tracker.h"
#include <alib5/autil.h>
#include <filesystem>
#include <string>

namespace {
    struct TempDirGuard {
        std::filesystem::path dir;
        explicit TempDirGuard(std::string_view name)
            : dir(std::filesystem::temp_directory_path() / name) {
            std::filesystem::create_directories(dir);
        }
        ~TempDirGuard() {
            std::error_code ec;
            std::filesystem::remove_all(dir, ec);
        }
        std::string child(std::string_view rel) const {
            return (dir / rel).string();
        }
    };
} // namespace

TEST(CoreIoTest, PathSeparator) {
#ifdef _WIN32
    EXPECT_EQ(alib5::io::path_sep, '\\');
#else
    EXPECT_EQ(alib5::io::path_sep, '/');
#endif
}

TEST(CoreIoTest, WriteAndReadAll) {
    TempDirGuard tmp("alib5_core_io_rw");
    std::string test_path = tmp.child("alib5_core_io_temp.txt");
    std::string_view payload = "GoogleTest for alib5.core:io 2026";

    auto written = alib5::io::write_all(test_path, payload);
    EXPECT_EQ(written, payload.size());

    std::pmr::string out;
    auto read_back = alib5::io::read_all(test_path, out);
    EXPECT_EQ(read_back, payload.size());
    EXPECT_EQ(out, payload);

    // alib6 形状的 PMR 重载
    auto direct = alib5::io::read_all(test_path);
    EXPECT_EQ(direct, payload);
}

TEST(CoreIoTest, ReadAllRoutesToGivenAllocator) {
    TempDirGuard tmp("alib5_core_io_alloc_dir");
    std::string test_path = tmp.child("alib5_core_io_alloc.txt");
    std::string_view payload = "allocator routing payload";
    ASSERT_EQ(alib5::io::write_all(test_path, payload), payload.size());

    alib5::test::CountingMemoryResource tracker;
    {
        auto content = alib5::io::read_all(test_path, 0, &tracker);
        EXPECT_EQ(content, payload);
        EXPECT_GT(tracker.allocation_count(), 0u);
    }
    EXPECT_FALSE(tracker.has_leak());
    EXPECT_EQ(tracker.live_bytes(), 0u);
}

TEST(CoreIoTest, LoadEntryWithAllocator) {
    TempDirGuard tmp("alib5_core_io_load_dir");
    ASSERT_EQ(alib5::io::write_all(tmp.child("sample.txt"), "hi"), 2u);

    alib5::test::CountingMemoryResource tracker;
    auto entry = alib5::io::load_entry(tmp.dir.string(), true, &tracker);
    EXPECT_FALSE(entry.invalid());
    EXPECT_TRUE(entry.is_directory());
    EXPECT_EQ(entry.path.back(), alib5::io::path_sep);

    // 子目录扫描走 entry 自己的分配器（tracker 必须被真正使用）
    const auto before = tracker.allocation_count();
    EXPECT_GT(entry.elements_size(), 0u);
    EXPECT_GT(tracker.allocation_count(), before);
}

TEST(CoreIoTest, TraverseDirectory) {
    TempDirGuard tmp("alib5_core_io_trav_dir");
    ASSERT_EQ(alib5::io::write_all(tmp.child("a.txt"), "alpha"), 5u);

    alib5::io::TraverseConfig cfg;
    cfg.depth = 1;
    auto data = alib5::io::traverse_files(tmp.dir.string(), cfg);

    EXPECT_FALSE(data.targets_absolute.empty());
    EXPECT_FALSE(data.root_absolute.empty());
    EXPECT_EQ(data.root_absolute.back(), alib5::io::path_sep);

    // try_get_relative 的 const 版本
    const auto& const_data = data;
    for (const auto& entry : const_data) {
        auto rel = const_data.try_get_relative(entry);
        EXPECT_LE(rel.size(), entry.path.size());
    }

    // write_to_log（alib6 parity）
    std::pmr::string buf;
    data.write_to_log(buf);
    EXPECT_NE(buf.find("TraverseData(root=\""), std::string::npos);
}

TEST(CoreIoTest, TraverseMissingDirectoryIsNotFatal) {
    alib5::io::TraverseConfig cfg;
    auto data = alib5::io::traverse_files("/definitely/not/here", cfg);
    EXPECT_TRUE(data.targets_absolute.empty());
}

TEST(CoreIoTest, SubEntryLookup) {
    TempDirGuard tmp("alib5_core_io_sub_dir");
    const std::string target_file = tmp.child("probe.txt");
    ASSERT_EQ(alib5::io::write_all(target_file, "subentry payload\n"), 17u);

    auto entry = alib5::io::load_entry(tmp.dir.string());
    const auto& child = entry("probe.txt");
    EXPECT_FALSE(child.invalid());
    EXPECT_GT(child.file_size(), 0u);
    EXPECT_EQ(child.read(), alib5::io::read_all(target_file));

    // write_to_log（alib6 parity）
    std::pmr::string buf;
    child.write_to_log(buf);
    EXPECT_NE(buf.find("FileEntry(path=\""), std::string::npos);
    EXPECT_NE(buf.find("probe.txt"), std::string::npos);
}

// ==================== PMR 内存池隔离与泄漏检测 ====================
TEST(CoreIoTest, PMRMemoryIsolationAndLeakCheck) {
    TempDirGuard tmp("alib5_core_io_pmr_dir");
    ASSERT_EQ(alib5::io::write_all(tmp.child("item.txt"), "data"), 4u);

    alib5::test::CountingMemoryResource tracker;

    {
        alib5::io::TraverseConfig cfg;
        cfg.depth = 1;
        auto data = alib5::io::traverse_files(tmp.dir.string(), cfg, &tracker);
        EXPECT_GT(tracker.allocated_bytes(), 0u);
        EXPECT_FALSE(data.targets_absolute.empty());
    }

    EXPECT_FALSE(tracker.has_leak());
    EXPECT_EQ(tracker.live_bytes(), 0u);
}
