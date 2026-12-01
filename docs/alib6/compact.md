# 便民设施与一站式配置流水线 (`alib6.compact`)

> 🧭 [alib6 总览](./index.md) · [仓库文档首页](../index.md) · [全维性能基准](../benchmarks.md)

`alib6.compact` 是 `alib6`（主力生产库 `alib5` 的 **C++26 模块化前瞻移植版**）中的高层便利封装模块，可通过 `import alib6;` 或 `import alib6.compact;` 引入。当前包含子分区 `:load_config`，利用 `alib6.data` 的 C++26 P2996 静态反射与 `Validator` 校验器，将强类型配置装载的固定样板链路压缩为单次调用。

> **与 `alib5` 的分工说明**：在主力库 `alib5` 中，`include/alib5/compact/` 提供 `make_table.h`、`manip_table.h` 与 `string_format.h`；在 `alib6` 中，表格生成与 `make_table*` 已统一归入 [`alib6.table`](./table.md)，`alib6.compact` 专注于基于 C++26 反射的高层组合流水线（`:load_config`）。

---

## 1. 流水线执行链路 (`:load_config`)

手动装载一个强类型配置结构体通常需要串联 5 个步骤：

```cpp
AData doc(alloc);
doc.load_from_entry<JSON>(io::load_entry("config.json", false, alloc));
AData schema = generate_schema<AppConfig>(alloc);
Validator validator(alloc);
auto schema_err = validator.from_adata(schema);
// 检查 schema_err -> validator.validate(doc, ignore_missing) -> from_adata(cfg, doc)
```

`alib6.compact:load_config` 将整条链路封装为：

$$\text{读取配置源} \rightarrow \text{解析为 } \texttt{AData} \rightarrow \texttt{generate\_schema<T>} \rightarrow \texttt{Validator::from\_adata} \rightarrow \texttt{Validator::validate} \rightarrow \texttt{from\_adata}$$

---

## 2. 两种调用口味与完整函数签名

### 2.1 口味一：出参 `T& in` + 返回 `Validator::Result`（完全诊断控制）

适用于需要检查详细错误列表（`result.recorded_errors`）并在失败时保持原默认结构体不被改写的场景：

```cpp
// 1. 已解析数据树 -> T
template<class T>
Validator::Result load_config_from_adata(
    AData& doc,
    T& in,
    memory_resource* allocator = get_default_resource(),
    bool ignore_missing = false
);

// 2. 内存文本 -> T (DataParser 默认为 JSON，可显式指定 TOML 等)
template<class T, class DataParser = JSON>
Validator::Result load_config_from_memory(
    std::string_view content,
    T& in,
    memory_resource* allocator = get_default_resource(),
    bool ignore_missing = false
);

// 3. io::FileEntry -> T
template<class T, class DataParser = JSON>
Validator::Result load_config_from_entry(
    const io::FileEntry& entry,
    T& in,
    memory_resource* allocator = get_default_resource(),
    bool ignore_missing = false
);

// 4. 文件路径 -> T
template<class T, class DataParser = JSON>
Validator::Result load_config_from_file(
    std::string_view path,
    T& in,
    memory_resource* allocator = get_default_resource(),
    bool ignore_missing = false
);
```

### 2.2 口味二：显式模板参数返回 `T` + `ErrorWrapper`（失败回退默认值）

适用于「配置缺失或损坏时自动回退默认值并上报诊断」的入口场景（因 `T` 不在形参列表中，**必须显式指定模板参数 `T`**）：

