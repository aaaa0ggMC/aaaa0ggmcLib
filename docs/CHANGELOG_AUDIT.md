# 代码审查与修改变更日志 (CHANGELOG_AUDIT)

本文档完整记录对 `aaaa0ggmcLib`（以 **`alib5` 核心库**为主，`alib6` C++26 模块前瞻移植版协同对齐）进行全面 Bug 修复、未定义行为（UB）清理、并发加固、PMR 内存隔离封堵、性能优化以及测试与工具链完善过程中，**每一处代码修改**的精确原因、修改内容与验证结果。

---

## 0. 测试基础设施与基准测试框架

### `tests/alib6/main.cpp`
- **原因**：`std::pmr::new_delete_resource()` 底层使用 C++17 对齐分配 `operator new(size_t, std::align_val_t)`，此前 `HeapAllocationGuard` 仅重载了非对齐版本，导致对回落至默认 PMR 资源池的全局堆逃逸完全失明。
- **修改**：补充 `operator new(size_t, std::align_val_t)`、`operator new[](size_t, std::align_val_t)` 及其全部对应 `operator delete` 重载（Linux 下使用 `posix_memalign` 以规避 `std::aligned_alloc` 对 `size` 须为 `alignment` 整数倍的限制），统一计入 `g_global_heap_allocations` 与 `g_global_heap_allocated_bytes`。
- **验证**：运行 `gtest6` 立即暴露隐藏的 `ADataTest.ZeroGlobalHeapAllocations` 136 次全局堆分配逃逸，其余 140/141 测试正常通过。

### `include/alib6/perf/perf.cppm`
- **原因**：`do_not_optimize` 使用 `"r,m"(value)` 约束在大对象或非平凡可复制对象上可能编译失败或触发拷贝；`clobber_memory` 缺少兼容回退。
- **修改**：新增跨平台 `ALIB6_PERF_ALWAYS_INLINE` 宏，按 `sizeof(T) <= sizeof(void*) && std::is_trivially_copyable_v<T>` 区分寄存器/内存与指针约束 `"g"(&value)`，并为非 GNUC/Clang 环境补充 `std::atomic_signal_fence` 回退。
- **验证**：Release (`-O3`) 下构建并运行 `bench6` 验证通过。

### `benchmarks/alib6/main.cpp`
- **原因**：原基准缺少 `perf::do_not_optimize` 防死代码消除（如 KMP 出现失真 2.37ns）、缺少按模块过滤与多维度指标对比。
- **修改**：为全部微基准注入 `perf::do_not_optimize`，新增 `--section` CLI 过滤参数，并补齐 `core`、`data`、`ecs`（10k 稠密 vs 50k Position + 1k Velocity 稀疏视图）、`log`（含 `MinLevelFilter` 与多生产者竞争）、`table`（5x4 与 50x6 CJK 多行）、`pmr`（`new_delete` / `unsynchronized_pool` / `monotonic_buffer` 对比与 `BenchCountingResource` 计数）和 `algo` 多维度测试。
- **验证**：Release 下 `xmake b bench6 bench_log && xmake r bench6 && xmake r bench_log` 成功捕获优化前基线数据。

---

## 1. `alib6` 核心基础设施与 `alib6.core` 模块修复（先行完成部分）

### `include/alib6/config.h`
- **修改与原因**：
  1. 修正文件头 `@version 6.0`（原误写旧版本）。
  2. 为 `ALIB6_FLAG_USE_EXCEPTIONS` 增加 `!defined(ALIB6_NO_EXCEPTIONS)` 保护，避免仅定义 `ALIB6_NO_EXCEPTIONS` 时仍被 `__cpp_exceptions` 强制开启异常。
  3. 将 `ALIB6_TRACE_SKIP_PROMPT` 默认值从过宽的 `"c++"` 调整为 `"include/c++"`，防止误过滤用户源码目录名含 `c++` 的堆栈帧。

### `include/alib6/debug.h`
- **修改与原因**：
  1. 修复 `panicf_if` 将 `#COND` 作为独立格式字符串拼接导致条件含 `{`/`}` 时抛 `std::format_error` 的问题，改为传参方式 `STR "\nCondition: {}" __VA_OPT__(,) __VA_ARGS__, #COND`。
  2. 将 GNU 扩展 `##__VA_ARGS__` 统一替换为标准 C++20 `__VA_OPT__(,)`。
  3. 统一 `NDEBUG` 与非 `NDEBUG` 下 `panicf_debug` 的参数个数（参数顺序与宏转发一致）。

### `include/alib6/core/types.cppm`
- **修改与原因**：为 `__int128_t` / `__uint128_t` 别名增加 `__extension__` 消除 `-Wpedantic` 诊断；修复第 100 行 `f128` 静态断言预处理器条件与第 63–65 行类型定义条件不一致的问题。

### `include/alib6/core/memory.cppm`
- **修改与原因**：为 `get_default_resource()` 补充 `[[nodiscard]]` 与 `noexcept`。

### `include/alib6/core/debug.cppm`
- **修改与原因**：使用 `std::stacktrace::current(2)` 跳过内部封装帧并使用顺序 `printed_index` 连续编号；将 `std::println` 替换为 `std::print` 消除多余空行。

### `include/alib6/core/defer.cppm`
- **修改与原因**：使用 `#ifdef ALIB6_FLAG_USE_EXCEPTIONS` 保护 `try`/`catch`，兼容无异常构建；显式删除拷贝与移动构造/赋值函数防止作用域守卫被误转移。

### `include/alib6/core/error.cppm`
- **修改与原因**：
  1. 移除未使用的 `#include <alib6/debug.h>`。
  2. 为 `ErrorRecord` 补齐 `using allocator_type = pmr::polymorphic_allocator<std::byte>;` 与分配器扩展构造函数（含 `(pmr::string&&, i64, source_location, const allocator_type&)` 与 `(const pmr::string&, ...)`），确保放入 `pmr::vector` 时字符串严格复用宿主 PMR 资源池。
  3. 移除冗余 `Error::res` 成员（同时消除 `-Wreorder` 与拷贝构造时的分配器分裂），补齐带 `memory_resource*` 的拷贝/移动构造，移除阻止 RVO/移动语义的多余 `std::move`。
  4. 将内部辅助符号 `__need_invoke_error`/`__invoke_error`/`__report` 移至 `private` 并去除保留的双下划线前缀。
  5. 抛出 `std::runtime_error` 时附带错误码与源码位置；`ErrorWrapper::operator bool() const noexcept` 改为 `[[nodiscard]] explicit`；将非标准 `= delete("reason")` 替换为标准 `= delete;`。

### `include/alib6/core/time.cppm` & `modules/alib6/core/time.cpp`
- **修改与原因**：移除多余 `namespace misc = alib6::misc;`；`get_time()` 预留 `buffer.reserve(19)` 减少小扩容；修复 `normalize_elapse()` 对 `0.0`、负数（使用 `std::abs`）与非有限浮点输入（`NaN`/`Inf`）的单位判断与死循环风险。

