# 核心基础库 (`alib6.core`)

> **文档导航**：[alib6 总览](./index.md) · [基准测试报告](../benchmarks.md) · [Data](./data.md) · [ECS](./ecs.md) · [Logger](./log.md)

`alib6.core` 是整个 `alib6` 体系的基石，聚合导出 **16 个细粒度模块分区**（[`include/alib6/core/core.cppm`](../../include/alib6/core/core.cppm)），将重型系统调用与解析算法实现隔离在 `modules/alib6/core/*.cpp` 中，确保修改实现时不会引发下游 `import alib6` 的级联重编译。所有动态分配结构与接口均支持注入 `memory_resource* mem = get_default_resource()`。

---

## 分区总览

| 分区名 | 接口文件 | 核心导出符号 |
| :--- | :--- | :--- |
| `:concepts` | `include/alib6/core/concepts.cppm` | `Cast<T, V>`、`CanExtendString<T>` |
| `:types` | `include/alib6/core/types.cppm` | `i8`..`i64`、`isize`、`iptr`、`u8`..`u64`、`usize`、`uptr`、`i128`/`u128`、`f16`/`bf16`/`f32`/`f64`/`f128`、`byte`、`mem_bytes` |
| `:memory` | `include/alib6/core/memory.cppm` | `memory_resource`（`std::pmr::memory_resource` 别名）、`get_default_resource()` |
| `:bstd` | `include/alib6/core/bstd.cppm` | `TransparentStringHash`、`TransparentStringEqual` |
| `:debug` | `include/alib6/core/debug.cppm` | `PanicFormat<Args...>`、`panic`、`panicf`、`vpanicf`（配合 `<alib6/debug.h>` 宏） |
| `:error` | `include/alib6/core/error.cppm` | `CodeWithLocation`、`ErrorRecord`、`Error`、`ErrorWrapper` |
| `:defer` | `include/alib6/core/defer.cppm` | `DeferManager` |
| `:str` | `include/alib6/core/str.cppm` | `str::trim*`、`str::split`、`str::to_upper/to_lower`、`str::escape/unescape`、`str::StringPool`、`ext::to_string`、`ext::to_T` |
| `:time` | `include/alib6/core/time.cppm` | `time::get_time`、`time::normalize_elapse`（`misc::normalize_elapse`）、`time::format_duration` |
| `:sys` | `include/alib6/core/sys.cppm` | `sys::enable_virtual_terminal`、`sys::ProgramMemUsage`、`sys::GlobalMemUsage`、`sys::get_cpu_brand`、`sys::get_prog_mem_usage`、`sys::get_global_mem_usage` |
| `:io` | `include/alib6/core/io.cppm` | `io::path_sep`、`io::write_all`、`io::read_all`、`io::load_entry`、`io::FileEntry`、`io::TraverseData`、`io::TraverseConfig`、`io::traverse_files` |
| `:ref` | `include/alib6/core/ref.cppm` | `IndexableContainer`、`RefWrapper`、`ref()`、`MultiRefWrapper`、`refs()` |
| `:parser` | `include/alib6/core/parser.cppm` | `Parser`、`pvalue_t`、`panalyser_t`、`pcursor_t` |
| `:router` | `include/alib6/core/router.cppm` | `RouterNode`、`rdispatcher_t`、`Router`、`rgroup_t`、`JudgeFn`、`RoamerFn` |
| `:cmd` | `include/alib6/core/cmd.cppm` | `Option`、`Toggle`、`Command`、`command_in_t`、`command_out_t` |
| `:storage` | `include/alib6/core/storage.cppm` | `MonoBitSet`（`MonoticBitSet`）、`FreelistLinearStorage<T, Internal>` |

---

## 1. 基础概念、定长类型、PMR 与透明哈希 (`:concepts`, `:types`, `:memory`, `:bstd`)

- **`:concepts`**：
  - `Cast<T, V>`：等价于 `std::convertible_to<T, V>`，替代冗余宽泛概念。
  - `CanExtendString<T>`：约束支持 `.data()`（转 `char*`）、`.resize(size_t)`、`.size()` 与 `std::ranges::contiguous_range` 的连续字节缓冲容器。
