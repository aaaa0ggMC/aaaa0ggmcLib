/**
 * @file test_perf.cpp
 * @brief alib5 perf/benchmark 分区对齐测试（alib6 alib6.perf 行为对齐）
 *
 * 覆盖：
 *  - do_not_optimize / clobber_memory 可调用
 *  - Benchmark 预热 + 多轮运行
 *  - bench() 便捷入口（alib6 形状）
 *  - BenchmarkResults 的 name ctor / calculate / str / write_to_log
 *  - SingleBenchmarkResult 的 average / str
 *  - std::formatter 特化与 std::format
 *  - alib5::perf 命名空间导出
 *  - PMR 内存池隔离与泄漏检测
 */
#include <gtest/gtest.h>
#include "pmr_tracker.h"
#include <alib5/aperf.h>
#include <atomic>
#include <string>

TEST(PerfTest, OptimizationSuppressionHelpers) {
    std::atomic<int> accumulator{0};
    alib5::perf::do_not_optimize(accumulator);
    alib5::do_not_optimize(accumulator);
    alib5::perf::clobber_memory();
    alib5::clobber_memory();
    SUCCEED();
}

TEST(PerfTest, BasicBenchmarkingAndStatistics) {
    std::atomic<int> accumulator{0};
    auto workload = [&]() {
        for (int i = 0; i < 100; ++i) accumulator.fetch_add(1, std::memory_order_relaxed);
    };

    auto results = alib5::perf::bench("BasicBenchmarking", 1000, 3, workload);
    EXPECT_EQ(results.m_name, "BasicBenchmarking");
    ASSERT_EQ(results.results.size(), 3u);
    for (const auto& r : results.results) {
        EXPECT_EQ(r.times, 1000u);
        EXPECT_GT(r.timeSum, 0.0);
        EXPECT_NEAR(r.average(), r.timeSum / 1000.0, 1e-9);
    }
    // 预热时长不固定，只验证正式批次的迭代总数
    EXPECT_GE(accumulator.load(), 3000u);

    auto info = results.calculate();
    EXPECT_EQ(info.times, 3000u);
    EXPECT_GT(info.sum, 0.0);
    EXPECT_GT(info.global_aver, 0.0);
    EXPECT_GE(info.longest_avg, info.shortest_avg);
    EXPECT_GE(info.stddev, 0.0);
    EXPECT_GE(info.cv, 0.0);

    // 预热 + 3 轮正式批次都必须真实执行过（预热时长不固定，只验证下界）
    EXPECT_GE(accumulator.load(), 3000u);

    // 链式配置
    results.name("Renamed").precision(3);
    EXPECT_EQ(results.m_name, "Renamed");
    EXPECT_EQ(results.m_precision, 3u);
}

TEST(PerfTest, ManualStatsAndFormatting) {
    alib5::BenchmarkResults br("ManualStatsTest");
    br.results.push_back(alib5::SingleBenchmarkResult{10.0, 10});
    br.results.push_back(alib5::SingleBenchmarkResult{20.0, 10});
    br.results.push_back(alib5::SingleBenchmarkResult{30.0, 10});

    auto info = br.calculate();
    EXPECT_NEAR(info.sum, 60.0, 1e-9);
    EXPECT_NEAR(info.global_aver, 2.0, 1e-9);
    EXPECT_NEAR(info.shortest_avg, 1.0, 1e-9);
    EXPECT_NEAR(info.longest_avg, 3.0, 1e-9);

    // str / write_to_log
    auto text = br.str();
    EXPECT_NE(text.find("ManualStatsTest"), std::string::npos);
    EXPECT_NE(text.find("TimeCost"), std::string::npos);
    EXPECT_NE(text.find("CV"), std::string::npos);

    std::pmr::string buf;
    br.write_to_log(buf);
    EXPECT_NE(buf.find("ManualStatsTest"), std::string::npos);

    // std::formatter 特化（alib6 parity）
    auto formatted = std::format("{}", br);
    EXPECT_NE(formatted.find("ManualStatsTest"), std::string::npos);
    auto single_text = std::format("{}", alib5::SingleBenchmarkResult{5.0, 5});
    EXPECT_NE(single_text.find("TimeCost"), std::string::npos);
}

TEST(PerfTest, BenchmarkClassRunWithAllocator) {
    std::atomic<int> counter{0};
    auto workload = [&]() { counter.fetch_add(1); };
    alib5::Benchmark<decltype(workload)> b(workload);

    alib5::test::CountingMemoryResource tracker;
    auto rs = b.run(200, 2, &tracker);
    EXPECT_EQ(rs.m_name, ""); // 未设置名字
    ASSERT_EQ(rs.results.size(), 2u);
    EXPECT_GT(tracker.allocated_bytes(), 0u);
}

TEST(PerfTest, EmptyResultsAreSafe) {
    alib5::BenchmarkResults br;
    EXPECT_TRUE(br.results.empty());
    EXPECT_TRUE(br.str().empty());
    auto info = br.calculate();
    EXPECT_EQ(info.times, 0u);
    EXPECT_EQ(info.sum, 0.0);
}

// ==================== PMR 内存池隔离与泄漏检测 ====================
TEST(PerfTest, PMRMemoryIsolationAndLeakCheck) {
    alib5::test::CountingMemoryResource tracker;

    {
        std::atomic<int> value{0};
        auto rs = alib5::perf::bench("PMR Benchmark", 500, 3, [&]() {
            value.fetch_add(1, std::memory_order_relaxed);
        }, &tracker);

        EXPECT_GT(tracker.allocated_bytes(), 0u);
        EXPECT_EQ(rs.results.size(), 3u);
        EXPECT_GE(value.load(), 1500u);
    }

    EXPECT_FALSE(tracker.has_leak());
    EXPECT_EQ(tracker.live_bytes(), 0u);
}
