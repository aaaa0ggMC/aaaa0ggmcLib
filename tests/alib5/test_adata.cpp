/**
 * @file test_adata.cpp
 * @brief AData JSON 转义 (RFC 8259) 与 Flat 扁平化策略测试 (ALib5)
 */
#include <gtest/gtest.h>
#include "pmr_tracker.h"
#include <alib5/adata.h>
#include <string>

namespace {

    struct FlatWindow {
        int x{0};
        int y{0};
    };

    // 注意: ALib5 的 to_adata 尚不支持 std::optional 成员(会按类类型反射其内部存储),
    // 因此这里不用 optional; null 渲染用下面手工构建的 AData 覆盖
    struct FlatOuter {
        int id{0};
        std::string name;
        bool active{false};
        double ratio{0.0};
        std::vector<int> tags;
        FlatWindow win{};
    };

    std::string json_of(const alib5::AData& d, alib5::data::JSONConfig cfg = {}) {
        alib5::data::JSON json(cfg);
        std::string out;
        json.dump(out, d);
        return out;
    }

} // namespace

// ==================== JSON dump 转义: 合法 RFC 8259 ====================

TEST(ADataTest, JsonDumpEscapesKeysAndValues) {
    using namespace alib5;
    AData d;
    d["a\"b"] = "x\\y";
    d["ctrl"] = "tab\tnl\nq\"quote\\";

    auto text = json_of(d);
    // 键与值都必须是 JSON 合法转义, 而不是 C 风格 \xNN / \a \v \e
    EXPECT_NE(text.find("\"a\\\"b\""), std::string::npos);
    EXPECT_NE(text.find("\"x\\\\y\""), std::string::npos);
    EXPECT_NE(text.find("\\t"), std::string::npos);
    EXPECT_NE(text.find("\\n"), std::string::npos);
    EXPECT_NE(text.find("\\\""), std::string::npos);
    EXPECT_EQ(text.find("\\x"), std::string::npos);
    EXPECT_EQ(text.find("\\a"), std::string::npos);
    EXPECT_EQ(text.find("\\v"), std::string::npos);
    EXPECT_EQ(text.find("\\e"), std::string::npos);
}

TEST(ADataTest, JsonDumpEscapesControlCharsAsUnicode) {
    using namespace alib5;
    AData d;
    d["c"] = std::string("a\0001\037b", 6);

    auto text = json_of(d);
    EXPECT_NE(text.find("\\u0000"), std::string::npos);
    EXPECT_NE(text.find("\\u001f"), std::string::npos);
}

TEST(ADataTest, JsonDumpEnsureAsciiUsesSurrogatePairs) {
    using namespace alib5;
    AData d;
    d["cn"] = "中文";      // U+4E2D U+6587
    d["emoji"] = "😀";     // U+1F600 -> 代理对

    alib5::data::JSONConfig cfg;
    cfg.ensure_ascii = true;
    auto text = json_of(d, cfg);
    EXPECT_NE(text.find("\\u4e2d"), std::string::npos);
    EXPECT_NE(text.find("\\u6587"), std::string::npos);
    EXPECT_NE(text.find("\\ud83d"), std::string::npos);
    EXPECT_NE(text.find("\\ude00"), std::string::npos);

    // 非 ensure_ascii 时原样输出 UTF-8
    auto raw = json_of(d);
    EXPECT_NE(raw.find("中文"), std::string::npos);
}

TEST(ADataTest, JsonDumpEscapingRoundTrip) {
    using namespace alib5;
    AData d;
    d["k\"ey"] = "v\nal\\ue\t\"quoted\"";
    d["nested"]["deep"] = "😀";

    auto text = json_of(d);

    AData back;
    ASSERT_TRUE(back.load_from_memory<data::JSON>(text));
    EXPECT_EQ(back["k\"ey"].to<std::string_view>(), "v\nal\\ue\t\"quoted\"");
    EXPECT_EQ(back["nested"]["deep"].to<std::string_view>(), "😀");
}

// ==================== Flat 扁平化控制台输出策略 ====================

TEST(ADataTest, JsonFixedPrecisionPreservesScalarsAndDoublePrecision) {
    using namespace alib5;
    AData doc;
    doc["version"] = 1;
    doc["count"] = 32;
    doc["enabled"] = true;
    doc["disabled"] = false;
    doc["nothing"].set_null();
    constexpr double precise = 1.2345678901234567;
    doc["precise"] = precise;
    for(bool warnings : {false, true}) {
        data::JSON json({.warn_when_nan = warnings, .float_precision = 47});
        std::string text;
        EXPECT_EQ(json.dump(text, doc), data::JSON::Success);
        AData parsed;
        ASSERT_TRUE(json.parse(text, parsed));
        EXPECT_EQ(parsed["version"].to<int>(), 1);
        EXPECT_EQ(parsed["count"].to<int>(), 32);
        EXPECT_TRUE(parsed["enabled"].to<bool>());
        EXPECT_FALSE(parsed["disabled"].to<bool>());
        EXPECT_EQ(parsed["enabled"].value().get_type(), Value::BOOL);
        EXPECT_EQ(parsed["disabled"].value().get_type(), Value::BOOL);
        EXPECT_EQ(parsed["count"].value().get_type(), Value::INT);
        EXPECT_TRUE(parsed["nothing"].is_null());
        EXPECT_DOUBLE_EQ(parsed["precise"].to<double>(), precise);
    }
}

