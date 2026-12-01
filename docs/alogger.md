# `alib5::log` — 异步/同步多目标日志引擎

> **头文件 / Header**: `#include <alib5/alogger.h>`（聚合 `log/kernel.h`、`log/targets.h`、`log/filters.h`、`log/prefab.h`，间接引入 `base_config.h`、`base_msg.h`、`base_mod.h`、`manipulator.h`、`streamed_context.h`、`fastfmt.h`）  
> **实现文件 / Implementation**: `modules/alib5/alogger.cpp`  
> **测试覆盖 / Tests**: `tests/alib5/test_log.cpp`, `tests/alib5/test_log_targets.cpp`

---

## 1. 核心架构与零拷贝 PMR 管线

`alib5::log` 由四大协作组件构成：

```text
Producer Threads:
  LogFactory (header + LogFactoryConfig + LogMsgConfig)
      └─> StreamedContext<LogFactory> (msg_str_alloc, tag_alloc)
              └─> [endlog / fls / std::endl] -> Logger::push_message_pmr()
                      ├─ 1. pre_filter() (has_filters 原子快速路径)
                      ├─ 2. LogMsg(msg_str_alloc, tag_alloc, cfg) -> O(1) std::move 零拷贝移入
                      └─ 3. consumer_count == 0 ? 同步直写 : msg_lock 入队 + waiting_consumers 精准唤醒
                                                                 │
Consumer Threads (std::jthread):                                 ▼
  Logger::consumer_func() -> fetch_messages() -> write_messages()
      ├─ 1. LogFilter::filter()
      ├─ 2. LogMsg::build_on_consumer() (thread_local 日期缓存)
      └─ 3. LogTarget::write() / flush() (Console / File / RotateFile / 自定义 Sink)
```

### 1.1 关键性能优化与生命周期保证

- **同源 PMR 零拷贝移动链**：
  - `Logger` 内部持有三套 `std::pmr::synchronized_pool_resource`：`msg_buf`（`msg_alloc` 驱动 `messages` deque）、`msg_str_buf`（`msg_str_alloc` 驱动日志正文字符串）与 `tag_buf`（`tag_alloc` 驱动 `LogCustomTag` 数组）。
  - `StreamedContext` 直接以 `logger.msg_str_alloc` 和 `logger.tag_alloc` 构造临时缓冲；`Logger::push_message_pmr()` 以完全一致的 `(msg_str_alloc, tag_alloc, cfg)` 构造 `LogMsg`，且 `LogMsg(LogMsg&&)` 通过成员初始化列表按源分配器直接移动 `body` 与 `tags`，实现长字符串（>15B SSO）**`O(1)` 零拷贝入队**。
- **Linux vDSO 粗糙时钟 (`CLOCK_MONOTONIC_COARSE`)**：
  - `log/kernel.h` 定义 `ALIB_DEF_CLOCK_SOURCE`（Linux 下默认 `CLOCK_MONOTONIC_COARSE`），通过 `clock_gettime(time_clock_source, &spec)` 走用户态 vDSO 快路径，避免每秒百万次内核系统调用。
- **精准唤醒与无锁剪枝**：
  - `has_filters`（`std::atomic<bool>`）：无过滤器时完全跳过 `mod_lock` 争抢。
  - `waiting_consumers`（`msg_lock` 内计数）：仅当存在休眠消费者时才触发 `cv.notify_one()`，大幅减少无效 `futex_wake`。
  - `consumers`（`std::vector<std::jthread>`）声明在 `Logger` 成员最末位；`~Logger()` 在 `msg_lock` 下置 `logger_not_on_destroying = false`，`notify_all()` 并 `consumers.clear()` join 全部工作线程后再执行 `flush()`，确保所有池与队列生命周期严格长于消费者线程。

---

## 2. 配置项与日志级别 (`Severity`, `LoggerConfig`, `LogFactoryConfig`, `LogMsgConfig`)

### 2.1 严重性级别 (`Severity` / `LogLevel`)

定义于 `include/alib5/autil.h`：

