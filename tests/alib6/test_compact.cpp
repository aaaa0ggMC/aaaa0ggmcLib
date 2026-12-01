/**
 * @file test_compact.cpp
 * @brief Google Test 单元测试套件：alib6.compact 配置装载流水线与 Validator::Result 诊断输出
 * @version 6.0
 * @date 2026-10-14
 * 
 * @copyright Copyright (c) 2026
 * 
 */
#include <gtest/gtest.h>
#include "pmr_tracker.h"
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>
import alib6;

namespace {

    struct CompactConfig {
        std::string host{"127.0.0.1"};
        int port{8080};
        bool debug{true};
        std::vector<int> weights{1, 2, 3};
    };

    constexpr std::string_view good_json =
        R"({"host":"0.0.0.0","port":9000,"debug":false,"weights":[7,8]})";

    struct TempFileGuard {
        std::filesystem::path path;
        TempFileGuard(std::string_view name, std::string_view content)
            : path(std::filesystem::temp_directory_path() / name) {
            std::ofstream ofs(path);
            ofs << content;
            ofs.close();
        }
        ~TempFileGuard() {
            std::error_code ec;
            std::filesystem::remove(path, ec);
        }
        std::string str() const { return path.string(); }
    };

} // namespace

// ==================== 1. 内存源：正常路径 ====================

TEST(CompactLoadConfigTest, MemorySuccess) {
    CompactConfig cfg;
    auto result = alib6::load_config_from_memory(good_json, cfg);

    EXPECT_TRUE(result.success) << std::format("{}", result);
    EXPECT_TRUE(result.recorded_errors.empty());
    EXPECT_EQ(cfg.host, "0.0.0.0");
    EXPECT_EQ(cfg.port, 9000);
    EXPECT_FALSE(cfg.debug);
    ASSERT_EQ(cfg.weights.size(), 2u);
    EXPECT_EQ(cfg.weights[0], 7);
    EXPECT_EQ(cfg.weights[1], 8);
}

// ==================== 2. 内存源：解析失败 / 类型不符 ====================

TEST(CompactLoadConfigTest, MalformedContentReportsFailure) {
    CompactConfig cfg;
    auto result = alib6::load_config_from_memory("{ not a json", cfg);

    EXPECT_FALSE(result.success);
    EXPECT_FALSE(result.recorded_errors.empty());
    EXPECT_NE(std::format("{}", result).find("Validator::Result"), std::string::npos);
    // 失败时不应改写目标
    EXPECT_EQ(cfg.port, 8080);
}

TEST(CompactLoadConfigTest, TypeMismatchFailsValidation) {
    CompactConfig cfg;
    auto result = alib6::load_config_from_memory(R"({"port":"not-a-number"})", cfg);

    EXPECT_FALSE(result.success);
    EXPECT_FALSE(result.recorded_errors.empty());
}

// ==================== 3. 返回 T 口味：失败退回默认值 + ErrorWrapper 上报 ====================

TEST(CompactLoadConfigTest, ReturnsDefaultAndReportsError) {
    alib6::Error err;
    CompactConfig cfg = alib6::load_config_from_memory<CompactConfig>(
        "{ broken",
        alib6::get_default_resource(),
        false,
        alib6::ErrorWrapper(err)
    );

    EXPECT_EQ(cfg.port, 8080);
    EXPECT_EQ(cfg.host, "127.0.0.1");
    ASSERT_TRUE(err.has_error());
    EXPECT_FALSE(std::string(err[0].message).empty());
}

TEST(CompactLoadConfigTest, ReturnsValueSilentlyOnSuccess) {
    alib6::Error err;
    CompactConfig cfg = alib6::load_config_from_memory<CompactConfig>(
        good_json,
        alib6::get_default_resource(),
        false,
        alib6::ErrorWrapper(err)
    );

    EXPECT_EQ(cfg.port, 9000);
    EXPECT_FALSE(err.has_error());
}

// ==================== 4. 文件 / Entry 源 ====================

