# PMR 多目标异步/同步日志系统 (`alib6.log`)

> **文档导航**：[alib6 总览](./index.md) · [基准测试报告](../benchmarks.md) · [Core](./core.md) · [Data](./data.md) · [ECS](./ecs.md)

`alib6.log` 是一套全链路 PMR 驱动的同步/异步多目标日志系统。其核心围绕**双 PMR 内存池隔离**（`msg_pool_res` 与 `pool_res`）、**Linux vDSO 粗粒度零系统调用计时**、`StreamedContext` 零拷贝流式管线、**原子 `waiting_flush` / `has_filters` 快速路径**以及非侵入式 `:fastfmt` 格式化扩展构建。

---

## 模块与分区总览

| 模块 / 分区 | 接口文件 | 核心导出符号 |
| :--- | :--- | :--- |
| `alib6.log:config` | `include/alib6/log/config.cppm` | `LogLevel`（`Severity`）、`get_log_level_name`、`LogCustomTag`、`LogMsgConfig`、`LoggerConfig`、`LogFactoryConfig` |
| `alib6.log:msg` | `include/alib6/log/msg.cppm` | `LogMsg`（`now_coarse_ns`、`build_on_producer`、`build_on_consumer`、`gen_composed`） |
| `alib6.log:mod` | `include/alib6/log/mod.cppm` | `LogTarget`、`LogFilter`、`IsLogTarget`/`IsLogFilter`/`IsLogMod`、`LogTargetGroup`、`LogFilterGroup` |
| `alib6.log:manip` | `include/alib6/log/manip.cppm` | `endlog`/`fls`、`log_source`、`log_bin`、`log_omit`、`log_rate`、`log_stacktrace`、`log_fmt`/`log_tfmt`、`log_header`/`log_level`/`log_date`/`log_time`/`log_tid`、`log_tag`/`log_erase`/`log_nop` |
| `alib6.log:targets` | `include/alib6/log/targets.cppm` | `lot::Console`、`lot::ConsoleConfig`、`lot::Color`/`Style`/`color`、`lot::File`、`lot::RotateFile`、`lot::ConsoleBuffer`、`lot::SyncConsoleBuffer` |
| `alib6.log:filters` | `include/alib6/log/filters.cppm` | `lof::MinLevelFilter`、`lof::CustomLevelBlocker` |
| `alib6.log:fastfmt` | `include/alib6/log/fastfmt.cppm` | 针对指针、`thread::id`、`source_location`、`chrono`、`filesystem::path`、`error_code`、`byte`、`pair`/`optional`/`variant` 的 `write_to_log` |
| `alib6.log:stream` | `include/alib6/log/stream.cppm` | `StreamedContext<LogFactory>`、`CanForward`、`CanManipulate`、`CanSelfForward`、`couple()` |
| `alib6.log:kernel` | `include/alib6/log/kernel.cppm` | `Logger`、`LogFactory` |
| `alib6.log.prefab` | `include/alib6/log/prefab.cppm` | `get_default_logger()`、`alogger`、`aout`、`AoutProxy` |
| `alib6.log.fastfmt` | `include/alib6/log/fastfmt_mod.cppm` | 独立重导出 `alib6.log` |
| `<alib6/log/glm_ext.h>` | `include/alib6/log/glm_ext.h` | Opt-in 头文件：GLM `vec` / `qua` 的 `write_to_log` 重载 |

---

## 1. 核心架构与热路径优化

### 1.1 双 PMR 同步池与 `LogMsg` 移动链

- **`Logger` 内部双池隔离**：
  - `pool_res`（`std::pmr::synchronized_pool_resource` 包装上游 `mem_res`）：服务于 `LogFactory::get_allocator()`、`StreamedContext::cache_str`、标签数组与 `push_message` 字符串构造，支持高并发复用小块内存并保证上游 `CountingMemoryResource` 100% 追踪归还。
  - `msg_pool_res`（独立的 `std::pmr::synchronized_pool_resource`）：专门驱动内部 `pmr::deque<LogMsg> messages` 的块分配，避免队列节点分配与生产者格式化字符串池争用同一把锁。
- **`LogMsg` 禁拷贝零移动**：`LogMsg` 显式删除拷贝构造与拷贝赋值，仅支持 `noexcept` 移动语义，确保 `StreamedContext::cache_str` 与 `tags` 一路经 `push_message_pmr` 零拷贝移交至后台消费批次。
- **`consumers` 末尾声明保证安全析构**：`std::vector<std::jthread> consumers` 声明于 `Logger` 成员最末位；`~Logger()` 持 `msg_lock` 置 `logger_running = false`，`cv.notify_all()` 后先 `consumers.clear()` join 所有工作线程，最后再 `flush()` 排空残余消息，彻底杜绝池先于线程销毁的 UAF。