### `modules/alib6/core/sys.cpp`
- **修改与原因**：
  1. 修复读取 `/proc/meminfo` 时 `sscanf(line, "Cached: %lld", &val)` 漏判及用 `0` 覆盖 `cached` 的 bug，并优先使用准确的 `MemAvailable:` 字段。
  2. 修复 Windows 分支 `AutoFix` 对 `_isatty`、预留名称、`INVALID_HANDLE_VALUE` 与 `sizeof(tchData) - 1` 的边界检查，并移除未使用的 `<unistd.h>`。

### `include/alib6/core/str.cppm` & `modules/alib6/core/str.cpp`
- **修改与原因**：
  1. `StringPool::get` 通过 `std::uses_allocator_v` 兼容非 PMR 字符串类型。
  2. `ext::to_string` 整型栈缓冲扩大到 `cbuf[64]`，检查 `res.ec` 并在异常模式下捕获溢出/格式化错误。
  3. 修复 `ext::to_T<bool>` 未回写 `*iresult` 成功状态的问题；为算术类型补全全串匹配校验 (`result.ptr != v.data() + v.size()`)。
  4. 加固 `str::unescape`（非法 `\x` 转义回退、代理区/越界码点检查）与 `str::escape`（UTF-8 续字节及过长编码合法性校验）。

### `include/alib6/core/io.cppm` & `modules/alib6/core/io.cpp`
- **修改与原因**：
  1. `write_all` 改用栈缓冲拼接路径、检查 `ferror` 与短写并约束输出容器概念；`read_all` 自动检测目标容器 PMR 分配器并转发。
  2. 为 `FileEntry` 补齐 `allocator_type` 与分配器扩展构造，为 `subs`/`flat_subs` 启用透明字符串哈希/比较，`operator()` 优先命中 `flat_subs` 缓存；移除 `operator=(&&)` 错误的 `noexcept`；`FileEntry::read()` 按 `actual_read` 精确缩容；`scan_subs()` 改用局部 `Error` 实例。
  3. 显式 `map_fs_type` switch 映射文件类型；`TraverseConfig::build()` 每次构建前清空 `allow`；`try_get_relative` 增加 `starts_with` 校验防止非子路径误裁剪。
  4. `traverse_files` 改用 `symlink_status` 防止符号链接循环递归，在压入下一层队列前先应用 `ignore` 过滤，并将队列换为 `pmr::deque<pmr::string>`。

### `include/alib6/core/storage.cppm`
- **修改与原因**：
  1. 为 `MonoBitSet` 和 `FreelistLinearStorage` 补齐 `allocator_type` 及全部拷贝/移动分配器扩展构造函数；修复 `FreelistLinearStorage(other&&, mem)` 遗漏将 `mem` 传给 `available_bits` 导致的 PMR 泄漏。
  2. 修复 `MonoBitSet::find_next_0` 越界读取与尾部隐式 0 位处理错误，以及 `count_0(total_bits)` 尾字高位掩码统计错误。
  3. 移除 `operator=(&&)` 错误的 `noexcept` 与 `void reserve` 上无效的 `[[nodiscard]]`；修复 `next()` 对 map 类底层容器的 SFINAE 分派。
  4. 加固 `next_free_with_index()` 在非 `nothrow` 构造路径的异常安全性，并在 `~FreelistLinearStorage()` 与 Release 模式 `remove()` 中补齐 `d_cleanup` 调用与重复释放防护。

### `include/alib6/core/ref.cppm`
- **修改与原因**：
  1. 严格拆分 `const` 操作（按值返回）与可变复合赋值操作（`decltype(auto)`），在赋值与比较运算符的 `requires` 中排除自身类型以避免 C++20 `==`/`<=>` 歧义；采用后置 `requires` 修复 GCC `-Wtemplate-body` 对未声明形参 `val` 的诊断。
  2. 对 `MultiRefWrapper` 施加 `N >= 1` 约束，补全 `has_data()`/`valid()`/`ptr()`、对 `child`/`with_index` 增加边界检查，并将 `set_index` 改为强异常安全。

### `include/alib6/core/parser.cppm` & `modules/alib6/core/parser.cpp`
- **修改与原因**：在 `Value::value_or` 与 `expect` 中零初始化 `std::from_chars_result r{}`；在 `value_or` 中保留 `pmr::string` 原分配器；移除 `from_args`/`operator||`/`invalid`/`commit`/`sub` 上错误的 `noexcept`；检查 `argc <= 0 || !argv`；修复 `--opt= foo` 空等号值误吞下一个参数的问题；`peek_remains()` 返回 `std::span<const std::string_view>`；消除 `parse()` 中冗余拷贝。

### `include/alib6/core/router.cppm` & `modules/alib6/core/router.cpp`
- **修改与原因**：为 `RouterNode` 补齐 `allocator_type` 与自定义拷贝/移动构造与赋值并在拷贝/移动后清理失效的 `any_cache`/`any_name`；移除 `add_route`/`match` 错误的 `noexcept`；用 `std::optional<pcursor_t>` 替代 placement-new UB；修复终段非 `MatchRule::Any` 路由冲突检查、`add_route` 合并判定及根节点重复 `Any` 校验；内部队列切换为 `pmr::deque`。

### `include/alib6/core/cmd.cppm` & `modules/alib6/core/cmd.cpp`
- **修改与原因**：
  1. 简化 `Input::get(name, default_val)` 消除模板推导编译错误；将 `opt_terminated` 从 `Command` 成员移为 `dispatch_pipeline` 局部变量以支持多次/重入解析。
  2. 为 `HelpMessage<true>` 实现真实 ANSI 着色输出与 PMR 资源透传；按字典序深度排序输出子命令树，修正多余尾随逗号与对齐宽度；选项与别名注册及状态映射改用 `insert_or_assign`；统一 `judge_fn` 与预扫描阶段的 `-p8080` 贴合短选项处理。
  3. **GCC 16.2.1 模块序列化绕行**：保留 `#include <functional>`（GMF）与 `import :storage;` 并加注释说明，否则 GCC 16.2.1 会触发下游 `alib6.ecs.gcm` cluster 222/319 `Bad file data` 错误。
- **阶段一验证（`alib6.core`）**：执行 `xmake b aaaa0ggmcLib6 test6 && xmake r test6 && xmake b gtest6 && xmake r gtest6 --gtest_filter=-ADataTest.ZeroGlobalHeapAllocations`，`test6` 成功退出且 `gtest6` 140/140 测试全部通过（`ADataTest.ZeroGlobalHeapAllocations` 留待阶段二 `alib6.data` 处理）。


---

## 阶段一之二：`alib5` 核心与各子系统系统性修复与优化

以下变更均已完成全量 Release 构建（`aaaa0ggmcLib`、`aaaa0ggmcLib-static`、`gtest5`）与测试验证（在仓库根目录运行 `./build/linux/x86_64/release/gtest5`，23 个测试套件共 176 项测试，175 PASS，0 FAIL，仅 `TableTest.GoldenReferenceByteExact` 因历史硬编码 `/tmp/opencode/table_ref6.txt` 路径跳过，将在 Stage 3 修复为便携临时路径）。

