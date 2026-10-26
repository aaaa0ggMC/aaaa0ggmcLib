/**
 * @file test_core_sys.cpp
 * @brief alib5 core sys 分区回移测试（alib6 core:sys 行为对齐）
 *
 * 覆盖：
 *  - get_cpu_brand（string_view 版与 PMR 重载版）
 *  - get_prog_mem_usage / get_global_mem_usage
 *  - enable_virtual_terminal 可调用
 *  - PMR 内存池隔离与泄漏检测
 */
#include <gtest/gtest.h>
#include "pmr_tracker.h"
#include <alib5/autil.h>
#include <string>

TEST(CoreSysTest, CpuBrand) {
    auto brand = alib5::sys::get_cpu_brand();
    EXPECT_FALSE(brand.empty());

    // alib6 形状的 PMR 重载
    auto pmr_brand = alib5::sys::get_cpu_brand(alib5::get_default_resource());
    EXPECT_FALSE(pmr_brand.empty());
    EXPECT_EQ(pmr_brand, brand);
}

TEST(CoreSysTest, EnableVirtualTerminalIsCallable) {
    // 非 Windows 上为 no-op，仅保证可调用且不抛异常
    alib5::sys::enable_virtual_terminal();
    SUCCEED();
}

TEST(CoreSysTest, MemoryUsage) {
    auto prog_mem = alib5::sys::get_prog_mem_usage();
    EXPECT_GT(prog_mem.memory, 0u); // 当前进程物理内存必定大于 0

    auto glob_mem = alib5::sys::get_global_mem_usage();
    EXPECT_GT(glob_mem.physical_total, 0u); // 系统物理内存必定大于 0
    EXPECT_LE(glob_mem.percent, 100u);
    EXPECT_LE(glob_mem.physical_used, glob_mem.physical_total);
    EXPECT_LE(glob_mem.page_used, glob_mem.page_total);
}

// ==================== PMR 内存池隔离与泄漏检测 ====================
TEST(CoreSysTest, PMRMemoryIsolationAndLeakCheck) {
    alib5::test::CountingMemoryResource tracker;

    {
        auto brand = alib5::sys::get_cpu_brand(&tracker);
        EXPECT_FALSE(brand.empty());
    }

    EXPECT_FALSE(tracker.has_leak());
    EXPECT_EQ(tracker.live_bytes(), 0u);
}
