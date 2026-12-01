/**
 * @file aperf.h
 * @brief Lightweight benchmark utilities with warm-up, repeat, and statistics (time/CV/stddev). / 简易性能基准工具，提供预热、重复运行与统计（耗时/变异系数/标准差）。
 * @author aaaa0ggmc
 * @date 2026/12/01
 * @version 5.5
 * @copyright Copyright(c) 2026
 *
 * @par Original Comment:
 * 一个简单的性能计算库，能确保数据大致准确，同时省的我每次都要写差不多的benchmark代码
 *
 * @start-date 2025/11/08
 *
 * @note 本文件以 alib6 `alib6.perf` 为基准对齐：
 *  - 新增 `bench(name, times, repeat, f, mem)` 便捷入口（alib6 形状）。
 *  - `BenchmarkResults` 增加 `BenchmarkResults(name, mem)` 构造与 PMR 存储，
 *    `str()` 改为可指定内存资源并返回 `std::pmr::string`。
 *  - `Benchmark::run` 增加 `mem` 形参；`write_to_log` / `calculate` 增加 const。
 *  - 新增 `alib5::perf` 命名空间导出与 `std::formatter` 特化。
 *  - 旧的 `run(times, repeat)` / `str()` / `Benchmark(f)` 调用方式全部保持可用。
 */
#ifndef ALIB5_APERF
#define ALIB5_APERF
#include <alib5/aclock.h>
#include <alib5/autil.h>
#include <atomic>
#include <sstream>
#include <iomanip>
#include <cmath>
#include <vector>
#include <type_traits>
#include <limits>
#include <memory_resource>
#include <string_view>

namespace alib5{

    /**
     * @brief Force the compiler to materialize @p value, preventing dead-store elimination.
     *
     * @par Original Comment:
     * 阻止编译器优化掉某个变量。使用GCC/Clang的内联汇编实现，确保在GCC下绝对可用。
     *
     * @tparam T 变量类型
     * @param value 变量引用
     */
    template <typename T>
    inline __attribute__((always_inline)) void do_not_optimize(T const& value) noexcept {
        #if defined(__GNUC__) || defined(__clang__)
            if constexpr (sizeof(T) <= sizeof(void*) && std::is_trivially_copyable_v<T>) {
                asm volatile("" : : "r,m"(value) : "memory");
            } else {
                asm volatile("" : : "g"(&value) : "memory");
            }
        #else
            std::atomic_signal_fence(std::memory_order_acq_rel);
        #endif
    }

    /**
     * @brief Emit a compiler memory barrier preventing reordering of loads/stores across this call.
     *
     * @par Original Comment:
     * 阻止编译器跨越此行进行内存优化（内存屏障）。
     */
    inline __attribute__((always_inline)) void clobber_memory() noexcept {
        #if defined(__GNUC__) || defined(__clang__)
            asm volatile("" : : : "memory");
        #else
            std::atomic_signal_fence(std::memory_order_acq_rel);
        #endif
    }

    /// @brief Minimum warm-up duration in milliseconds before measurement begins. 进行热身的最低热身时长
    constexpr uint32_t warm_up_time_ms = 100;

    /// @brief Concept requiring @p T be invocable with no arguments; used to constrain benchmark functions.
    template<class T> concept IsValidBenchmarkFunction = requires(T & t){
        t();
    };

    /// @brief Result of a single benchmark run: total elapsed time and iteration count. 单次运行结果
    struct SingleBenchmarkResult{
        double timeSum { 0.0 }; ///< Total elapsed time in milliseconds. 单次运行总时间 (ms)
        uint32_t times { 0 };   ///< Number of iterations executed. 运行总次数

        /// @brief 单次运行的平均耗时 / average time per iteration
        [[nodiscard]] double average() const noexcept {
            return times > 0 ? timeSum / times : 0.0;
        }