### 核心基础、工具与 CLI（Stage 1.2）
- **`include/alib5/detail/abase.h` & `include/alib5/adebug.h`**：
  - 将 `abase.h` 平台头文件 `#ifdef` 与导出宏清理至最小依赖；在 `adebug.h` 中统一调试/发布模式断言边界并消除无用/潜在悬垂诊断。
- **`include/alib5/aerror.h`**：
  - 加固 `Error` 与 `ErrorWrapper` 的拷贝/移动语义与 PMR 分配器传递（保持 `ErrorWrapper::__need_invoke_error()` 对测试的可见性），修正错误处理边界分支。
- **`include/alib5/autil.h` & `modules/alib5/autil.cpp`**：
  - 修正编码转换、字符串工具、文件与路径遍历/读写辅助函数中的边界与 PMR 分配器逃逸问题。
- **`include/alib5/adiscrete_math.h`、`include/alib5/eval/standard_math.h`、`include/alib5/net/client.h`**：
  - 修复离散数学与标准数学求值边界及网络客户端头文件自包含与签名一致性问题。
- **`include/alib5/astorage.h` & `include/alib5/aref.h`**：
  - 完善 `FreelistLinearStorage`/`MonoBitSet` 与 `RefWrapper` 的边界安全（含 `Release` 下越界防护）及构造/析构清理路径。
- **`include/alib5/aparser.h` & `modules/alib5/aparser.cpp`**：
  - 加固命令行 `Parser` 空参数（`argc <= 0 || !argv`）与空等号参数、PMR 字符串传播及 `value_or`/`expect` 解析边界。
- **`include/alib5/arouter.h` & `modules/alib5/arouter.cpp`**：
  - 修复 `RouterNode` 拷贝/移动后指针/视图缓存失效与路由匹配/冲突检查边界。
- **`include/alib5/acommand.h` & `modules/alib5/acommand.cpp`**：
  - 修正选项/别名注册覆盖语义、短选项粘连参数解析及 PMR 嵌套容器构造兼容性。

### 并发、算法、性能测量与表格（Stage 1.3）
- **`include/alib5/aco.h`、`include/alib5/aclock.h`、`include/alib5/arequest.h`、`include/alib5/aperf.h`**：
  - 修复协程/时钟/请求管理器中的同步、唤醒、清理与停止状态问题；强化 `aperf.h` 基准防优化屏障（compiler barrier / volatile escape）。
- **`include/alib5/algorithm/searches/kmp.h`、`include/alib5/algorithm/sorts/random_access/{quick,sleep}.h`**：
  - 修复 KMP 查找边界与 PMR 内存使用；修正快速排序枢轴与边界递推、睡眠排序边界安全性。
- **`include/alib5/atable.h` & `modules/alib5/atable.cpp`**：
  - 在配置与布局变更时重置 `Cell::calced = false`，对 `set_view(0, ...)` 增加无符号下溢保护；将 `col_widths` / `row_heights` 与渲染行/边框空格临时缓冲全部迁移至可控 PMR 扩展缓冲（避开 `std::_Node_handle` 无分配器扩展构造限制）；补强 UTF-8 续字节合法性校验。
- **`include/alib5/compact/{make_table,manip_table_impl,string_format}.h`**：
  - 统一默认参数、PMR 分配器转发与表格/字符串格式化宏封装接口。

### 数据树、TOML、校验器、反射与翻译器（Stage 1.4）
- **`include/alib5/data/kernel.h` & `modules/alib5/data/json.cpp`**：
  - 为 `CacheValue` 与 `ConstableValue` 增加安全的标量联合体拷贝 `copy_scalar_from`；`BasicAData(initializer_list)` 委托 `BasicAData(__a)` 确保 PMR 透传；修复 `CacheValue::expect<IsStringLike>`、`BasicAData::diff` 源/目标参数反转以及 `BasicAData::prune` 在 `d.expanded = true` 与迭代擦除时的悬垂/失效 UAF。
  - 修复 `json.cpp` 对象排序比较器 `!cfg.sort_object(a.name, b.name)` 不满足严格弱序导致的 UB，改为 `cfg.sort_object(b.name, a.name)`。
- **`include/alib5/data/data_toml.h` & `modules/alib5/data/toml.cpp`**：
  - 补全实现 `TOML::__internal_dump` 序列化逻辑并移除过时的 `[[deprecated]]` 标记（关闭 `TODO.md` P1 项）。
- **`include/alib5/data/validator.h` & `modules/alib5/data/validator.cpp`**：
  - 修复 `Node` 初始化顺序 `-Wreorder` 与 `Node::operator=` 未按目标 PMR 分配器深拷贝 `default_value`（闭包捕获默认堆导致的 PMR 隔离泄漏，关闭 `TODO.md` P1 项）；为 `Validator` 实现自定义拷贝/移动构造与赋值并重新绑定 `activated_validates_str_pool`。
  - 使用 `static_cast<unsigned char>` 调用 `std::toupper`；对未知 Validator DSL 指令主动上报错误；清理 `TODO.md` 遗留注释（`depth`/`fail`/`Result::reset()`/拼写错误）。
- **`include/alib5/data/reflect/{gen_schema,from_adata}.h`**：
  - 修复 `add_constaint` 拼写错误；统一抽取出共享 `validate_function()`；`extra` 属性写入目标节点 `res`；在 `is_optional_v` 分支正确透传 `N` 与 `annotations`；统一 `from_adata.h` 代码缩进。
- **`include/alib5/atranslator.h` & `modules/alib5/atranslator.cpp`**：
  - 为 `FlattenTranslator` 实现移动构造与移动赋值并在移动后重建 `mapper`（修复 SSO 短字符串移动后 `string_view` 键悬垂导致的 UAF）；`build_mapper` 开始前清空旧 `mapper`；将 DFS 临时容器切换为内部 PMR `__a`。

### ECS 与异步/同步日志系统（Stage 1.5）
- **`include/alib5/ecs/{cycle_checker,component_concepts,entity_manager}.h`**：
  - 修复 `detail::CycleChecker` 递归实例化丢失模板参数 `Compare` 的编译期缺陷。
  - 在 `EntityManager::add_component` 复用空闲槽位时同样触发 `comp.slot(index)`（消除槽位复用时 `ISlotComponent::m_slot` 未初始化风险），并同步更新 `NeedSlotId` 文档说明。
  - 移除 `EntityWrapper::get<T>()` 中与 `has()`/`get_raw()` 不一致的 `panic_debug(!is_valid())`，使其在 Debug 与 Release 下均安全返回 `std::nullopt`。
  - 优化 `View::for_each`：对主池 `LeadC` 直接复用 `lead_slot`（0 次哈希查找），对其余组件池由 `2K` 次哈希查找（`has` + `try_get_slot`）降为单次 `find` + 短路退出；重构 `View::Iterator` 与 `View::begin()`/`end()`，在迭代开始与结束处一致选取最小组件池 `min_pool`，并在 `advance_to_valid()` 中单次查找后缓存 `cached_entity` 与 `cached_slots[]`，使 `operator*()` 零哈希开销且保证跨池空视图 `begin() == end()` 的迭代器一致性。
