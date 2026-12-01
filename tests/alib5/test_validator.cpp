/**
 * @file test_validator.cpp
 * @brief alib5 data 层回移行为回归测试 (ALib5)
 *
 * 覆盖从 alib6 回移时已核实的数据层缺陷：
 *  - 缺陷 1：validator 自定义 VALIDATE 失败被忽略，validate() 仍返回 true。
 *  - 缺陷 6：simp_validate_type 缺 RValue 分支，"TYPE VALUE" 规则永假。
 *  - 缺陷 8：Validator::validate(doc, ignore_missing) 便捷重载用默认 memory resource，
 *    绕过调用方 allocator。
 *  - 缺陷 9：tuple 下降越界处 alib5 直接 panic，alib6 为 break + 报错。
 *  - 缺陷 10：std::optional<T> 在 to_adata / from_adata / gen_schema 三处均无分支。
 *  - 缺陷 12：DefaultValue 固定写 root[1]，在 TUPLE 节点上覆盖元素 schema。
 */
#include <gtest/gtest.h>
#include "pmr_tracker.h"
#include <alib5/adata.h>
#include <array>
#include <optional>
#include <string>
#include <vector>

namespace {

    struct WithOptional {
        std::optional<int> count;
        std::optional<std::string> label;
        int fixed{0};
    };

    struct OptionalHolder {
        WithOptional inner;
        int mode{0};
    };

    inline constexpr int kTupleDefaultFirst = 7;

    struct TupleWithDefault {
        [[=alib5::attr::schema::default_value{kTupleDefaultFirst}]]
        std::array<int, 2> pair;
    };

    /// 供自定义 VALIDATE 使用：要求整数值为正。
    bool validate_positive(alib5::dadata_t& node, std::pmr::vector<std::pmr::string>& args) {
        (void)args;
        return node.to<int>() > 0;
    }

    inline constexpr int kScalarDefaultLevel = 11;

} // namespace

using namespace alib5;

// ==================== 缺陷 1：自定义 VALIDATE 失败必须让校验失败 ====================

TEST(ValidatorPort, CustomValidateFailureFailsValidation) {
    AData schema;
    // LIST 形态：[规则串, (可选)默认值]
    schema["level"][0] = "TYPE INT VALIDATE positive";

    Validator validator(schema);
    validator.emplace_validate_method("positive", validate_positive);

    // 通过的情况
    {
        AData doc;
        doc["level"] = 5;
        auto r = validator.validate(doc);
        EXPECT_TRUE(r.success);
        EXPECT_TRUE(r.recorded_errors.empty());
    }

    // 关键回归点：自定义校验返回 false，validate() 必须返回 false。
    {
        AData doc;
        doc["level"] = -5;
        auto r = validator.validate(doc);
        EXPECT_FALSE(r.success);
        ASSERT_FALSE(r.recorded_errors.empty());
        EXPECT_NE(r.recorded_errors.front().find("Validation(positive) failed"), std::string::npos);
    }

    // 未注册的校验方法只登记 missing，不算失败。
    {
        AData schema2;
        schema2["level"][0] = "TYPE INT VALIDATE not_registered";
        Validator v2(schema2);
        AData doc;
        doc["level"] = 1;
        auto r = v2.validate(doc);
        EXPECT_TRUE(r.success);
        EXPECT_EQ(r.missings.size(), 1u);
    }
}

// ==================== 缺陷 6：RValue 通配分支 ====================

TEST(ValidatorPort, TypeValueAcceptsAnyScalarButRejectsContainers) {
    // 语法约定：MIN/MAX/VALIDATE 后直接跟 token（参考 attr 生成的规则串）。

    // 1. 所有标量类型都必须命中 RValue 通配。
    {
        AData schema;
        schema["i"] = "TYPE VALUE";
        schema["d"] = "TYPE VALUE";
        schema["b"] = "TYPE VALUE";
        schema["s"] = "TYPE VALUE";
        Validator validator(schema);

        AData doc;
        doc["i"] = 42;
        doc["d"] = 1.5;
        doc["b"] = true;
        doc["s"] = "hello";
        auto r = validator.validate(doc);
        EXPECT_TRUE(r.success) << std::format("{}", r);
    }

    // 2. 容器类型仍然要被拒绝。
    {
        AData schema;
        schema["arr"] = "TYPE VALUE";
        schema["obj"] = "TYPE VALUE";
        Validator validator(schema);

        AData doc;
        doc["arr"][0] = 1;
        doc["obj"]["k"] = 1;
        auto r = validator.validate(doc);
        EXPECT_FALSE(r.success);
        bool hit_arr = false;
        bool hit_obj = false;
        for (const auto& e : r.recorded_errors) {
            if (e.find(".arr") != std::string::npos) hit_arr = true;
            if (e.find(".obj") != std::string::npos) hit_obj = true;
        }
        EXPECT_TRUE(hit_arr);
        EXPECT_TRUE(hit_obj);
    }
}

