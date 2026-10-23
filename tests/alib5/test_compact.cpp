/**
 * @file test_compact.cpp
 * @brief compact 配置装载流水线 load_config_from_* 测试 (ALib5)
 */
#include <gtest/gtest.h>
#include "pmr_tracker.h"
#include <alib5/compact/load_config.h>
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
    const char* path = "/tmp/opencode/alib5_load_config_test.json";
    {
        FILE* f = std::fopen(path, "w");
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
