/**
 * @file test_error.cpp
 * @brief alib5 错误上报设施测试 (ALib5)
 *
 * 行为对齐 alib6 `alib6.core:error`：
 *  - Error 是不收缩的累积容器，clear() 后复用同一条记录。
 *  - ErrorWrapper 有宿主则累积；右值 / const 左值宿主一律禁止。
 *  - report 的各重载保持 source_location 捕获与分配器路由。
 */
#include <gtest/gtest.h>
#include "pmr_tracker.h"
#include <alib5/aerror.h>
#include <string>

TEST(ErrorTest, AccumulatesAndReusesRecords) {
    alib5::Error err;
    EXPECT_FALSE(err.has_error());
    EXPECT_EQ(err.size(), 0u);

    const auto line = std::source_location::current().line() + 1;
    err.report(std::pmr::string("literal"), alib5::CodeWithLocation(17));
    ASSERT_EQ(err.size(), 1u);
    EXPECT_EQ(err[0].message, "literal");
    EXPECT_EQ(err[0].code, 17);
    EXPECT_EQ(err[0].location.line(), line);

    // string_view 重载必须拷贝，且走 Error 的分配器
    err.report(std::string_view("view"), 18);
    ASSERT_EQ(err.size(), 2u);
    EXPECT_EQ(err[1].message, "view");

    // 格式化重载
    err.report(alib5::CodeWithLocation(19), "formatted {} {}", 1, 2);
    ASSERT_EQ(err.size(), 3u);
    EXPECT_EQ(err[2].message, "formatted 1 2");

    EXPECT_TRUE(err.has_error());
    EXPECT_EQ(std::distance(err.begin(), err.end()), 3);

    // clear 只隐藏记录，不释放容量
    const size_t cap = err.capacity();
    err.clear();
    EXPECT_FALSE(err.has_error());
    EXPECT_EQ(err.size(), 0u);
    EXPECT_EQ(err.begin(), err.end());
    EXPECT_GE(err.capacity(), cap);

    // clear 之后再次上报必须复用第一条记录
    err.report(std::pmr::string("replacement"), alib5::CodeWithLocation(21));
    ASSERT_EQ(err.size(), 1u);
    EXPECT_EQ(err[0].code, 21);
    EXPECT_EQ(err[0].message, "replacement");
}

TEST(ErrorTest, ErrorWrapperRejectsRvalueAndConstHosts) {
    static_assert(!std::is_constructible_v<alib5::ErrorWrapper, alib5::Error&&>);
    static_assert(!std::is_constructible_v<alib5::ErrorWrapper, const alib5::Error&>);
    static_assert(std::is_constructible_v<alib5::ErrorWrapper, alib5::Error&>);
    SUCCEED();
}

TEST(ErrorTest, ErrorWrapperRoutesToHostAllocator) {
    alib5::Error err;
    alib5::ErrorWrapper ew(err);

    EXPECT_TRUE(bool(ew));
    EXPECT_EQ(err.size(), 0u);

    ew.report(std::pmr::string("via wrapper"), 7);
    ASSERT_EQ(err.size(), 1u);
    EXPECT_EQ(err[0].code, 7);

    ew.report(std::string_view("sv"), 8);
    ew.report(alib5::CodeWithLocation(9), "wrapped {}", 42);
    ASSERT_EQ(err.size(), 3u);
    EXPECT_EQ(err[2].message, "wrapped 42");
}

TEST(ErrorTest, ErrorWrapperWithoutHostIsStillUsable) {
    alib5::ErrorWrapper ew;
    // 无宿主时策略决定行为（默认异常环境 -> 抛异常）；至少不能崩。
    // 这里只验证构造与 bool 语义，不触发实际上报路径。
    EXPECT_TRUE(bool(ew));
}

TEST(ErrorTest, WriteToLogRendersRecords) {
    alib5::Error err;
    err.report(std::pmr::string("boom"), alib5::CodeWithLocation(5));

    std::pmr::string buf;
    err[0].write_to_log(buf);
    EXPECT_NE(buf.find("Error code=5"), std::string::npos);
    EXPECT_NE(buf.find("boom"), std::string::npos);

    buf.clear();
    alib5::CodeWithLocation cc(11);
    cc.write_to_log(buf);
    EXPECT_NE(buf.find("[Code 11 at "), std::string::npos);
}

TEST(ErrorTest, PMRMemoryIsolationAndLeakCheck) {
    alib5::test::CountingMemoryResource tracker;

    {
        alib5::Error err(&tracker);
        alib5::ErrorWrapper ew(err);
        for (int i = 0; i < 32; ++i) {
            ew.report(std::pmr::string(64, 'x', &tracker), i);
        }
        EXPECT_EQ(err.size(), 32u);
        EXPECT_GT(tracker.allocated_bytes(), 0u);

        err.clear();
        for (int i = 0; i < 8; ++i) {
            ew.report(alib5::CodeWithLocation(100 + i), "reuse {}", i);
        }
        EXPECT_EQ(err.size(), 8u);
    }

    EXPECT_FALSE(tracker.has_leak());
    EXPECT_EQ(tracker.live_bytes(), 0);
}

// AVE 等既有消费者的调用形态：整数错误码 + 格式化。
// 依赖 Error/ErrorWrapper 上的 `report(int64_t, fmt, ...)` 便捷重载，
// 且必须与显式 CodeWithLocation 重载共存而不产生歧义。
TEST(ErrorTest, IntegerCodeConvenienceOverloads) {
    using namespace alib5;
    std::pmr::string sink(ALIB5_DEFAULT_MEMORY_RESOURCE);
    Error err;
    ErrorWrapper ew(err);

    ew.report(int64_t{100'004}, "create instance failed: {}", 3);
    ew.report(int64_t{0}, "plain");
    ew.report(CodeWithLocation(7), "explicit {}", "x");
    ew.report(std::string_view("sview"), 9);

    ASSERT_EQ(err.size(), 4u);
    EXPECT_EQ(err[0].code, 100'004);
    EXPECT_EQ(err[0].message, "create instance failed: 3");
    EXPECT_EQ(err[1].code, 0);
    EXPECT_EQ(err[1].message, "plain");
    EXPECT_EQ(err[2].code, 7);
    EXPECT_EQ(err[2].message, "explicit x");
    EXPECT_EQ(err[3].code, 9);
    EXPECT_EQ(err[3].message, "sview");

    // Error 本体也应有同一便捷重载
    Error direct;
    direct.report(int64_t{42}, "direct {}", 1);
    ASSERT_EQ(direct.size(), 1u);
    EXPECT_EQ(direct[0].code, 42);
    EXPECT_EQ(direct[0].message, "direct 1");

    // 无宿主时报 "可上报"（默认 panic 策略），与迁移前 AVE 行为一致
    EXPECT_EQ(bool(ErrorWrapper{}), ErrorWrapper::__need_invoke_error());
}