- **`:types`**：
  - 提供 `i8`/`i16`/`i32`/`i64`/`isize`/`iptr`、`u8`/`u16`/`u32`/`u64`/`usize`/`uptr`、扩展 128 位整数 `i128`/`u128`（带 `__extension__`）、C++23/26 浮点 `f16`/`bf16`/`f32`/`f64`/`f128` 及 `byte`/`mem_bytes`。
  - 默认开启编译期 `static_assert` 位宽校验（可通过定义 `ALIB6_NO_STRICT_TYPE_CHECK` 关闭）。
- **`:memory`**：
  - 定义 `using memory_resource = std::pmr::memory_resource;` 与 `[[nodiscard]] memory_resource* get_default_resource() noexcept;`。
- **`:bstd`**：
  - `TransparentStringHash` 与 `TransparentStringEqual`（声明 `using is_transparent = void;`），支持直接使用 `std::string_view` 查询 `pmr::unordered_map` / `pmr::unordered_set`，避免每次查找构造临时 `pmr::string`。

---

## 2. 错误处理与 Panic 系统 (`:error`, `:debug`, `:defer`)

### 2.1 `ErrorWrapper` 零开销注入与 `Error` 复用池 (`:error`)

- **`CodeWithLocation`**：打包 `i64 code` 与默认捕获的 `std::source_location location`。
- **`Error`**：PMR 可复用错误收集容器（`messages` 在 `clear()` 时**不缩容**，仅重置 `cursor = 0`，避免重复报错产生堆/池反复重分配）。
- **`ErrorWrapper`**：非拥有型错误接收器，置于可能失败 API 的末尾参数 `ErrorWrapper err = {}`：
  - 传入 `Error&` 时将 `ErrorRecord` 写入该收集器并复用其 PMR 内存池（禁用 `Error&&` 与 `const Error&` 构造以防悬垂）。
  - 默认构造（无接收器）时，根据 [`include/alib6/config.h`](../../include/alib6/config.h) 的编译期宏策略分发：
    - 开启异常（默认）：抛出附带错误码与 `file:line` 的 `std::runtime_error`；
    - 定义 `ALIB6_NO_EXCEPTIONS` 或 `ALIB6_ERROR_USE_PANIC`：调用 `vpanicf(...)` 输出堆栈并 `std::abort()`；
    - 定义 `ALIB6_ERROR_IGNORE`：`need_invoke_error()` 返回 `false`，由编译器折叠为零开销空操作。

```cpp
import std;
import alib6;

using namespace alib6;

void parse_port(std::string_view sv, ErrorWrapper err = {}) {
    std::from_chars_result r{};
    int port = ext::to_T<int>(sv, &r);
    if (r.ec != std::errc{} || r.ptr != sv.data() + sv.size() || port < 0 || port > 65535) {
        err.report(CodeWithLocation(400), "Port '{}' must be in [0, 65535]", sv);
    }
}

int main() {
    Error err;
    parse_port("99999", err);
    if (err.has_error()) {
        const auto& rec = err[0];
        std::println("Error [{}]: {} ({}:{})",
            rec.code, rec.message, rec.location.file_name(), rec.location.line());
        err.clear(); // 仅重置 cursor，保留已分配字符串缓冲容量
    }
}
```

### 2.2 无宏位置捕获 Panic 与调试宏 (`:debug` & `<alib6/debug.h>`)

- **`PanicFormat<Args...>`**：`consteval` 构造函数自动捕获调用点的 `std::source_location`，使 `panicf("Invalid idx: {}", idx)` **无需宏**即可打印精确的文件名、行号、函数名及经过 `ALIB6_TRACE_SKIP_PROMPT`（默认 `"include/c++"`）过滤后的 `std::stacktrace::current(2)`。
- **`<alib6/debug.h>`**：提供带条件字符串化的宏辅助：`panic_if(COND, ARG)`、`panicf_if(COND, STR, ...)`、`panic_assert(COND)`，以及在 `NDEBUG` 下编译为空的 `panic_debug`、`panic_debug_if`、`panicf_debug`、`panic_debug_assert`。

### 2.3 PMR 作用域延迟执行 (`:defer`)

