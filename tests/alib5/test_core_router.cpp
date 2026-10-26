/**
 * @file test_core_router.cpp
 * @brief alib5 core router 分区回移测试（alib6 core:router 行为对齐）
 *
 * 覆盖：
 *  - 基本路由匹配与 dispatcher 链
 *  - {any} 动态参数提取
 *  - 空 inputs 的 match 不再 erase(begin())（release 安全）
 *  - clear() 保留分配器
 *  - DispatchResult 的 PMR 化与 write_to_log
 *  - Group / dispatch / rule 分组 API
 *  - PMR 内存池隔离与泄漏检测
 */
#include <gtest/gtest.h>
#include "pmr_tracker.h"
#include <alib5/arouter.h>
#include <string>

TEST(CoreRouterTest, BasicRouteMatch) {
    alib5::Router router;

    router.add_route("user/profile", alib5::rdispatcher_t(101));
    router.add_route("user/settings", alib5::rdispatcher_t(102));
    router.add_route("system/reboot", alib5::rdispatcher_t(201));

    alib5::Parser parser;
    parser.parse("cli user profile");

    auto res = router.match(
        parser,
        [](alib5::pcursor_t* p) { return p->invalid(); },
        [](alib5::panalyser_t*) {}
    );

    ASSERT_EQ(res.dispatches.size(), 2u);
    EXPECT_EQ(res.dispatches.back().id, 101);
    ASSERT_EQ(res.routes.size(), 2u);
    EXPECT_EQ(res.routes[0], "user");
    EXPECT_EQ(res.routes[1], "profile");
}

TEST(CoreRouterTest, DynamicAnyRouteParam) {
    alib5::Router router;
    router.add_route("user/{uid}/detail", alib5::rdispatcher_t(300));

    alib5::Parser parser;
    parser.parse("app user 98765 detail");

    auto res = router.match(
        parser,
        [](alib5::pcursor_t* p) { return p->invalid(); },
        [](alib5::panalyser_t*) {}
    );

    ASSERT_EQ(res.dispatches.size(), 3u);
    EXPECT_EQ(res.dispatches.back().id, 300);

    auto it = res.keys.find("uid");
    ASSERT_NE(it, res.keys.end());
    EXPECT_EQ(it->second, "98765");
}

TEST(CoreRouterTest, EmptyInputsMatchIsSafe) {
    alib5::Router router;
    router.add_route("user/profile", alib5::rdispatcher_t(101));

    alib5::Parser parser; // 空命令行：旧实现会 erase(inputs.begin()) 越界
    auto res = router.match(
        parser,
        [](alib5::pcursor_t* p) { return p->invalid(); },
        [](alib5::panalyser_t*) {}
    );
    EXPECT_TRUE(res.dispatches.empty());
    EXPECT_TRUE(res.routes.empty());
}

TEST(CoreRouterTest, ClearKeepsAllocator) {
    alib5::test::CountingMemoryResource tracker;
    alib5::Router router(&tracker);
    router.add_route("user/profile", alib5::rdispatcher_t(101));
    EXPECT_FALSE(router.root.children.empty());

    router.clear();
    EXPECT_TRUE(router.root.children.empty());
    EXPECT_EQ(router.root.children.get_allocator().resource(), &tracker);

    // 清空后仍可继续添加（证明分配器没有被换成默认资源）
    EXPECT_TRUE(router.add_route("user/profile", alib5::rdispatcher_t(202)));
    EXPECT_EQ(router.root.children.size(), 1u);
}

TEST(CoreRouterTest, GroupApi) {
    alib5::Router router;
    auto node = router.Group("user");
    node = node.Group("profile", alib5::rdispatcher_t(7));
    node.dispatch(alib5::rdispatcher_t(9));

    alib5::Parser parser;
    parser.parse("cli user profile");
    auto res = router.match(
        parser,
        [](alib5::pcursor_t* p) { return p->invalid(); },
        [](alib5::panalyser_t*) {}
    );
    ASSERT_EQ(res.dispatches.size(), 2u);
    EXPECT_EQ(res.dispatches.back().id, 9);
}

TEST(CoreRouterTest, ConflictingAnyRuleIsRejected) {
    alib5::Router router;
    EXPECT_TRUE(router.add_route("user/{uid}", alib5::rdispatcher_t(1)));
    // 同一层不允许两个 ANY
    EXPECT_FALSE(router.add_route("user/{other}", alib5::rdispatcher_t(2)));
}

TEST(CoreRouterTest, DispatchResultWriteToLog) {
    alib5::Router router;
    router.add_route("a/b", alib5::rdispatcher_t(1));

    alib5::Parser parser;
    parser.parse("cli a b");
    auto res = router.match(
        parser,
        [](alib5::pcursor_t* p) { return p->invalid(); },
        [](alib5::panalyser_t*) {}
    );

    std::pmr::string buf;
    res.write_to_log(buf);
    EXPECT_NE(buf.find("DispatchResult(dispatches="), std::string::npos);

    // Dispatcher 自身的 write_to_log（alib6 parity）
    buf.clear();
    alib5::rdispatcher_t(42).write_to_log(buf);
    EXPECT_EQ(buf, "Dispatcher(42)");
}

// ==================== PMR 内存池隔离与泄漏检测 ====================
TEST(CoreRouterTest, PMRMemoryIsolationAndLeakCheck) {
    alib5::test::CountingMemoryResource tracker;

    {
        alib5::Router router(&tracker);
        router.add_route("api/v1/{service}/start", alib5::rdispatcher_t(1));
        router.add_route("api/v1/{service}/stop", alib5::rdispatcher_t(2));
        router.add_route("api/v1/{service}/status", alib5::rdispatcher_t(3));
        EXPECT_GT(tracker.allocated_bytes(), 0u);

        alib5::Parser parser(&tracker);
        parser.parse("cli api v1 auth_service status");

        auto res = router.match(
            parser,
            [](alib5::pcursor_t* p) { return p->invalid(); },
            [](alib5::panalyser_t*) {}
        );

        EXPECT_EQ(res.dispatches.back().id, 3);
        EXPECT_EQ(res.keys.find("service")->second, "auth_service");
    }

    EXPECT_FALSE(tracker.has_leak());
    EXPECT_EQ(tracker.live_bytes(), 0u);
}
