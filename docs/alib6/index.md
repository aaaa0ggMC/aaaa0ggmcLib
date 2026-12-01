# `alib6` 开发者指南与架构总览（已暂时弃用 / Temporarily Deprecated Archive）

> **⚠️ 弃用与冻结声明 / Deprecation Notice**：目前 **100% 的实际项目均使用 [`alib5`](../index.md)**。`alib6`（`export module alib6;`）因 C++20/26 模块中间文件（BMI）易损坏、编译速度较慢以及模块依赖管理问题**目前已暂时弃用并冻结**，不再作为主动维护与性能优化目标。下文仅保留历史设计文档供技术参考，请在新项目与生产优化中全面使用 [`alib5`](../index.md)。
>
> **相关文档**：[alib5 主生产库文档](../index.md) · [性能基准报告 (`alib5` 主视角)](../benchmarks.md) · [代码审计变更日志](../CHANGELOG_AUDIT.md)

---

## 目录
- [核心架构演进](#核心架构演进)
- [模块与分区全景图](#模块与分区全景图)
- [10 秒快速上手体验](#10-秒快速上手体验)
- [全链路 PMR 内存模型与零全局堆逃逸](#全链路-pmr-内存模型与零全局堆逃逸)
- [验证环境与测试基线](#验证环境与测试基线)
- [子系统性能速览](#子系统性能速览)

---

## 核心架构演进

1. **全量 C++26 Named Modules 与分区架构**：
   - 顶层聚合模块 `export module alib6;`（[`include/alib6/main.cppm`](../../include/alib6/main.cppm)）统一导出 12 个命名子模块。
   - 重型实现（OS 系统调用、文件系统遍历、RapidJSON/toml++ 解析器、后台日志消费者等）隔离于 `modules/alib6/**.cpp`，修改实现不会触发下游 `import alib6` 的级联重编译。
2. **全链路 PMR 注入（消除 `thread_local` 悬垂风险）**：
   - 所有涉及动态分配的类型与函数均提供 `memory_resource* mem = get_default_resource()` 参数。
   - 彻底废除 `alib5` 历史中部分工具函数借助 `thread_local` 静态缓冲返回 `std::string_view` 的做法，`alib6` 统一返回拥有自身 PMR 分配器的 `std::pmr::string`。
3. **C++26 P2996 静态反射（`<meta>`）**：
   - `alib6.data:reflect` 基于 `<meta>`、`^^T` 反射运算符与 `template for` 实现零样板代码的 `to_adata`、`from_adata`、`fill_matching` 异类字段对齐以及 `generate_schema`。
4. **更纯正的 Concepts 与显式导航**：
   - 统一在 `alib6.core:concepts` 维护 `Cast<From, To>` 与 `CanExtendString`；`RefWrapper`/`MultiRefWrapper` 采用 100% 透明操作符穿透，将索引/层级移动显式收敛至 `next_element()`、`parent()`、`child()` 等方法。
5. **`ErrorWrapper` 零开销错误传递与自动源码位置捕获**：
   - 在潜在失败 API 末尾注入 `ErrorWrapper err = {}`，利用 `PanicFormat` 与 `CodeWithLocation` 自动捕获 `std::source_location`，不传 `Error` 时由 `ALIB6_FLAG_ERROR_*` 编译期裁剪分支。

---

## 模块与分区全景图

顶层入口 [`include/alib6/main.cppm`](../../include/alib6/main.cppm) 聚合导出如下模块与分区：

| 聚合模块 | 子分区（Partitions） | 文档导航 | 核心职责 |
| :--- | :--- | :--- | :--- |
| **`alib6.core`** | `:concepts`, `:types`, `:memory`, `:bstd`, `:debug`, `:error`, `:defer`, `:str`, `:time`, `:sys`, `:io`, `:ref`, `:parser`, `:router`, `:cmd`, `:storage` | **[核心基础库 (Core)](./core.md)** | 定长类型、`memory_resource`、透明哈希、`PanicFormat`、`ErrorWrapper`、`DeferManager`、`StringPool`、VFS `FileEntry`、`RefWrapper`/`MultiRefWrapper`、`Parser`、`Router`、`Command`、`MonoBitSet`、`FreelistLinearStorage` |
| **`alib6.data`** | `:concepts`, `:kernel`, `:json`, `:toml`, `:flat`, `:validator`, `:reflect`, `:translator` | **[多态数据与反射 (Data)](./data.md)** | `AData`/`Value` 动态树、JSON/TOML/Flat 编解码、Validator DSL、C++26 `<meta>` 静态反射、`Translator`/`FlattenTranslator` |
| **`alib6.ecs`** | `:entity`, `:concepts`, `:pool`, `:view`, `:manager` | **[实体组件系统 (ECS)](./ecs.md)** | 代际 `Entity`、PMR 隔离 `ComponentPool<T>`、`EntityManager`、编译期依赖栈 `ComponentStack`、最小池驱动 `View<Components...>` |
| **`alib6.log`** | `:config`, `:msg`, `:mod`, `:manip`, `:targets`, `:filters`, `:fastfmt`, `:stream`, `:kernel` | **[日志系统 (Logger)](./log.md)** | 异步/同步双池 `Logger`、vDSO 粗粒度时钟、流式 `StreamedContext`、`Console`/`File`/`RotateFile`、非侵入 `write_to_log` |
| **`alib6.log.prefab`** | — | **[日志系统 (Logger)](./log.md#6-开箱即用的-aout-与-alogger-prefab)** | 全局同步调试单例 `alogger` 与流式代理 `aout` |
| **`alib6.log.fastfmt`** | （独立重导出 `alib6.log`） | **[日志系统 (Logger)](./log.md#7-非侵入式高性能格式化-fastfmt-与-glm_ext)** | 标准库类型零开销 `write_to_log` 重载（GLM 需显式 `#include <alib6/log/glm_ext.h>`） |
| **`alib6.table`** | — | **[现代化表格排版 (Table)](./table.md)** | Unicode/ASCII 边框、CJK/Emoji 终端视觉宽度计算、多行对齐与嵌套表格 |
| **`alib6.perf`** | — | **[性能基准框架 (Perf)](./perf.md)** | `Benchmark`、`bench()`、`do_not_optimize`、`clobber_memory`、均值/标准差/CV 统计 |
| **`alib6.algo`** | `:base`, `:sort`, `:search` | **[经典算法库 (Algo)](./algo.md)** | 9 种排序算法（含 `quick_sort<Lomuto/Hoare/MedianThree>`）与 `kmp_search`/`plain_search` |
| **`alib6.co`** | `:concepts`, `:task`, `:sync`, `:algo` | **[协程与时钟 (Co & Clock)](./co_clock.md)** | 基于 `std::generator` 的 `Task<T>`、`Signal`/`WaitGroup`/`RepetitiveWork`/`Race` |
| **`alib6.clock`** | `:core`, `:limiter`, `:nap` | **[协程与时钟 (Co & Clock)](./co_clock.md)** | `Clock`、`Trigger`、`RateLimiter`、`Timer`、`nap`/`nap0` |
| **`alib6.request`** | `:manager` | **[批量窃取队列 (Request)](./request.md)** | `RequestManager<Ctx, Reqs...>` 双缓冲批量窃取与 `process_batch` / `handle_request` |
| **`alib6.compact`** | `:load_config` | **[便民配置装载 (Compact)](./compact.md)** | `load_config_from_memory` / `load_config_from_file` 一站式生成 Schema、校验与反序列化 |

---

## 10 秒快速上手体验

```cpp
import std;
import alib6;

using namespace alib6;

struct ServerConfig {
    std::string host{"127.0.0.1"};
    int port{8080};
    bool debug{true};
};

int main() {
    // 1. 初始化多目标日志（默认 1 个后台消费者线程）
    Logger logger;
    logger.append_mod<lot::Console>("console");
    LogFactory lg(logger, "ServerApp");

    // 2. LIFO 延迟清理守卫（PMR 支持）
    DeferManager defer;
    defer.defer([&] {
        lg(LogLevel::Info) << lot::color(lot::Color::Green)
                           << "alib6 server closed cleanly." << endlog;
    });

    // 3. AData JSON 解析 + C++26 静态反射自动反序列化
    AData doc;
    doc.load_from_memory(R"({"host": "0.0.0.0", "port": 9000, "debug": false})");
    ServerConfig cfg = from_adata<ServerConfig>(doc);

    lg(LogLevel::Info) << "Server starting on "
                       << lot::color(lot::Color::Cyan) << cfg.host << ":" << cfg.port << endlog;

    // 4. 现代化 Unicode 表格渲染
    table::Table tbl(table::TableConfig::unicode_rounded());
    tbl[0][0] = "配置项"; tbl[0][1] = "生效值";
    tbl[1][0] = "Host";   tbl[1][1] = cfg.host;
    tbl[2][0] = "Port";   tbl[2][1] = ext::to_string(cfg.port);
    tbl[3][0] = "Debug";  tbl[3][1] = cfg.debug ? "true" : "false";

    std::println("{}", tbl);
    return 0;
}
```

---

## 全链路 PMR 内存模型与零全局堆逃逸

`alib6` 将 `std::pmr::memory_resource*` 贯穿至容器、字符串、数据结构树、ECS 存储池、日志双池与解析器中。借助 [`tests/alib6/pmr_tracker.h`](../../tests/alib6/pmr_tracker.h) 提供的 `CountingMemoryResource` 与全局 `operator new` 拦截守卫 `HeapAllocationGuard`：

```cpp
#include "pmr_tracker.h"
import std;
import alib6;

int main() {
    alib6::test::CountingMemoryResource tracker;
    std::size_t global_allocs = 0;

    {
        alib6::test::HeapAllocationGuard guard;

        alib6::AData doc(&tracker);
        doc["service"] = "AuthCluster";
        doc["workers"][0] = "Worker-0";

        auto json_str = doc.dump_to_string(alib6::data::JSON{}, &tracker);

        alib6::AData parsed(&tracker);
        parsed.load_from_memory(json_str, alib6::data::JSON{});

        global_allocs = guard.new_allocations();
    }

    // global_allocs == 0，tracker.has_leak() == false，tracker.live_bytes() == 0
}
```

在 `gtest6` 的 `ADataTest.ZeroGlobalHeapAllocations` 用例中，上述全过程（含 RapidJSON 超过 16KB 栈缓冲后的 `PmrRapidJsonDeleterAllocator`、`merge`、`diff` 与序列化）**全局堆分配逃逸次数严格为 `0`**，且析构后 100% 归还所有字节。

---

## 验证环境与测试基线

- **测试平台**：Arch Linux x86_64，AMD Ryzen 9 8945HX with Radeon Graphics，~31.37 GiB RAM
- **编译器**：`g++ (GCC) 16.2.1 20260810`（`-std=c++26 -freflection`，XMake Release `-O3 -DNDEBUG`）
- **构建与验证指令**：

```bash
# 构建核心库与集成联调测试
xmake b aaaa0ggmcLib6 test6 && xmake r test6

# 构建并运行全量 Google Test 单元测试套件
xmake b gtest6 && xmake r gtest6
```

- **实测结果**：
  - `test6`：退出码 `0`
  - `gtest6`：**149/149 PASSED**（24 test suites，0 failed，0 skipped，`ADataTest.ZeroGlobalHeapAllocations` 全局堆分配 = `0`）

---

## 子系统性能速览

以下数据摘自 [`bench6_after.txt`](../benchmarks.md) 在 `g++ 16.2.1` Release 模式下的实测快照（完整 8 维度对比与 `alib5` 同机数据见 [基准测试报告](../benchmarks.md)）：

| 基准项 | `alib6` 实测均值 | 说明 |
| :--- | :--- | :--- |
| `ext::to_string(double, pool)` | **`42.55 ns`** | 优于同机 `std::to_string(double)`（`48.41 ns`） |
| `RefWrapper<vector<int>> increment` | **`0.41 ns`** | 透明穿透封装接近原生 `int&`（`0.22 ns`） |
| `AData jump_ptr("/metrics/limits/cpu")` | **`59.73 ns`** | 零分配原位 RFC 6901 指针跳转 |
| `AData JSON Parse / Dump (pool)` | **`1.09 us` / `657.44 ns`** | RapidJSON PMR SAX 解析与非递归迭代序列化 |
| `FlattenTranslator(JsonP)::get_key_value` | **`3.50 ns`** | O(1) 扁平快照哈希查找 |
| `ECS 50k Pos + 1k Vel View::for_each` | **`6.09 us`** | 自动按最小池（1k Vel）驱动联合遍历 |
| `ECS 50k Pos + 1k Vel View range-for` | **`15.98 us`** | 结构化绑定迭代器（相比优化前提升 **14.81x**） |
| `Logger Sync Direct (2 args)` | **`137.70 ns`** | vDSO 粗粒度时钟 + `std::to_chars` + 缓冲池（相比优化前提升 **11.52x**） |
| `Logger Async 4P->2C (With MinLevelFilter)` | **`681,682.61 logs/sec`** | 4 生产者竞争入队 + 2 消费者并发处理 |
| `Table 50x6 CJK Multiline Render (pool)` | **`26.70 us`** | 中英多行对齐 + 复用 PMR 渲染缓冲 |
