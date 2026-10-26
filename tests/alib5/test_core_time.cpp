/**
 * @file test_core_time.cpp
 * @brief alib5 core time 分区回移测试（alib6 core:time 行为对齐）
 *
 * 覆盖：
 *  - time::get_time 的格式与 PMR 版本
 *  - time::format_duration 的自适应单位换算（修正旧版 hour/day/year 换算错误）
 *  - time::normalize_elapse
 *  - 旧 misc::* 接口仍然可用且与 time::* 一致
 *  - PMR 内存池隔离与泄漏检测
 */
#include <gtest/gtest.h>
#include "pmr_tracker.h"
#include <alib5/autil.h>
#include <string>

TEST(CoreTimeTest, GetTimeFormat) {
    auto t = alib5::time::get_time();
    ASSERT_EQ(t.size(), 19u);
    EXPECT_EQ(t[4], '-');
    EXPECT_EQ(t[7], '-');
    EXPECT_EQ(t[10], ' ');
    EXPECT_EQ(t[13], ':');
    EXPECT_EQ(t[16], ':');

    // 旧接口仍然可用，内容一致
    EXPECT_EQ(alib5::misc::get_time(), t);
}

TEST(CoreTimeTest, FormatDuration) {
    // alib6 语义：非正数返回 "0s"
    EXPECT_EQ(alib5::time::format_duration(0), "0s");
    EXPECT_EQ(alib5::time::format_duration(-5), "0s");
    EXPECT_EQ(alib5::time::format_duration(45), "45s");
    EXPECT_EQ(alib5::time::format_duration(125), "2m 5s");
    EXPECT_EQ(alib5::time::format_duration(3665), "1h 1m 5s");
    EXPECT_EQ(alib5::time::format_duration(86400 * 365 + 3600 * 2 + 10), "1y 2h 10s");
    EXPECT_EQ(alib5::time::format_duration(86400 * 2 + 3661), "2d 1h 1m 1s");
}

TEST(CoreTimeTest, NormalizeElapse) {
    auto [t1, u1] = alib5::time::normalize_elapse(1500.0); // 1500 ms -> 1.5 s
    EXPECT_NEAR(t1, 1.5, 0.001);
    EXPECT_EQ(u1, "s");

    auto [t2, u2] = alib5::time::normalize_elapse(0.005); // 0.005 ms -> 5 us
    EXPECT_NEAR(t2, 5.0, 0.001);
    EXPECT_EQ(u2, "us");

    // 旧接口走同一实现
    auto [t3, u3] = alib5::misc::normalize_elapse(1500.0);
    EXPECT_NEAR(t3, 1.5, 0.001);
    EXPECT_EQ(u3, "s");
}

TEST(CoreTimeTest, LegacyMiscFormatDurationFollowsAlib6) {
    // 旧 int 版签名保留，但换算与 alib6 一致
    EXPECT_EQ(alib5::misc::format_duration(0), "0s");
    EXPECT_EQ(alib5::misc::format_duration(125), "2m 5s");
    EXPECT_EQ(alib5::misc::format_duration(86400 * 365 + 3600 * 2 + 10), "1y 2h 10s");
}

// ==================== PMR 内存池隔离与泄漏检测 ====================
TEST(CoreTimeTest, PMRMemoryIsolationAndLeakCheck) {
    alib5::test::CountingMemoryResource tracker;

    {
        auto t_str = alib5::time::get_time(&tracker);
        auto dur_str = alib5::time::format_duration(86400 * 500 + 3600 * 12 + 45, &tracker);
        EXPECT_FALSE(t_str.empty());
        EXPECT_FALSE(dur_str.empty());
    }

    EXPECT_FALSE(tracker.has_leak());
    EXPECT_EQ(tracker.live_bytes(), 0u);
}