### 1.2 vDSO 粗粒度时钟、并发快速路径与消费者批渲染

1. **零系统调用时间采样（`LogMsg::now_coarse_ns()`）**：
   - 在 Linux 下通过 `CLOCK_MONOTONIC_COARSE` 走内核 vDSO 内存读取单调相对时间戳（消除 `steady_clock::now()` 的百万次内核系统调用）；非 Linux 平台回退至 `steady_clock`。
   - 消费者端日期字符串通过 `CLOCK_REALTIME_COARSE` 获取秒级时间，仅在跨秒时格式化并缓存在 `thread_local` `sdate()` 缓冲内。
2. **原子快速路径与低争用临界区**：
   - `has_filters` 原子标记：未挂载任何 `LogFilter` 时完全跳过 `mod_lock`；存在过滤器时直接在 `mod_lock` 下只读执行 `pre_filter`，消除逐条日志拷贝 `std::shared_ptr` 的原子引用计数乒乓。
   - `waiting_consumers` 与 `waiting_flush` 快速路径：仅当存在休眠消费者时才调用 `cv.notify_one()`；仅当外部显式调用 `Logger::flush()` 等待排空（`waiting_flush > 0`）时，消费者批处理结束后才加 `msg_lock` 并唤醒 `cv_flush`。
   - 消费者在释放 `msg_lock` 后再执行 `write_messages(...)` 与 `target_batch.clear()`，将 `LogMsg` 的 PMR 内存归还与 I/O 写入完全移出队列锁临界区。
3. **一次组合、多目标共享（`gen_composed()`）**：
   - `write_messages` 以消息为外层循环、`targets` 为内层循环；`LogMsg::gen_composed()` 使用 `std::to_chars` 拼接头部与正文至 `thread_local` `scomposed()` 缓冲，同一条消息跨多个 `File` / `RotateFile` 目标写入时直接复用视图。

---

## 2. 快速上手与配置示例

### 2.1 基础用法（异步彩色控制台 + 持久化文件）

```cpp
import std;
import alib6;

using namespace alib6;

int main() {
    // 1. 初始化 Logger（默认 consumer_count = 1，后台异步消费）
    Logger logger(LoggerConfig{
        .consumer_count = 1,
        .fetch_message_count_max = 128,
        .enable_back_pressure = true
    });

    // 2. 挂载目标与过滤器
    logger.append_mod<lot::Console>("console");
    logger.append_mod<lot::File>("app_log", "app.log");
    logger.append_mod<lof::MinLevelFilter>("min_lvl", LogLevel::Info);

    // 3. 创建业务模块工厂
    LogFactory lg(logger, "NetworkWorker");

    // 4. 流式日志输出（endlog / fls 提交）
    lg(LogLevel::Debug) << "This will be dropped by MinLevelFilter" << endlog;
    lg(LogLevel::Info)  << "Worker ready on port " << 8080 << endlog;
    lg(LogLevel::Warn)  << lot::color(lot::Color::Yellow, lot::Color::None, lot::Style::Bold)
                        << "High latency detected!" << endlog;
    lg(LogLevel::Error) << lot::color(lot::Color::Red)
                        << "Connection reset " << log_source() << endlog;

    logger.flush();
    return 0;
}
```

### 2.2 同步直写 vs 异步多消费者配置

```cpp
// 同步直写模式：consumer_count = 0，在生产者当前线程直接过滤并写入 Target
Logger sync_logger(LoggerConfig{.consumer_count = 0});

// 异步多消费者模式：2 个后台工作线程
Logger async_logger(LoggerConfig{
    .consumer_count = 2,
    .fetch_message_count_max = 128,
    .enable_back_pressure = false,
    .maximum_message_count = 100'000
});
```

---

## 3. 流式上下文与 Manipulators 操纵符 (`:stream`, `:manip`)

`StreamedContext<LogFactory>` 为仅可移动（move-only）右值收集上下文：通过 `operator<<` 将整数/浮点（直接走 `std::to_chars`）、指针、`std::string_view`、`CanForward`（`t.write_to_log(str)` 或 `write_to_log(str, t)`）、范围容器、`std::optional`/`std::pair` 及 `std::formattable` 类型写入 `cache_str`（由 `logger.get_allocator()` 分配），并在收到 `endlog` / `fls` 或析构时触发 `upload()`。