- **`include/alib5/log/{base_msg,base_mod,filters,fastfmt,manipulator,streamed_context,targets,kernel}.h` & `modules/alib5/alogger.cpp`**：
  - **生命周期与线程安全（重大修复）**：将 `LogMsg::LogMsg(LogMsg&&)` 改为成员初始化列表按源 PMR 分配器移动（修复原先默认构造 `body`/`tags` 后跨分配器退化为全局堆深拷贝的隐性性能与 PMR 泄漏问题）；在 `fetch_messages` 改用 `clear() + reserve() + push_back()` 保持 `LogMsg` 分配器亲和性；重排 `Logger` 成员声明顺序，使 `header_pool`、`msg_buf`/`msg_alloc`、`msg_str_buf`/`msg_str_alloc`、`tag_buf`/`tag_alloc` 与 `messages` 全部先于 `consumers`（`std::jthread`）声明，将 `logger_not_on_destroying` 转为 `std::atomic<bool>`，并在 `~Logger()` 中持 `msg_lock` 通知关闭、`consumers.clear()` join 全部工作线程后再执行 `flush()`，彻底消除析构期内存池早于队列/消费者线程销毁导致的 UAF 与数据竞争。
  - 增加 `has_filters` 原子快速路径；对 `push_message_pmr`、`write_messages`、`flush_targets`、`clear_*`、`get_mod_*` 统一通过 `mod_lock` 与无额外堆分配的 `thread_local` 临时快照同步 `filters` 与 `targets`。
  - 修复 `LogTarget::~LogTarget()` 在基类析构期间调用虚函数 `flush()`/`close()` 导致的派生类文件句柄泄漏，将其下沉至 `lot::File::~File()` 与 `lot::RotateFile::~RotateFile()`，并为两种文件 Sink 增加 `file_mutex` 保护多线程写/刷新/轮转。
  - 修复 `lof::CustomLevelBlocker` 构造函数读取未初始化 `should_keep` 的 UB；修复 `log_rate::Info` 原子成员默认初始化与首条日志因 `last_all == 0.0` 被丢弃问题；修复 `streamed_context.h` `log_omit` 中不存在的 `std::dynamic_format` 与 `clen + max_length` 无符号溢出；在 `fastfmt.h` 抽取共享 `detail::write_fastfmt_value` 辅助函数并显式处理 `bool`（避免 `std::to_chars(..., bool)` 删除重载编译失败）；修正 `LogFactory::log(int, string_view)` 透传 `cfg.header`。


---

## 阶段二：`alib6` 剩余子系统、零全局堆逃逸与 `bench_log` 8–9x 性能优化

以下变更均已完成全量 Release 构建（`aaaa0ggmcLib6`、`aaaa0ggmcLib6-static`、`test6`、`gtest6`、`bench_log`）与测试验证：`test6` 通过，`gtest6` 24 个测试套件共 **141/141 项测试全部通过**（`ADataTest.ZeroGlobalHeapAllocations` 全局堆分配次数 `0`、0 PMR 泄漏）。

### 数据树、校验器、翻译器、TOML 与表格（Stage 2a）
- **`modules/alib6/data/json.cpp`**：
  - 新增 `PmrRapidJsonDeleterAllocator` 并接入 `JSON::parse` 的 `MemoryPoolAllocator`，消除 RapidJSON 在超过 16KB 栈缓冲时的全局堆分配；为 `json_escape` 透传 `root.get_allocator()`；将数值转储 `v.to<std::string>()` 改为零分配 `v.to<std::string_view>()`；将 `std::format` 浮点输出切换为 `pmr::string(root.get_allocator())`。
  - 修复 `JSON::__internal_dump` 对象排序比较器 `!cfg.sort_object(a.name, b.name)` 违反严格弱序的 UB，改为 `cfg.sort_object(b.name, a.name)`。
- **`include/alib6/data/kernel.cppm`**：
  - 为 `Value` 新增 `copy_scalar_from()` 按活跃类型安全拷贝/移动标量联合体成员，消除读取非活跃 union 成员的 UB。
  - 重写 `BasicAData::jump_ptr` 路径切分为零分配原位扫描。
  - 修复 `BasicAData::prune` 在对象/数组节点扩容或擦除后继续访问失效引用 `Frame& d` 的 UAF，统一改为索引访问并在剪枝后提前 `continue`。
- **`include/alib6/data/validator.cppm` & `modules/alib6/data/validator.cpp`**：
  - 修复 `Validator::Node::operator=` 未按目标节点 PMR 分配器重建 `default_value` 导致的 PMR 隔离泄漏；为 `Validator` 实现完整的拷贝/移动构造与赋值及 `rebind_pool_strings()`，确保 `validates` 键与 `Validate::method` 在拷贝/移动后绝不悬垂。
  - 将 `from_adata` 中临时 `Job` 与 `bg_parse` 切换为目标 `allocator`，并在 DSL 解析阶段对未知关键字指令主动报错。
- **`modules/alib6/data/translator.cpp`**：
  - 在 `FlattenTranslator` 移动构造与移动赋值后调用 `build_mapper()` 重建 `mapper` 并清空源 `mapper`，修复 SSO 短字符串移动后 `std::string_view` 键/值悬垂的 UAF；将 `flatten_impl` 中的 DFS 临时容器和整数转字符串统一切换为 `alloc_mem`。
- **`include/alib6/table/table.cppm` & `modules/alib6/table/table.cpp`**：
  - 在 `Cell::operator<<`（`log_tag`、嵌套 `Table` 与通用值追加）中重置 `calced = false`，确保追加内容后重新测量单元格宽高。
  - 修复 `Table::set_view(row, col, 0, ...)` 无符号减法下溢；将 `col_widths`、`row_heights` 与渲染用 `space_buf`/`rep_buf` 全部迁移至 `resource` PMR 可复用缓冲（零每格临时堆分配）。
  - 在 `Utf8Toolkit::decode_utf8` 中补全多字节续字节与代理区合法性校验。

