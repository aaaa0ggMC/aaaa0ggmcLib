# 性能基准测试与精度校验 (`alib6.perf`)

> 🧭 [alib6 总览](./index.md) · [仓库文档首页](../index.md) · [全维性能基准](../benchmarks.md)

`alib6.perf` 是主力生产库 `alib5` 性能测试模块（`aperf.h`）的 **C++26 模块化前瞻移植版（Forecast Port）**，可通过 `import alib6;` 或 `import alib6.perf;` 引入（提供子命名空间别名 `alib6::perf` 并重导出核心类型）。它内置跨平台防死代码消除屏障（`do_not_optimize` / `clobber_memory`）、自动热身、多轮采样统计（均值、极值、加权标准差与变异系数 CV）、`std::formatter` / 日志流输出以及全链路 PMR 内存池支持。

---

## 1. 模块导出符号一览 (`alib6.perf`)

| 符号 | 声明 / 签名 | 说明 |
| :--- | :--- | :--- |
| `do_not_optimize` | `template<typename T> void do_not_optimize(const T& value) noexcept` | 阻止编译器消除目标值计算；按 `sizeof(T) <= sizeof(void*) && std::is_trivially_copyable_v<T>` 区分 `"r,m"` 与 `"g"(&value)` 约束 |
| `clobber_memory` | `void clobber_memory() noexcept` | 编译器内存屏障（GNUC/Clang 下 `asm volatile("" ::: "memory")`，其余平台回退至 `std::atomic_signal_fence`） |
| `warm_up_time_ms` | `constexpr u32 warm_up_time_ms = 100;` | `Benchmark::run` 自动预热时长（毫秒） |
| `IsValidBenchmarkFunction` | `requires(T& t) { t(); }` | 零参数基准负载约束概念 |
| `SingleBenchmarkResult` | `{ double timeSum; u32 times; }` | 单轮统计结果，提供 `average()`、`str(mem)`、`write_to_log()` 与 `std::formatter` |
| `BenchmarkResults` | `{ pmr::string m_name; pmr::vector<SingleBenchmarkResult> results; usize m_precision{6}; }` | 多轮汇总结果，提供 `calculate()`、`str(mem)`、`name()`、`precision()`、`write_to_log()` 与 `std::formatter` |
| `Benchmark<Function>` | `run(u32 times, u32 repeat, memory_resource* mem = get_default_resource())` | 基准测试驱动器：预热 `100 ms` 后采样 `repeat` 轮（每轮 `times` 次） |
| `bench` | `bench(name, times, repeat, Function&& f, memory_resource* mem = get_default_resource())` | 一步执行并命名返回 `BenchmarkResults` 的便捷入口 |

> 说明：`Benchmark::run()` 在检测到被测函数返回 `void` 时自动插入 `clobber_memory()`，返回非 `void` 值时自动调用 `do_not_optimize(r)`。

---

## 2. 快速上手与 PMR 隔离示例

### 2.1 基础用法、`calculate()` 统计读取与 `make_table` 集成

```cpp
import std;
import alib6;

using namespace alib6;

int main() {
    std::vector<int> vec;
    vec.reserve(10000);

    // 1. 预热 100ms 后运行 100 轮 × 3000 次 = 300,000 次采样
    auto res = perf::Benchmark([&vec] {
        vec.push_back(42);
        perf::do_not_optimize(vec.back());
        vec.pop_back();
    }).run(3000, 100).name("VectorPushPopBenchmark").precision(4);

    // 2. 读取统计指标 CalculateInfo
    auto info = res.calculate();
    std::println("avg = {:.6f} ms, cv = {:.2f}%", info.global_aver, info.cv);

    // 3. 直接 std::println 输出完整文本报告（也可传入 alib6::make_table / make_table_compare）
    std::println("{}", res);
    return 0;
}
```

### 2.2 注入自定义 PMR 资源池（零泄漏）

`BenchmarkResults` 与 `bench()`、`run()`、`str()` 均支持显式传入 `memory_resource* mem`：