| 操纵符 / 工具 | 作用说明 |
| :--- | :--- |
| `endlog` / `fls` | 终止并提交当前日志行至 `LogFactory::log_pmr` |
| `lot::color(fg, bg, style, cat_id)` | 插入终端前景色（`Color::Red`, `Green`, `Cyan`...）、背景色与样式掩码（`Style::Bold`, `Underline`, `Blink`...）；`Console` 构造时通过 `isatty` 自动探测终端能力 |
| `log_tag(category, payload)` | 在当前字符偏移插入自定义 `LogCustomTag` 元数据（单条最多 `log_custom_tag_count = 8`） |
| `log_source(keep_full = false)` | 自动捕获调用处 `std::source_location`，格式化为 `[file:line func]` |
| `log_tfmt(fmt)` / `tfmt(fmt)` | **单次临时** `std::vformat_to` 格式化标记，紧随其后的一个参数消费后自动恢复默认快速路径 |
| `log_fmt(fmt)` | 持久格式化标记（影响后续所有输出直至覆盖） |
| `log_bin(val_or_ptr, cfg)` | 将内存块按 `LogBinFormat::Hex` / `Oct` / `Bin` 分组转储（支持 `split_when`、`split_str`、`capital`） |
| `log_omit(val, max_len, omit_str, need_fmt)` | 当单次写入长度超过 `max_len` 时自动截断并追加省略后缀（默认 `"...[+{} bytes]"`） |
| `log_rate(info)` / `log_rate(id, ctx)` | 限流或仅输出一次控制（`log_rate::Info::Rate` 按每秒次数限频，`Once` 全局仅放行一次） |
| `log_stacktrace(skip = 2, newline = true)` | 基于 `std::stacktrace::current()` 输出调用栈 |
| `log_header(bool)` / `log_level(bool)` / `log_date(bool)` / `log_time(bool)` / `log_tid(bool)` | 单条日志级别动态开关元信息字段 |
| `log_erase(count)` / `log_nop{}` | 从已缓冲末尾回退擦除 `count` 个字符（同步清理超出位置标签）/ 空操作占位 |
| `couple(args...)` | 将多参数打包为 `CoupledArgs`，支持一次性 `lg << couple("a=", 1)` |

---

## 4. 内置过滤器与输出目标 (`:filters`, `:targets`)

### 4.1 过滤器 (`alib6::lof`)

- **`lof::MinLevelFilter(LogLevel::Info)`**：生产端 `pre_filter` 拦截所有 `level < min_level` 的日志，未达标消息直接丢弃、跳过字符串格式化与入队。
- **`lof::CustomLevelBlocker(fn)`**：传入 `std::function<bool(int)>` 自定义级别谓词。
- **`LogFilterGroup<Fs...>`**：编译期组合多个过滤器（AND 逻辑）。

### 4.2 输出目标 (`alib6::lot`)

- **`lot::Console(cat_id, ConsoleConfig)`**：静态 `console_lock` 保护多目标写入，结合 `isatty` 自动启用 ANSI 彩色标签渲染与可定制 `level_color_schema` / `head_color_schema` 等。
- **`lot::File(fpath, mem)` / `lot::File(std::FILE*)`**：自带 `file_mutex` 保护写/刷盘/关闭，`~File()` 自动执行 `flush()` 与 `close()`。
- **`lot::RotateFile(RotateFileConfig, mem)`**：支持按字节上限（`rotate_size`，默认 4MB）或时间间隔（`rotate_time_ms`）自动滚动切分日志文件（路径模板支持 `{0}` 时间戳与 `{1}` 序号），全程 `file_mutex` 保护。
- **`lot::ConsoleBuffer<StrT>` / `lot::SyncConsoleBuffer<StrT>`**：分别基于 `std::promise`（一次性结果捕获）与互斥锁 + 条件变量（`version_code` + `wait_update`）的内存渲染接收器，便于测试与 UI 采集。

---

## 5. 开箱即用的 `aout` 与 `alogger` Prefab (`alib6.log.prefab`)

无需手动装配 `Logger` 与 `LogFactory` 时，可直接使用全局默认实例：

- **`alogger`（`get_default_logger()`）**：全局同步模式 `Logger`（`consumer_count = 0`），预注册 `lot::Console`，确保调试与测试信息即时刷新可见。
- **`aout`**：基于 `thread_local StreamedContext<LogFactory>` 的全局流式代理（已设置 `disable_extra_information = true`，输出纯净内容）：

```cpp
import alib6;
using namespace alib6;

int main() {
    aout << lot::color(lot::Color::Green) << "Hello from alib6::aout!" << endlog;
    aout << "Value = " << 42 << fls;
}
```

---

## 6. 非侵入式高性能格式化 (`:fastfmt` 与 `<alib6/log/glm_ext.h>`)