        /// @brief Render the result as a fixed-precision multi-line string. 输出为string
        /// @note alib6 parity: 可指定内存资源并返回 pmr::string（旧的零参 `str()` 调用保持可用）。
        [[nodiscard]] std::pmr::string str(std::pmr::memory_resource* mem = ALIB5_DEFAULT_MEMORY_RESOURCE) const {
            std::pmr::string ss(mem);
            std::format_to(
                std::back_inserter(ss),
                "{:>12} : {:.6f} ms\n"
                "{:>12} : {}\n"
                "{:>12} : {:.6f} ms",
                "TimeCost", timeSum,
                "RunTimes", times,
                "Average", average()
            );
            return ss;
        }

        /// @brief Append the string form to a log-like container exposing append().
        template<class Str> void write_to_log(Str & s) const {
            s.append(str());
        }
    };

    /// @brief Aggregated result of multiple repeated runs with derived statistics. Repeat结果
    struct BenchmarkResults{
        /// @brief Human-readable name shown in str(). Name of the benchmark suite.
        std::pmr::string m_name;
        /// @brief Per-run results. 结果列表
        std::pmr::vector<SingleBenchmarkResult> results;
        /// @brief Decimal digits used for non-CV fields. 除了CV外精度
        size_t m_precision { 6 };

        /// @brief Cached aggregates computed by calculate(). / calculate() 计算出的汇总统计信息。
        struct CalculateInfo{
            double sum { 0 };                                           ///< Total elapsed time across all runs (ms). / 所有轮次总耗时 (ms)。
            double shortest_avg { std::numeric_limits<double>::max() }; ///< Minimum per-run average iteration time (ms). / 最短单轮平均耗时 (ms)。
            double longest_avg { 0 };                                   ///< Maximum per-run average iteration time (ms). / 最长单轮平均耗时 (ms)。
            uint32_t times { 0 };                                       ///< Total iteration count across all runs. / 总迭代次数。
            double stddev { 0 };                                        ///< Sample standard deviation across weighted run averages (ms). / 样本标准差 (ms)。
            double global_aver { 0 };                                   ///< Global average time per iteration (ms). / 全局单次平均耗时 (ms)。
            double cv { 0 };                                            ///< Coefficient of variation percentage (`stddev / global_aver * 100`). / 变异系数百分比。
        };

        /// @brief alib6 parity: 可指定内存资源 / allocator-aware construction
        explicit BenchmarkResults(std::pmr::memory_resource* mem = ALIB5_DEFAULT_MEMORY_RESOURCE)
            : m_name(mem), results(mem) {}

        /// @brief alib6 parity: 直接带名字构造 / construct with a suite name
        BenchmarkResults(std::string_view name, std::pmr::memory_resource* mem = ALIB5_DEFAULT_MEMORY_RESOURCE)
            : m_name(name, mem), results(mem) {}

        /// @brief Compute sum, average, shortest/longest per-run averages, stddev, and CV across all runs.
        [[nodiscard]] CalculateInfo calculate() const noexcept {
            CalculateInfo c;
            if(results.empty()) return c;

            for(auto & t : results){
                c.sum += t.timeSum;
                c.times += t.times;
            }
            if(!c.times)return c;
            c.global_aver = c.sum / c.times;
            for(auto & t : results){
                double thisAver = t.times > 0 ? t.timeSum / t.times : 0.0;

                if(thisAver > c.longest_avg)c.longest_avg = thisAver;
                if(thisAver < c.shortest_avg)c.shortest_avg = thisAver;

                c.stddev += (thisAver - c.global_aver)*(thisAver-c.global_aver) * t.times;
            }
            c.stddev = std::sqrt(c.stddev / (c.times > 1 ? c.times - 1 : 1));
            c.cv = (c.global_aver != 0) ? (c.stddev / c.global_aver * 100) : 0;
            return c;
        }

