/**
 * @file test_map_config.cpp
 * @brief 字符串键关联容器（std::map / std::unordered_map）经反射读写测试 (ALib5)
 *
 * fog 的 scene.json/scene 描述使用 std::unordered_map<std::string, SceneMaterial>。
 * 迁移到 alib5 后该类型曾被当作普通类反射（去校验内部 _M_h/_M_buckets），导致
 * 配置校验必然失败；本测试固定住「映射 = 键字符串 -> 值对象的 JSON 对象」语义。
 */
#include <gtest/gtest.h>
#include "pmr_tracker.h"
#include <alib5/compact/load_config.h>
#include <map>
#include <memory_resource>
#include <string>
#include <unordered_map>
#include <vector>

namespace {

    struct Material {
        std::string name;
        int value {0};
        std::vector<std::string> tags;
    };

    struct Scene {
        std::unordered_map<std::string, Material> materials;
        std::map<std::string, int> weights;
        int version {0};
    };

} // namespace

TEST(MapConfig, DeserializeStringKeyedMaps) {
    using namespace alib5;
    Scene scene;
    auto result = compact::load_config_from_memory<Scene>(
        R"({"version":3,
            "materials":{
                "stone":{"name":"stone","value":7,"tags":["hard","gray"]},
                "wood":{"name":"wood","value":2,"tags":[]}
            },
            "weights":{"a":1,"b":2}})",
        scene);
    ASSERT_TRUE(result.success);
    EXPECT_EQ(scene.version, 3);
    ASSERT_EQ(scene.materials.size(), 2u);
    EXPECT_EQ(scene.materials.at("stone").name, "stone");
    EXPECT_EQ(scene.materials.at("stone").value, 7);
    ASSERT_EQ(scene.materials.at("stone").tags.size(), 2u);
    EXPECT_EQ(scene.materials.at("stone").tags[1], "gray");
    EXPECT_EQ(scene.materials.at("wood").value, 2);
    ASSERT_EQ(scene.weights.size(), 2u);
    EXPECT_EQ(scene.weights.at("b"), 2);
}

TEST(MapConfig, SerializeThenDeserializeKeepsMapSemantics) {
    using namespace alib5;
    Scene scene;
    scene.version = 4;
    scene.materials.emplace("glass", Material{"glass", 1, {"clear"}});
    scene.weights.emplace("z", 26);

    AData doc = to_adata(scene);
    // 必须是对象，而不是被误判成数组。
    ASSERT_TRUE(doc["materials"].is_object());
    ASSERT_TRUE(doc["weights"].is_object());
    EXPECT_EQ(doc["materials"].object().size(), 1u);

    Scene restored;
    auto result = compact::load_config_from_adata(doc, restored);
    ASSERT_TRUE(result.success);
    EXPECT_EQ(restored.version, 4);
    ASSERT_EQ(restored.materials.size(), 1u);
    EXPECT_EQ(restored.materials.at("glass").tags.at(0), "clear");
    ASSERT_EQ(restored.weights.size(), 1u);
    EXPECT_EQ(restored.weights.at("z"), 26);
}

TEST(MapConfig, EmptyMapDoesNotRequirePhantomMembers) {
    using namespace alib5;
    Scene scene;
    auto result = compact::load_config_from_memory<Scene>(
        R"({"version":0,"materials":{},"weights":{}})", scene);
    EXPECT_TRUE(result.success) << (result.recorded_errors.empty() ? "" : result.recorded_errors.front().c_str());
    EXPECT_TRUE(scene.materials.empty());
    EXPECT_TRUE(scene.weights.empty());
}

TEST(MapConfig, PMRMapRoundTripAndLeakCheck) {
    using namespace alib5;
    alib5::test::CountingMemoryResource tracker;
    {
        std::pmr::unordered_map<std::pmr::string, int> values(&tracker);
        AData doc(&tracker);
        doc["x"] = 1;
        auto result = compact::load_config_from_adata(doc, values);
        EXPECT_TRUE(result.success);
        ASSERT_EQ(values.size(), 1u);
        EXPECT_EQ(values.begin()->second, 1);
        EXPECT_GT(tracker.allocated_bytes(), 0u);
    }
    EXPECT_FALSE(tracker.has_leak());
    EXPECT_EQ(tracker.live_bytes(), 0u);
}