| 枚举值 | 数值 | 默认标签 | `Console` 默认级别颜色 |
| :--- | :--- | :--- | :--- |
| `Severity::Trace` | `0` | `"Trace"` | `\e[37m`（白色） |
| `Severity::Debug` | `1` | `"Debug"` | `\e[35m`（紫色） |
| `Severity::Info` | `2` | `"Info"` | `\e[33m`（黄色） |
| `Severity::Warn` | `3` | `"Warn"` | `\e[34m`（蓝色） |
| `Severity::Error` | `4` | `"Error"` | `\e[31m`（红色） |
| `Severity::Fatal` | `5` | `"Fatal"` | `\e[31;47m`（白底红字） |

### 2.2 核心配置结构体 (`log/base_config.h`)

- **`LoggerConfig`**：
  - `consumer_count`（默认 `1`）：`0` 为同步直写模式，`>= 1` 为异步多消费者模式。
  - `fetch_message_count_max`（默认 `128`）：消费者单次批量拉取上限。
  - `enable_back_pressure`（默认 `false`）& `back_pressure_multiply`（默认 `4`）：队列积压达到 `multiply * fetch_max * consumer_count` 时，生产者线程协助消费一批以施加背压（注意：可能引起不同线程消息顺序微调）。
  - `maximum_message_count`（默认 `100'000`）：队列硬上限，超出时丢弃最旧的一半消息保护内存。
- **`LogMsgConfig`**：
  - `disable_extra_information`（`false`）、`gen_thread_id`（`false`）、`gen_time`（`true`）、`gen_date`（`true`）、`out_header`（`true`）、`out_level`（`true`）、`level_cast`（`default_level_cast`）、`separator`（`"\n"`）。
- **`LogFactoryConfig`**：
  - `header`（自动驻留至 `Logger::header_pool`，保证 `string_view` 永不悬垂）、`def_level`（`0`）、`level_should_keep`（静态函数指针前置剪枝 `bool(*)(int)`）、`msg`（默认 `LogMsgConfig`）。

---

## 3. 流式上下文、`fastfmt` 与 Manipulators

### 3.1 推送方式与终止符

`LogFactory` 支持格式化调用与移动链式流输出：
- **直接/格式化调用**：`lg.log(Severity::Info, "msg")`, `lg.log(Severity::Info, "fmt {}", arg)`, `lg.log_fast(level, "compile-time {}", arg)`。
- **流式终止符**：`endlog`、`fls`、`std::endl`，或管道符 `lg << "msg" | fls`。
- **注意**：`StreamedContext` 为单线程临时表达式对象，禁止拷贝；若在 `upload()` 之后重复复用会直接 `panic_if`。

### 3.2 零抽象格式化扩展 (`fastfmt.h` & `glm_ext.h`)

`streamed_context.h` 自动包含 `alib5/log/fastfmt.h`，无需走 `std::format` 即可高性能输出以下标准库类型：
- 指针 & `std::nullptr_t`（`"0x<hex>"` / `"nullptr"`，排除 `char*`/`char8_t*`）
- `std::thread::id`（`"TID:<hex-hash>"`）
- `std::source_location`（`"<file>:<line> in <function>"`）
- `std::chrono::duration`（自动附带 `ns`/`us`/`ms`/`s`/`min`/`h` 后缀）
- `std::filesystem::path`、`std::error_code` / `std::error_condition`
- `std::byte`（`"0xNN"`）、`std::monostate`
- `std::pair`、 `std::optional`、`std::variant`（内部自动路由至 `detail::write_fastfmt_value`）

**GLM 支持**：`StreamedContext` 默认内置 `glm::vec` / `glm::mat` / `glm::qua` 的 `operator<<` 重载（定义 `ALIB_DISABLE_GLM_EXTENSIONS` 可关闭）；若需在自有 `write_to_log(buf, v)` 转发逻辑中直接格式化 GLM 类型，可按需 `#include <alib5/log/glm_ext.h>`。

**自定义类型接入**：只需为类型实现成员函数 `void write_to_log(std::pmr::string&)` 或同命名空间自由函数 `void write_to_log(std::pmr::string&, const T&)`（自由函数优先级更高，支持非侵入覆写），或实现 `self_forward(StreamedContext&&)`。

