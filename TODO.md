# aaaa0ggmcLib TODO & Roadmap

本文档追踪现役主生产核心库 **`alib5`** 的已验证完成项与后续优化规划（**100% 现役项目均使用 `alib5`**；原 C++26 模块实验版 `alib6` 因模块中间文件破坏、编译速度与依赖问题已**暂时弃用并冻结**）。所有 `alib5` 已完成条目均经 `g++ (GCC) 16.2.1 20260810` Release 构建及 `gtest5`（**193/193 PASSED**）回归验证。详细变更脉络见 [CHANGELOG_AUDIT.md](./docs/CHANGELOG_AUDIT.md)。

---

## 已完成并验证 / Completed & Verified

### 1. Data, Validator, TOML & Static Reflection (`alib5` & `alib6`)
- **[P0 已完成] `generate_schema`: class 路径补全 `[ALIB5_OBJ]` / `[ALIB6_OBJ]` magic key 承接类级约束**
  - 文件：`include/alib5/data/reflect/gen_schema.h`、`include/alib6/data/reflect.cppm`
  - 已实现：`obj_restraint` 分支将对象成员级约束（`Optional`、`Required`、`OverrideIfConflict`、`Extra`、`SchemaValidate`、`ValidateWithArgs`、`SchemaRange`）统一写入 `[ALIB5_OBJ]` magic key；同时保护 `TUPLE`（`std::array`）和对象形态不被 `DefaultValue` 覆盖 `root[1]`；`is_optional_v` 分支正确透传 `N` 与 `annotations` 到 `std::optional` 内部类型。
- **[P1 已完成] `TOML` policy: 补全 `__internal_dump` 与 `dump` 序列化支持**
  - 文件：`include/alib5/data/data_toml.h`、`modules/alib5/data/toml.cpp`、`include/alib6/data/toml.cppm`、`modules/alib6/data/toml.cpp`
  - 已实现：通过 `toml++` 完整实现 `TOML::__internal_dump` 与 `TOML::dump`，移除过时 `[[deprecated]]` 标记与陈旧注释。
- **[P1 已完成] `Validator::Node::operator=` 与 `Validator` 拷贝/移动 PMR 隔离修复**
  - 文件：`include/alib5/data/validator.h`、`modules/alib5/data/validator.cpp`、`include/alib6/data/validator.cppm`、`modules/alib6/data/validator.cpp`
  - 已实现：`Node::operator=` 通过 `default_value.emplace(*other.default_value, validates.get_allocator().resource())` 保持目标端 PMR 分配器；`Validator` 实现自定义拷贝/移动构造与赋值并通过 `rebind_pool()` 重绑定 `activated_validates_str_pool` 视图。
- **[P2 已完成] `Validator` 健壮性、死变量、注释与拼写清理**
  - 文件：`include/alib5/data/validator.h`、`modules/alib5/data/validator.cpp`、`include/alib5/data/reflect/gen_schema.h`、`include/alib5/data/reflect/from_adata.h`
  - 已实现：TUPLE 超长输入改为 `result.record_error(...)` + `break` 而非 `panic`；未知 DSL 指令主动上报错误；清理死变量 `depth`/`fail`、修复 `-Wreorder` 初始化顺序、修正 `add_constaint`/`ignore_mussing` 等拼写错误、抽取共享 `validate_function()` 并补全 `Result::reset()` 注释。
- **[P2 已完成] Validator DSL 权威 EBNF 文法文档**
  - 文件：`include/alib5/data/validator.h`、`include/alib6/data/validator.cppm`、`docs/adata.md`
  - 已实现：对照 `parse_restriction()` 与 `from_adata()` 补全完整 EBNF 语法规范。
- **[已完成] `AData` 零全局堆逃逸与树操作修复**
  - 文件：`include/alib5/data/kernel.h`、`modules/alib5/data/json.cpp`、`include/alib6/data/kernel.cppm`、`modules/alib6/data/json.cpp`
  - 已实现：`Copy/Move` 联合体标量安全拷贝 `copy_scalar_from`、`BasicAData(initializer_list)` PMR 透传、`jump_ptr` 零分配扫描、`diff`/`prune` UAF 修复、`json.cpp` 严格弱序修复及 RapidJSON `PmrRapidJsonDeleterAllocator` 接入；`gtest6` 中 `ADataTest.ZeroGlobalHeapAllocations` 实测全局堆分配次数 = **0**。

### 2. Logger, Clock, Co, Request, Table, Algorithm & Core
- **[已完成] `Logger` vDSO 粗糙时钟与异步零拷贝 PMR 移动链**
  - 文件：`include/alib5/log/{kernel,base_msg,base_mod,targets,filters,fastfmt,manipulator,streamed_context}.h`、`modules/alib5/alogger.cpp`、`include/alib6/log/**`、`modules/alib6/log/log.cpp`
  - 已实现：Linux 下默认 `CLOCK_MONOTONIC_COARSE` 走 vDSO 快路径；修正 `Logger::push_message_pmr` 中 `LogMsg(msg_str_alloc, tag_alloc, cfg)` 分配器亲和性与 `LogMsg(LogMsg&&)` 初始化列表移动，实现异步日志 `O(1)` 零拷贝入队；新增 `has_filters` 原子快路径与 `waiting_consumers` 精确唤醒；修复析构期成员顺序与 `File`/`RotateFile` 的 `file_mutex` 线程安全。