- **`DeferManager`**：基于 `std::pmr::deque<std::move_only_function<void()>>` 的 LIFO 逆序析构守卫，构造可注入 `memory_resource* mem = get_default_resource()`，不可拷贝/移动。

---

## 3. 字符串、时间、系统监控与文件系统 (`:str`, `:time`, `:sys`, `:io`)

### 3.1 字符串工具与 `StringPool` (`:str`)

- **零分配视图**：`str::trim` / `str::trim_left` / `str::trim_right` 为 `constexpr` `string_view` 操作；`str::split(source, sep, mem)` 返回借用 `source` 生命周期的 `pmr::vector<std::string_view>`。
- **独立所有权输出（告别 `thread_local` UB）**：`str::to_upper`、`str::to_lower`、`str::unescape`（支持 `\n`、`\xHH`、`\uXXXX`、`\UXXXXXXXX` 与八进制转义及非法码点/代理区校验）、`str::escape(in, ensure_ascii, mem)` 与 `ext::to_string(v, mem)` 均直接返回由 `mem` 分配的 `pmr::string`。
- **`str::StringPool<StringType>`**：基于 `TransparentStringHash` 的驻留字符串常量池，`get(sv)` 返回稳定视图（在池销毁或清空前有效）。
- **`ext::to_T<T>(sv, &result, err)`**：基于 `std::from_chars` 的算术与布尔转换，无 `iresult` 时要求全串匹配，否则自动向 `ErrorWrapper` 报错。

### 3.2 时间与系统监控 (`:time`, `:sys`)

- **`:time`**：
  - `time::get_time(mem)`：格式化当前本地时间为 `"YYYY-MM-DD HH:MM:SS"`。
  - `time::normalize_elapse(double t_ms)`（同时重导出至 `misc::normalize_elapse`）：将毫秒自适应换算至 `"s"` / `"ms"` / `"us"` / `"ns"`（已处理 `0.0`、负数与 `NaN`/`Inf`）。
  - `time::format_duration(i64 total_secs, mem)`：格式化为可读时长字符串（如 `"1y 2d 3h 4m 5s"`）。
- **`:sys`**：
  - `sys::enable_virtual_terminal()`：Windows 启用 VT100 转义支持（Linux 下为 no-op）。
  - `sys::get_cpu_brand(mem)`、`sys::get_prog_mem_usage()`（返回 `ProgramMemUsage{.memory, .virt_memory}`）、`sys::get_global_mem_usage()`（读取 `/proc/meminfo`，优先采用 `MemAvailable:`，返回 `GlobalMemUsage`）。

### 3.3 文件 I/O 与惰性目录树 (`:io`)

- **`io::write_all` / `io::read_all`**：直接面向路径或 `CanExtendString` 缓冲的二进制读写；`write_all` 对 `< 512B` 路径走栈缓冲避免堆分配并检查 `ferror` 与短写。
- **`io::FileEntry`**：支持惰性目录扫描与缓存的树节点：
  - `entry[name]` 首次访问自动调用 `scan_subs()` 扫描直接子项并缓存至透明哈希表 `subs`；
  - `entry(name)` 未全量扫描时按需探测单个子路径并缓存至 `flat_subs`；
  - 支持 `entry.read(...)`、`entry.write_all(...)` 与范围 `for (auto& [name, child] : entry)`。
- **`io::traverse_files(path, cfg, mem, err)`**：广度优先遍历，使用 `symlink_status` 防止符号链接循环递归，支持 `TraverseConfig::depth`、`ignore` 过滤闭包与 `keep` 类型白名单。

---

## 4. 防悬垂透明引用系统 (`:ref`)

`alib6.core:ref` 解决容器（如 `std::vector`）在扩容重分配后原始指针/迭代器立即失效的问题。`RefWrapper<Cont>` 与 `MultiRefWrapper<Cont, N>`（约束 `N >= 1`）内部保存 `(Cont* cont, index / indices)`：