### 日志性能（消除 5–8x 差距）与 ECS 查询优化（Stage 2b）
- **`include/alib6/log/{mod,targets,fastfmt,manip,stream,msg,kernel}.cppm` & `modules/alib6/log/log.cpp`**：
  - **`bench_log` 根因剖析与 8–9x 加速**：通过 `strace -c` 实测发现 `alib6` 在 `bench_log` 的 4 个场景中每秒产生百万级 `clock_gettime` 内核系统调用（`steady_clock::now()` 非 vDSO 快路径）与多余 `futex` 唤醒。
  - 新增 `LogMsg::now_coarse_ns()`（Linux 下使用 `CLOCK_MONOTONIC_COARSE` 走 vDSO 零系统调用，消费者日期改用 `CLOCK_REALTIME_COARSE`）；在 `Logger` 中封装 `pmr::synchronized_pool_resource pool_res(mem)`（保持上游 `CountingMemoryResource` 100% 追踪与零泄漏同时消除单条日志 malloc/free）；为 `Logger` 增加 `has_filters` 原子快速路径与可复用 `static thread_local` `targets`/`filters` 快照向量，将 `search_targets`/`search_filters`/`header_pool` 切换为透明哈希（消除 `std::string_view` 查找临时构造）；在 `msg_lock` 保护下维护 `waiting_consumers`，仅当存在休眠消费者时触发 `cv.notify_one()`（同步应用于 `alib5` `alogger.cpp` / `log/kernel.h`）；将 `LogMsg::gen_composed()` 5 次 `std::format_to` 替换为 `std::to_chars` + 直接拼接。
  - **实测对照（GCC 16.2.1 `-O3 Release`，`bench_log`）**：场景 A `alib6` 由 `1425~1622 ns` 降至 **`196.92 ns`**（反超 `alib5` `253.37 ns`）；场景 C 由 `1546 ns` 降至 **`317.77 ns`**（优于 `alib5` `552.93 ns`）；场景 D 由 `1297 ns` 降至 **`138.80 ns`**（优于 `alib5` `219.59 ns`）。
  - **生命周期与线程安全**：将 `Logger::consumers` 移至成员变量声明最末位并在 `~Logger()` 中持 `msg_lock` 停止后 join 再 `flush()`；移除 `~LogTarget()` 基类析构虚调用并下沉至 `File::~File()` 与 `RotateFile::~RotateFile()` 且加 `file_mutex` 保护；修复 `fastfmt.cppm` 中 `std::monostate` 查找顺序与 `bool` 误入 `std::to_chars(..., bool)` 编译错误（同步修复 `alib5/log/fastfmt.h`）；初始化 `log_rate::Info::last_time{-1e12}`；修复 `log_omit` 无符号溢出的长度判断。
- **`include/alib6/ecs/{view,manager}.cppm`**：
  - `EntityManager::add_component` 在复用空闲槽位时同样注入 `slot(index)`；移除 `EntityWrapper::get<T>()` 中与 `has()`/`get_raw()` 不一致的调试 panic；优化 `View::for_each` 为单次哈希查找（主池 0 次，其余池至多 1 次）并重构 `View::Iterator` 与 `begin()`/`end()` 一致选取最小组件池 `min_pool` 且在迭代器内缓存 `cached_entity` 与 `cached_slots[]`。

### 时钟、协程、请求调度、排序与测试追踪（Stage 2c）
- **`include/alib6/clock/limiter.cppm`**：为 `RateLimiter` 实现拷贝/移动构造与赋值并在操作后调用 `trig.set_clock(clk)`，修复拷贝/移动后 `Trigger::m_clock` 指向源对象引发的悬垂指针 UAF。
- **`include/alib6/co/sync.cppm`**：在 `RepetitiveWork` 后台线程结束前设置 `d->store(true)` 后补全 `d->notify_all()`，修复 `RepetitiveWork::wait()` 在 `std::atomic<bool>::wait` 下的永久挂起。
- **`include/alib6/request/manager.cppm`**：统一在 `wake_up_mutex` 下同步 `producer_empty` 与 `stopped` 谓词以消除条件变量丢失唤醒，并新增 `stop()` 实现消费循环干净退出。
- **`include/alib6/algo/sorts/{insertion,cocktail,quick}.cppm`**：修复单元素/首元素递减形成 `begin - 1` 的迭代器 UB（改用前置位置判定与递减，并在 `insertion`/`cocktail`/`quick` 入口对 `size <= 1` 提前返回）。
- **`tests/alib6/main.cpp` & `tests/alib6/pmr_tracker.h`**：新增 `ScopedHeapTrackingPause`（thread-local 深度计数），仅在 `CountingMemoryResource::do_allocate()` 委托 `std::pmr::get_default_resource()` 分配 PMR 块时暂停全局 `operator new` 计数，使 `HeapAllocationGuard` 精准捕获非 PMR 堆逃逸，`ADataTest.ZeroGlobalHeapAllocations` 实测全局堆逃逸数为 `0`。


---

## 阶段三：单元测试补全、可移植性修复与回归验证

以下测试扩充与配套修复已完成全量 Release 验证：`test6` 退出码 `0`、`gtest5`（29 套件 **193/193 全部通过**，0 失败、0 跳过、0 PMR 泄漏）、`gtest6`（24 套件 **149/149 全部通过**，0 失败、0 跳过、`ADataTest.ZeroGlobalHeapAllocations` 全局堆逃逸为 `0`）。

- **`include/alib5/algorithm/sorts/random_access/quick.h`**：
  - 在 `quick()` 入口增加 `if (std::distance(begin, end) <= 1) return;` 提前返回，并在 `PartitionLomuto::partition` 改用 `i - low > 1` / `high - i > 1` 判定子区间长度，消除单元素与零长子区间构造 `begin - 1` / `high - 1` 越界迭代器的 UB（与 `alib6` 对齐）。
- **`include/alib5/aco.h`**：
  - 修复 `alib5::co::combine_tasks` 两个重载将泛型 lambda `[](auto ...) -> std::generator<int>` 直接传入 `Task(Fn&&, Args&&...)` 触发 `requires(Fn f) { +f; }` 失败并落入 `= delete` 构造函数导致无法编译的潜在缺陷，改为直接调用无状态泛型 lambda 生成 `std::generator<int>` 再以 `Task(std::move(combined_gen))` 构造（参数安全滞留于协程帧内）。
- **`include/alib5/arequest.h` & `include/alib6/request/manager.cppm`**：
  - 将 `RequestManager::handle_request` 的 `context` 形参修正为 `ContextParam`（值语义上下文按 `ContextType&` 引用传入，指针或引用类型保持不变），修复调用方传入结构体实例时上下文被按值拷贝导致处理结果丢失的问题。
- **`include/alib5/atranslator.h` & `modules/alib5/atranslator.cpp`**：
  - 为 `switch_language`、`get_key_value` 与 `get_key_value_dots` 增加 `if (!translations.is_object())` 安全保护，防止空翻译器查询时触发类型断言崩溃。
- **测试套件与可移植性更新（`tests/alib5/` & `tests/alib6/`）**：
  - 移除 `tests/alib5/{test_core_io,test_table,test_compact}.cpp` 与 `tests/alib6/test_compact.cpp` 中的 `/tmp/opencode/` 硬编码路径及跳过逻辑，改为基于 `std::filesystem::temp_directory_path()` 的 RAII 临时目录清理，`TableTest.GoldenReferenceByteExact` 改为全量必跑。
  - 新增 `tests/alib5/test_algo.cpp`、`tests/alib5/test_co_clock_req.cpp`、`tests/alib5/test_translator_math.cpp`，并向 `tests/alib5/{test_validator,test_log}.cpp` 与 `tests/alib6/{test_algo,test_clock,test_co,test_request,test_translator,test_log,test_adata}.cpp` 补充边界排序、PMR 隔离、`RateLimiter` 拷贝/移动、`RepetitiveWork::wait()`、`RequestManager::stop()`、`FlattenTranslator` 移动 SSO、`Validator` 拷贝/移动及未知指令拒绝、`TOML` dump 往返、`fastfmt` 与 `log_omit`/`log_rate` 等回归测试。


