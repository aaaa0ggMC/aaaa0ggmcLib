/**
 * @file test_log.cpp
 * @brief 日志 fastfmt write_to_log 重载与 glm_ext opt-in 头文件测试 (ALib5)
 */
#include <gtest/gtest.h>
#include "pmr_tracker.h"
#include <alib5/alogger.h>
#include <alib5/log/glm_ext.h>
#include <optional>
#include <variant>
#include <utility>
#include <thread>
#include <chrono>

TEST(LogTest, FastfmtWriteToLogOverloads) {
    using namespace alib5;
    std::pmr::string buf;

    write_to_log(buf, nullptr);
    EXPECT_EQ(buf, "nullptr");
    buf.clear();

    int value = 42;
    int* p = &value;
    write_to_log(buf, p);
    EXPECT_EQ(buf.substr(0, 2), "0x");
    buf.clear();

    write_to_log(buf, static_cast<int*>(nullptr));
    EXPECT_EQ(buf, "nullptr");
    buf.clear();

    std::optional<int> has{5};
    write_to_log(buf, has);
    EXPECT_EQ(buf, "5");
    buf.clear();

    std::optional<int> none{};
    write_to_log(buf, none);
    EXPECT_EQ(buf, "nullopt");
    buf.clear();

    std::variant<int, std::string> var{std::string("hi")};
    write_to_log(buf, var);
    EXPECT_EQ(buf, "hi");
    buf.clear();

    std::pair<int, const char*> pr{7, "x"};
    write_to_log(buf, pr);
    EXPECT_EQ(buf, "(7, x)");
    buf.clear();

    std::chrono::milliseconds dur{5};
    write_to_log(buf, dur);
    EXPECT_EQ(buf, "5ms");
    buf.clear();

    write_to_log(buf, std::byte{0x0a});
    EXPECT_EQ(buf, "0x0a");
    buf.clear();

    write_to_log(buf, std::monostate{});
    EXPECT_EQ(buf, "monostate");
    buf.clear();

    std::thread::id tid{};
    write_to_log(buf, tid);
    EXPECT_EQ(buf.substr(0, 4), "TID:");
    buf.clear();
}

TEST(LogTest, FastfmtUsedByStreamedContext) {
    using namespace alib5;
    LogFactory lg(alogger, "gtest5_fastfmt");
    // 能编译即说明 CanForward 分发没有与 GoUniversal 产生歧义
    lg << std::optional<int>{5} << "|" << std::monostate{} << "|" << std::byte{0xff} << endlog;
    SUCCEED();
}

#ifndef ALIB_DISABLE_GLM_EXTENSIONS
TEST(LogTest, GlmExtWriteToLogOverloads) {
    using namespace alib5;
    std::pmr::string buf;

    glm::vec3 v{1.5f, 2.5f, 3.5f};
    write_to_log(buf, v);
    EXPECT_EQ(buf, "vec3(1.5, 2.5, 3.5)");
    buf.clear();

    glm::qua q{1.0f, 0.0f, 0.0f, 0.0f};
    write_to_log(buf, q);
    EXPECT_EQ(buf, "quat(w=1, x=0, y=0, z=0)");
    buf.clear();

    glm::ivec2 iv{3, 4};
    write_to_log(buf, iv);
    EXPECT_EQ(buf, "vec2(3, 4)");
    buf.clear();
}
#endif

TEST(LogTest, PMRMemoryIsolationAndLeakCheck) {
    using namespace alib5;
    alib5::test::CountingMemoryResource tracker;

    {
        std::pmr::string buf(&tracker);
        // 长字符串确保走堆分配, 从而验证分配确实落在 tracker 上
        write_to_log(buf, std::optional<std::string>{
            std::string("long_enough_to_force_dynamic_heap_allocation_for_pmr_check")});
        EXPECT_GT(buf.size(), 32u);
        EXPECT_GT(tracker.allocated_bytes(), 0u);
    }

    EXPECT_FALSE(tracker.has_leak());
    EXPECT_EQ(tracker.live_bytes(), 0u);
}