// ==================== 缺陷 8：便捷重载必须走 Validator 的 allocator ====================

TEST(ValidatorPort, ConvenienceOverloadUsesValidatorAllocator) {
    alib5::test::CountingMemoryResource tracker;

    {
        AData schema;
        schema["level"][0] = "TYPE INT MIN 10";
        Validator validator(schema, &tracker);

        AData doc(&tracker);
        doc["level"] = 1; // 触发一次错误记录

        const size_t before = tracker.allocated_bytes();
        auto r = validator.validate(doc);
        EXPECT_FALSE(r.success);
        ASSERT_FALSE(r.recorded_errors.empty());

        // 错误字符串必须从 tracker 分配，而不是偷偷走全局默认资源。
        EXPECT_GT(tracker.allocated_bytes(), before);
        EXPECT_EQ(
            r.recorded_errors.get_allocator().resource(),
            static_cast<std::pmr::memory_resource*>(&tracker)
        );
        EXPECT_EQ(r.missings.get_allocator().resource(), static_cast<std::pmr::memory_resource*>(&tracker));
    }

    EXPECT_FALSE(tracker.has_leak());
    EXPECT_EQ(tracker.live_bytes(), 0);
}

// ==================== 缺陷 9：tuple 下降越界不得 panic ====================

TEST(ValidatorPort, TupleDescentOutOfRangeReportsInsteadOfPanicking) {
    // 直接构造 Node 树，绕过 from_adata 的 min/max 自动补齐，
    // 这样才能单独触达"数据比 TUPLE 规则长"的下钻分支。
    Validator validator;
    auto& n = validator.root;
    n.type_restrict = Validator::Node::RArray;
    n.is_tuple = true;
    n.array_subs.emplace_back(validator.allocator);
    n.array_subs[0].type_restrict = Validator::Node::RInt;

    AData doc;
    doc[0] = 1;
    doc[1] = 2;
    doc[2] = 3; // 超出 array_subs 的 1 条规则

    auto r = validator.validate(doc);
    EXPECT_FALSE(r.success);
    bool hit = false;
    for (const auto& e : r.recorded_errors) {
        if (e.find("Expected tuple size") != std::string::npos) hit = true;
    }
    EXPECT_TRUE(hit);

    // 长度匹配时照常通过。
    AData ok;
    ok[0] = 1;
    EXPECT_TRUE(validator.validate(ok).success);
}

TEST(ValidatorPort, TupleSchemaLengthMismatchIsValidationFailure) {
    AData schema;
    schema["pair"][0] = "TUPLE";
    schema["pair"][1] = "TYPE INT";
    schema["pair"][2] = "TYPE STRING";

    Validator validator(schema);

    AData good;
    good["pair"][0] = 1;
    good["pair"][1] = "a";
    EXPECT_TRUE(validator.validate(good).success);

    AData too_long;
    too_long["pair"][0] = 1;
    too_long["pair"][1] = "a";
    too_long["pair"][2] = 3;
    EXPECT_FALSE(validator.validate(too_long).success);

    AData too_short;
    too_short["pair"][0] = 1;
    EXPECT_FALSE(validator.validate(too_short).success);
}

// ==================== 缺陷 10：std::optional 三处分支 ====================

TEST(ValidatorPort, OptionalRoundTripThroughToAndFromAData) {
    WithOptional src;
    src.count = 5;
    src.label = std::nullopt;
    src.fixed = 3;

    auto doc = to_adata(src);
    ASSERT_TRUE(doc.is_object());
    EXPECT_EQ(doc["count"].to<int>(), 5);
    EXPECT_TRUE(doc["label"].is_null());
    EXPECT_EQ(doc["fixed"].to<int>(), 3);

    // 反序列化：有值 -> 填充；NULL -> 置空
    WithOptional back;
    from_adata(back, doc);
    ASSERT_TRUE(back.count.has_value());
    EXPECT_EQ(*back.count, 5);
    EXPECT_FALSE(back.label.has_value());
    EXPECT_EQ(back.fixed, 3);

    // 反向：显式 NULL 输入
    WithOptional cleared;
    cleared.count = 9;
    cleared.label = "x";
    AData nulled;
    nulled["count"].set_null();
    nulled["label"].set_null();
    from_adata(cleared, nulled);
    EXPECT_FALSE(cleared.count.has_value());
    EXPECT_FALSE(cleared.label.has_value());
}