`alib6.log:fastfmt`（亦可通过独立模块 `import alib6.log.fastfmt;` 获取）为常用标准库类型提供零额外抽象的 `write_to_log(std::pmr::string& target, ...)` 重载：
- 原生指针与 `std::nullptr_t`（十六进制地址 / `"nullptr"`）
- `std::thread::id`（`TID:<hex>`）与 `std::source_location`
- `std::chrono::duration<Rep, Period>`（自动附加 `ns`/`us`/`ms`/`s`/`min`/`h` 后缀）
- `std::filesystem::path`、`std::error_code` / `std::error_condition`、`std::byte`
- 结构化类型：`std::monostate`、`std::pair<T1, T2>`、`std::optional<T>`、`std::variant<Ts...>`

**GLM 扩展说明**：为防止 GCC 模块全局片段与调用方 TU 文本包含 GLM 时引发 `ext/quaternion_geometric.inl` 的 ODR 重定义错误，GLM 向量与四元数（`glm::vec` / `glm::qua`）重载已分离至 Opt-in 头文件 [`include/alib6/log/glm_ext.h`](../../include/alib6/log/glm_ext.h)，并在 `namespace glm` 提供 ADL 转发层：

```cpp
import alib6;
#include <glm/glm.hpp>
#include <alib6/log/glm_ext.h>

int main() {
    glm::vec3 pos(1.0f, 2.5f, -3.0f);
    alib6::aout << "Entity pos: " << pos << alib6::endlog;
}
```

---

## 7. 性能基准实测 (`g++ 16.2.1` Release，`NullTarget`)

### 7.1 `bench6` `[维度 A-4]`（优化前 `bench_before` -> 优化后 `bench6_after`）

| 测试项 | 规模 | 优化前 (`bench_before`) | 优化后 (`bench6_after`) | 说明 |
| :--- | :--- | :--- | :--- | :--- |
| `Logger Sync Direct (2 args)` | 250,000 | `1.586014 us` | **`137.699844 ns`** (`CV: 2.9695%`) | **11.52x** 加速（~726 万条/s） |
| `Logger Async 1P1C (No Filter)` | 250,000 | `2.259604 us` | **`1.140035 us`** (`ShortestAvg: 284.01 ns`) | **1.98x** 加速（受 `NullTarget` 唤醒抖动影响 `CV: 167.41%`） |
| `Logger Async 1P1C (With MinLevelFilter Pass)` | 250,000 | `2.085986 us` | **`2.018870 us`** (`ShortestAvg: 302.53 ns`) | 最小轮平均从 `1.86 us` 降至 `302.53 ns` |
| `Logger Async 1P1C (With MinLevelFilter Drop)` | 500,000 | `54.391598 ns` | **`44.049328 ns`** (`CV: 3.6463%`) | `MinLevelFilter` 生产端快速剪枝 |
| `Logger Async 4P->2C (With MinLevelFilter)` | 400,000 | `833.29 ms` (`480024.82 logs/sec`) | **`586.78 ms`** (**`681682.61 logs/sec`**) | `1466.96 ns/log`（4 生产者向 2 消费者竞争） |

### 7.2 `bench_log` 细粒度对照（`alib5` vs `alib6`，250,000 条）

| 场景 | `alib5` (`bench_log_after`) | `alib6` (`bench_log_after`) | `alib6` 相比优化前提升 |
| :--- | :--- | :--- | :--- |
| **场景 A**：纯 Raw 消息入队（`push_message_pmr`） | `1786.44 ns/条` (`55.98 万条/s`) | **`1408.06 ns/条`** (**`71.02 万条/s`**) | **1.80x** (`2537.41 ns` -> `1408.06 ns`) |
| **场景 B**：定长字符串流式推送（`lg << "Hello World" << endlog`） | **`182.07 ns/条`** (**`549.23 万条/s`**) | `311.63 ns/条` (`320.90 万条/s`) | **6.20x** (`1931.31 ns` -> `311.63 ns`) |
| **场景 C**：2 变量格式化流式推送（`100`, `true`） | `2767.20 ns/条` (`36.14 万条/s`) | **`1852.98 ns/条`** (**`53.97 万条/s`**) | **1.11x** (`2058.42 ns` -> `1852.98 ns`) |
| **场景 D**：同步直写模式（`consumer_count = 0`） | `163.95 ns/条` (`609.93 万条/s`) | **`120.47 ns/条`** (**`830.05 万条/s`**) | **13.47x** (`1622.84 ns` -> `120.47 ns`) |

> 关于 `NullTarget` 空回调下异步队列与同步直写的调度行为差异，以及真实 `File`/`Console` I/O（5–50 us 系统调用阻塞）下异步模式的吞吐逆转机理，参见 [基准测试报告第 4.1 节](../benchmarks.md#41-日志系统-sync-vs-asyncnulltarget-微基准-vs-真实-io)。