        /// @brief Render the aggregated report (name, totals, average, shortest/longest, stddev, CV%). 输出为string
        /// @note alib6 parity: 可指定内存资源并返回 pmr::string。
        [[nodiscard]] std::pmr::string str(std::pmr::memory_resource* mem = ALIB5_DEFAULT_MEMORY_RESOURCE) const {
            if(results.empty())return std::pmr::string(mem);
            auto info = calculate();

            std::pmr::string ss(mem);

            auto norm_format = [&](double v) {
                auto p = time::normalize_elapse(v);
                return std::format("{:.{}f} {}", p.first, m_precision, p.second);
            };

            std::format_to(
                std::back_inserter(ss),
                "\n-----------------------\n"
                "{}\n\n"
                "{:<16} : {}\n"
                "{:<16} : {}\n"
                "{:<16} : {}\n"
                "{:<16} : {}\n"
                "{:<16} : {}\n"
                "{:<16} : {:.{}f}\n"
                "{:<16} : {:.4f}%\n"
                "--------------------------------",
                m_name,
                "TimeCost", norm_format(info.sum),
                "RunTimes", info.times,
                "Average", norm_format(info.global_aver),
                "ShortestAvg", norm_format(info.shortest_avg),
                "LongestAvg", norm_format(info.longest_avg),
                "Stddev", info.stddev, m_precision,
                "CV", info.cv
            );
            return ss;
        }

        /// @brief Set the benchmark suite name; returns *this for chaining.
        BenchmarkResults& name(std::string_view name){
            m_name = name; // 这里是和意味?
            return *this;
        }

        /// @brief Set the decimal precision for non-CV fields; returns *this for chaining.
        BenchmarkResults& precision(size_t prec) noexcept {
            m_precision = prec;
            return *this;
        }

        /// @brief Append the string form to a log-like container exposing append().
        template<class Str> void write_to_log(Str & s) const {
            s.append(str());
        }
    };

    // 添加对alogger的流式输出
    /// @brief Extension namespace bridging benchmark results to the alogger streaming API.
    namespace ext{
        /// @brief Convert a SingleBenchmarkResult to string for alogger integration.
        template<bool copy = true> inline auto to_string(const SingleBenchmarkResult & r){
            return r.str();
        }

        /// @brief Convert a BenchmarkResults to string for alogger integration.
        template<bool copy = true> inline auto to_string(const BenchmarkResults & r){
            return r.str();
        }
    }
    // 对ostream的流式输出
    /// @brief Stream a SingleBenchmarkResult to an ostream.
    inline std::ostream& operator<<(std::ostream & os,const SingleBenchmarkResult & val){
        os << val.str();
        return os;
    }
    /// @brief Stream a BenchmarkResults to an ostream.
    inline std::ostream& operator<<(std::ostream & os,const BenchmarkResults & val){
        os << val.str();
        return os;
    }

    /// @brief Reusable benchmark driver that warms up and then repeats a function under measurement. 简易的benchmark类
    template<IsValidBenchmarkFunction Function> struct Benchmark{
        /// @brief The callable under test.
        Function func;

        /// @brief Store the callable to be benchmarked. 初始化benchmark函数
        Benchmark(Function f):func(std::move(f)){}

        /**
         * @brief Warm up, then run @p repeat batches of @p times iterations and aggregate the results.
         *
         * @param times 单次运行迭代次数
         * @param repeat 重复运行组数
         * @param mem 结果使用的 PMR 内存资源（alib6 形状新增形参）
         * @return BenchmarkResults
         */
        inline BenchmarkResults run(uint32_t times,uint32_t repeat,std::pmr::memory_resource* mem = ALIB5_DEFAULT_MEMORY_RESOURCE){
            BenchmarkResults rs(mem);

            /// 预热：让 CPU 进入高频状态并预热缓存
            {
                Clock clk;
                clk.start();
                while(clk.get_all() < warm_up_time_ms){
                    // 预热时执行一小部分迭代
                    for(uint32_t i = 0; i < 100; ++i){
                         if constexpr (std::is_void_v<std::invoke_result_t<Function>>) {
                            func();
                            clobber_memory();
                        } else {
                            auto r = func();
                            do_not_optimize(r);
                        }
                    }
                }
            }

            rs.results.reserve(repeat);
            for(uint32_t i = 0; i < repeat; ++i){
                rs.results.push_back(single_run(times));
            }

            return rs;
        }

    private:
        /// @brief Time @p times invocations of func, returning the elapsed time and count. 单次运行测试
        inline SingleBenchmarkResult single_run(uint32_t times){
            SingleBenchmarkResult result { 0.0, times };

            auto st = std::chrono::steady_clock::now();
            for(uint32_t i = 0; i < times; ++i){
                if constexpr (std::is_void_v<std::invoke_result_t<Function>>) {
                    func();
                    clobber_memory();
                } else {
                    auto res = func();
                    do_not_optimize(res);
                }
            }
            auto ed = std::chrono::steady_clock::now();

            result.timeSum = std::chrono::duration<double, std::milli>(ed - st).count();
            return result;
        }
    };