TEST(ValidatorPort, OptionalGeneratesSchemaWithOptionalRule) {
    auto schema = generate_schema<WithOptional>();
    ASSERT_TRUE(schema.is_object());
    ASSERT_TRUE(schema.object().contains("count"));

    // count 是 optional<int>：schema 形态为 [ "TYPE INT OPTIONAL" ]
    ASSERT_TRUE(schema["count"].is_array());
    auto rule = schema["count"][0].to<std::string_view>();
    EXPECT_NE(rule.find("TYPE INT"), std::string_view::npos);
    EXPECT_NE(rule.find("OPTIONAL"), std::string_view::npos);

    // fixed 是普通 int，不应被污染成 OPTIONAL
    EXPECT_EQ(schema["fixed"][0].to<std::string_view>(), "TYPE INT");
}

TEST(ValidatorPort, OptionalSchemaValidatesAndFillsThroughValidator) {
    auto schema = generate_schema<WithOptional>();
    Validator validator(schema);

    // 可选键缺席 -> 不报错，C++ 侧保持默认（nullopt）
    {
        AData doc;
        doc["fixed"] = 1;
        auto r = validator.validate(doc);
        EXPECT_TRUE(r.success) << std::format("{}", r);
        WithOptional holder;
        from_adata(holder, doc);
        EXPECT_FALSE(holder.count.has_value());
        EXPECT_EQ(holder.fixed, 1);
    }

    // 可选键在场 -> 正常填充
    {
        AData doc;
        doc["count"] = 12;
        doc["label"] = "hello";
        doc["fixed"] = 2;
        auto r = validator.validate(doc);
        EXPECT_TRUE(r.success) << std::format("{}", r);
        WithOptional holder;
        from_adata(holder, doc);
        ASSERT_TRUE(holder.count.has_value());
        EXPECT_EQ(*holder.count, 12);
        ASSERT_TRUE(holder.label.has_value());
        EXPECT_EQ(*holder.label, "hello");
    }
}

TEST(ValidatorPort, NestedOptionalHolderRoundTrip) {
    OptionalHolder src;
    src.inner.count = 4;
    src.inner.fixed = 8;
    src.mode = 9;

    auto doc = to_adata(src);
    ASSERT_TRUE(doc.is_object());
    EXPECT_EQ(doc["inner"]["count"].to<int>(), 4);
    EXPECT_TRUE(doc["inner"]["label"].is_null());

    OptionalHolder back;
    from_adata(back, doc);
    ASSERT_TRUE(back.inner.count.has_value());
    EXPECT_EQ(*back.inner.count, 4);
    EXPECT_FALSE(back.inner.label.has_value());
    EXPECT_EQ(back.inner.fixed, 8);
    EXPECT_EQ(back.mode, 9);
}

TEST(ValidatorPort, OptionalPMRMemoryIsolationAndLeakCheck) {
    alib5::test::CountingMemoryResource tracker;

    {
        WithOptional src;
        src.label = std::string("a_long_optional_string_payload_to_force_heap_allocation");
        auto doc = to_adata(src, &tracker);
        EXPECT_GT(tracker.allocated_bytes(), 0u);

        auto schema = generate_schema<WithOptional>(&tracker);
        Validator validator(schema, &tracker);

        AData target(&tracker);
        target["count"] = 1;
        target["fixed"] = 2;
        auto r = validator.validate(target);
        EXPECT_TRUE(r.success) << std::format("{}", r);

        WithOptional back;
        from_adata(back, target);
        EXPECT_FALSE(back.label.has_value());
        ASSERT_TRUE(back.count.has_value());
        EXPECT_EQ(*back.count, 1);

        // 字符串在场时必须原样往返（走 PMR 分配）
        AData with_label(&tracker);
        with_label["count"] = 1;
        with_label["label"] = *src.label;
        with_label["fixed"] = 2;
        auto r2 = validator.validate(with_label);
        EXPECT_TRUE(r2.success) << std::format("{}", r2);
        WithOptional back2;
        from_adata(back2, with_label);
        ASSERT_TRUE(back2.label.has_value());
        EXPECT_EQ(*back2.label, *src.label);
    }

    EXPECT_FALSE(tracker.has_leak());
    EXPECT_EQ(tracker.live_bytes(), 0);
}

// ==================== 缺陷 12：DefaultValue 不能覆盖 TUPLE 元素 schema ====================

