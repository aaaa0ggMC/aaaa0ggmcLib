/**
 * @file test_compact.cpp
 * @brief compact 配置装载流水线 load_config_from_* 测试 (ALib5)
 */
#include <gtest/gtest.h>
#include "pmr_tracker.h"
#include <alib5/compact/load_config.h>
#include <alib5/aio.h>
#include <filesystem>
#include <string>

namespace {

    struct ServerCfg {
        std::string host{"127.0.0.1"};
        int port{8080};
        [[=alib5::attr::schema::optional{}]]
        std::string note{"none"};
    };

} // namespace

TEST(CompactTest, LoadConfigFromMemory) {
    using namespace alib5;
    ServerCfg cfg;
    auto r = compact::load_config_from_memory<ServerCfg>(
        R"({"host":"0.0.0.0","port":9090})", cfg);
    EXPECT_TRUE(r.success);
    EXPECT_EQ(cfg.host, "0.0.0.0");
    EXPECT_EQ(cfg.port, 9090);
    EXPECT_EQ(cfg.note, "none");  // optional 缺席 -> C++ 默认成员兜底
}

TEST(CompactTest, LoadConfigValidationFailure) {
    using namespace alib5;
    ServerCfg cfg;
    auto r = compact::load_config_from_memory<ServerCfg>(
        R"({"host":"x","port":"not_a_number"})", cfg);
    EXPECT_FALSE(r.success);
    EXPECT_FALSE(r.recorded_errors.empty());
}

TEST(CompactTest, LoadConfigParseFailure) {
    using namespace alib5;
    ServerCfg cfg;
    auto r = compact::load_config_from_memory<ServerCfg>("{{{bad json", cfg);
    EXPECT_FALSE(r.success);
    EXPECT_FALSE(r.recorded_errors.empty());
}

TEST(CompactTest, LoadConfigFromMissingFile) {
    using namespace alib5;
    ServerCfg cfg;
    auto r = compact::load_config_from_file<ServerCfg>("/definitely/not/here.json", cfg);
    EXPECT_FALSE(r.success);
    EXPECT_FALSE(r.recorded_errors.empty());
}

TEST(CompactTest, LoadConfigFromRealFile) {
    using namespace alib5;
    const auto path_obj = std::filesystem::temp_directory_path() / "alib5_load_config_test.json";
    const std::string path = path_obj.string();
    {
        FILE* f = std::fopen(path.c_str(), "w");
        ASSERT_NE(f, nullptr);
        std::fputs(R"({"host":"10.0.0.1","port":1234,"note":"hi"})", f);
        std::fclose(f);
    }

    ServerCfg cfg;
    auto r = compact::load_config_from_file<ServerCfg>(path, cfg);
    EXPECT_TRUE(r.success);
    EXPECT_EQ(cfg.host, "10.0.0.1");
    EXPECT_EQ(cfg.port, 1234);
    EXPECT_EQ(cfg.note, "hi");

    std::error_code ec;
    std::filesystem::remove(path_obj, ec);
}

TEST(CompactTest, LoadConfigReturningTReportsViaInvokeError) {
    using namespace alib5;
    static int error_hits = 0;
    set_fast_error_callback([](const RuntimeError& e) {
        if (e.id == err_config_error) ++error_hits;
    });

    // 成功: 不上报
    auto cfg = compact::load_config_from_memory<ServerCfg>(R"({"host":"h","port":1})");
    EXPECT_EQ(cfg.host, "h");
    EXPECT_EQ(cfg.port, 1);
    EXPECT_EQ(error_hits, 0);

    // 失败: 返回默认构造的 T 并上报一次
    auto cfg2 = compact::load_config_from_memory<ServerCfg>(R"({"host":"h","port":"bad"})");
    EXPECT_EQ(cfg2.host, "127.0.0.1");
    EXPECT_EQ(cfg2.port, 8080);
    EXPECT_EQ(error_hits, 1);

    set_fast_error_callback(nullptr);
}