TEST(CompactLoadConfigTest, FileSuccess) {
    TempFileGuard tmp("alib6_compact_ok.json", good_json);

    CompactConfig cfg;
    auto result = alib6::load_config_from_file(tmp.str(), cfg);
    EXPECT_TRUE(result.success) << std::format("{}", result);
    EXPECT_EQ(cfg.port, 9000);
}

TEST(CompactLoadConfigTest, FileMissingIsNotFatalForOutParam) {
    CompactConfig cfg;
    const auto missing = (std::filesystem::temp_directory_path() / "alib6_definitely_missing_config.json").string();
    auto result = alib6::load_config_from_file(missing, cfg);

    EXPECT_FALSE(result.success);
    EXPECT_NE(std::format("{}", result).find("alib6_definitely_missing_config"), std::string::npos);
    EXPECT_EQ(cfg.port, 8080);
}

TEST(CompactLoadConfigTest, FileMissingReturnsDefaultAndReports) {
    alib6::Error err;
    const auto missing = (std::filesystem::temp_directory_path() / "alib6_definitely_missing_config.json").string();
    CompactConfig cfg = alib6::load_config_from_file<CompactConfig>(
        missing,
        alib6::get_default_resource(),
        false,
        alib6::ErrorWrapper(err)
    );

    EXPECT_EQ(cfg.port, 8080);
    EXPECT_TRUE(err.has_error());
}

TEST(CompactLoadConfigTest, EntrySource) {
    TempFileGuard tmp("alib6_compact_entry.json", good_json);
    auto entry = alib6::io::load_entry(tmp.str(), false);
    ASSERT_FALSE(entry.invalid());

    CompactConfig cfg;
    auto result = alib6::load_config_from_entry(entry, cfg);
    EXPECT_TRUE(result.success) << std::format("{}", result);
    EXPECT_EQ(cfg.host, "0.0.0.0");
}

TEST(CompactLoadConfigTest, AdataSource) {
    alib6::AData doc;
    ASSERT_TRUE(doc.load_from_memory(good_json));

    CompactConfig cfg;
    auto result = alib6::load_config_from_adata(doc, cfg);
    EXPECT_TRUE(result.success) << std::format("{}", result);
    EXPECT_EQ(cfg.weights.size(), 2u);
}

// ==================== 5. Validator::Result 诊断输出（write_to_log + std::formatter） ====================

TEST(CompactLoadConfigTest, ResultIsFormattableAndStreamable) {
    CompactConfig cfg;
    auto bad = alib6::load_config_from_memory(R"({"port":"oops"})", cfg);
    ASSERT_FALSE(bad.success);

    // std::format 支持
    const std::string text = std::format("{}", bad);
    EXPECT_NE(text.find("Validator::Result"), std::string::npos);

    // write_to_log：直接写入调用方的 PMR 缓冲，无中间分配
    alib6::test::CountingMemoryResource tracker;
    {
        std::pmr::string buf(&tracker);
        bad.write_to_log(buf);
        EXPECT_NE(buf.find("Validator::Result"), std::pmr::string::npos);
        EXPECT_GT(tracker.allocation_count(), 0u);
    }
    EXPECT_FALSE(tracker.has_leak());
    EXPECT_EQ(tracker.live_bytes(), 0u);
}

// ==================== 6. PMR 内存路由与泄漏检查 ====================

TEST(CompactLoadConfigTest, PMRMemoryIsolationAndLeakCheck) {
    alib6::test::CountingMemoryResource tracker;

    {
        CompactConfig cfg;
        auto result = alib6::load_config_from_memory(good_json, cfg, &tracker);

        EXPECT_TRUE(result.success) << std::format("{}", result);
        // schema 生成、校验与诊断字符串都必须走传入的内存池
        EXPECT_GT(tracker.allocation_count(), 0u);
        EXPECT_GT(tracker.allocated_bytes(), 0u);
    }

    // 作用域析构后，内存必须 100% 归还，绝无泄漏
    EXPECT_FALSE(tracker.has_leak());
    EXPECT_EQ(tracker.live_bytes(), 0u);
}