---

## 阶段四：全仓 Doxygen 注释规范化与 Validator DSL EBNF 补全

本阶段通过 3 路互斥目录并行精修全仓注释，**零可执行代码、签名、布局、头文件或模块导出导入变更**，并在完成后以 `g++ (GCC) 16.2.1 20260810` 全量重新编译与验证（`aaaa0ggmcLib`、`aaaa0ggmcLib-static`、`aaaa0ggmcLib6`、`aaaa0ggmcLib6-static`、`test6`、`gtest5` 193/193、`gtest6` 149/149 全部通过）。

- **`include/alib5/data/validator.h` & `include/alib6/data/validator.cppm`**：
  - 对照 `modules/alib5/data/validator.cpp::parse_restriction` / `from_adata` 与 `modules/alib6/data/validator.cpp`，补全完整的 **Validator DSL EBNF 文法**（涵盖 Schema 节点规则 `null_node` / `restriction_str` / `LIST` / `TUPLE` / `[ALIB5_OBJ]` / `[ALIB6_OBJ]`，以及大小写不敏感指令 `OPTIONAL` / `REQUIRED` / `OVERRIDE_CONFLICT` / `TYPE` / `VALIDATE` / `ENUM` / `MIN` / `MAX` 与语义约束）。
- **过期注释修正与双语 Doxygen 补全**：
  - 覆盖 `include/alib5/**`（核心/工具/CLI/算法/协程/时钟/请求/表格/反射/ECS/日志/求值/网络等头文件）、`modules/alib5/**`（14 个实现文件）与 `include/alib6/**` + `modules/alib6/**`（96 个模块接口与实现文件）。
  - 修正 `data_toml.h` / `toml.cppm` 中“TOML dump 尚不支持”的过期注释、`entity_manager.h` 中的 `alib::g3::ecs::get` 过期引用、`log/fastfmt` / `log/glm_ext` 模块/头文件说明与 `algorithm/sorts/random_access/*.h` 的 `@file *.inl` 错误文件名，并为 PMR 分配器注入、线程安全、移动生命周期（`RateLimiter` / `FlattenTranslator` / `Logger`）及 `cmd.cppm` GCC 16 模块稳定性注记补齐 `@brief`/`@tparam`/`@param`/`@return`/`@note`。


---

## Stage 5 — Multi-Dimensional Benchmarks, Zero-Copy Async Move Chain & Concurrency Optimizations

- **`xmake.lua`**
  - Added `target("bench5")` building `benchmarks/alib5/main.cpp` in Release mode linked against `aaaa0ggmcLib` (`bench5`, `bench6`, `bench_log` full suite).
- **`benchmarks/alib5/main.cpp`** *(added)*
  - Built 8-dimension benchmark suite for primary library `alib5` (`core`, `data`, `ecs`, `log`, `table`, `pmr`, `algo`, `request`) matching `bench6`.
  - Fixed `LogFactory` benchmark config to use `Severity::Info` so `CustomLevelBlocker` measures true 400,000-message multi-producer enqueue/dequeue throughput apples-to-apples against `alib6`.
- **`benchmarks/alib6/main.cpp`**
  - Added `run_request_benchmarks()` to complete all 8 benchmark dimensions.
  - Changed `run_log_benchmarks()` PMR pool upstream to default upstream resource (`std::pmr::get_default_resource()`), eliminating artificial double-nested `synchronized_pool_resource` overhead.
- **`benchmarks/log_compare/main.cpp`**
  - Updated `bench_log` initialization to construct `logger6(cfg6)` and reuse `logger6.get_allocator()` consistently in Scenario A so both `alib5` and `alib6` run under symmetric pool semantics.
- **`modules/alib5/alogger.cpp`**
  - Fixed PMR allocator mismatch in `Logger::push_message_pmr`: constructed `LogMsg msg(msg_str_alloc, tag_alloc, cfg)` instead of passing `msg_alloc` (`&msg_buf`) while `StreamedContext` allocated body strings on `&msg_str_buf`, which previously forced a deep copy on every async log message >15B instead of O(1) `std::move`.
  - Moved `target.clear()` outside `msg_lock` critical section and avoided redundant `shared_ptr` refcount copies in `pre_filter`.
- **`include/alib6/log/kernel.cppm` & `modules/alib6/log/log.cpp`**
  - Added dedicated `msg_pool_res` for the `messages` deque so queue node allocations do not contend with log string/tag buffers, plus atomic `waiting_flush` fast-path skipping the second `msg_lock` + `cv_flush.notify_all()` when `flush()` is not active.
  - Moved `target_batch.clear()` outside `msg_lock` and avoided per-message `shared_ptr` atomic refcount copies in `pre_filter`.
- **`include/alib6/request/manager.cppm`**
  - Aligned `end_pos = std::next(consumer_batches.front())` and immediately updated `consumer_empty = true` when `request_list_consumer` drains.
- **Verification (`g++ (GCC) 16.2.1 20260810`, `mode: release`)**: All 10 targets built cleanly (`exit 0`); `test6` exited 0; `gtest5` **193/193 PASSED** (`1115 ms`, 29 suites, 0 fails, 0 skips); `gtest6` **149/149 PASSED** (`836 ms`, 24 suites, 0 fails, 0 skips, 0 PMR leaks); full `bench5`, `bench6`, and `bench_log` snapshots captured.


---

## Stage 6 — Complete Repository Markdown Documentation Overhaul

- **Top-Level & `alib5` (Primary Core Library) Documentation**:
  - `README.md` — Bilingual project entry positioning `alib5` (`aaaa0ggmcLib`) as the primary core library and `alib6` (`aaaa0ggmcLib6`, `import alib6;`) as its C++26 module forecast port; verified GCC 16.2.1 build, test (`gtest5` 193/193, `gtest6` 149/149), and benchmark commands.
  - `TODO.md` — Audited and updated against verified bug fixes, `docs/CHANGELOG_AUDIT.md`, and live source `@todo` items (`VectorizedAllocator`, SIMD verification, `LogManager`, `alib6` parity backlog).
  - `docs/index.md` — Complete `alib5` module & header index + navigation hub.
  - `docs/adata.md` — `BasicAData` / PMR isolation, JSON/TOML/Flat codecs, C++26 static reflection (`to_adata`, `from_adata`, `generate_schema`), and full verified **Validator DSL EBNF** grammar.
  - `docs/aecs.md` — `alib5::ecs` Sparse Set (`ComponentPool`), `EntityManager`, `ComponentTraits`/`CycleChecker`, `View::for_each` & range-for iteration, and Release benchmarks.
  - `docs/alogger.md` — `alib5::log` (`Logger`, `LogFactory`, `StreamedContext`, zero-copy PMR `LogMsg` move chain, vDSO `CLOCK_MONOTONIC_COARSE`, `fastfmt`, `manipulator`, `filters`, `targets`) and `bench_log` comparisons.
  - `docs/aalgorithm.md` — Verified guide covering `include/alib5/aalgorithm.h` and `include/alib5/algorithm/**` (9+2 sorting algorithms, `InjectPosIterator`, `plain_pattern`, `kmp`/`KmpContext`, and `quick.h` boundary hardening).
  - `docs/benchmarks.md` — Multi-dimensional Release (`g++ 16.2.1`, `-O3 -DNDEBUG`) benchmark report covering BEFORE -> AFTER speedups, all 8 `alib5` vs `alib6` dimensions, `bench_log` A–D scenarios, Sync vs Async `NullTarget`/real I/O analysis, and PMR allocator comparisons.