TEST(CompactTest, LoadConfigReturningTReportsViaErrorWrapper) {
    using namespace alib5;
    alib5::Error err;

    // 失败: 返回默认构造的 T，并把 Result 诊断上报给 ErrorWrapper（alib6 形状）
    auto cfg = compact::load_config_from_memory<ServerCfg>(
        R"({"host":"h","port":"bad"})",
        ALIB5_DEFAULT_MEMORY_RESOURCE,
        false,
        alib5::ErrorWrapper(err)
    );
    EXPECT_EQ(cfg.host, "127.0.0.1");
    EXPECT_EQ(cfg.port, 8080);
    ASSERT_TRUE(err.has_error());
    EXPECT_EQ(err[0].code, err_config_error);
    EXPECT_NE(err[0].message.find("Validator::Result"), std::string::npos);

    // 成功: 不上报
    err.clear();
    auto ok = compact::load_config_from_memory<ServerCfg>(
        R"({"host":"h","port":1})",
        ALIB5_DEFAULT_MEMORY_RESOURCE,
        false,
        alib5::ErrorWrapper(err)
    );
    EXPECT_EQ(ok.port, 1);
    EXPECT_FALSE(err.has_error());
}

TEST(CompactTest, LoadConfigFromMissingFileViaErrorWrapper) {
    using namespace alib5;
    alib5::Error err;
    auto cfg = compact::load_config_from_file<ServerCfg>(
        "/definitely/not/here.json",
        ALIB5_DEFAULT_MEMORY_RESOURCE,
        false,
        alib5::ErrorWrapper(err)
    );
    EXPECT_EQ(cfg.port, 8080);
    ASSERT_TRUE(err.has_error());
    EXPECT_NE(err[0].message.find("configuration file not found"), std::string::npos);
}

TEST(CompactTest, LoadConfigIgnoreMissing) {
    using namespace alib5;
    // ignore_missing = true：schema 中缺席的键不算错误（稀疏配置）
    ServerCfg cfg;
    auto r = compact::load_config_from_memory<ServerCfg>(
        R"({"host":"only-host"})", cfg, ALIB5_DEFAULT_MEMORY_RESOURCE, true);
    EXPECT_TRUE(r.success);
    EXPECT_EQ(cfg.host, "only-host");
    EXPECT_EQ(cfg.port, 8080); // schema 默认值注入

    // ignore_missing = false：缺席的必填键报错
    ServerCfg strict;
    auto strict_result = compact::load_config_from_memory<ServerCfg>(
        R"({"host":"only-host"})", strict, ALIB5_DEFAULT_MEMORY_RESOURCE, false);
    EXPECT_FALSE(strict_result.success);
    EXPECT_FALSE(strict_result.recorded_errors.empty());
}

TEST(CompactTest, LoadConfigFromEntrySource) {
    using namespace alib5;
    const auto path_obj = std::filesystem::temp_directory_path() / "alib5_load_config_entry_test.json";
    const std::string path = path_obj.string();
    {
        FILE* f = std::fopen(path.c_str(), "w");
        ASSERT_NE(f, nullptr);
        std::fputs(R"({"host":"entry.host","port":4321})", f);
        std::fclose(f);
    }

    auto entry = io::load_entry(path, false);
    ASSERT_FALSE(entry.invalid());

    ServerCfg cfg;
    auto r = compact::load_config_from_entry<ServerCfg>(entry, cfg);
    EXPECT_TRUE(r.success);
    EXPECT_EQ(cfg.host, "entry.host");
    EXPECT_EQ(cfg.port, 4321);

    // 无效 entry 直接失败
    auto invalid_entry = io::load_entry("/definitely/not/here.json", false);
    ServerCfg cfg2;
    auto r2 = compact::load_config_from_entry<ServerCfg>(invalid_entry, cfg2);
    EXPECT_FALSE(r2.success);

    std::filesystem::remove(path);
}

TEST(CompactTest, LoadConfigFromAdataSource) {
    using namespace alib5;
    dadata_t doc(ALIB5_DEFAULT_MEMORY_RESOURCE);
    ASSERT_TRUE(doc.load_from_memory(R"({"host":"adata.host","port":5555})"));

    ServerCfg cfg;
    auto r = compact::load_config_from_adata<ServerCfg>(doc, cfg);
    EXPECT_TRUE(r.success);
    EXPECT_EQ(cfg.host, "adata.host");
    EXPECT_EQ(cfg.port, 5555);
}

TEST(CompactTest, PMRMemoryIsolationAndLeakCheck) {
    using namespace alib5;
    alib5::test::CountingMemoryResource tracker;

    {
        ServerCfg cfg;
        auto r = compact::load_config_from_memory<ServerCfg>(
            R"({"host":"pmr.example","port":4321,"note":"leak check"})", cfg, &tracker);
        EXPECT_TRUE(r.success);
        EXPECT_GT(tracker.allocated_bytes(), 0u);
        EXPECT_EQ(cfg.host, "pmr.example");
    }

    EXPECT_FALSE(tracker.has_leak());
    EXPECT_EQ(tracker.live_bytes(), 0u);
}
