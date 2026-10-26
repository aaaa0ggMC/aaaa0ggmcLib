/**
 * @file test_core_parser.cpp
 * @brief alib5 core parser 分区回移测试（alib6 core:parser 行为对齐）
 *
 * 覆盖：
 *  - parse / from_args / match
 *  - Value 的 as / value_or / expect / explicit bool / write_to_log
 *  - Analyser / Cursor 事务（提取 option、flag、remains）
 *  - 未匹配 cursor 的 peek/next/commit/sub/next_value_bundle 必须安全返回 invalid
 *  - 空 inputs 的 peek_remains / remains 必须安全
 *  - 管道分析
 *  - PMR 内存池隔离与泄漏检测
 */
#include <gtest/gtest.h>
#include "pmr_tracker.h"
#include <alib5/aparser.h>
#include <alib5/aerror.h>
#include <string>

TEST(CoreParserTest, BasicParsing) {
    alib5::Parser parser;
    parser.parse("git commit -m \"initial commit\" --author=test");

    EXPECT_EQ(parser.head, "git");
    ASSERT_EQ(parser.args.size(), 5u);
    EXPECT_EQ(parser.args[0], "git");
    EXPECT_EQ(parser.args[1], "commit");
    EXPECT_EQ(parser.args[2], "-m");
    EXPECT_EQ(parser.args[3], "initial commit");
    EXPECT_EQ(parser.args[4], "--author=test");

    EXPECT_TRUE(parser.match("git"));
    EXPECT_TRUE(parser.match({"git", "svn"}));
    EXPECT_FALSE(parser.match("hg"));
}

TEST(CoreParserTest, EmptyAndQuotedParsing) {
    alib5::Parser parser;
    parser.parse("");
    EXPECT_TRUE(parser.args.empty());
    EXPECT_TRUE(parser.head.empty());

    parser.parse("\"quoted head\" tail");
    ASSERT_EQ(parser.args.size(), 2u);
    EXPECT_EQ(parser.args[0], "quoted head");
    EXPECT_EQ(parser.args[1], "tail");

    parser.parse("meta | pipe");
    ASSERT_EQ(parser.args.size(), 3u);
    EXPECT_EQ(parser.args[1], "|");

    // write_to_log（alib6 parity）
    std::pmr::string buf;
    parser.write_to_log(buf);
    EXPECT_NE(buf.find("Parser(head=\""), std::string::npos);
    EXPECT_NE(buf.find("args_count=3"), std::string::npos);
}

TEST(CoreParserTest, FromArgs) {
    const char* argv[] = {"prog", "--flag", "value"};
    alib5::Parser parser;
    parser.from_args(3, argv);
    EXPECT_EQ(parser.head, "prog");
    ASSERT_EQ(parser.args.size(), 3u);
    EXPECT_EQ(parser.args[2], "value");
}

TEST(CoreParserTest, ValueCastAndExpect) {
    alib5::pvalue_t v_int("12345");
    EXPECT_TRUE(bool(v_int));
    EXPECT_EQ(v_int.as<int>(), 12345);
    EXPECT_EQ(v_int.value_or(0), 12345);
    EXPECT_EQ(v_int.expect<int>(), 12345);

    alib5::pvalue_t v_invalid(false);
    EXPECT_FALSE(bool(v_invalid));
    EXPECT_EQ(v_invalid.value_or(999), 999);
    EXPECT_EQ(v_invalid.expect<int>(), std::nullopt);

    // write_to_log
    std::pmr::string buf;
    v_invalid.write_to_log(buf);
    EXPECT_EQ(buf, "<invalid>");
    buf.clear();
    v_int.write_to_log(buf);
    EXPECT_EQ(buf, "12345");

    // alib6 形状：as(ErrorWrapper)
    alib5::Error err;
    alib5::ErrorWrapper ew(err);
    EXPECT_EQ(v_int.as<int>(ew), 12345);
    EXPECT_EQ(v_invalid.as<int>(ew), 0);
    ASSERT_TRUE(err.has_error());
    EXPECT_NE(err[0].message.find("Parser::Value is invalid"), std::string::npos);
}