TEST(ADataTest, JsonFixedPrecisionPMRMemoryIsolationAndLeakCheck) {
    using namespace alib5;
    alib5::test::CountingMemoryResource tracker;
    {
        AData doc(&tracker);
        doc["number"] = 0.125;
        doc["integer"] = 42;
        std::pmr::string text(&tracker);
        data::JSON json({.float_precision = 47});
        EXPECT_EQ(json.dump(text, doc), data::JSON::Success);
        AData parsed(&tracker);
        ASSERT_TRUE(json.parse(text, parsed));
        EXPECT_DOUBLE_EQ(parsed["number"].to<double>(), 0.125);
        EXPECT_EQ(parsed["integer"].to<int>(), 42);
        EXPECT_GT(tracker.allocated_bytes(), 0u);
    }
    EXPECT_FALSE(tracker.has_leak());
    EXPECT_EQ(tracker.live_bytes(), 0u);
}

TEST(ADataTest, FlatPolicyDump) {
    using namespace alib5;
    FlatWindow window{10, 20};
    EXPECT_EQ(to_adata(window).str<data::Flat>(), "x=10,y=20");

    FlatOuter outer;
    outer.id = 7;
    outer.name = "123";  // 形似数字, 应被加引号避免解析歧义
    outer.active = true;
    outer.ratio = 1.5;
    outer.tags = {1, 2, 3};
    outer.win = {10, 20};

    auto ad = to_adata(outer);
    auto text = ad.str<data::Flat>();
    EXPECT_EQ(
        text,
        "active=true,id=7,name=\"123\",ratio=1.5,"
        "tags[0]=1,tags[1]=2,tags[2]=3,win.x=10,win.y=20"
    );

    // null 值渲染
    AData with_null;
    with_null["nothing"].set_null();
    EXPECT_EQ(with_null.str<data::Flat>(), "nothing=null");

    // 自定义配置: 点号数组下标
    data::FlatConfig cfg;
    cfg.array_bracket = false;
    auto text2 = ad.str<data::Flat>(data::Flat(cfg));
    EXPECT_NE(text2.find("tags.0=1"), std::string::npos);
}

TEST(ADataTest, FlatPolicyLossyParseRoundTrip) {
    using namespace alib5;
    FlatWindow window{10, 20};
    auto text = to_adata(window).str<data::Flat>();
    EXPECT_EQ(text, "x=10,y=20");

    // 有损解析回 AData: 数字可还原类型, 嵌套路径可还原结构
    AData doc;
    data::Flat flat;
    EXPECT_TRUE(flat.parse(text, doc));
    EXPECT_TRUE(doc.is_object());
    EXPECT_EQ(doc["x"].to<int>(), 10);
    EXPECT_EQ(doc["y"].to<int>(), 20);

    FlatOuter outer;
    outer.id = 7;
    outer.name = "123";
    outer.active = true;
    outer.ratio = 1.5;
    outer.tags = {1, 2, 3};
    outer.win = {10, 20};

    auto dumped = to_adata(outer).str<data::Flat>();

    AData back;
    EXPECT_TRUE(flat.parse(dumped, back));
    EXPECT_EQ(back["id"].to<int>(), 7);
    EXPECT_EQ(back["name"].to<std::string_view>(), "123");
    EXPECT_TRUE(back["active"].to<bool>());
    EXPECT_NEAR(back["ratio"].to<double>(), 1.5, 1e-9);
    EXPECT_EQ(back["win"]["x"].to<int>(), 10);
    EXPECT_EQ(back["win"]["y"].to<int>(), 20);
    ASSERT_TRUE(back["tags"].is_array());
    EXPECT_EQ(back["tags"].array().size(), 3u);
    EXPECT_EQ(back["tags"][1].to<int>(), 2);

    // 有损性验证: 无引号的形似数字字符串会被推断成整数
    AData lossy;
    EXPECT_TRUE(flat.parse("name=123", lossy));
    EXPECT_EQ(lossy["name"].value().get_type(), alib5::Value::INT);

    // null 往返
    AData nulls;
    EXPECT_TRUE(flat.parse("a=null,b=true,c=false", nulls));
    EXPECT_TRUE(nulls["a"].is_null());
    EXPECT_TRUE(nulls["b"].to<bool>());
    EXPECT_FALSE(nulls["c"].to<bool>());
}

TEST(ADataTest, FlatPolicyDumpToCustomContainerAndParseFailures) {
    using namespace alib5;
    AData d;
    d["a"] = 1;
    std::string out;
    d.dump(out, data::Flat());
    EXPECT_EQ(out, "a=1");

    data::Flat flat;
    AData root_scalar;
    EXPECT_TRUE(flat.parse("42", root_scalar));
    EXPECT_EQ(root_scalar.to<int>(), 42);

    AData empty;
    EXPECT_TRUE(flat.parse("", empty));
    EXPECT_TRUE(empty.is_null());

    AData bad;
    EXPECT_FALSE(flat.parse("a=1,b", bad));  // 缺少键值分隔符
}

TEST(ADataTest, FlatPolicyPMRMemoryIsolationAndLeakCheck) {
    using namespace alib5;
    alib5::test::CountingMemoryResource tracker;

    {
        AData doc(&tracker);
        doc["x"] = 1;
        doc["y"] = 2;
        auto text = doc.template str<data::Flat>();
        EXPECT_EQ(text, "x=1,y=2");
        EXPECT_GT(tracker.allocated_bytes(), 0u);

        data::Flat flat;
        AData parsed(&tracker);
        EXPECT_TRUE(flat.parse(text, parsed));
        EXPECT_EQ(parsed["x"].to<int>(), 1);
        EXPECT_EQ(parsed["y"].to<int>(), 2);
    }

    EXPECT_FALSE(tracker.has_leak());
    EXPECT_EQ(tracker.live_bytes(), 0u);
}
