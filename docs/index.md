# aaaa0ggmcLib 文档中心 / Documentation Hub

欢迎来到 **aaaa0ggmcLib** 文档中心。本仓库 **100% 现役项目均采用 `alib5`（唯一现役主生产核心库）**；原 C++26 模块移植版 **`alib6`** 因模块中间文件（BMI）破坏、编译速度与依赖链问题目前**已暂时弃用并冻结**，相关文档仅作历史归档参考。

Welcome to the **aaaa0ggmcLib** documentation hub. **`alib5`** is the **100% active primary production C++ library**, while **`alib6`** (`import alib6;`) is **temporarily deprecated / frozen** due to C++ module BMI fragility, compile-time cost, and dependency issues.

---

## 核心导航 / Navigation

| 文档 / Document | 适用范围 / Scope | 内容简介 / Overview |
| :--- | :--- | :--- |
| **[README.md](../README.md)** | 全局 / Project | 仓库定位、工具链要求（GCC 16.2.1 / C++26 / XMake）、构建测试命令与性能概览 |
| **[数据处理、Validator DSL 与反射](./adata.md)** | `alib5::adata` | `AData` / `ConstableAData`、PMR 隔离、`JSON`/`TOML`/`Flat`、完整 Validator DSL EBNF、C++26 反射 |
| **[稀疏集 ECS 系统](./aecs.md)** | `alib5::ecs` | `EntityManager`、`ComponentPool`、`LinearStorage`、编译期依赖与循环检测、`View` 联合遍历 |
| **[异步/同步日志系统](./alogger.md)** | `alib5::log` | `Logger` / `LogFactory`、PMR 零拷贝移动链、vDSO 粗糙时钟、`fastfmt`、Manipulators 与 Targets |
| **[排序与模式匹配算法](./aalgorithm.md)** | `alib5::algo` | 9+2 种随机访问排序、`InjectPosIterator` 交换注入、KMP/朴素搜索与复杂度回归分析 |
| **[全维度性能基准报告](./benchmarks.md)** | `alib5` & `alib6` | 8 维度 micro-benchmarks 与细粒度 `bench_log` 对照数据 |
| **[代码审查与修复日志](./CHANGELOG_AUDIT.md)** | `alib5` & `alib6` | 全仓 Bug 修复、UB 清理、PMR 封堵、并发加固与回归验证记录 |
| **[`alib6` 模块化前瞻版指南](./alib6/index.md)** | `alib6` | C++26 标准库与分区模块架构、零全局堆逃逸设计与子模块手册 |
| **[TODO 与演进路线](../TODO.md)** | 全局 / Project | 已完成验证清单与待办演进计划 |

---

## `alib5` 主生产核心库模块全景 / `alib5` Module & Header Matrix

### 1. 核心基础、错误处理与工具 (`autil` / `aerror` / `adebug` / `aref` / `astorage` / `aio`)

| 头文件 / Header | 核心符号 / Key Symbols | 主要职责 / Responsibility |
| :--- | :--- | :--- |
| `include/alib5/autil.h` | `i8..u128`, `f16..f128`, `Cast`, `get_default_resource()`, `ext::to_string`, `ext::to_T`, `str::*`, `io::FileEntry`, `io::traverse_files`, `sys::*`, `time::*`, `$defer`, `misc::DeferManager` | 定长类型别名、概念、PMR 入口、字符串转换/切分/转义、文件遍历与读写、系统/时间工具与作用域延迟清理 |
| `include/alib5/detail/aerr_id.h` | `err_success`, `err_format_error`, `err_filesystem_error`, `err_io_error`, `err_conflict_router`, `err_dump_error`, `err_locate_error`, `err_config_error` | 统一错误码常量定义 |
| `include/alib5/aerror.h` | `CodeWithLocation`, `ErrorRecord`, `Error`, `ErrorWrapper` | 零开销错误注入与源码位置自动捕获（有宿主 `Error` 累积，无宿主走异常/Panic/忽略策略） |
| `include/alib5/adebug.h` | `panic`, `panicf`, `panic_if`, `panicf_if`, `vpanicf_if`, `panic_debug`, `panicf_debug` | 带 `std::source_location` 与 `std::stacktrace` 的 Rustic 硬防御断言 |
| `include/alib5/aref.h` | `RefWrapper`, `MultiRefWrapper`, `ref()`, `refs()`, `IndexableContainer` | 防止容器扩容引起迭代器/指针悬垂的索引安全引用；全运算符透明穿透 + 显式导航（`next_element`/`parent`/`child`） |
| `include/alib5/astorage.h` | `storage::MonoBitSet`, `storage::FreelistLinearStorage` | PMR 支持的单调增长 64 位位图（硬件 `std::countr_zero` 位遍历）与空闲列表线性存储池 |
| `include/alib5/aio.h` | `aio::Context`, `aio::FileType`, `aio::File` | 轻量 IO/VFS 全局上下文与文件类型元信息封装 |

### 2. CLI 词法解析与树形路由 (`aparser` / `arouter` / `acommand`)

