/**
 * @file test_core_str.cpp
 * @brief alib5 core str 分区回移测试（alib6 core:str 行为对齐）
 *
 * 覆盖：
 *  - trim / trim_left / trim_right（零分配切片）
 *  - split 的 PMR 重载（含空分隔符与单字符分隔符）
 *  - to_upper / to_lower 的 PMR 重载
 *  - escape / unescape 的 PMR 重载（含 Unicode 与 round-trip）
 *  - StringPool（默认模板参数 + 同字符串同地址）
 *  - ext::to_string(v, mem) / ext::to_T(v, ErrorWrapper)
 *  - PMR 内存池隔离与泄漏检测
 */
#include <gtest/gtest.h>
#include "pmr_tracker.h"
#include <alib5/autil.h>
#include <alib5/aerror.h>
#include <string>

TEST(CoreStrTest, TrimFamily) {
    EXPECT_EQ(alib5::str::trim(""), "");
    EXPECT_EQ(alib5::str::trim("   "), "");
    EXPECT_EQ(alib5::str::trim(" \t\r\n hello world \n\t "), "hello world");
    EXPECT_EQ(alib5::str::trim_left("  abc  "), "abc  ");
    EXPECT_EQ(alib5::str::trim_right("  abc  "), "  abc");
    // 旧 API 仍然可用
    EXPECT_EQ(alib5::str::trim("xx"), "xx");
}

TEST(CoreStrTest, SplitPmrOverloads) {
    auto res1 = alib5::str::split("a,b,c", ",", alib5::get_default_resource());
    ASSERT_EQ(res1.size(), 3u);
    EXPECT_EQ(res1[0], "a");
    EXPECT_EQ(res1[1], "b");
    EXPECT_EQ(res1[2], "c");

    auto res2 = alib5::str::split("hello::world::test", std::string_view("::"), alib5::get_default_resource());
    ASSERT_EQ(res2.size(), 3u);
    EXPECT_EQ(res2[1], "world");

    auto res3 = alib5::str::split("single", ",", alib5::get_default_resource());
    ASSERT_EQ(res3.size(), 1u);
    EXPECT_EQ(res3[0], "single");

    // alib6 parity: 空分隔符返回整串
    auto res4 = alib5::str::split("whole", std::string_view(""), alib5::get_default_resource());
    ASSERT_EQ(res4.size(), 1u);
    EXPECT_EQ(res4[0], "whole");

    // 旧的无分配器重载不受影响
    auto legacy = alib5::str::split("a,b", ',');
    ASSERT_EQ(legacy.size(), 2u);
    EXPECT_EQ(legacy[1], "b");
}

TEST(CoreStrTest, CaseConversionPmrOverloads) {
    EXPECT_EQ(alib5::str::to_upper("hello World 123!", alib5::get_default_resource()), "HELLO WORLD 123!");
    EXPECT_EQ(alib5::str::to_lower("HELLO World 123!", alib5::get_default_resource()), "hello world 123!");
}

TEST(CoreStrTest, EscapeAndUnescapePmrOverloads) {
    std::string_view original = "Hello \"World\"\n\t\r\\";
    auto escaped = alib5::str::escape(original, false, alib5::get_default_resource());
    auto unescaped = alib5::str::unescape(escaped, alib5::get_default_resource());
    EXPECT_EQ(unescaped, original);

    // Unicode 转义
    auto unicode_unescaped = alib5::str::unescape("\\u4e2d\\u6587", alib5::get_default_resource());
    EXPECT_EQ(unicode_unescaped, "中文");

    // 十六进制与八进制转义
    EXPECT_EQ(alib5::str::unescape("\\x41", alib5::get_default_resource()), "A");
    EXPECT_EQ(alib5::str::unescape("\\101", alib5::get_default_resource()), "A");
}

TEST(CoreStrTest, StringPoolDefaultTemplateArgAndStability) {
    // alib6 parity: StringPool 可以直接使用（默认 std::pmr::string）
    alib5::str::StringPool pool;
    auto s1 = pool.get("test_key");
    auto s2 = pool.get("test_key");
    EXPECT_EQ(s1, "test_key");
    EXPECT_EQ(s1.data(), s2.data()); // 相同字符串在池内地址必须完全相同

    // 旧写法仍然可用
    alib5::str::StringPool<std::pmr::string> legacy_pool;
    EXPECT_EQ(legacy_pool.get("legacy"), "legacy");
}

TEST(CoreStrTest, ExtToStringAndToT) {
    EXPECT_EQ(alib5::ext::to_string(12345, alib5::get_default_resource()), "12345");
    EXPECT_EQ(alib5::ext::to_string(3.14, alib5::get_default_resource()), "3.14");
    EXPECT_EQ(alib5::ext::to_string("hello", alib5::get_default_resource()), "hello");

    EXPECT_EQ(alib5::ext::to_T<int>("999"), 999);
    EXPECT_EQ(alib5::ext::to_T<double>("3.14"), 3.14);
    EXPECT_TRUE(alib5::ext::to_T<bool>("true"));
    EXPECT_FALSE(alib5::ext::to_T<bool>("false"));

    // alib6 形状：ErrorWrapper 上报路径
    alib5::Error err;
    alib5::ErrorWrapper ew(err);
    EXPECT_EQ(alib5::ext::to_T<int>("777", ew), 777);
    EXPECT_FALSE(err.has_error());
    EXPECT_EQ(alib5::ext::to_T<int>("abc", ew), 0);
    ASSERT_TRUE(err.has_error());
    EXPECT_NE(err[0].message.find("Failed to parse number"), std::string::npos);
    EXPECT_EQ(alib5::ext::to_T<bool>("def", ew), false);
    ASSERT_EQ(err.size(), 2u);
    EXPECT_NE(err[1].message.find("Invalid boolean literal"), std::string::npos);
}

// ==================== PMR 内存池隔离与泄漏检测 ====================
TEST(CoreStrTest, PMRMemoryIsolationAndLeakCheck) {
    alib5::test::CountingMemoryResource tracker;

    {
        auto vec = alib5::str::split("one,two,three,four,five", ",", &tracker);
        EXPECT_GT(tracker.allocation_count(), 0u);
        EXPECT_EQ(vec.size(), 5u);
    }
    EXPECT_FALSE(tracker.has_leak());
    EXPECT_EQ(tracker.live_bytes(), 0u);

    {
        auto escaped = alib5::str::escape("PMR Test Long String With Escapes \n\t\r", false, &tracker);
        auto unescaped = alib5::str::unescape(escaped, &tracker);
        EXPECT_EQ(unescaped, "PMR Test Long String With Escapes \n\t\r");
    }
    EXPECT_FALSE(tracker.has_leak());
    EXPECT_EQ(tracker.live_bytes(), 0u);

    {
        alib5::str::StringPool pool(&tracker);
        [[maybe_unused]] auto s1 = pool.get("A long string exceeding small string optimization size 1234567890");
        [[maybe_unused]] auto s2 = pool.get("Another long string exceeding SSO buffer 1234567890");
        EXPECT_GT(tracker.allocated_bytes(), 0u);
    }
    EXPECT_FALSE(tracker.has_leak());
    EXPECT_EQ(tracker.live_bytes(), 0u);
}
