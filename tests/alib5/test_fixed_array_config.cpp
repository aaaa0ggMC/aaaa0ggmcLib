/**
 * @file test_fixed_array_config.cpp
 * @brief 定长数组 std::array<T,N> 经 compact::load_config 反序列化测试 (ALib5)
 *
 * 覆盖 fog 等消费者大量使用的 std::array<float,3>/<int,3>（SceneVec / texture.extent 等）：
 *  - 顶层、嵌套结构、std::vector 中从 JSON 数组反序列化；
 *  - 数组长度不符应判为 validation 失败（Result.success=false，而非越界/abort）；
 *  - PMR 隔离与泄漏检查。
 */
#include <gtest/gtest.h>
#include "pmr_tracker.h"
#include <alib5/compact/load_config.h>
#include <array>
#include <vector>
#include <string>

namespace {

    struct Nested {
        std::array<float, 3> pos {};
        std::array<int, 3> idx {};
    };

    struct ArrayConfig {
        std::array<float, 3> extent {};
        std::array<int, 3> dims {};
        Nested nested {};
        std::vector<std::array<float, 3>> points {};
    };

} // namespace

TEST(FixedArrayConfig, DeserializeTopLevelNestedAndVector) {
    using namespace alib5;
    ArrayConfig cfg;
    auto r = compact::load_config_from_memory<ArrayConfig>(
        R"({"extent":[1.0,2.0,3.0],"dims":[4,5,6],
            "nested":{"pos":[7.5,8.5,9.5],"idx":[10,11,12]},
            "points":[[1.0,1.0,1.0],[2.0,2.0,2.0],[3.0,3.0,3.0]]})",
        cfg);
    EXPECT_TRUE(r.success);
    EXPECT_FLOAT_EQ(cfg.extent[0], 1.0f);
    EXPECT_FLOAT_EQ(cfg.extent[2], 3.0f);
    EXPECT_EQ(cfg.dims[0], 4);
    EXPECT_EQ(cfg.dims[2], 6);
    EXPECT_FLOAT_EQ(cfg.nested.pos[1], 8.5f);
    EXPECT_EQ(cfg.nested.idx[2], 12);
    ASSERT_EQ(cfg.points.size(), 3u);
    EXPECT_FLOAT_EQ(cfg.points[1][2], 2.0f);
    EXPECT_FLOAT_EQ(cfg.points[2][0], 3.0f);
}

TEST(FixedArrayConfig, LengthMismatchIsValidationFailureNotAbort) {
    using namespace alib5;
    {   // 顶层过短
        ArrayConfig cfg;
        auto r = compact::load_config_from_memory<ArrayConfig>(
            R"({"extent":[1.0,2.0],"dims":[4,5,6],"nested":{"pos":[7.0,8.0,9.0],"idx":[10,11,12]},"points":[]})", cfg);
        EXPECT_FALSE(r.success);
        EXPECT_FALSE(r.recorded_errors.empty());
    }
    {   // 顶层过长
        ArrayConfig cfg;
        auto r = compact::load_config_from_memory<ArrayConfig>(
            R"({"extent":[1.0,2.0,3.0,4.0],"dims":[4,5,6],"nested":{"pos":[7.0,8.0,9.0],"idx":[10,11,12]},"points":[]})", cfg);
        EXPECT_FALSE(r.success);
    }
    {   // 嵌套 int 数组长度不符
        ArrayConfig cfg;
        auto r = compact::load_config_from_memory<ArrayConfig>(
            R"({"extent":[1.0,2.0,3.0],"dims":[4,5,6],"nested":{"pos":[7.0,8.0,9.0],"idx":[10,11]},"points":[]})", cfg);
        EXPECT_FALSE(r.success);
    }
    {   // vector 内元素长度不符
        ArrayConfig cfg;
        auto r = compact::load_config_from_memory<ArrayConfig>(
            R"({"extent":[1.0,2.0,3.0],"dims":[4,5,6],"nested":{"pos":[7.0,8.0,9.0],"idx":[10,11,12]},"points":[[1.0,2.0]]})", cfg);
        EXPECT_FALSE(r.success);
        EXPECT_FALSE(r.recorded_errors.empty());
    }
}

TEST(FixedArrayConfig, PMRIsolationAndLeakCheck) {
    using namespace alib5;
    alib5::test::CountingMemoryResource tracker;
    {
        ArrayConfig cfg;
        auto r = compact::load_config_from_memory<ArrayConfig>(
            R"({"extent":[1.0,2.0,3.0],"dims":[4,5,6],"nested":{"pos":[7.0,8.0,9.0],"idx":[10,11,12]},"points":[[1.0,2.0,3.0]]})",
            cfg, &tracker);
        EXPECT_TRUE(r.success);
        EXPECT_GT(tracker.allocated_bytes(), 0u);   // 确经 PMR 分配
    }
    EXPECT_FALSE(tracker.has_leak());               // 作用域结束无残留
    EXPECT_EQ(tracker.live_bytes(), 0u);
}