- **[已完成] 排序边界 UB 修复**
  - 文件：`include/alib5/algorithm/sorts/random_access/quick.h`、`include/alib6/algo/sorts/{insertion,cocktail,quick}.cppm`
  - 已实现：入口 `std::distance(begin, end) <= 1` 提前返回，消除 `begin - 1` / `high - 1` 越界迭代器构造 UB。
- **[已完成] `co::combine_tasks`、`RequestManager::handle_request` 与 `FlattenTranslator` 修复**
  - 文件：`include/alib5/aco.h`、`include/alib5/arequest.h`、`include/alib5/atranslator.h`、`modules/alib5/atranslator.cpp`、`include/alib6/request/manager.cppm`、`include/alib6/co/sync.cppm`、`include/alib6/clock/limiter.cppm`
  - 已实现：修复 `combine_tasks` 泛型 lambda 命中 `= delete` 构造函数问题；`handle_request` 改用 `ContextParam` 修复值语义上下文修改丢失；`FlattenTranslator` 移动后重建 `mapper` 修复 SSO 悬垂及空对象查询保护。
- **[已完成] `Table` PMR 临时缓冲迁移与 UTF-8 校验**
  - 文件：`include/alib5/atable.h`、`modules/alib5/atable.cpp`、`include/alib6/table/table.cppm`、`modules/alib6/table/table.cpp`
  - 已实现：`col_widths`/`row_heights` 与渲染空格缓冲迁移至可控 PMR 缓冲、`set_view(0, ...)` 无符号下溢防护、UTF-8 续字节合法性校验。
- **[已完成] 单元测试补全、便携临时目录与多维度基准体系**
  - 文件：`tests/alib5/**`、`tests/alib6/**`、`benchmarks/alib5/main.cpp`、`benchmarks/alib6/main.cpp`、`benchmarks/log_compare/main.cpp`、`docs/**`
  - 已实现：移除 `/tmp/opencode/` 硬编码，实现 `gtest5` 193/193、`gtest6` 149/149 全量通过；建立 8 维度 `bench5` / `bench6` 与细粒度 `bench_log` 基准框架并完成核心文档重构。

---

## 待办与后续规划 / Remaining & Future Work

### 1. 内存池与 SIMD 加速 / Allocator & SIMD Vectorization
- **[P2] `VectorizedAllocator` / SIMD 对齐内存分配器**
  - 为高频数值计算、ECS 批量组件存储与批量字符串处理设计缓存行/SIMD 对齐（如 32/64 字节对齐）的 PMR `memory_resource` 封装。
- **[P2] SIMD 验证与性能基准对比**
  - 评估在 `MonoBitSet` 位扫描、`str::` 字符查找/转义、`AData` JSON 转义及 `atable` UTF-8 宽度计算中引入 AVX2/SSE4.2 快路径，并在 `bench5` / `bench6` 中建立标量 vs SIMD 对照基准。

### 2. 日志与现有源码 `@todo` 清理 / Logger & Code-Level Enhancements
- **[P2] `LogManager` 日志文件与目录生命周期管理**（`include/alib5/log/kernel.h:24` `@todo`）
  - 在 `RotateFile` 之上提供归档压缩、最大保留文件数/保留天数清理与目录配额管理。
- **[P3] `alib5` 源码内遗留 `@todo` 清理**
  - `modules/alib5/atranslator.cpp:241`: 抽取 `flatten_jsonp` 与 `flatten_dots` 的公共扁平化骨架，消除重复 DFS 代码。
  - `include/alib5/aparser.h:202`: 预留词法/语法级自定义 `validate` 钩子槽位。
  - `include/alib5/compact/manip_table_impl.h:407`: 细化旧版 `log_table` 末尾行/列边框连接符（border joint）渲染。

### 3. `alib6` 模块状态（已暂时弃用 / 冻结）/ `alib6` Status (Temporarily Deprecated / Frozen)
> **状态说明**：因 C++20/26 模块中间文件（BMI）破坏、编译速度慢与模块依赖链脆弱问题，`alib6` 现已**暂时弃用并冻结**。以下原规划暂缓执行，开发与优化资源 100% 优先投入 `alib5`：
- **[已冻结 / 暂缓] `alib5` 专属模块向 `alib6` 移植**
  - 原计划移植范围：`aeval`（延迟求值表达式引擎）、`adiscrete_math.h`（离散数学与数论工具）、`anet`（网络客户端抽象）。
- **[P3 — `alib5`] 网络传输层实现 (`alib5::web`)**
  - 完善 `alib5::web::TCPClient` 与 `alib5::web::UDPClient`（当前为继承 `Client` 的占位声明）的异步/PMR 传输实现与对应单元测试。