### 3.3 内置 Manipulators (`manipulator.h`)

| Manipulator | 作用与用法示例 |
| :--- | :--- |
| `LOG_COLOR1(fg)` / `LOG_COLOR2(fg, bg)` / `LOG_COLOR3(fg, bg, style)` | 注入 `lot::color(...)`（底层为 `log_tag`），`Console` 自动识别 `isatty()` 控制 ANSI 转义输出 |
| `log_fmt(fmt)` / `log_tfmt(fmt)` | 持久格式化 / 单次临时格式化（如 `lg << log_tfmt("{:.2f}") << 3.14159 << endlog`） |
| `log_source(keep_full = true)` | 自动捕获当前 `std::source_location` 并格式化为 `[file:line:col func]` |
| `log_tag(category, payload)` | 在当前字符偏移处插入 16-bit category + 48-bit payload 自定义标签 |
| `log_header(b)` / `log_level(b)` / `log_date(b)` / `log_time(b)` / `log_tid(b)` | 单条日志动态覆写 `LogMsgConfig` 开关 |
| `log_omit(val, max_len, omit_str, need_fmt)` | 截断超长输出并附加 `"...[+{} bytes]"`（可与 `log_bin` 配合限流估算） |
| `log_bin(ptr_or_val, size, cfg)` | 以 `Hex` / `Oct` / `Bin` 格式输出内存或二进制数据 |
| `log_stacktrace(skip_depth, skip_prompt, skip_str, auto_nl)` | 基于 `<stacktrace>` 输出当前调用栈 |
| `log_rate(info)` / `log_rate(id, context)` | 限流输出：`Rate`（每秒最多 N 次）或 `Once`（全局仅输出一次） |
| `log_erase(count)` / `log_nop{}` | 回退删除末尾 `count` 字符（同步清理溢出 tag） / 零开销占位符 |
| `couple(args...)` | 打包多参数配合 `log_fmt` 一次性应用 `std::make_format_args` |

---

## 4. 内置 Targets、Filters、表格操纵子与全局 Prefab

- **输出目标 (`alib5::lot::*`)**：
  - `lot::Console(category_id = 0, ConsoleConfig{})`：支持 `ISATTY(FILENO(out))` 自动检测（重定向到文件时自动关闭 ANSI 颜色）与各字段自定义 `ColorSchemaFn`；全局 `console_lock` 保证多线程控制台输出不交错。
  - `lot::File(path_or_FILE)`：以 `"a"` 追加模式打开，所有操作由 `file_mutex` 保护，析构自动 `flush()` + `close()`。
  - `lot::RotateFile(RotateFileConfig{fmt, rotate_size, rotate_time, failed_open_fn})`：支持按字节大小（默认 4MB）及时间间隔（ms）自动轮转文件名（`{0}` 时间戳，`{1}` 索引），打开失败不推进 `rotate_index`，由 `file_mutex` 保护。
  - `lot::ConsoleBuffer<T>` & `lot::SyncConsoleBuffer<T>`：分别通过 `std::promise<T>` 或互斥锁 + 版本号 + 条件变量将格式化日志输出捕获到内存字符串。
  - `LogTargetGroup<Ts...>`：组合多个 Target 统一写入与刷新。
- **过滤器 (`alib5::lof::*`)**：
  - `lof::CustomLevelBlocker(fn)`：在 `pre_filter` 阶段按自定义谓词 `bool(int level)` 提前剪枝丢弃日志。
  - `LogFilterGroup<Ts...>`：逻辑与（AND）组合多个 Filter。
- **全局快捷入口 (`log/prefab.h`) & 字符串格式化 (`compact/string_format.h`)**：
  - `alib5::alogger`（同步模式全局 `Logger`，默认挂载 `Console`）与 `alib5::aout`（关闭额外前缀的全局流式代理，如 `aout << "Hello" << fls;`）。
  - `compact::string_fmt([](auto& ctx){ ctx << ...; }, mem)`：复用完整 `alogger` 流式管线将结果渲染为 `std::pmr::string`。
  - `compact/manip_table.h`：`log_table` 支持稀疏二维单元格、颜色标签与嵌套表格直接流入 `lg << table << endlog`（如需完整 CJK/Emoji 视觉宽度与 PMR 优化独立渲染，推荐使用 [`atable.h`](../include/alib5/atable.h) 中的 `alib5::table::Table`）。