1. **100% 透明操作符穿透**：`*`、`->`、隐式转原生引用、`[]`、`()`、算术运算符（`+ - * / % & | ^ << >>`）、复合赋值（`+= -= ...`）、前置/后置 `++`/`--` 与 C++20 比较（`==`, `<=>`）**全部直接穿透至底层被引用元素**。
2. **显式索引与层级导航 API**：绝不使用 `[]` 或 `()` 移动引用本身，统一使用：
   - 单层 & 多层通用：`next_element()`、`prev_element()`、`advance(offset)`、`offset_element(offset)`、`set_index(idx)`、`get_index()`、`has_data()` / `valid()`、`ptr()`；
   - 多层专用（`MultiRefWrapper`）：`parent()`（回溯上一层，约束 `N > 1`）、`child(next_index)`（深入下一层）、`with_index(new_index)`、`set_indices(...)`、`get_indices()`。

```cpp
import std;
import alib6;

using namespace alib6;

int main() {
    std::vector<int> vec = {10, 20, 30};
    auto r = ref(vec, 1);

    // 触发底层重分配
    vec.reserve(1024);
    vec.push_back(40);

    // 透明穿透写入与算术操作
    *r = 99;
    r += 1;                        // vec[1] == 100
    r.next_element();              // 显式步进到 vec[2]
    std::println("vec[1]={}, *r={}", vec[1], *r); // vec[1]=100, *r=30

    std::vector<std::vector<int>> grid = {{1, 2}, {3, 4}};
    auto mr = refs(grid, 1, 0);    // 指向 grid[1][0]
    mr *= 10;                      // grid[1][0] == 30
    auto mr2 = mr.with_index(1);   // 指向 grid[1][1] == 4
    auto row = mr.parent();        // 回退至 grid[1]
    row.push_back(5);
    std::println("mr2={}, row.size={}", *mr2, row.size());
}
```

---

## 5. 命令行分词、前缀树路由与 CLI 引擎 (`:parser`, `:router`, `:cmd`)

### 5.1 `Parser` 词法分词与事务游标 (`:parser`)

- **`Parser`**：支持 `parse(cmd, slice_args)`（支持双引号转义与独立 shell 元字符 `| & ; ( ) < >` 分词）或 `from_args(argc, argv)`；全部 token 存储于构造注入的 PMR 资源。
- **`Parser::Analyser` & `Cursor`**：提供 `analyse()` / `analyse_pipe()`（按 `|` 拆分为多段 `Analyser`），支持事务式匹配与回滚：
  - `with_opt` / `with_opts`、`with_prefix` / `with_prefixes` 匹配选项；
  - `Cursor` 支持 `peek()`、`next()`、`next_value_bundle("=")`、`commit()`（提交并从待解析区移除已消费 token）、`sub()`、`abort()` 与 `||` 备选组合；
  - 便捷提取：`extract_flag`、`extract_an_option`、`extract_options`；提取值为 `Parser::Value`（`pvalue_t`），支持 `.as<T>(err)`、`.value_or(default)` 与 `.expect<T>()`。

### 5.2 `Router` 前缀树路由 (`:router`)

- 支持三种匹配规则（`RouterNode::MatchRule`）：`Follow`（中间路径）、`Full`（精确终段匹配）与 `Any`（`{param}` 命名通配参数捕获）。
- 使用 `add_route("/api/v1/user/{id}", rdispatcher_t(1))` 或 `Group("api")` 链式构树。
- `match(parser, judge_fn, roamer_fn)` 返回 `DispatchResult`（均基于注入的 PMR 资源），包含命中顺序的 `dispatches`、`keys`（捕获的 `{param}` 映射）、`depth_analysers`、`remains` 与 `routes`。

```cpp
import std;
import alib6;

using namespace alib6;

int main() {
    Router router;
    router.add_route("/api/v1/user/{id}", rdispatcher_t(101));

    Parser p;
    p.parse("prog api v1 user 42 --verbose");

    auto res = router.match(
        p.analyse(),
        [](pcursor_t* c) { return c->commit(); },
        [](panalyser_t*) {},
        true // remove_head: 跳过 "prog"
    );

    if (!res.dispatches.empty()) {
        std::println("Handler={}, id={}, remains={}",
            res.dispatches.back().id, res.keys.at("id"), res.remains.size());
    }
}
```

### 5.3 `Command` CLI 引擎 (`:cmd`)

`Command` 组合了 `Parser` 与 `Router`，提供开箱即用的企业级 CLI 解析能力：

