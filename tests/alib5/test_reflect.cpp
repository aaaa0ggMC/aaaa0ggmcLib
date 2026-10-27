/**
 * @file test_reflect.cpp
 * @brief 反射：别名/重命名、fill_by 异类填充、schema optional/required、validator 宽松缺失 (ALib5)
 */
#include <gtest/gtest.h>
#include "pmr_tracker.h"
#include <alib5/adata.h>
#include <optional>
#include <string>

namespace {

    struct Window {
        int width{0};
        int height{0};
    };

    struct AppCfg {
        [[=alib5::attr::rename<"win">{}]]
        Window window;
        [[=alib5::attr::alias<"old_name", "legacy">{}]]
        std::string name{"none"};
        int mode{7};
    };

    struct Big {
        int a{1};
        double b{2.5};
        std::string c{"x"};
    };

    struct Small {
        int a{0};
        double b{0.0};
    };

    struct Holder {
        Big big{};
        [[=alib5::attr::fill_by<"big">{}]]
        Small small{};
    };

    struct PriSrc {
        std::string title{"origin_title"};
        [[=alib5::attr::rename<"tag">{}]]
        std::string custom_tag{"rename_tag"};
        [[=alib5::attr::alias<"title">{}]]
        std::string alias_title{"alias_title_winner"};
        [[=alib5::attr::alias<"tag">{}]]
        std::string alias_tag{"alias_tag_winner"};
    };

    struct PriTgt {
        std::string title{""};
        std::string tag{""};
    };

    struct Inner {
        int x{0};
        int y{0};
    };

    struct Outer {
        [[=alib5::attr::schema::optional{}]]
        Inner inner;
        [[=alib5::attr::schema::required{}]]
        int must_have{0};
        int normal{0};
    };

    inline constexpr int kGadgetDefaultLevel = 42;
    inline constexpr int kWindowDefaultWidth = 10;
    inline constexpr int kWindowDefaultHeight = 100;

    struct Gadget {
        [[=alib5::attr::schema::default_value{kGadgetDefaultLevel}]]
        int level{42};
    };

    struct DeepSub {
        [[=alib5::attr::schema::required{}]]
        Gadget gadget;
        int plain{3};
    };

    struct NestedHolder {
        [[=alib5::attr::schema::optional{}]]
        DeepSub sub;
        int mode{1};
    };

    struct WindowWithDefaults {
        [[=alib5::attr::schema::default_value{kWindowDefaultWidth}]]
        int width{kWindowDefaultWidth};
        [[=alib5::attr::schema::default_value{kWindowDefaultHeight}]]
        int height{kWindowDefaultHeight};
    };

    struct DefaultsHolder {
        [[=alib5::attr::schema::optional{}]]
        WindowWithDefaults window;
        int mode{1};
    };

    enum class LookupMode { Fast, Slow };

    struct LookupCfg {
        LookupMode mode { LookupMode::Fast };
    };

} // namespace

// ---- 枚举名大小写不敏感 ---------------------------------------------------------------

TEST(ReflectTest, EnumNameLookupIgnoresCase) {
    using namespace alib5;
    for(const char* text : { R"({"mode":"Slow"})", R"({"mode":"slow"})", R"({"mode":"SLOW"})" }) {
        AData d;
        ASSERT_TRUE(data::JSON{}.parse(text, d));
        LookupCfg cfg;
        from_adata(cfg, d);
        EXPECT_EQ(cfg.mode, LookupMode::Slow) << text;
    }
}

// ---- 重命名与别名 ---------------------------------------------------------------------

TEST(ReflectTest, RenameAndAliasMatching) {
    using namespace alib5;
    AData d;
    d["win"]["width"] = 800;
    d["win"]["height"] = 600;
    d["legacy"] = "hello";
    d["mode"] = 3;

    AppCfg cfg;
    from_adata(cfg, d);
    EXPECT_EQ(cfg.window.width, 800);
    EXPECT_EQ(cfg.window.height, 600);
    EXPECT_EQ(cfg.name, "hello");  // 别名命中
    EXPECT_EQ(cfg.mode, 3);

    // 另一个别名
    AData d2;
    d2["win"]["width"] = 1;
    d2["old_name"] = "other";
    AppCfg cfg2;
    from_adata(cfg2, d2);
    EXPECT_EQ(cfg2.name, "other");
}

// ---- fill_by / fill_matching ----------------------------------------------------------

TEST(ReflectTest, FillByDuringFromADataAndSkipInSerialization) {
    using namespace alib5;
    AData d;
    d["big"]["a"] = 9;
    d["big"]["b"] = 1.5;
    d["big"]["c"] = "z";

    Holder h;
    from_adata(h, d);
    EXPECT_EQ(h.big.a, 9);
    EXPECT_EQ(h.small.a, 9);   // fill_by 异类填充
    EXPECT_EQ(h.small.b, 1.5);

    // fill_by 成员在 to_adata / generate_schema 中被 skip
    auto exported = to_adata(h);
    ASSERT_TRUE(exported.is_object());
    EXPECT_TRUE(exported.object().contains("big"));
    EXPECT_FALSE(exported.object().contains("small"));

    auto schema = generate_schema<Holder>();
    ASSERT_TRUE(schema.is_object());
    EXPECT_TRUE(schema.object().contains("big"));
    EXPECT_FALSE(schema.object().contains("small"));
}