```cpp
#include <memory_resource>
#include <array>
import std;
import alib6;

void run_isolated_bench() {
    std::array<std::byte, 8192> buf{};
    std::pmr::monotonic_buffer_resource arena(buf.data(), buf.size());

    auto results = alib6::perf::bench("PMR_Bench", 1000, 5, [] {
        alib6::u32 val = 42;
        alib6::perf::do_not_optimize(val);
    }, &arena);

    auto report = results.str(&arena);
    std::println("{}", report);
}
```

---

## 3. 外部时钟偏差校验模式 (`AccuracyDiscrepancyCheck`)

`BenchmarkResults::calculate()` 返回 `CalculateInfo { sum, shortest_avg, longest_avg, times, stddev, global_aver, cv }`，可用于比对 `alib6.perf` 与外部独立 `std::chrono::steady_clock` 计时的相对偏差（完整测试见 `tests/alib6/test_perf.cpp`）：

```cpp
constexpr alib6::u32 batch_times = 50'000;
constexpr alib6::u32 repeat_batches = 5;

auto workload = [] {
    volatile double x = 1.0001;
    for (int i = 0; i < 50; ++i) x = x * 1.00001 + 0.000001;
    alib6::perf::do_not_optimize(x);
};

auto aperf_info = alib6::perf::bench("AccuracyCheck", batch_times, repeat_batches, workload).calculate();
// 检查变异系数与外部 std::chrono::steady_clock 对照相对误差
// EXPECT_LT(rel_error, 0.25);
```

---

## 4. GCC 16.2.1 实测基准数据快照 (`bench6`)

测试环境：Arch Linux x86_64 · AMD Ryzen 9 8945HX · `g++ (GCC) 16.2.1 20260810` (`-std=c++26 -freflection`, XMake Release `-O3 -DNDEBUG`)。完整多维度基准见 [`benchmarks/alib6/main.cpp`](../../benchmarks/alib6/main.cpp) 与 [`bench6_after.txt`](../benchmarks.md)。

### 4.1 `AData` 路径访问与 JSON 序列化基准

```txt
-----------------------
AData Single-Level Access

TimeCost         : 19.460068 ms
RunTimes         : 1000000
Average          : 19.460068 ns
ShortestAvg      : 18.047200 ns
LongestAvg       : 21.727800 ns
Stddev           : 0.000001
CV               : 3.4830%
--------------------------------

-----------------------
AData 3-Level Nested Access

TimeCost         : 33.700705 ms
RunTimes         : 1000000
Average          : 33.700705 ns
ShortestAvg      : 32.294900 ns
LongestAvg       : 39.418800 ns
Stddev           : 0.000001
CV               : 3.0559%
--------------------------------

-----------------------
AData JSON Parse (pool)

TimeCost         : 272.323387 ms
RunTimes         : 250000
Average          : 1.089294 us
ShortestAvg      : 1.048160 us
LongestAvg       : 1.163567 us
Stddev           : 0.000024
CV               : 2.1667%
--------------------------------

-----------------------
AData JSON Dump (pool)

TimeCost         : 164.359790 ms
RunTimes         : 250000
Average          : 657.439160 ns
ShortestAvg      : 647.085800 ns
LongestAvg       : 672.969200 ns
Stddev           : 0.000006
CV               : 0.8428%
--------------------------------
```

### 4.2 维度 B：PMR 内存分配器横向对比 (`AData JSON Parse+Dump`, 30,000 次)

单次迭代 PMR 分配画像：`alloc_count = 43`, `alloc_bytes = 10694 B`。

| 内存资源 (`memory_resource*`) | `TimeCost` | `Average` | `ShortestAvg` | `LongestAvg` | `CV` |
| :--- | :--- | :--- | :--- | :--- | :--- |
| `std::pmr::new_delete_resource()` | `77.025765 ms` | **`2.567525 us`** | `2.426869 us` | `2.836492 us` | `4.3333%` |
| `std::pmr::unsynchronized_pool_resource` | `115.247759 ms` | **`3.841592 us`** | `3.738850 us` | `4.144911 us` | `2.4969%` |
| `std::pmr::monotonic_buffer_resource` (64KB 栈缓冲) | `81.613551 ms` | **`2.720452 us`** | `2.680954 us` | `2.923165 us` | `1.9285%` |