```cpp
// 1. 已解析数据树 -> T
template<class T>
[[nodiscard]] T load_config_from_adata(
    AData& doc,
    memory_resource* allocator = get_default_resource(),
    bool ignore_missing = false,
    ErrorWrapper ew = {}
);

// 2. 内存文本 -> T
template<class T, class DataParser = JSON>
[[nodiscard]] T load_config_from_memory(
    std::string_view content,
    memory_resource* allocator = get_default_resource(),
    bool ignore_missing = false,
    ErrorWrapper ew = {}
);

// 3. io::FileEntry -> T
template<class T, class DataParser = JSON>
[[nodiscard]] T load_config_from_entry(
    const io::FileEntry& entry,
    memory_resource* allocator = get_default_resource(),
    bool ignore_missing = false,
    ErrorWrapper ew = {}
);

// 4. 文件路径 -> T
template<class T, class DataParser = JSON>
[[nodiscard]] T load_config_from_file(
    std::string_view path,
    memory_resource* allocator = get_default_resource(),
    bool ignore_missing = false,
    ErrorWrapper ew = {}
);
```

> **PMR 存储适配**：口味二内部通过 `make_config_storage<T>(allocator)` 构造返回值；若 `T` 支持 `T(allocator)` 构造（PMR 感知类型），将自动注入 `allocator`，否则调用 `T{}`。

---

## 3. 代码示例

### 3.1 出参诊断 + 日志与 `std::format` 输出

```cpp
import std;
import alib6;

struct AppConfig {
    std::string host{"127.0.0.1"};
    int port{8080};
    bool debug{true};
    std::vector<int> weights{1, 2, 3};
};

int main() {
    alib6::Logger logger;
    logger.append_mod<alib6::log::lot::Console>("console");
    alib6::LogFactory lg(logger, "ConfigLoader");

    AppConfig cfg;
    // 默认使用 JSON 解析器；若需解析 TOML 可写 load_config_from_file<AppConfig, alib6::TOML>(...)
    auto result = alib6::load_config_from_file("config.json", cfg);

    if (!result.success) {
        // Validator::Result 原生支持写入日志缓冲与 std::format
        lg(alib6::log::Severity::Warn) << "Bad config, keeping defaults: " << result << alib6::log::endlog;
        std::println("{}", result);
    } else {
        std::println("Loaded {}:{} (debug={})", cfg.host, cfg.port, cfg.debug);
    }
    return 0;
}
```

### 3.2 `ErrorWrapper` 故障回退 + PMR 资源池隔离

```cpp
import std;
import alib6;

struct ServiceConfig {
    std::string host{"127.0.0.1"};
    int port{8080};
};

int main() {
    std::array<std::byte, 16384> arena_buf{};
    std::pmr::monotonic_buffer_resource pool(arena_buf.data(), arena_buf.size());

    alib6::Error err(&pool);
    // 传入非法 JSON 时返回默认构造的 ServiceConfig，并将诊断注入 ErrorWrapper
    auto cfg = alib6::load_config_from_memory<ServiceConfig>(
        "{ broken json",
        &pool,
        false, // ignore_missing
        alib6::ErrorWrapper(err)
    );

    if (err.has_error()) {
        std::println("Fallback port={} | diag={}", cfg.port, err[0].message);
    }
    return 0;
}
```

---

## 4. 语义约定与测试覆盖

1. **Schema 编译失败直接 `panic`**：由 `generate_schema<T>` 生成的 Schema 若无法通过 `validator.from_adata(schema)` 编译，会触发 `panicf_if(!schema_error.empty(), ...)`——这代表静态反射或注解本身的内部缺陷，而非用户配置文件错误。
2. **就地默认值注入**：`load_config_from_adata` 接收非常量 `AData& doc`，因为 `validator.validate(doc, ignore_missing)` 会就地补全 Schema 中声明的默认值。
3. **非致命配置失败**：对于口味一，文件缺失、解析失败、类型不匹配或反序列化失败均记录在 `Validator::Result`（`success = false`）中，且不会半途改写调用方的 `in` 结构体。
4. **全链路 PMR 零泄漏**：`Schema` 生成、`AData` 解析、`Validator` 编译/校验与 `Result::write_to_log` 诊断输出全部路由至传入的 `memory_resource*`（已由 `tests/alib6/test_compact.cpp::PMRMemoryIsolationAndLeakCheck` 验证 `live_bytes() == 0`）。

```bash
# 运行 alib6.compact 单元测试
xmake b gtest6 && xmake r gtest6 --gtest_filter="CompactLoadConfigTest.*"
```