| 头文件 / Header | 核心符号 / Key Symbols | 主要职责 / Responsibility |
| :--- | :--- | :--- |
| `include/alib5/aparser.h` | `Parser`, `Analyser`, `Cursor`, `Value` (`panalyser_t`, `pcursor_t`, `pvalue_t`) | 命令行分词（支持引号、`\` 转义、`()` 独立 token）、渐进式分析与事务性游标（`Validator` DSL 的底层词法器） |
| `include/alib5/arouter.h` | `Router`, `RouterNode`, `MatchRule` (`Follow`/`Full`/`Any`) | 树形路径分发器，支持精确匹配、通配捕获与游标遍历 |
| `include/alib5/acommand.h` | `Command`, `BundleWithDefault`, `Toggle`, `CommandInput`, `CommandOutput` | 树形路由命令行解释器：支持根层预扫描选项、混排参数、`--` 终止符、近者优先作用域查找与自动帮助生成 |

### 3. 数据树、序列化、校验与国际化 (`adata` / `atranslator`)

| 头文件 / Header | 核心符号 / Key Symbols | 主要职责 / Responsibility |
| :--- | :--- | :--- |
| [`include/alib5/adata.h`](./adata.md) | `AData`, `ConstableAData`, `CacheValue`, `ConstableValue`, `CompareStrategy` | 动态多态数据树（`Null`/`Value`/`Object`/`Array`），支持 `merge`/`diff`/`prune`/`jump_ptr`/`migrate` |
| [`include/alib5/data/data_json.h`](./adata.md) | `data::JSON`, `data::JSONConfig` | 基于 RapidJSON SAX 的高性能解析与 RFC 8259 转储（支持注释、排序、过滤、浮点精度） |
| [`include/alib5/data/data_toml.h`](./adata.md) | `data::TOML`, `data::TOMLConfig` | 基于 `toml++` 的 TOML 双向解析与转储 |
| [`include/alib5/data/data_flat.h`](./adata.md) | `data::Flat`, `data::FlatConfig` | 控制台/日志友好的 `a.b=1,c=2` 扁平化文本策略（有损） |
| [`include/alib5/data/validator.h`](./adata.md) | `Validator`, `Validator::Node`, `Validator::Result` | 声明式 Schema DSL 编译、递归校验、默认值填充与冲突覆盖 |
| [`include/alib5/data/reflect.h`](./adata.md) | `to_adata`, `from_adata`, `generate_schema`, `fill_matching`, `attr::*` | 基于 C++26 `<meta>` 的零开销双向序列化、异类结构体匹配填充与 Schema 生成 |
| `include/alib5/atranslator.h` | `GenericTranslator`, `Translator`, `FlattenTranslator` | 多语言 JSON 翻译器（`Translator`）与线程安全 `O(1)` 扁平化查找器（`FlattenTranslator`，支持 `Dots` 与 `JsonP`） |

### 4. 日志、ECS、表格排版与算法 (`alogger` / `aecs` / `atable` / `aalgorithm`)

| 头文件 / Header | 核心符号 / Key Symbols | 主要职责 / Responsibility |
| :--- | :--- | :--- |
| [`include/alib5/alogger.h`](./alogger.md) | `Logger`, `LogFactory`, `StreamedContext`, `LogMsg`, `aout`, `alogger` | 同步/多消费者异步日志、PMR 零拷贝移动链、`fastfmt` 格式化、ANSI 色彩、轮转文件与限流器 |
| [`include/alib5/ecs/entity_manager.h`](./aecs.md) | `EntityManager`, `EntityWrapper`, `Entity`, `ComponentPool`, `View`, `ComponentStack` | 稀疏集 ECS 引擎、编译期依赖绑定与循环检测、最小池驱动的多组件 `View` 联合遍历 |
| `include/alib5/atable.h` | `table::Table`, `table::TableConfig`, `table::Cell`, `table::calc_string_dimensions` | 7 套边框预设（`unicode_rounded`/`markdown`/`ascii_classic` 等）、CJK/Emoji 视觉宽度计算、多行对齐与嵌套表格 |
| [`include/alib5/aalgorithm.h`](./aalgorithm.md) | `algo::sort::*`, `algo::search::*`, `InjectPosIterator`, `KmpContext` | 9+2 种随机访问排序（支持交换过程注入钩子）与 KMP/朴素模式匹配 |

### 5. 并发调度、性能测试、数学与便捷套件 (`aco` / `aclock` / `arequest` / `aperf` / `adiscrete_math` / `aeval` / `anet` / `compact`)

| 头文件 / Header | 核心符号 / Key Symbols | 主要职责 / Responsibility |
| :--- | :--- | :--- |
| `include/alib5/aclock.h` | `Clock`, `Trigger`, `RateLimiter`, `nap` | 高精度段计时器、时间触发器与带碎片时间让渡的 FPS 限制器 |
| `include/alib5/aco.h` | `co::Task<T>`, `co::Signal`, `co::WaitGroup`, `co::RepetitiveWork`, `co::combine_tasks`, `co::any` | 基于 C++23 `std::generator` 的轻量协程任务与并发等待原语 |
| `include/alib5/arequest.h` | `RequestManager<Ctx, Reqs...>`, `IsRequestType` | 双队列批量窃取（`conf_steal_batch_size = 32`）MPSC/MPMC 请求调度器 |
| `include/alib5/aperf.h` | `Benchmark`, `BenchmarkResults`, `SingleBenchmarkResult`, `do_not_optimize`, `clobber_memory`, `perf::bench` | 自动预热 + 多轮采样基准测试框架，输出 Average / Shortest / Longest / Stddev / CV% |
| `include/alib5/adiscrete_math.h` | `congruence_modulo`, `fast_pow_modulo`, `isqrt`, `is_prime`, `factorize` | 模同余（含十进制大数串）、快速幂取模、牛顿整数开方、素数判定与质因数分解 |
| `include/alib5/aeval.h` | `eval::Context`, `eval::Symbol`, `eval::Operation`, `eval::Expression` | 延迟求值数学表达式图构建与执行引擎 |
| `include/alib5/anet.h` | `web::Client`, `web::TCPClient`, `web::UDPClient` | 网络客户端抽象基类（`TCPClient`/`UDPClient` 目前为占位声明） |
| `include/alib5/compact/load_config.h` | `compact::load_config_from_{adata,memory,entry,file}` | `读取 -> 解析 -> generate_schema -> validate -> from_adata` 单调用配置装载流水线 |
| `include/alib5/compact/make_table.h` | `make_table` | 将多个 `BenchmarkResults` 汇总渲染为 `log_table` 对比表格 |
| `include/alib5/compact/manip_table.h` | `log_table` | 直接嵌入 `alogger` 流式管线的彩色表格操纵子 |
| `include/alib5/compact/string_format.h` | `compact::StringFormatter`, `compact::string_fmt` | 复用完整 `alogger` 流式语法的线程局部 PMR 字符串格式化器 |

---

## `alib5` 综合快速上手示例 / Quick Start

```cpp
#include <alib5/alogger.h>
#include <alib5/adata.h>
#include <alib5/aecs.h>
#include <alib5/atable.h>
#include <alib5/autil.h>
#include <alib5/compact/load_config.h>