TEST(ReflectTest, FillMatchingPriorityAliasOverRenameOverOrigin) {
    using namespace alib5;
    PriSrc src;
    PriTgt tgt;
    fill_matching(tgt, src);
    EXPECT_EQ(tgt.title, "alias_title_winner");
    EXPECT_EQ(tgt.tag, "alias_tag_winner");
}

TEST(ReflectTest, FillMatchingTypeIncompatibilityGracefulSkip) {
    using namespace alib5;
    struct SrcA { int v{1}; std::string s{"hello"}; };
    struct TgtA { int v{0}; };

    // 同名同类型 -> 填充
    SrcA sa;
    TgtA ta;
    fill_matching(ta, sa);
    EXPECT_EQ(ta.v, 1);

    // string -> int 不可赋值/不可构造: 不填充, 保持默认值
    struct TypeMismatchSource {
        std::string count{"not_a_number"};
        int width{1920};
    };
    struct TypeMismatchTarget {
        int count{999};
        int width{0};
    };
    TypeMismatchSource src;
    TypeMismatchTarget tgt;
    fill_matching(tgt, src);
    EXPECT_EQ(tgt.count, 999);    // 类型不兼容, 安全跳过
    EXPECT_EQ(tgt.width, 1920);   // 类型兼容, 正常赋值
}

// ---- schema: optional/required 与对象型节点约束 ----------------------------------------

TEST(ReflectTest, SchemaRequiredAndObjectMagicKey) {
    using namespace alib5;
    auto schema = generate_schema<Outer>();
    ASSERT_TRUE(schema.is_object());

    // window 是对象型 schema 节点, 成员级 OPTIONAL 必须落进 [ALIB5_OBJ] 规则串
    ASSERT_TRUE(schema.object().contains("inner"));
    auto& inner = schema["inner"];
    ASSERT_TRUE(inner.is_object());
    ASSERT_TRUE(inner.object().contains(magic_key_for_schema_restr));
    auto rule = inner[magic_key_for_schema_restr].to<std::string_view>();
    EXPECT_NE(rule.find("TYPE OBJECT"), std::string_view::npos);
    EXPECT_NE(rule.find("OPTIONAL"), std::string_view::npos);

    // width 显式 required; normal 未标记走默认策略
    auto must = schema["must_have"][0].to<std::string_view>();
    EXPECT_NE(must.find("TYPE INT"), std::string_view::npos);
    EXPECT_NE(must.find("REQUIRED"), std::string_view::npos);
    EXPECT_EQ(schema["normal"][0].to<std::string_view>(), "TYPE INT");
}

TEST(ReflectTest, ValidatorOptionalNestedStructKeyLevelBoundary) {
    using namespace alib5;
    alib5::test::CountingMemoryResource tracker;

    {
        auto schema = generate_schema<Outer>(&tracker);
        Validator validator(schema, &tracker);

        // 1. inner 整键缺席 -> optional 只管"键在不在", 整棵子树免检
        {
            AData doc(&tracker);
            doc["must_have"] = 1;
            doc["normal"] = 2;
            auto r = validator.validate(doc);
            EXPECT_TRUE(r.success);
            EXPECT_TRUE(r.recorded_errors.empty());
            EXPECT_TRUE(doc.object().contains("inner"));
            EXPECT_TRUE(doc["inner"].is_object());
        }

        // 2. inner 完整在场 -> 正常通过
        {
            AData doc(&tracker);
            doc["must_have"] = 1;
            doc["normal"] = 2;
            doc["inner"]["x"] = 1;
            doc["inner"]["y"] = 2;
            auto r = validator.validate(doc);
            EXPECT_TRUE(r.success);
            EXPECT_TRUE(r.recorded_errors.empty());
        }

        // 3. required 键缺席 -> 报错
        {
            AData doc(&tracker);
            doc["normal"] = 2;
            auto r = validator.validate(doc);
            EXPECT_FALSE(r.success);
            bool hit = false;
            for (const auto& e : r.recorded_errors) {
                if (e.find("Required child must_have") != std::string::npos) hit = true;
            }
            EXPECT_TRUE(hit);
        }
    }

    EXPECT_FALSE(tracker.has_leak());
    EXPECT_EQ(tracker.live_bytes(), 0u);
}

