# aaaa0ggmcLib

[![C++26](https://img.shields.io/badge/C%2B%2B-26%20(%2Dfreflection)-blue.svg)](https://en.cppreference.com/w/cpp/26)
[![Build](https://img.shields.io/badge/Build-XMake-success.svg)](https://xmake.io/)
[![Tests alib5](https://img.shields.io/badge/gtest5-193%2F193%20PASS-brightgreen.svg)](./tests/alib5/main.cpp)
[![Tests alib6](https://img.shields.io/badge/gtest6-149%2F149%20PASS-brightgreen.svg)](./tests/alib6/main.cpp)

一个基于现代 C++20/23/26 特性构建的高性能全栈基础工具库，专注于 Linux 生态（兼顾 Windows 兼容），涵盖异步/同步日志、多态数据树与 Schema 校验、C++26 静态反射、稀疏集 ECS、协程/时钟/批量请求调度、终端排版表格、排序/搜索算法与微基准测试框架。

A high-performance modern C++20/23/26 toolkit library focused on the Linux ecosystem (with Windows compatibility), providing async/sync logging, polymorphic data trees with Schema DSL validation, C++26 static reflection, Sparse-Set ECS, coroutines/timers/batch-stealing request queues, terminal tables, sorting/searching algorithms, and micro-benchmarking.

---

## 架构定位 / Architecture Positioning

> **重要状态说明 / Status Notice**：目前 **100% 的生产与业务项目均使用 `alib5`**。原 C++26 Named Modules 实验移植版 **`alib6`** 因模块中间文件（BMI）易损坏、编译速度较慢及模块依赖链脆弱等问题，**现已暂时弃用并冻结（Temporarily Deprecated / Frozen）**。仓库的缺陷修复、性能优化与日常维护现 **100% 聚焦于 `alib5`**。

| 轨道 / Track | 库目标 / Targets | 定位与现状 / Role & Status | 引入方式 / Usage | 内存与编译特性 / Memory & Build Model |
| :--- | :--- | :--- | :--- | :--- |
| **`alib5`** *(100% Active Production)* | `aaaa0ggmcLib` (shared)<br>`aaaa0ggmcLib-static` (static) | **唯一现役主生产核心库（Primary Production Library）**，当前 100% 项目依赖此版本，功能完整、持续接收缺陷修复与深度性能优化 | `#include <alib5/...>` | 传统头文件 + 编译单元分离，编译稳健；关键组件全面支持 PMR 注入与零拷贝移动链 |
| **`alib6`** *(Temporarily Deprecated)* | `aaaa0ggmcLib6` (shared)<br>`aaaa0ggmcLib6-static` (static) | **暂时弃用 / 冻结（Frozen Module Experiment）**：因 C++ 模块中间文件破坏、编译速度与依赖问题暂停维护，仅保留历史快照供参考 | `import alib6;` | C++26 模块分区实验版，当前不再作为开发与优化目标 |

---

## 工具链与环境要求 / Toolchain & Environment

- **编译器 / Compiler**: `g++ (GCC) 16.2.1 20260810`（构建脚本启用 `-std=c++26 -freflection` 与 `-lstdc++exp`）
- **构建系统 / Build System**: [XMake](https://xmake.io/)
- **第三方依赖 / Dependencies**（由 `xmake.lua` 自动管理）: `glm`, `rapidjson`, `toml++`, `gtest`
- **已验证测试平台 / Verified Platform**:
  - OS: Arch Linux x86_64
  - CPU: AMD Ryzen 9 8945HX with Radeon Graphics
  - Memory: ~31.37 GiB
  - Build Mode: XMake Release (`-O3 -DNDEBUG`)

---

## 构建、测试与基准指令 / Build, Test & Benchmark Commands

```bash
# 1. 构建并运行 alib5 主生产库及全量 Google Test (193 tests / 29 suites)
xmake f -m release -y
xmake b aaaa0ggmcLib
xmake b gtest5 && xmake r gtest5

# 可选：构建 alib5 静态库
xmake b aaaa0ggmcLib-static

# 2. 构建并运行 alib6 C++26 模块前瞻移植版及测试 (test6 + gtest6: 149 tests / 24 suites)
xmake b aaaa0ggmcLib6
xmake b test6 && xmake r test6
xmake b gtest6 && xmake r gtest6

# 可选：构建 alib6 静态库
xmake b aaaa0ggmcLib6-static

# 3. 运行多维度性能基准测试 (支持 --section 过滤)
xmake b bench5 bench6 bench_log
xmake r bench5
xmake r bench6
xmake r bench_log
```

**已验证测试结果（Release `-O3 -DNDEBUG`）**：
- `gtest5` *(Primary Production)*: **193 / 193 PASSED**（29 suites，0 failed，0 skipped，PMR 零泄漏）

---

## 核心特性与实测性能亮点 / Key Features & Verified Performance (`alib5`)

以下数据来自主核心库 `alib5` 在 Release 模式下的实测快照（`AMD Ryzen 9 8945HX`, `GCC 16.2.1 -O3 -DNDEBUG`，详见 [benchmark 报告](./docs/benchmarks.md)）：

- **多态数据树、Validator DSL 与 C++26 静态反射 (`adata` / `atranslator`)**
  - Python 字典风格动态数据节点 `AData`（`CacheValue`）与 const 安全变体 `ConstableAData`（`ConstableValue`），严格禁止跨大类隐式转换。
  - 原生支持 `JSON`（RapidJSON SAX）、`TOML`（`toml++` 双向解析与序列化）与控制台友好 `Flat` 策略；支持 `merge` / `diff` / `prune` / `jump_ptr`（Stage 7 全程 PMR 化且无堆拆分的指针扫描）。
  - 声明式 **Validator DSL** 与 C++26 `<meta>` 静态反射（`to_adata`、`from_adata`、`generate_schema`、`fill_matching`），配合 `compact::load_config_from_*` 实现配置加载一条龙。
  - 实测：`AData` 单层访问 **16.24 ns**（`jump_ptr` 优化后 **`83.21 ns`**，`ShortestAvg: 66.76 ns`），`Translator::get_key_value` **`63.00 ns`**，`FlattenTranslator(JsonP)` 查找 **5.68 ns**。
- **异步/同步多目标日志引擎 (`alogger`)**
  - 支持流式输出（`lg << ... << endlog`）、`fastfmt` 与原生数值 `std::to_chars` 零抽象格式化、ANSI TTY 彩色标签、`log_rate`/`log_omit`/`log_bin`/`log_stacktrace` 操纵子、`Console`/`File`/`RotateFile` 目标与 `CustomLevelBlocker` 过滤器。
  - 生产者到消费者采用同源 `synchronized_pool_resource` 零拷贝 `std::move` 直接构造移动链、Linux `CLOCK_MONOTONIC_COARSE`/`CLOCK_REALTIME_COARSE` vDSO 计时及 `waiting_consumers` 精准唤醒。
  - 实测：异步 1P1C `No Filter` **`1.12 μs`**（`ShortestAvg: 172.00 ns`）、`Filter Drop` **`60.67 ns`**、4P->2C 并发异步吞吐 **`715,439 logs/sec`**；`bench_log` 2-var 格式化异步场景 **`1106.18 ns`**（较优化前提速 **2.50x**），同步直写 **171.52 ns**（`bench_log` 场景 D `191.16 ns` / 凉机 `163.95 ns`）。
- **稀疏集 ECS (`aecs`)**
  - 基于 `LinearStorage<T>`（空闲槽位复用 + 64 位 `MonoticBitSet` 硬件 `countr_zero` 扫描）与 `id -> slot` 映射表，支持编译期依赖解析、循环依赖静态检查（`CycleChecker`）与最小主池驱动的 `View<Components...>` 联合遍历。
  - 实测：`50k Pos + 1k Vel` 稀疏 `View::for_each` **5.26 μs**（`10k` 稠密双组件 **34.93 μs**）。
- **终端排版表格 (`atable`) & 批量请求调度 (`arequest`)**
  - `alib5::table::Table` 支持 7 种预设边框、CJK/Emoji 终端宽度计算、多行对齐与嵌套表格，5x4 表格渲染 **1.12 μs**。
  - `RequestManager` 双队列批量窃取（`conf_steal_batch_size = 32`），2P->1C 并发 `handle_request` 实测峰值吞吐 **1,888,891 reqs/sec**（**529.41 ns/req**）。
- **核心基础设施与算法 (`autil` / `aerror` / `adebug` / `aref` / `aco` / `aclock` / `aalgorithm`)**
  - 零开销 `ErrorWrapper` 错误注入、带 `std::stacktrace` 的 Rustic `panic`/`panic_if`、不悬垂容器索引引用 `RefWrapper`（0.43 ns vs 裸引用 0.21 ns）、PMR `str::unescape`（`resize_and_overwrite` 优化至 **`48.41 ns`**）、9 种排序算法 + KMP/朴素查找（`plain_pattern` 对抗长模式 **`852.27 μs`**，较优化前 `8.99 ms` 提速 **10.55x**，1MB KMP **1.06 ms**）。

---

## 快速示例 / Quick Start (`alib5`)

```cpp
#include <alib5/alogger.h>
#include <alib5/adata.h>
#include <alib5/autil.h>
#include <alib5/adebug.h>

using namespace alib5;

int main() {
    Logger logger;
    LogFactory lg(logger, "app");
    logger.append_mod<lot::Console>("console");

    $defer { lg << LOG_COLOR1(Green) << "Shutdown cleanly." << endlog; };

    AData doc;
    doc.load_from_memory(R"({"name": "aaaa0ggmcLib", "version": 5, "ready": true})");
    panic_if(!doc["ready"].to<bool>(), "Service not ready!");

    lg(Severity::Info) << "Loaded " << LOG_COLOR1(Cyan) << doc["name"]
                       << LOG_COLOR1(None) << " v" << doc["version"] << endlog;
    return 0;
}
```

---

## 文档导航 / Documentation

- 📚 **[总文档中心 / Documentation Hub (`docs/index.md`)](./docs/index.md)** — `alib5` 主核心库全模块索引与快速参考
- 🗂️ **[数据处理、Validator DSL 与静态反射 (`docs/adata.md`)](./docs/adata.md)**
- 🧩 **[稀疏集 ECS 系统 (`docs/aecs.md`)](./docs/aecs.md)**
- 📝 **[异步/同步日志系统 (`docs/alogger.md`)](./docs/alogger.md)**
- ⚙️ **[排序与模式匹配算法 (`docs/aalgorithm.md`)](./docs/aalgorithm.md)**
- 📊 **[全维度性能基准报告 (`docs/benchmarks.md`)](./docs/benchmarks.md)**
- 🔍 **[代码审查与修复变更日志 (`docs/CHANGELOG_AUDIT.md`)](./docs/CHANGELOG_AUDIT.md)**
- 🚀 **[`alib6` C++26 模块前瞻移植版文档 (`docs/alib6/index.md`)](./docs/alib6/index.md)**
- 📋 **[项目待办与演进路线 (`TODO.md`)](./TODO.md)**