    /**
     * @brief Convenience benchmark helper creating a `Benchmark`, executing `run(times, repeat, mem)`, and tagging @p name. / 便捷基准测试入口函数（alib6 形状）。
     *
     * @tparam Function Callable type satisfying `IsValidBenchmarkFunction`. / 满足 `IsValidBenchmarkFunction` 的被测可调用类型。
     * @param name Display suite name assigned to the returned BenchmarkResults. / 基准测试套件名称。
     * @param times Iterations executed per measurement batch. / 每组运行的迭代次数。
     * @param repeat Number of repeated measurement batches. / 重复运行的组数。
     * @param f Zero-argument callable under test. / 无参被测可调用对象。
     * @param mem PMR memory resource for the returned BenchmarkResults (`m_name` and `results`). / 返回结果使用的 PMR 内存资源。
     * @return Aggregated `BenchmarkResults` containing all batch timings. / 包含各组耗时统计的 `BenchmarkResults`。
     * @par Original Comment (alib6):
     * 便捷基准测试入口函数
     */
    template<IsValidBenchmarkFunction Function>
    [[nodiscard]] BenchmarkResults bench(
        std::string_view name,
        uint32_t times,
        uint32_t repeat,
        Function&& f,
        std::pmr::memory_resource* mem = ALIB5_DEFAULT_MEMORY_RESOURCE
    ) {
        Benchmark<std::decay_t<Function>> b(std::forward<Function>(f));
        auto rs = b.run(times, repeat, mem);
        rs.name(name);
        return rs;
    }

} // namespace alib5

//// alib6 形状的命名空间导出 ////
namespace alib5::perf {
    using alib5::do_not_optimize;
    using alib5::clobber_memory;
    using alib5::warm_up_time_ms;
    using alib5::IsValidBenchmarkFunction;
    using alib5::SingleBenchmarkResult;
    using alib5::BenchmarkResults;
    using alib5::Benchmark;
    using alib5::bench;
}

namespace alib5 {
    namespace perf = alib5::perf;

    using alib5::perf::do_not_optimize;
    using alib5::perf::clobber_memory;
    using alib5::perf::SingleBenchmarkResult;
    using alib5::perf::BenchmarkResults;
    using alib5::perf::Benchmark;
    using alib5::perf::bench;
}

namespace std {
    /// @brief `std::formatter` specialization rendering `SingleBenchmarkResult` via `res.str()`. / 通过 `res.str()` 格式化 `SingleBenchmarkResult` 的 `std::formatter` 特化。
    template<>
    struct formatter<alib5::SingleBenchmarkResult> : formatter<string_view> {
        auto format(const alib5::SingleBenchmarkResult& res, format_context& ctx) const {
            auto s = res.str();
            return formatter<string_view>::format(s, ctx);
        }
    };

    /// @brief `std::formatter` specialization rendering `BenchmarkResults` via `res.str()`. / 通过 `res.str()` 格式化 `BenchmarkResults` 的 `std::formatter` 特化。
    template<>
    struct formatter<alib5::BenchmarkResults> : formatter<string_view> {
        auto format(const alib5::BenchmarkResults& res, format_context& ctx) const {
            auto s = res.str();
            return formatter<string_view>::format(s, ctx);
        }
    };
} // namespace std

#endif
