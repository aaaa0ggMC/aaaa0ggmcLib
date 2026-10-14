# 便民设施 (alib6.compact)

`alib6.compact` 收集「每次写入口都要抄一遍」的固定流程，把多步样板压成一次调用。目前包含：

- `:load_config` —— 配置装载流水线（本页）。

---

## 1. 配置装载流水线 (`:load_config`)

`alib6` 里装载一个强类型配置原本需要手写这条固定链路：

```cpp
AData data;
data.load_from_entry(io::load_entry("config.json", false));
AData schema = generate_schema<AppConfig>();
Validator validator;
if (auto err = validator.from_adata(schema); err != "") { /* Schema 编译失败 */ }
auto result = validator.validate(data);
if (result.success) { from_adata(cfg, data); }
```

`:load_config` 把它封装为「生成 Schema → 编译 Schema → 校验 → 反射反序列化」，并提供两种口味。

### 1.1 口味一：出参 + `Validator::Result`（完全控制）

```cpp
AppConfig cfg;
auto result = alib6::load_config_from_file("config.fog.json", cfg);
if (!result.success) {
    lg(Warn) << "Bad config, using default: " << result << endlog;  // Result 可直接流入日志
}
```

### 1.2 口味二：返回 T + `ErrorWrapper`（失败退回默认值）

```cpp
// 失败时返回默认构造的 T，并通过 ErrorWrapper 上报诊断
// 注意：该口味无法从参数推导 T，必须显式指定
AppConfig cfg = alib6::load_config_from_file<AppConfig>("config.fog.json");
```

### 1.3 四种数据源

| 数据源 | 出参 + `Validator::Result` | 返回 T + `ErrorWrapper` |
| :--- | :--- | :--- |
| `AData&` 数据树 | `load_config_from_adata(doc, in, alloc, ignore_missing)` | `load_config_from_adata<T>(doc, alloc, ignore_missing, ew)` |
| 内存文本 | `load_config_from_memory(text, in, alloc, ignore_missing)` | `load_config_from_memory<T>(text, alloc, ignore_missing, ew)` |
| `io::FileEntry` | `load_config_from_entry(entry, in, alloc, ignore_missing)` | `load_config_from_entry<T>(entry, alloc, ignore_missing, ew)` |
| 文件路径 | `load_config_from_file(path, in, alloc, ignore_missing)` | `load_config_from_file<T>(path, alloc, ignore_missing, ew)` |

数据解析器可显式指定（默认 JSON）：`load_config_from_file<AppConfig, TOML>("config.toml")`。

### 1.4 约定

- **Schema 编译失败直接 panic**：由反射/注解自身缺陷导致，属于 `alib6` 的 BUG，不是配置错误。
- **校验会就地注入默认值**：`AData` 入参为非 const，这与 `Validator::validate` 语义一致。
- **失败不致命（口味一）**：文件缺失、解析失败、类型不符、反序列化失败都只体现在 `result.success` 与 `result.recorded_errors` 上，调用方自行决定退回默认值还是中止。
- **全链路 PMR**：所有分配都走传入的 `memory_resource*`；`write_to_log` 直接写目标缓冲，`std::formatter` 支持直接 `std::format`。