TEST(ValidatorPort, DefaultValueDoesNotClobberTupleElementSchema) {
    auto schema = generate_schema<TupleWithDefault>();
    ASSERT_TRUE(schema.is_object());
    ASSERT_TRUE(schema.object().contains("pair"));

    auto& pair = schema["pair"];
    ASSERT_TRUE(pair.is_array());
    // root[0] 是 TUPLE 规则串
    EXPECT_EQ(pair[0].to<std::string_view>(), "TUPLE");

    // 关键回归点：root[1] 必须仍是"第 0 个元素的子 schema"，
    // 不能被 DefaultValue 覆写成裸标量 7。
    ASSERT_TRUE(pair[1].is_array());
    EXPECT_EQ(pair[1][0].to<std::string_view>(), "TYPE INT");
    ASSERT_TRUE(pair[2].is_array());
    EXPECT_EQ(pair[2][0].to<std::string_view>(), "TYPE INT");

    // schema 依旧可以驱动 validate
    Validator validator(schema);
    AData doc;
    doc["pair"][0] = 1;
    doc["pair"][1] = 2;
    EXPECT_TRUE(validator.validate(doc).success);

    AData bad;
    bad["pair"][0] = 1;
    EXPECT_FALSE(validator.validate(bad).success);
}

TEST(ValidatorPort, DefaultValueStillLandsOnScalarListSlot) {
    // 回归保护：LIST/标量形态下 root[1] 仍然是默认值槽，修复不能把这条路改坏。
    struct ScalarDefault {
        [[=alib5::attr::schema::default_value{kScalarDefaultLevel}]]
        int level{0};
    };

    auto schema = generate_schema<ScalarDefault>();
    ASSERT_TRUE(schema["level"].is_array());
    ASSERT_EQ(schema["level"].array().size(), 2u);
    EXPECT_EQ(schema["level"][0].to<std::string_view>(), "TYPE INT");
    EXPECT_EQ(schema["level"][1].to<int>(), kScalarDefaultLevel);

    Validator validator(schema);
    AData doc;
    doc["level"].set_null();
    auto r = validator.validate(doc);
    EXPECT_TRUE(r.success) << std::format("{}", r);
    EXPECT_EQ(doc["level"].to<int>(), 11);
}

TEST(ValidatorPort, ValidatorCopyMoveAndUnknownDirective) {
    alib5::test::CountingMemoryResource tracker;

    {
        AData schema(&tracker);
        schema["name"] = "TYPE STRING MIN 1";
        schema["port"] = "TYPE INT MIN 1024 MAX 65535";

        Validator v1(schema, &tracker);
        Validator v2(v1);
        Validator v3(std::move(v2));

        AData good(&tracker);
        good["name"] = "srv";
        good["port"] = 8080;
        EXPECT_TRUE(v3.validate(good).success);

        AData bad(&tracker);
        bad["name"] = "";
        bad["port"] = 80;
        EXPECT_FALSE(v3.validate(bad).success);

        // 未知 DSL 指令必须触发解析/构建失败而非静默放行
        AData invalid_schema(&tracker);
        invalid_schema["field"] = "TYPE INT TOTALLY_UNKNOWN_DIRECTIVE";
        Validator invalid_v(&tracker);
        auto parse_err = invalid_v.from_adata(invalid_schema);
        EXPECT_FALSE(parse_err.empty());
    }

    EXPECT_FALSE(tracker.has_leak());
    EXPECT_EQ(tracker.live_bytes(), 0u);
}

TEST(ValidatorPort, TomlDumpRoundTrip) {
    alib5::test::CountingMemoryResource tracker;

    {
        AData src(&tracker);
        src["title"] = "alib5-config";
        src["nested"]["port"] = 9000;
        src["nested"]["tls"] = true;
        src["nested"]["tags"][0] = "fast";
        src["nested"]["tags"][1] = "pmr";

        auto dumped = src.str<alib5::data::TOML>();
        EXPECT_NE(dumped.find("title"), std::string::npos);
        EXPECT_NE(dumped.find("port"), std::string::npos);

        AData roundtrip(&tracker);
        EXPECT_TRUE(roundtrip.load_from_memory<alib5::data::TOML>(dumped));
        EXPECT_EQ(roundtrip["title"].to<std::string_view>(), "alib5-config");
        EXPECT_EQ(roundtrip["nested"]["port"].to<int>(), 9000);
        EXPECT_TRUE(roundtrip["nested"]["tls"].to<bool>());
        EXPECT_EQ(roundtrip["nested"]["tags"].array().size(), 2u);
    }

    EXPECT_FALSE(tracker.has_leak());
    EXPECT_EQ(tracker.live_bytes(), 0u);
}
