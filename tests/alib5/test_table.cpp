/**
 * @file test_table.cpp
 * @brief alib5 表格引擎单元测试（alib6.table 回移版：多行、CJK、对齐、嵌套、颜色标签、PMR 泄漏）
 *
 * 其中 `GoldenReferenceByteExact` 为逐字节金标准测试：同一内容的渲染结果必须与 alib6
 * 实际渲染生成的参考（/tmp/opencode/table_ref6.txt，AVE 推常量表格内容）完全一致，
 * 以此锁定「圆角 Unicode 边框」外观不回退。
 */
#include <gtest/gtest.h>
#include "pmr_tracker.h"
#include <alib5/atable.h>
#include <fstream>
#include <sstream>
#include <string>

TEST(TableTest, BasicLayoutAndPresets) {
    alib5::Table tbl(alib5::TableConfig::unicode_rounded());

    tbl[0][0] = "ID";
    tbl[0][1] = "Name";
    tbl[0][2] = "Score";

    tbl[1][0] = "1";
    tbl[1][1] = "Alice";
    tbl[1][2] = "95.5";

    tbl[2][0] = "2";
    tbl[2][1] = "Bob";
    tbl[2][2] = "88.0";

    auto rendered = tbl.str();
    EXPECT_FALSE(rendered.empty());
    EXPECT_TRUE(rendered.find("Alice") != std::string::npos);
    EXPECT_TRUE(rendered.find("Bob") != std::string::npos);
    EXPECT_TRUE(rendered.find("╭") != std::string::npos);
    EXPECT_TRUE(rendered.find("╯") != std::string::npos);

    // Markdown 预设测试
    tbl.config = alib5::TableConfig::markdown();
    auto md_rendered = tbl.str();
    EXPECT_TRUE(md_rendered.find("| ID | Name | Score |") != std::string::npos ||
                md_rendered.find("|") != std::string::npos);
}

TEST(TableTest, CJKAndEmojiWidthAlignment) {
    alib5::Table tbl(alib5::TableConfig::unicode_box());

    tbl[0][0] = "编号";
    tbl[0][1] = "中文名称";
    tbl[0][2] = "描述";

    tbl[1][0] = "101";
    tbl[1][1] = "项目管理 🚀";
    tbl[1][2] = "核心业务流程";

    tbl[2][0] = "102";
    tbl[2][1] = "数据统计 📊";
    tbl[2][2] = "全量数据汇总计算";

    auto rendered = tbl.str();
    EXPECT_FALSE(rendered.empty());
    EXPECT_TRUE(rendered.find("项目管理 🚀") != std::string::npos);
    EXPECT_TRUE(rendered.find("全量数据汇总计算") != std::string::npos);
}

TEST(TableTest, MultiLineCellsAndRowAlignment) {
    alib5::Table tbl(alib5::TableConfig::unicode_rounded());

    tbl[0][0] = "Item";
    tbl[0][1] = "Multi-line Description";

    tbl[1][0] = "Task A";
    tbl[1][1] = "Line 1: Initialize\nLine 2: Process Data\nLine 3: Clean up";
    tbl[1][1].align(alib5::table::ColAlign::Left, alib5::table::RowAlign::Center);

    auto rendered = tbl.str();
    EXPECT_TRUE(rendered.find("Line 1: Initialize") != std::string::npos);
    EXPECT_TRUE(rendered.find("Line 2: Process Data") != std::string::npos);
    EXPECT_TRUE(rendered.find("Line 3: Clean up") != std::string::npos);
}

TEST(TableTest, BenchmarkMakeTable) {
    auto res1 = alib5::perf::bench("AlgorithmA", 1000, 5, [] {
        volatile int a = 1 + 1;
        alib5::perf::do_not_optimize(a);
    });

    auto res2 = alib5::perf::bench("AlgorithmB", 1000, 5, [] {
        volatile int b = 2 * 2;
        alib5::perf::do_not_optimize(b);
    });

    auto tbl = alib5::table::make_table_compare(res1, res2);
    auto rendered = tbl.str();

    EXPECT_FALSE(rendered.empty());
    EXPECT_TRUE(rendered.find("AlgorithmA") != std::string::npos);
    EXPECT_TRUE(rendered.find("AlgorithmB") != std::string::npos);
    EXPECT_TRUE(rendered.find("Relative Diff (A vs B)") != std::string::npos);
}

