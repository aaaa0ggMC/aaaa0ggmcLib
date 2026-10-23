/**
 * @file test_cmd.cpp
 * @brief 命令行选项位置解析 / "--" 终止符 / 长选项前缀匹配 回归测试 (ALib5)
 */
#include <gtest/gtest.h>
#include "pmr_tracker.h"
#include <alib5/acommand.h>
#include <string>
#include <vector>

namespace {

    struct Seen {
        bool called{false};
        bool json{false};
        bool quiet{false};
        std::string instance;
        std::string to;
        std::vector<std::string> args;
        int depth{-1};
    };

    /// 注册 `mods/list`、`mods/enable`、`plan` 三条路由，handler 把所见写进 Seen
    void setup_position_cmd(alib5::Command& cmd, Seen& seen) {
        cmd.register_toggles({{.name = "--json"}, {.name = "-q"}});
        cmd.register_options({{.name = "--instance"}, {.name = "--to"}});
        auto h = [&seen](const alib5::Command::CommandInput& in) {
            seen = Seen{};
            seen.called = true;
            seen.json = in.check("--json");
            seen.quiet = in.check("-q");
            seen.instance = std::string(in.get("--instance").view());
            seen.to = std::string(in.get("--to").view());
            seen.depth = static_cast<int>(in.depth);
            for (auto a : in.remains) seen.args.emplace_back(a);
            return alib5::Command::CommandOutput::with_code(0);
        };
        cmd.add_route("mods/list", h);
        cmd.add_route("mods/enable", h);
        cmd.add_route("plan", h);
    }

} // namespace

// ---- 传统用法: 选项出现在最后一个路由 token 之后 -------------------------------------

TEST(CmdTest, OptionsAfterLastRouteToken) {
    alib5::Command cmd;
    Seen seen;
    setup_position_cmd(cmd, seen);

    cmd.from_str("mods list --json");
    EXPECT_TRUE(seen.called);
    EXPECT_TRUE(seen.json);
    EXPECT_EQ(seen.depth, 1);
    EXPECT_TRUE(seen.args.empty());
}

TEST(CmdTest, OptionsMixedWithPositionalArgs) {
    alib5::Command cmd;
    Seen seen;
    setup_position_cmd(cmd, seen);

    cmd.from_str("mods enable ModA --to 3");
    EXPECT_EQ(seen.to, "3");
    ASSERT_EQ(seen.args.size(), 1u);
    EXPECT_EQ(seen.args[0], "ModA");
}

// ---- 选项位置：前置选项、跨层扫描 ----------------------------------------------------

TEST(CmdTest, LeadingOptionsBeforeFirstRoute) {
    alib5::Command cmd;
    Seen seen;
    setup_position_cmd(cmd, seen);

    cmd.from_str("--json mods list");
    EXPECT_TRUE(seen.called);
    EXPECT_TRUE(seen.json);
    EXPECT_EQ(seen.depth, 1);  // 仍然下降到 mods/list
    EXPECT_TRUE(seen.args.empty());

    cmd.from_str("--instance /x mods list");
    EXPECT_TRUE(seen.called);
    EXPECT_EQ(seen.instance, "/x");

    cmd.from_str("--instance=/y mods list");
    EXPECT_EQ(seen.instance, "/y");

    cmd.from_str("--json -q --instance /x mods enable ModA");
    EXPECT_TRUE(seen.json);
    EXPECT_TRUE(seen.quiet);
    EXPECT_EQ(seen.instance, "/x");
    ASSERT_EQ(seen.args.size(), 1u);
    EXPECT_EQ(seen.args[0], "ModA");

    cmd.from_str("-q plan");
    EXPECT_TRUE(seen.called);
    EXPECT_TRUE(seen.quiet);
}

TEST(CmdTest, LeadingOptionsViaFromArgsRemoveHead) {
    alib5::Command cmd;
    Seen seen;
    setup_position_cmd(cmd, seen);
    const char* argv[] = {"prog", "--json", "--instance", "/x", "mods", "enable", "ModA", "--to", "3"};
    cmd.from_args(9, argv);
    EXPECT_TRUE(seen.called);
    EXPECT_TRUE(seen.json);
    EXPECT_EQ(seen.instance, "/x");
    EXPECT_EQ(seen.to, "3");
    ASSERT_EQ(seen.args.size(), 1u);
    EXPECT_EQ(seen.args[0], "ModA");
}

TEST(CmdTest, OptionsAnywhereAfterFirstRoute) {
    alib5::Command cmd;
    Seen seen;
    setup_position_cmd(cmd, seen);

    cmd.from_str("mods --json list");  // 路由 token 之间
    EXPECT_TRUE(seen.json);
    cmd.from_str("mods --instance /x list --json");  // 前后混合
    EXPECT_EQ(seen.instance, "/x");
    EXPECT_TRUE(seen.json);
    cmd.from_str("mods enable ModA --json --to 3");  // 与位置参数混排
    EXPECT_TRUE(seen.json);
    EXPECT_EQ(seen.to, "3");
    ASSERT_EQ(seen.args.size(), 1u);
    EXPECT_EQ(seen.args[0], "ModA");
}