```cpp
#include <alib5/alogger.h>
using namespace alib5;

int main() {
    LoggerConfig lcfg;
    lcfg.consumer_count = 1; // 异步单消费者
    Logger logger(lcfg);

    logger.append_mod<lot::Console>("console");
    logger.append_mod<lot::RotateFile>("rot", lot::RotateFileConfig("app_{1}.log", 4 * 1024 * 1024));
    logger.append_mod<lof::CustomLevelBlocker>("lvl", [](int lv) {
        return lv >= static_cast<int>(Severity::Info);
    });

    LogFactory lg(logger, "NetSvc", static_cast<int>(Severity::Info));
    lg << LOG_COLOR1(Green) << "Listening on port " << 8080 << endlog;
    lg(Severity::Debug) << "Dropped by filter at pre_filter stage" << endlog;

    logger.flush();
    return 0;
}
```

---

## 5. 实测性能数据 (`bench5` & `bench_log`, Release `-O3 -DNDEBUG`)

### 5.1 `bench5` 日志吞吐演进 (`bench5_after` → Stage 7 `bench5_v3`)

| 测试项 | 规模 | 优化前 (`bench5_after`) | Stage 7 优化后 (`bench5_v3`) |
| :--- | :--- | :--- | :--- |
| `Logger Sync Direct (2 args)` (`consumer_count = 0`) | 250,000 | 171.52 ns | **`216.92 ns`** (`Shortest: 149.91 ns`) |
| `Logger Async 1P1C (No Filter)` | 250,000 | 2.14 μs (`Shortest: 394.66 ns`) | **`1.12 μs`** (`Shortest: 172.00 ns`) |
| `Logger Async 1P1C (With CustomLevelBlocker Pass)` | 250,000 | 2.98 μs (`Shortest: 407.25 ns`) | **`1.55 μs`** (`Shortest: 151.57 ns`) |
| `Logger Async 1P1C (With CustomLevelBlocker Drop)` | 500,000 | 64.86 ns | **`60.67 ns`** (`Shortest: 46.21 ns`) |
| `Logger Async 4P->2C (With CustomLevelBlocker)` | 400,000 | 586,188.00 logs/sec (1,705.94 ns/log) | **`715,438.80 logs/sec`** (`1,397.74 ns/log`) |

### 5.2 `bench_log` 细粒度对照 (`bench_log_v3`；`alib6` 为已冻结历史参考)

| 场景 | `alib5` Stage 5 (`bench_log_after`) | `alib5` Stage 7 (`bench_log_v3`) | 历史 `alib6` 同轮参考 |
| :--- | :--- | :--- | :--- |
| **场景 A**：纯 Raw 消息入队 (`push_message_pmr`) | 1786.44 ns (55.98 万/s) | **`1423.54 ns`** (70.25 万/s) | 1091.12 ns (91.65 万/s) |
| **场景 B**：纯定长字符串流式推送 (`lg << "Hello World" << endlog`) | 182.07 ns (549.23 万/s) | `239.22 ns` (418.03 万/s) | 212.57 ns (470.44 万/s) |
| **场景 C**：含 2 个变量格式化流式推送 | 2767.20 ns (36.14 万/s) | **`1106.18 ns`** (**90.40 万/s**, **2.50x**!) | 1338.41 ns (74.72 万/s) |
| **场景 D**：同步直写模式 (`consumer_count = 0`) | 163.95 ns (609.93 万/s) | **`191.16 ns`** (523.13 万/s) | 208.56 ns (479.49 万/s) |

> *注：Stage 7 通过 `StreamedContext::write` 按类型走 `std::to_chars`、`LogMsg` 直接移动构造、`CLOCK_REALTIME_COARSE` 以及 `write_messages` 复用锁内 `tl_targets` 消除冗余 `autoflush` 锁拷贝，使 `alib5` 场景 C 提速 **2.50x**、4P->2C 异步吞吐提升 **22%**。*