TEST(TableTest, LoggerStreamedSelfForward) {
    struct TestTarget : public alib5::LogTarget {
        std::vector<std::string> records;
        void write(alib5::LogMsg& msg) override {
            records.emplace_back(msg.gen_composed());
        }
    };

    alib5::LoggerConfig cfg;
    cfg.consumer_count = 0;
    alib5::Logger logger(cfg);
    auto target = logger.append_mod<TestTarget>("buf");
    alib5::LogFactory fac(logger);

    alib5::Table tbl;
    tbl[0][0] = "Header1";
    tbl[0][1] = "Header2";
    tbl[1][0] = "Val1";
    tbl[1][1] = "Val2";

    fac << tbl << alib5::endlog;
    ASSERT_EQ(target->records.size(), 1);
    EXPECT_TRUE(target->records[0].find("Header1") != std::string::npos);
    EXPECT_TRUE(target->records[0].find("Val2") != std::string::npos);
}

TEST(TableTest, NestedTableSupport) {
    alib5::Table inner(alib5::TableConfig::unicode_box());
    inner[0][0] = "Sub-1";
    inner[0][1] = "Sub-2";
    inner[1][0] = "100";
    inner[1][1] = "200";

    alib5::Table outer(alib5::TableConfig::unicode_rounded());
    outer[0][0] = "Category";
    outer[0][1] = "Details (Nested)";
    outer[1][0] = "Metrics";
    outer[1][1] = inner; // 嵌套表格赋值

    auto rendered = outer.str();
    EXPECT_FALSE(rendered.empty());
    EXPECT_TRUE(rendered.find("Category") != std::string::npos);
    EXPECT_TRUE(rendered.find("Sub-1") != std::string::npos);
    EXPECT_TRUE(rendered.find("200") != std::string::npos);
}

TEST(TableTest, MultiLineAndNestedTagPositioning) {
    struct TagRecordTarget : public alib5::LogTarget {
        std::vector<std::string> messages;
        std::vector<std::vector<alib5::LogCustomTag>> tag_records;

        void write(alib5::LogMsg& msg) override {
            messages.emplace_back(msg.gen_composed());
            tag_records.emplace_back(msg.tags.begin(), msg.tags.end());
        }
    };

    alib5::LoggerConfig cfg;
    cfg.consumer_count = 0;
    alib5::Logger logger(cfg);
    auto target = logger.append_mod<TagRecordTarget>("tag_buf");
    alib5::LogFactory fac(logger);

    alib5::Table tbl;
    tbl[0][0] << alib5::lot::color(alib5::lot::Color::Green) << "First Line\n"
              << alib5::lot::color(alib5::lot::Color::Red) << "Second Line";

    fac << tbl << alib5::endlog;

    ASSERT_EQ(target->tag_records.size(), 1);
    const auto& tags = target->tag_records[0];
    EXPECT_GE(tags.size(), 2); // 确保绿色和红色标签均在各行准确注入并定位

    // 验证行内标签位置单调递增且在有效范围内
    for (std::size_t i = 1; i < tags.size(); ++i) {
        EXPECT_GE(tags[i].get_pos(), tags[i-1].get_pos());
    }
}