// ---- "--" 终止符 ---------------------------------------------------------------------

TEST(CmdTest, DoubleDashTerminatesOptionParsing) {
    alib5::Command cmd;
    Seen seen;
    setup_position_cmd(cmd, seen);

    cmd.from_str("mods list -- --json");
    EXPECT_FALSE(seen.json);  // "--" 之后的 --json 是位置参数
    ASSERT_EQ(seen.args.size(), 1u);
    EXPECT_EQ(seen.args[0], "--json");  // "--" 本身不出现在 args

    cmd.from_str("mods enable ModA -- --to 3 x");
    EXPECT_EQ(seen.to, "");
    ASSERT_EQ(seen.args.size(), 4u);
    EXPECT_EQ(seen.args[0], "ModA");
    EXPECT_EQ(seen.args[1], "--to");
    EXPECT_EQ(seen.args[2], "3");
    EXPECT_EQ(seen.args[3], "x");

    cmd.from_str("--json -- mods list");  // 前置 "--": 之后不再解析选项，但路由仍然下降
    EXPECT_TRUE(seen.json);
    EXPECT_EQ(seen.depth, 1);
}

// ---- 回归：长选项不按前缀匹配另一个长选项 ---------------------------------------------

TEST(CmdTest, LongOptionIsNotAPrefixOfAnotherLongOption) {
    alib5::Command cmd;
    bool defaults = false;
    std::string fomod;
    cmd.register_options({{.name = "--fomod"}, {.name = "--mod"}});
    cmd.register_toggles({{.name = "--fomod-defaults"}});
    cmd.add_route("collection/resolve", [&](const alib5::Command::CommandInput& in) {
        defaults = in.check("--fomod-defaults");
        fomod = std::string(in.get("--fomod").view());
        return alib5::Command::CommandOutput::with_code(0);
    });

    cmd.from_str("collection resolve SLUG --mod K --fomod-defaults");
    EXPECT_TRUE(defaults);
    EXPECT_TRUE(fomod.empty());

    cmd.from_str("collection resolve SLUG --fomod=c.json");  // "=" 写法照常
    EXPECT_FALSE(defaults);
    EXPECT_EQ(fomod, "c.json");
    cmd.from_str("collection resolve SLUG --fomod c.json");  // 空格写法照常
    EXPECT_EQ(fomod, "c.json");
}

// ---- 回归：选项名与子命令路由名撞车 ---------------------------------------------------

TEST(CmdTest, OptionNameDoesNotSwallowSameNamedRoute) {
    alib5::Command cmd;
    std::string got_route_args;
    std::string got_instance;
    cmd.register_options({{.name = "--instance"}});
    cmd.add_route("instance/init", [&](const alib5::Command::CommandInput& in) {
        got_instance = std::string(in.get("--instance").view());
        for (auto a : in.remains) got_route_args += std::string(a) + ",";
        return alib5::Command::CommandOutput::with_code(0);
    });

    auto outs = cmd.from_str("instance init --instance=/x extra");
    ASSERT_FALSE(outs.empty());
    EXPECT_TRUE(static_cast<bool>(outs.front()));
    EXPECT_EQ(got_instance, "/x");
    EXPECT_EQ(got_route_args, "extra,");

    got_instance.clear();
    got_route_args.clear();
    cmd.from_str("--instance /y instance init");  // 前置选项 + 同名路由
    EXPECT_EQ(got_instance, "/y");
}

// ---- 默认 handler 只看到选项 ----------------------------------------------------------

TEST(CmdTest, DefaultHandlerStillSeesOnlyOptions) {
    alib5::Command cmd;
    bool called = false;
    bool json = false;
    cmd.register_toggles({{.name = "--json"}});
    cmd.register_default_handler([&](const alib5::Command::CommandInput& in) {
        called = true;
        json = in.check("--json");
        return alib5::Command::CommandOutput::with_code(0);
    });
    cmd.from_str("--json");
    EXPECT_TRUE(called);
    EXPECT_TRUE(json);
}

// ---- PMR 隔离与泄漏 ------------------------------------------------------------------

TEST(CmdTest, PMRMemoryIsolationAndLeakCheck) {
    alib5::test::CountingMemoryResource tracker;

    {
        alib5::Command cmd(&tracker);
        Seen seen;
        setup_position_cmd(cmd, seen);
        cmd.from_str("--json --instance /x mods enable ModA --to 3");
        EXPECT_GT(tracker.allocated_bytes(), 0u);
        EXPECT_TRUE(seen.called);
        EXPECT_TRUE(seen.json);
    }

    EXPECT_FALSE(tracker.has_leak());
    EXPECT_EQ(tracker.live_bytes(), 0u);
}