- **`alib6` (C++26 Module Forecast Port) Documentation**:
  - `docs/alib6/index.md` — Module architecture, partition map, PMR isolation guarantee, and navigation.
  - `docs/alib6/core.md` — All 16 `alib6.core:*` partitions (`concepts`, `types`, `memory`, `bstd`, `debug`, `error`, `defer`, `str`, `time`, `sys`, `io`, `ref`, `parser`, `router`, `cmd`, `storage`).
  - `docs/alib6/data.md` — `alib6.data` DOM, codecs (JSON/TOML/Flat), zero global heap allocation guarantee, C++26 `<meta>` reflection, `Translator`, and complete Validator DSL EBNF.
  - `docs/alib6/ecs.md` — `alib6.ecs` (`entity`, `concepts`, `pool`, `view`, `manager`) and Release throughput metrics.
  - `docs/alib6/log.md` — `alib6.log` async kernel, `msg_pool_res` + `waiting_flush` optimization, vDSO coarse clock, filters, targets, and benchmarks.
  - `docs/alib6/table.md` — `alib6.table` (`Table`, presets, `swap_rows`/`swap_cols`, `set_view()`, `log_tag` propagation, PMR scratchpads).
  - `docs/alib6/algo.md` — `alib6.algo` (`base`, 11 sorts, `plain_search`, `kmp_search`/`KmpContext`) and $2^{12}$–$2^{18}$ / 1MB scaling benchmarks.
  - `docs/alib6/co_clock.md` — `alib6.co` (`Task`, `Signal`, `WaitGroup`, `RepetitiveWork`, `ThreadingWork`, `combine_tasks`, `wait_until`, `any`, `Race`) and `alib6.clock` (`Clock`, `Trigger`, `RateLimiter`, `Timer`, `nap`).
  - `docs/alib6/request.md` — `alib6.request` double-buffered `RequestManager` (`push_request`, `process_batch`, `handle_request`, `stop`, `until`).
  - `docs/alib6/perf.md` — `alib6.perf` benchmark harness (`Benchmark`, `BenchmarkResults`, `do_not_optimize`, `clobber_memory`).
  - `docs/alib6/compact.md` — `alib6.compact:load_config` (`load_config_from_*`, `DataParser`, `make_config_storage`).

---

## Complete Modified & Added File Manifest (100% Diff Coverage)

- **Stage 3 Test Additions & Fixes**:
  - `tests/alib5/test_compact.cpp`, `tests/alib5/test_core_io.cpp`, `tests/alib5/test_log.cpp`, `tests/alib5/test_table.cpp`, `tests/alib5/test_validator.cpp`
  - `tests/alib6/test_adata.cpp`, `tests/alib6/test_algo.cpp`, `tests/alib6/test_clock.cpp`, `tests/alib6/test_co.cpp`, `tests/alib6/test_log.cpp`, `tests/alib6/test_request.cpp`, `tests/alib6/test_translator.cpp`
- **Stage 4 Doxygen Standardizations & Fixes (`alib5`)**:
  - `include/alib5/adata.h`, `include/alib5/aeval.h`, `include/alib5/aio.h`, `include/alib5/anet.h`
  - `include/alib5/algorithm/search.h`, `include/alib5/algorithm/searches/_template.inl`, `include/alib5/algorithm/searches/base.h`, `include/alib5/algorithm/searches/plain.h`
  - `include/alib5/algorithm/sort.h`, `include/alib5/algorithm/sorts/_template.inl`, `include/alib5/algorithm/sorts/base.h`, `include/alib5/algorithm/sorts/bases/pos_iterator.h`, `include/alib5/algorithm/sorts/bases/wrapper_concepts.h`
  - `include/alib5/algorithm/sorts/random_access/bozo.h`, `include/alib5/algorithm/sorts/random_access/bubble.h`, `include/alib5/algorithm/sorts/random_access/cocktail.h`, `include/alib5/algorithm/sorts/random_access/comb.h`, `include/alib5/algorithm/sorts/random_access/gnome.h`, `include/alib5/algorithm/sorts/random_access/insertion.h`, `include/alib5/algorithm/sorts/random_access/odd_even.h`, `include/alib5/algorithm/sorts/random_access/selection.h`, `include/alib5/algorithm/sorts/random_access/shell.h`, `include/alib5/algorithm/sorts/random_access/sleep.h`
  - `include/alib5/compact/load_config.h`, `include/alib5/compact/make_table.h`, `include/alib5/compact/manip_table.h`, `include/alib5/compact/manip_table_impl.h`, `include/alib5/compact/string_format.h`
  - `include/alib5/data/reflect.h`, `include/alib5/data/reflect/from_adata.h`, `include/alib5/data/reflect/gen_schema.h`, `include/alib5/data/reflect/to_adata.h`
  - `include/alib5/detail/aerr_id.h`
  - `include/alib5/ecs/component_concepts.h`, `include/alib5/ecs/cycle_checker.h`, `include/alib5/ecs/entity_manager.h`
  - `include/alib5/eval/kernel.h`
  - `include/alib5/log/base_mod.h`, `include/alib5/log/base_msg.h`, `include/alib5/log/fastfmt.h`, `include/alib5/log/filters.h`, `include/alib5/log/glm_ext.h`, `include/alib5/log/kernel.h`, `include/alib5/log/manipulator.h`, `include/alib5/log/streamed_context.h`, `include/alib5/log/targets.h`
  - `modules/alib5/aeval.cpp`, `modules/alib5/data/validator_debug.cpp`, `modules/alib5/mainp_table.cpp`