TEST(CoreParserTest, AnalyserAndCursorTransactions) {
    alib5::Parser parser;
    parser.parse("server --port 8080 --host=127.0.0.1 --verbose file1.txt file2.txt");

    auto ana = parser.analyse();

    auto port_val = ana.extract_an_option("--port", "");
    EXPECT_EQ(port_val.view(), "8080");

    auto host_val = ana.extract_an_option("--host", "=");
    EXPECT_EQ(host_val.view(), "127.0.0.1");

    EXPECT_TRUE(ana.extract_flag("--verbose"));
    EXPECT_FALSE(ana.extract_flag("--debug"));

    auto remains = ana.remains();
    ASSERT_EQ(remains.size(), 2u);
    EXPECT_EQ(remains[0], "file1.txt");
    EXPECT_EQ(remains[1], "file2.txt");
}

TEST(CoreParserTest, UnmatchedCursorIsSafe) {
    alib5::Parser parser;
    parser.parse("cli nope");
    auto ana = parser.analyse();

    auto c = ana.with_opt("--nothing");
    EXPECT_FALSE(bool(c));
    // 未匹配的 cursor：peek / next / match / commit / sub 必须安全返回 invalid
    EXPECT_FALSE(bool(c.peek()));
    EXPECT_FALSE(bool(c.next()));
    EXPECT_FALSE(c.match("x"));
    EXPECT_FALSE(c.match({"x", "y"}));
    auto sub = c.sub();
    EXPECT_FALSE(bool(sub));
    auto committed = c.commit();
    EXPECT_FALSE(bool(committed));

    auto bundle = c.next_value_bundle("=");
    EXPECT_FALSE(bool(bundle.first));
    EXPECT_FALSE(bool(bundle.second));

    auto peeked = c.peek_value_bundle("=");
    EXPECT_FALSE(bool(peeked.first));
    EXPECT_FALSE(bool(peeked.second));
}

TEST(CoreParserTest, EmptyAnalyserIsSafe) {
    alib5::Parser parser;
    parser.parse("");
    auto ana = parser.analyse();

    EXPECT_FALSE(bool(ana));
    EXPECT_TRUE(ana.peek_remains().empty());
    EXPECT_TRUE(ana.remains().empty());

    auto c = ana.as_cursor();
    EXPECT_FALSE(bool(c));
    EXPECT_FALSE(bool(c.head()));
}

TEST(CoreParserTest, HeadIsInvalidForEmptySpan) {
    alib5::Parser parser;
    parser.parse("only_head");
    auto ana = parser.analyse();
    auto c = ana.as_cursor();
    EXPECT_FALSE(bool(c)); // 只有一个元素，无法构成 matched cursor
}

TEST(CoreParserTest, PipeAnalysis) {
    alib5::Parser parser;
    parser.parse("cat file.txt | grep error | wc -l");

    auto segments = parser.analyse_pipe();
    ASSERT_EQ(segments.size(), 3u);
    EXPECT_EQ(segments[0].inputs[0], "cat");
    EXPECT_EQ(segments[1].inputs[0], "grep");
    EXPECT_EQ(segments[2].inputs[0], "wc");
}

// ==================== PMR 内存池隔离与泄漏检测 ====================
TEST(CoreParserTest, PMRMemoryIsolationAndLeakCheck) {
    alib5::test::CountingMemoryResource tracker;

    {
        alib5::Parser parser(&tracker);
        parser.parse("curl -X POST https://api.example.com/v1/resource -d \"{\\\"key\\\": \\\"value\\\"}\"", true);
        EXPECT_GT(tracker.allocated_bytes(), 0u);

        auto ana = parser.analyse();
        auto method = ana.extract_an_option("-X", "");
        EXPECT_EQ(method.view(), "POST");
    }

    EXPECT_FALSE(tracker.has_leak());
    EXPECT_EQ(tracker.live_bytes(), 0u);
}