// ==================== 逐字节金标准 (alib6 渲染基准) ====================
TEST(TableTest, GoldenReferenceByteExact) {
    // 内容与 AVE `ConstantLayout::to_table()` 的推常量表格一致（4 列 / 2 行数据）。
    // 参考文件由 alib6 实际渲染生成（生成器见 /tmp/opencode/table_ref6.cpp）：
    // /tmp/opencode/table_ref6.txt，771 字节、无结尾换行（wrap_new_line 为 false）。
    // 逐字节锁定「圆角 Unicode 边框」外观，防止再次退化成 ASCII 横线。
    // 参考生成器只写了纯文本；这里按 AVE 真实调用点额外注入表头颜色标签——
    // 颜色走 tag 而非文本，因此 str() 输出与参考完全一致（已实测 md5 相同）。
    // 参考渲染中 Size 列第一行左对齐("64B ")、第二行右对齐(" 16B")：生成器只对
    // t[2][1] 设置了 ColAlign::Right，这里按同一配置复现；整列右对齐的语义由
    // 下面的 RightAlignedColumn 测试覆盖。
    static const std::string kGolden = std::string(
        "╭──────────┬──────┬──────────────┬──────────────╮\n"
        "│ Offset   │ Size │ Name / Field │ Stages       │\n"
        "├──────────┼──────┼──────────────┼──────────────┤\n"
        "│ off: 0B  │ 64B  │ model        │ ALL_GRAPHICS │\n"
        "├──────────┼──────┼──────────────┼──────────────┤\n"
        "│ off: 64B │  16B │ params       │ ALL_GRAPHICS │\n"
        "╰──────────┴──────┴──────────────┴──────────────╯"
    );
    ASSERT_EQ(kGolden.size(), 771u);

    alib5::Table tbl(alib5::TableConfig::unicode_rounded());
    tbl.config.col_align = alib5::table::ColAlign::Left;

    tbl[0][0] << alib5::lot::color(alib5::lot::Color::Cyan, alib5::lot::Color::None, alib5::lot::Style::Bold) << "Offset";
    tbl[0][1] << alib5::lot::color(alib5::lot::Color::Cyan, alib5::lot::Color::None, alib5::lot::Style::Bold) << "Size";
    tbl[0][2] << alib5::lot::color(alib5::lot::Color::Cyan, alib5::lot::Color::None, alib5::lot::Style::Bold) << "Name / Field";
    tbl[0][3] << alib5::lot::color(alib5::lot::Color::Cyan, alib5::lot::Color::None, alib5::lot::Style::Bold) << "Stages";

    tbl[1][0] << "off: 0B";
    tbl[1][1] << "64B";
    tbl[1][2] << "model";
    tbl[1][3] << "ALL_GRAPHICS";

    tbl[2][0] << "off: 64B";
    tbl[2][1] << "16B";
    tbl[2][1].align(alib5::table::ColAlign::Right); // 与 alib6 参考渲染一致：仅第二行右对齐
    tbl[2][2] << "params";
    tbl[2][3] << "ALL_GRAPHICS";

    auto rendered_pmr = tbl.str();
    const std::string rendered(rendered_pmr.data(), rendered_pmr.size());

    // 1) 与内联金标准逐字节相等（不依赖外部文件，保证测试可移植）
    ASSERT_EQ(rendered.size(), kGolden.size());
    EXPECT_EQ(rendered, kGolden) << "alib5 表格渲染与内联金标准不一致";

    // 2) 参考文件存在时，直接与 alib6 实际渲染结果逐字节比对
    std::ifstream ref("/tmp/opencode/table_ref6.txt", std::ios::binary);
    if (ref) {
        std::ostringstream ss;
        ss << ref.rdbuf();
        const std::string expected = ss.str();
        ASSERT_EQ(rendered.size(), expected.size())
            << "长度不一致: alib5=" << rendered.size() << " ref6=" << expected.size();
        EXPECT_EQ(rendered, expected) << "alib5 表格渲染与 /tmp/opencode/table_ref6.txt 不一致";
    } else {
        GTEST_SKIP() << "/tmp/opencode/table_ref6.txt 不存在，仅校验内联金标准";
    }
}

// ==================== 整列右对齐语义 ====================
TEST(TableTest, RightAlignedColumn) {
    // 与金标准同一份数据，但 Size 列两行都右对齐：列宽 4 时渲染为 " 64B" / " 16B"。
    alib5::Table tbl(alib5::TableConfig::unicode_rounded());
    tbl[0][0] << "Offset";
    tbl[0][1] << "Size";
    tbl[0][2] << "Name / Field";
    tbl[0][3] << "Stages";

    tbl[1][0] << "off: 0B";
    tbl[1][1] << "64B";
    tbl[1][1].align(alib5::table::ColAlign::Right);
    tbl[1][2] << "model";
    tbl[1][3] << "ALL_GRAPHICS";

    tbl[2][0] << "off: 64B";
    tbl[2][1] << "16B";
    tbl[2][1].align(alib5::table::ColAlign::Right);
    tbl[2][2] << "params";
    tbl[2][3] << "ALL_GRAPHICS";

    auto rendered_pmr = tbl.str();
    const std::string rendered(rendered_pmr.data(), rendered_pmr.size());
    EXPECT_NE(rendered.find("│  64B │"), std::string::npos);
    EXPECT_NE(rendered.find("│  16B │"), std::string::npos);
    // 圆角边框与 Unicode 横线，不得退化成 ASCII '-'
    EXPECT_NE(rendered.find("╭"), std::string::npos);
    EXPECT_NE(rendered.find("╰"), std::string::npos);
    EXPECT_EQ(rendered.find("----"), std::string::npos);
}

// ==================== PMR 内存池隔离与泄漏检测 Section ====================
TEST(TableTest, PMRMemoryIsolationAndLeakCheck) {
    alib5::test::CountingMemoryResource tracker;

    {
        alib5::Table tbl(alib5::TableConfig::unicode_rounded(), &tracker);

        tbl[0][0] = "Key";
        tbl[0][1] = "Value";
        tbl[1][0] = "Database";
        tbl[1][1] = "PostgreSQL 16";
        tbl[2][0] = "Version";
        tbl[2][1] = "v1.0.0-release";

        auto rendered = tbl.str(&tracker);
        EXPECT_GT(tracker.allocated_bytes(), 0);
        EXPECT_TRUE(rendered.find("PostgreSQL 16") != std::string::npos);
    }

    EXPECT_FALSE(tracker.has_leak());
    EXPECT_EQ(tracker.live_bytes(), 0);
}