- **Stage 4 Doxygen Standardizations & Fixes (`alib6`)**:
  - `include/alib6/algo/algo.cppm`, `include/alib6/algo/base.cppm`, `include/alib6/algo/search.cppm`, `include/alib6/algo/searches/kmp.cppm`, `include/alib6/algo/searches/plain.cppm`, `include/alib6/algo/sort.cppm`
  - `include/alib6/algo/sorts/bozo.cppm`, `include/alib6/algo/sorts/bubble.cppm`, `include/alib6/algo/sorts/cocktail.cppm`, `include/alib6/algo/sorts/comb.cppm`, `include/alib6/algo/sorts/gnome.cppm`, `include/alib6/algo/sorts/insertion.cppm`, `include/alib6/algo/sorts/odd_even.cppm`, `include/alib6/algo/sorts/quick.cppm`, `include/alib6/algo/sorts/selection.cppm`, `include/alib6/algo/sorts/shell.cppm`, `include/alib6/algo/sorts/sleep.cppm`
  - `include/alib6/clock/clock.cppm`, `include/alib6/clock/core.cppm`, `include/alib6/clock/nap.cppm`
  - `include/alib6/co/algo.cppm`, `include/alib6/co/co.cppm`, `include/alib6/co/concepts.cppm`, `include/alib6/co/task.cppm`
  - `include/alib6/compact/compact.cppm`, `include/alib6/compact/load_config.cppm`
  - `include/alib6/core/bstd.cppm`, `include/alib6/core/concepts.cppm`, `include/alib6/core/core.cppm`, `include/alib6/core/sys.cppm`
  - `include/alib6/data/concepts.cppm`, `include/alib6/data/data.cppm`, `include/alib6/data/flat.cppm`, `include/alib6/data/json.cppm`, `include/alib6/data/reflect.cppm`, `include/alib6/data/toml.cppm`, `include/alib6/data/translator.cppm`
  - `include/alib6/ecs/concepts.cppm`, `include/alib6/ecs/ecs.cppm`, `include/alib6/ecs/entity.cppm`, `include/alib6/ecs/manager.cppm`, `include/alib6/ecs/pool.cppm`, `include/alib6/ecs/view.cppm`
  - `include/alib6/log/config.cppm`, `include/alib6/log/fastfmt.cppm`, `include/alib6/log/fastfmt_mod.cppm`, `include/alib6/log/filters.cppm`, `include/alib6/log/glm_ext.h`, `include/alib6/log/log.cppm`, `include/alib6/log/manip.cppm`, `include/alib6/log/mod.cppm`, `include/alib6/log/msg.cppm`, `include/alib6/log/prefab.cppm`, `include/alib6/log/stream.cppm`, `include/alib6/log/targets.cppm`
  - `include/alib6/main.cppm`, `include/alib6/request/request.cppm`
  - `modules/alib6/data/flat.cpp`, `modules/alib6/data/toml.cpp`, `modules/alib6/data/validator_debug.cpp`, `modules/alib6/log/prefab.cpp`


---

## Stage 7 — 100% `alib5` Focus Policy (`AGENTS.md`) & Core Hot-Path Optimizations

- **Policy & Documentation Alignment (`alib5` Primary Production, `alib6` Temporarily Deprecated/Frozen)**:
  - `AGENTS.md` — Rewrote architecture & coding guidelines around **`alib5`** (`aaaa0ggmcLib` / `aaaa0ggmcLib-static`) as the sole 100% active production library, documenting the temporary deprecation/freeze of `alib6` due to C++20/26 module BMI breakage, slow module compilation, and fragile module dependency graphs; moved `alib6` rules to an archive appendix.
  - `README.md`, `TODO.md`, `docs/index.md`, `docs/alib6/index.md` — Added clear deprecation status notices for `alib6` and anchored builds/tests/benchmarks on `alib5`.
- **`alib5` Core, Data DOM & Translator Optimizations**:
  - `modules/alib5/autil.cpp` — Optimized `str::unescape(in, mem)` with zero-backslash early return (`in.find('\\') == npos`) plus `std::pmr::string::resize_and_overwrite` direct pointer writing and nibble LUT (`65.12 ns` -> **`48.41 ns`**, `ShortestAvg: 36.35 ns`).
  - `include/alib5/data/kernel.h` — Replaced `str::split` + `thread_local std::string` inside `BasicAData<V>::jump_ptr` with zero-allocation inline `/` scanning + `std::from_chars` + no-`~` zero-copy lookup (`110.52 ns` -> **`83.21 ns`**, `ShortestAvg: 66.76 ns`); converted scratch containers in `equals`, `__merge_impl`, `diff`, `prune`, and `migrate` from global heap `std::vector`/`std::deque` to PMR `std::pmr::vector` using the node allocator (`BasicAData::prune` safely copies `Frame` before `emplace_back` to prevent vector reallocation reference invalidation).
  - `include/alib5/atranslator.h` & `modules/alib5/atranslator.cpp` — Marked `Translator::get_key_value` `override final`; initialized `schema` & `validator` with PMR resource `__a`; routed `load_from_memory` through `AData tmp(res)` + `std::string_view`; eliminated `str::split` heap allocation inside `Translator::get_key_value_dots` (`99.49 ns` -> **`63.00 ns`**).
- **`alib5` Logger & Search Hot-Path Optimizations**:
  - `include/alib5/log/streamed_context.h` — Replaced generic `std::format_to` for booleans, `char`, integers, and floats in `StreamedContext::write()` with direct `std::to_chars` / append fast paths; eliminated redundant `.data()` hops on `fmt_str`.
  - `include/alib5/log/base_msg.h`, `include/alib5/log/kernel.h`, `modules/alib5/alogger.cpp` — Added direct move-constructor on `LogMsg`; updated `Logger::push_message_pmr` to move-construct `LogMsg` directly instead of default-construct + move-assign; used Linux `CLOCK_REALTIME_COARSE` in `LogMsg::build_on_consumer()`; replaced `snprintf` in `LogMsg::gen_composed()` with `std::to_chars` while keeping exact `:` + decimal `TID` wire format; eliminated duplicate `flush_targets()` `mod_lock` acquisition when `autoflush == true` in `Logger::write_messages()` (`bench_log` Scenario C `2767.20 ns` -> **`1106.18 ns`**, `bench5` Async 1P1C `2.14 us` -> **`1.12 us`**, 4P->2C `586,188` -> **`715,439 logs/sec`**).
  - `include/alib5/log/targets.h` — Replaced `snprintf` in `lot::color_out` ANSI/time/TID rendering with `std::to_chars`.
  - `include/alib5/algorithm/searches/plain.h` — Added contiguous `char` fast path dispatching `p_len >= 16` to vectorized `std::string_view::find` while keeping short patterns (`p_len < 16`) on the zero-call inline loop (`Plain Search Adversarial 100k` `8.9903 ms` -> **`852.27 us`**, `Plain Search 1MB` preserved at `1.3933 ms`).
- **Benchmark & Subsystem Doc Refreshes**:
  - `docs/benchmarks.md`, `docs/adata.md`, `docs/alogger.md`, `docs/aalgorithm.md` — Updated with verified `bench5_v3` / `bench_log_v3` metrics (`alib5` primary view).
- **Verification (`g++ (GCC) 16.2.1 20260810`, `mode: release`)**: `aaaa0ggmcLib`, `aaaa0ggmcLib-static`, `gtest5`, `bench5`, `bench_log` built cleanly; `gtest5` **193 / 193 PASSED** (29 suites, 0 failures, 0 skips, 0 PMR leaks).