TEST(ReflectTest, ValidatorOptionalShellMaterializesSubtreeDefaults) {
    using namespace alib5;
    alib5::test::CountingMemoryResource tracker;

    {
        auto schema = generate_schema<DefaultsHolder>(&tracker);
        ASSERT_TRUE(schema.object().contains("window"));
        // default_value 落在标量节点的数组表达 [规则, 默认值] 上
        ASSERT_TRUE(schema["window"]["width"].is_array());
        EXPECT_EQ(schema["window"]["width"].array().size(), 2u);
        EXPECT_EQ(schema["window"]["width"][1].to<int>(), kWindowDefaultWidth);

        Validator validator(schema, &tracker);

        // 整键缺席: 不报错, 且默认值通过补出的壳落进 doc
        AData doc(&tracker);
        doc["mode"] = 2;
        auto r = validator.validate(doc);
        EXPECT_TRUE(r.success);
        EXPECT_TRUE(r.recorded_errors.empty());
        ASSERT_TRUE(doc.object().contains("window"));
        EXPECT_EQ(doc["window"]["width"].to<int>(), kWindowDefaultWidth);
        EXPECT_EQ(doc["window"]["height"].to<int>(), kWindowDefaultHeight);

        // 联动 from_adata: schema 默认值进入 C++ 结构体
        DefaultsHolder holder;
        from_adata(holder, doc);
        EXPECT_EQ(holder.window.width, kWindowDefaultWidth);
        EXPECT_EQ(holder.window.height, kWindowDefaultHeight);

        // 部分在场: 在场键照常严格校验, 缺失键用默认值补齐
        AData partial(&tracker);
        partial["mode"] = 2;
        partial["window"]["width"] = 5;
        EXPECT_TRUE(validator.validate(partial).success);
        EXPECT_EQ(partial["window"]["width"].to<int>(), 5);
        EXPECT_EQ(partial["window"]["height"].to<int>(), kWindowDefaultHeight);
    }

    EXPECT_FALSE(tracker.has_leak());
    EXPECT_EQ(tracker.live_bytes(), 0u);
}

TEST(ReflectTest, ValidatorRelaxedMissingPropagatesIntoNestedSubtree) {
    using namespace alib5;
    alib5::test::CountingMemoryResource tracker;

    {
        // optional sub -> { required gadget; plain } -> gadget { default_value level }
        // sub 缺席: sub 是 optional 壳, gadget 是 required 但无自身默认,
        // 应继续补壳 + relaxed 下钻, 让 gadget.level 的默认值落地, 而不是因 gadget 缺失报错
        auto schema = generate_schema<NestedHolder>(&tracker);
        ASSERT_TRUE(schema.object().contains("sub"));
        EXPECT_NE(
            schema["sub"][magic_key_for_schema_restr].to<std::string_view>().find("OPTIONAL"),
            std::string_view::npos
        );

        Validator validator(schema, &tracker);

        AData doc(&tracker);
        doc["mode"] = 1;
        auto r = validator.validate(doc);
        EXPECT_TRUE(r.success);
        EXPECT_TRUE(r.recorded_errors.empty());
        ASSERT_TRUE(doc.object().contains("sub"));
        ASSERT_TRUE(doc["sub"].object().contains("gadget"));
        EXPECT_EQ(doc["sub"]["gadget"]["level"].to<int>(), kGadgetDefaultLevel);
    }

    EXPECT_FALSE(tracker.has_leak());
    EXPECT_EQ(tracker.live_bytes(), 0u);
}

// ---- Validator::Result 诊断输出 --------------------------------------------------------

TEST(ReflectTest, ValidatorResultWriteToLogAndFormatter) {
    using namespace alib5;
    auto schema = generate_schema<Outer>();
    Validator validator(schema);

    AData doc;
    doc["normal"] = 2;  // must_have 缺席
    auto r = validator.validate(doc);
    EXPECT_FALSE(r.success);

    std::pmr::string rendered;
    r.write_to_log(rendered);
    EXPECT_NE(rendered.find("Validator::Result(success=false"), std::string::npos);
    EXPECT_NE(rendered.find("Required child must_have"), std::string::npos);

    // std::format / std::println
    auto text = std::format("{}", r);
    EXPECT_NE(text.find("Validator::Result(success=false"), std::string::npos);
    EXPECT_NE(text.find("Required child must_have"), std::string::npos);

    // 成功时同样可渲染
    AData ok;
    ok["must_have"] = 1;
    ok["normal"] = 2;
    auto r2 = validator.validate(ok);
    EXPECT_TRUE(r2.success);
    auto text2 = std::format("{}", r2);
    EXPECT_NE(text2.find("success=true"), std::string::npos);
}

TEST(ReflectTest, PMRMemoryIsolationAndLeakCheck) {
    using namespace alib5;
    alib5::test::CountingMemoryResource tracker;

    {
        AppCfg cfg;
        cfg.name = "very_long_string_to_ensure_dynamic_heap_allocation_and_pmr_check";
        auto doc = to_adata(cfg, &tracker);
        EXPECT_GT(tracker.allocated_bytes(), 0u);

        auto schema = generate_schema<AppCfg>(&tracker);
        EXPECT_GT(tracker.allocated_bytes(), 0u);

        AppCfg back;
        from_adata(back, doc);
        EXPECT_EQ(back.name, cfg.name);
    }

    EXPECT_FALSE(tracker.has_leak());
    EXPECT_EQ(tracker.live_bytes(), 0u);
}