- **声明式选项与开关**：`register_option(Option{...})` / `register_options({...})` 与 `register_toggle(Toggle{...})` / `register_toggles({...})`，支持规范名 `name`、短名 `short_name`、长名 `long_name` 与 `default_val`。
- **完整 UNIX/POSIX 习惯支持**：支持 `--port=8080`、`--port 8080`、`-p 8080`、短选项贴合 `-p8080`、根层（主命令）前置选项预扫描，以及 `--` 选项终止符（`--` 之后参数全部归入 `remains` 位置参数）。
- **分层作用域回溯**：路由回调签名接受 `const Command::Input&`（别名 `command_in_t`）返回 `Command::Output`（别名 `command_out_t`）；`in.get("port")` 自当前子命令层向上回溯查找，支持 `in.key("id")`、`in.arg(idx)`、`in.args()`、`in.has("debug")`。
- **内置帮助树**：`cmd.help()` 生成按字典序排序的子命令树与选项对齐帮助；`cmd.help().color()` 支持 ANSI 彩色输出，且原生适配 `std::format` 与 `alib6.log`。

```cpp
import std;
import alib6;

using namespace alib6;

int main(int argc, const char** argv) {
    Command cmd;
    cmd.register_option({
        .name = "port", .short_name = "-p", .long_name = "--port",
        .description = "Listen port", .default_val = "8080"
    });
    cmd.register_toggle({
        .name = "debug", .short_name = "-d", .long_name = "--debug",
        .description = "Enable debug mode"
    });

    cmd.add_route("service/start/{name}", [](const Command::Input& in) -> Command::Output {
        std::println("Starting {} on port {} (debug={}, extra_args={})",
            in.key("name").view(),
            in.get("port", 8080),
            in.has("debug"),
            in.args().size());
        return Command::Output::with_code(0);
    });

    // 也可通过 cmd.from_args(argc, argv) 解析进程参数
    cmd.from_str("service start auth -p9000 -d -- --raw-arg");
    std::println("{}", cmd.help().color().str());
}
```

> **GCC 16.2.1 模块稳定性注记**：[`include/alib6/core/cmd.cppm`](../../include/alib6/core/cmd.cppm) 在全局模块片段保留了 `#include <functional>` 并显式导入 `:storage`，用于规避 GCC 16.2.1 在导出 downstream `alib6.ecs.gcm` 时的 module cluster 序列化错误，请勿移除。

---

## 6. 高性能存储原语 (`:storage`)

### 6.1 `MonoBitSet`（SIMD 加速单调位图）

- 基于 `pmr::vector<u64>`（每字 64 位），支持自动按需 `ensure(bit_count)` 与 `set(pos)`、`reset(pos)`、`get(pos)`/`test(pos)`。
- **硬件指令跳步**：`count_1()`/`count_0(total_bits)` 使用 `std::popcount`；`find_next_1` / `find_next_0` / `for_each_1` / `for_each_0` 使用 `std::countr_zero` 与 `w &= w - 1`（BLSR）跳过全零/全一字。
- **256-bit SIMD 向量化**（探测 `<experimental/simd>` 启用）：`fill()`、`none()`、`bitwise_and()`、`bitwise_or()` 采用 4×64-bit 并行通道加速。
- **实测性能**：`MonoBitSet::for_each_1`（4096 bits, 1/3 dense）平均仅 **`548.20 ns`**。

### 6.2 `FreelistLinearStorage<T, Internal>`（线性槽位重用存储池）

- 底层组合 `Internal data`（默认 `pmr::vector<T>`）、`pmr::vector<usize> free_elements` 空闲栈与 `MonoBitSet available_bits`（`1` 表示空闲，`0` 表示有效占用）。
- **稳定索引与就地复用**：`remove(index)` 触发 `NeedDataCleanup<T>`（若元素实现 `d_cleanup()`）并归还空闲栈；`try_next_with_index` 优先复用空闲槽位（若实现 `CanReset<T, Args...>` 则直接调用 `ref.reset(...)`，否则异常安全重建），保证既有元素槽位索引永不漂移。
- **高密度跳过空洞遍历**：`for_each` 基于 `available_bits.for_each_0` 跳步遍历已占用槽位；1000 个 `int` 元素遍历实测平均 **`574.69 ns`**。