using namespace alib5;

struct AppConfig {
    std::string host{"127.0.0.1"};
    [[=attr::schema::range{1, 65535}]] int port{8080};
    [[=attr::schema::optional{}]] bool verbose{false};
};

int main() {
    Logger logger;
    LogFactory lg(logger, "core");
    logger.append_mod<lot::Console>("console");

    $defer { lg << LOG_COLOR1(Green) << "Clean shutdown." << endlog; };

    // 1. 一条龙加载 + 校验 + 反射配置
    AppConfig cfg = compact::load_config_from_memory<AppConfig>(
        R"({"host": "0.0.0.0", "port": 9090})"
    );

    // 2. 现代化 UTF-8 / CJK 对齐表格输出
    table::Table tbl(table::TableConfig::unicode_rounded());
    tbl[0][0] = "Config"; tbl[0][1] = "Value";
    tbl[1][0] = "Host";   tbl[1][1] = cfg.host;
    tbl[2][0] = "Port";   tbl[2][1] = std::to_string(cfg.port);

    lg(Severity::Info) << "Booted:\n" << tbl.str() << endlog;
    return 0;
}
```

---

## 最近从 `alib6` 回移的核心能力 / Backported Capabilities in `alib5`

- **CLI 解释器 (`acommand`)**：支持根层预扫描选项（`prog -j -i /x mods list`）、参数混排、`--` 终止符、精确长选项匹配与近者优先作用域查找。
- **数据树与反射 (`adata`)**：RFC 8259 JSON 转义、`data::Flat` 策略、`TOML::dump` 完整实现、`IsDataParser`/`IsDataDumper` 拆分、`attr::alias` / `attr::fill_by` / `fill_matching` / `attr::schema::required`、`[ALIB5_OBJ]` 类级约束与 `Validator::Result::write_to_log`。
- **配置一条龙 (`compact/load_config.h`)**：支持出参 `Result` 返回、默认构造 + `invoke_error` 以及 `ErrorWrapper` 注入三种调用形式。
- **日志系统 (`alogger`)**：`fastfmt.h` 自动注入、`glm_ext.h` 按需包含、`CLOCK_MONOTONIC_COARSE` vDSO 计时、`LogMsg` 同池零拷贝移动链与析构线程安全加固。
- **ECS (`aecs`)**：`Entity::is_valid`/`is_null`/`<=>`、`EntityManager::view<Cs...>()`（最小池驱动 + `Iterator`）、槽位复用 `ISlotComponent` 注入。
- **核心与表格 (`autil` / `aerror` / `aref` / `astorage` / `atable` / `aperf`)**：`Error`/`ErrorWrapper`、`RefWrapper` 全运算符透明穿透、`MonoBitSet`、`table::Table` 与 `perf::bench`。
