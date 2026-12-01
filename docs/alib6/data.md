# 多态数据引擎、校验器与 C++26 反射 (`alib6.data`)

> **文档导航**：[alib6 总览](./index.md) · [基准测试报告](../benchmarks.md) · [Core](./core.md) · [ECS](./ecs.md) · [Logger](./log.md)

`alib6.data` 提供集动态字典树（`AData`）、多策略编解码（JSON / TOML / Flat）、声明式 Schema 校验（`Validator`）、C++26 P2996 静态反射（`:reflect`）与多语言国际化（`Translator`）于一体的数据处理体系。所有容器、节点与解析中间缓冲均支持注入 `memory_resource*`，在 `ADataTest.ZeroGlobalHeapAllocations` 中实测**全局堆分配逃逸次数为 `0`**。

---

## 模块分区总览

| 分区 | 接口文件 | 核心能力 |
| :--- | :--- | :--- |
| `:concepts` | `include/alib6/data/concepts.cppm` | `IsNodeValue`、`IsDataParser`、`IsDataDumper`、`IsDataPolicy`、`CompareStrategy`、`MergeOperation` |
| `:kernel` | `include/alib6/data/kernel.cppm` | `Value`（`CacheValue`）、`BasicAData<V>`（`AData`）、`Object`、`Array`、`jump_ptr`、`merge`、`diff`、`prune`、`migrate` |
| `:json` | `include/alib6/data/json.cppm` | `JSON`、`JSONConfig`（RapidJSON PMR SAX 解析 + 非递归格式化转储） |
| `:toml` | `include/alib6/data/toml.cppm` | `TOML`、`TOMLConfig`（基于 `toml++` 的双向解析与转储） |
| `:flat` | `include/alib6/data/flat.cppm` | `Flat`、`FlatConfig`（控制台/日志友好单行 `k=v` 展平与有损解析） |
| `:validator` | `include/alib6/data/validator.cppm` | `Validator`、`Validator::Node`、`Validator::Result`（DSL 校验与默认值就地注入） |
| `:reflect` | `include/alib6/data/reflect.cppm` | `to_adata`、`from_adata`、`fill_matching`、`generate_schema`/`gen_schema`、`alib6::attr::*` 注解 |
| `:translator` | `include/alib6/data/translator.cppm` | `GenericTranslator`、`Translator`、`FlattenTranslator`（Dots / JsonP 只读快照） |

---

## 1. `AData` 多态字典树与 `Value` (`:kernel`)

### 1.1 类型体系与转换边界

- **`BasicAData<Value>`（别名 `AData`）** 拥有 4 种互斥大类型（`AData::Type`）：`TNull`、`TValue`、`TObject`、`TArray`。
- **`Value`（别名 `CacheValue`）** 拥有 4 种标量子类型（`Value::Type`）：`STRING`、`INT`（`i64`）、`FLOATING`（`double`）、`BOOL`（`bool`），写标量时置脏标记延迟序列化为 `pmr::string`。
- **安全类型约束**：
  - `TNull` 可隐式初始化为任意类型（如首次通过 `doc["k"]` 变为 `TObject`，通过 `doc[0]` 变为 `TArray`，通过 `doc = 42` 变为 `TValue`）。
  - 禁止在 `TObject`、`TArray`、`TValue` 之间通过 `operator=`/`operator[]` 发生跨大类隐式转换（会触发 `panic`）；若需强制覆写类型，显式调用 `node.rewrite(val)` 或 `node.set_null()`。
  - `Array::operator[]` 支持负索引（从尾部倒数）及非 `const` 模式下最多 `conf_array_auto_expand`（4）个槽位的自动补齐扩展。

### 1.2 核心操作示例

```cpp
import std;
import alib6;

using namespace alib6;

int main() {
    std::array<std::byte, 65536> stack_buf;
    std::pmr::monotonic_buffer_resource mono(
        stack_buf.data(), stack_buf.size(), std::pmr::null_memory_resource()
    );

    AData doc(&mono);
    doc["app_name"] = "alib6_cluster";
    doc["port"] = 8080;
    doc["active"] = true;
    doc["nodes"][0] = "192.168.1.10";
    doc["nodes"][1] = "192.168.1.11";
    doc["metrics"]["limits"]["cpu"] = 4.0;

    // 1. RFC 6901 JSON Pointer 原位零分配跳转（支持 ~0 -> ~, ~1 -> /）
    if (auto* cpu = doc.jump_ptr("/metrics/limits/cpu")) {
        std::println("CPU Limit: {}", cpu->to<double>());
    }

    // 2. 树合并 (merge)、差异计算 (diff) 与空节点剪枝 (prune)
    AData patch(&mono);
    patch["port"] = 9090;
    patch["empty_obj"]._set_object();

    AData added(&mono), deleted(&mono);
    doc.diff(patch, &added, &deleted);
    doc.merge(patch);
    doc.prune(); // 移除 null、空对象（传 prune<true>() 时同时清理空数组）
}
```

### 1.3 零全局堆逃逸保证

`AData`、其内部 `Object`（基于 `FreelistLinearStorage` + 透明哈希映射）、`Array`（`pmr::vector`）、`Value`（`pmr::string`）及 `JSON::parse` 中的 `PmrRapidJsonDeleterAllocator`（超过 16KB 栈上缓冲时自动路由至 `root.get_allocator()`）全部绑定注入的 `memory_resource*`：

- 在 `std::pmr::monotonic_buffer_resource(stack_buf, null_memory_resource())` 下可实现**完全栈上运行、0 次系统堆调用**。
- 在 `gtest6` 的 [`ADataTest.ZeroGlobalHeapAllocations`](../../tests/alib6/test_adata.cpp#L483-L537) 中，涵盖构建、JSON 转储与解析、`merge`、`diff` 全流程的全局 `operator new`（含 C++17 对齐分配 `std::align_val_t`）逃逸次数严格为 **`0`**，析构后 `CountingMemoryResource::live_bytes() == 0`。

---

## 2. 序列化策略：JSON、TOML 与 Flat (`:json`, `:toml`, `:flat`)

所有编解码策略均通过 `IsDataParser<T, Data>` 与 `IsDataDumper<T, Data>`（合称 `IsDataPolicy`）接入 `BasicAData`，可通过 `load_from_memory`、`load_from_file`、`dump`、`dump_to_string`、`dump_to_file`、`str` 调用，亦可自定义策略扩展：

| 策略类 | 底层实现 | 核心配置项与特性 |
| :--- | :--- | :--- |
| **`data::JSON`** | RapidJSON SAX 解析 + 迭代非递归转储 | `JSONConfig`：`dump_indent`（默认 2）、`dump_indent_char`、`compact_lines`、`compact_spaces`、`ensure_ascii`（RFC 8259 转义含 UTF-16 代理对）、`warn_when_nan`、`float_precision`、`sort_object`（`sort_asc`/`sort_dsc`）、`filter`、`rapidjson_recursive`、`allow_comments`；转储返回 `DumpResult`（`Success`/`EncounteredNAN`/`EncounteredINF`） |
| **`data::TOML`** | `toml++` 迭代解析与全树序列化 | 同时完整实现 `parse()` 与 `dump()`/`__internal_dump()`；由于 TOML 无 `null` 字面量，转储时 `TNull` 节点输出为空字符串 `""` |
| **`data::Flat`** | 单行扁平 `k=v` 展平器 | `FlatConfig`：`key_value_sep`（`"="`）、`path_sep`（`"."`）、`item_sep`（`","`）、`array_bracket`（`true` 输出 `a[0]`，`false` 输出 `a.0`）、`sort_keys`、`quote_when_needed`、`float_precision`。<br>**注意**：`Flat` 为**有损（lossy）**格式，解析时无法区分空对象/数组与 `null`，无损往返请使用 `JSON` 或 `TOML` |

```cpp
JSONConfig jcfg{
    .dump_indent = 2,
    .float_precision = 2,
    .sort_object = JSONConfig::sort_asc,
    .filter = [](std::string_view key, const AData&) {
        return key == "secret" ? JSONConfig::Discard : JSONConfig::Keep;
    }
};
auto json_text = doc.str(JSON(jcfg));
auto toml_text = doc.str(TOML{});
auto flat_text = doc.str(Flat{});
```

---

## 3. `Validator` 声明式校验器与完整 DSL EBNF 文法 (`:validator`)

`Validator` 通过 `from_adata(schema)` 将描述约束的 `AData` 树编译为规则节点树 `Validator::Node`，并通过 `validate(doc, result, ignore_missing)` 执行类型检查、数值/长度上下界校验、枚举校验、自定义回调验证以及缺省/`null` 时的**默认值就地注入**。

### 3.1 完整 Validator DSL EBNF 文法（与 `include/alib6/data/validator.cppm` 严格对齐）

约束串由 `alib6::Parser` 分词（支持空白分隔、带反斜杠转义的双引号 `"..."` 字符串以及独立元字符 `(` `)`），所有指令关键字与类型名均**大小写不敏感**：

```bnf
(* Schema AData tree accepted by Validator::from_adata *)
schema_node      ::= null_node
                   | restriction_str
                   | list_schema
                   | tuple_schema
                   | object_schema ;

list_schema      ::= "[" restriction_str "]"
                   | "[" [ "LIST" "," ] restriction_str [ "," ( default_value | elem_schema ) ] "]" ;
                     (* Note: "LIST" keyword is case-insensitive and may be omitted;
                        if TYPE is ARRAY, the 3rd element is parsed as elem_schema,
                        otherwise validated as default_value. *)

tuple_schema     ::= "[" "TUPLE" "," schema_node { "," schema_node } "]" ;
                     (* Sets TYPE ARRAY, is_tuple = true, and MIN = MAX = element count. *)

object_schema    ::= "{" [ magic_key ":" restriction_str "," ] { field_key ":" schema_node } "}" ;
magic_key        ::= "[ALIB6_OBJ]" | "[ALIB5_OBJ]" ;

(* Restriction DSL string accepted by parse_restriction *)
restriction_str  ::= { directive } ;

directive        ::= "OPTIONAL"
                   | "REQUIRED"
                   | "OVERRIDE_CONFLICT"
                   | "TYPE" type_name
                   | "VALIDATE" method_token [ "(" { arg_token } ")" ]
                   | "ENUM" "(" { item_token } ")"
                   | "MIN" number_token
                   | "MAX" number_token ;

type_name        ::= "NONE" | "NULL" | "INT" | "DOUBLE"
                   | "STRING" | "VALUE" | "OBJECT" | "ARRAY" | "BOOL" ;

method_token     ::= token ;        (* Custom validator name, interned in activated_validates_str_pool *)
arg_token        ::= token ;        (* Any Parser token other than ")" *)
item_token       ::= token ;        (* Allowed string literal; ENUM requires TYPE NONE/VALUE/STRING *)
number_token     ::= token ;        (* Parseable as double; MIN <= MAX enforced when both set *)
```

### 3.2 `Validator` 使用与 `Validator::Result` 诊断输出

```cpp
import std;
import alib6;

using namespace alib6;

int main() {
    AData schema;
    schema.load_from_memory(R"({
        "[ALIB6_OBJ]": "TYPE OBJECT MIN 1",
        "app_name": "REQUIRED TYPE STRING VALIDATE not_empty",
        "env":      ["TYPE STRING ENUM ( \"dev\" \"prod\" )", "dev"],
        "port":     ["TYPE INT MIN 1024 MAX 65535", 8080],
        "nodes":    ["LIST", "TYPE ARRAY MIN 1", ["TYPE STRING"]]
    })");

    Validator val;
    val.emplace_validate_method("not_empty", [](AData& node, std::pmr::vector<std::pmr::string>&) {
        return node.is_value() && !node.to<std::string_view>().empty();
    });
    auto compile_err = val.from_adata(schema);
    if (!compile_err.empty()) {
        std::println("Schema error: {}", compile_err);
        return 1;
    }

    AData config;
    config["app_name"] = "AuthService";
    config["nodes"][0] = "10.0.0.1";
    // env 与 port 缺失，validate() 会自动就地注入默认值 "dev" 与 8080

    auto res = val.validate(config);
    if (!res.success) {
        // Validator::Result 原生支持 std::format 与 alib6.log 流式 write_to_log
        std::println("{}", res);
    } else {
        std::println("Validated: env={}, port={}",
            config["env"].to<std::string_view>(), config["port"].to<i64>());
    }
}
```

---

## 4. C++26 静态反射与异类字段迁移 (`:reflect`)

基于 C++26 `<meta>`、`^^T` 与注解（`[[=...]]`），`alib6.data:reflect` 提供四大核心能力（均同时导出至 `alib6` 与 `alib6::data`）：

1. **`to_adata(const T&, mem, err)`**：将结构体、枚举（经 `EnumMapper` 转枚举标识符名）、`std::optional`、映射容器与序列容器自动序列化为 `AData`。
2. **`from_adata<T>(data, mem, err)` / `from_adata(out, data, err)` / `extract_from(data, targets...)`**：将 `AData` 树反向填充至 C++ 对象；支持 `rename` 名称与 `alias` 别名匹配，并在后置阶段自动执行 `[[=attr::fill_by<"src">]]` 异类字段填充。
3. **`fill_matching(target, source)`**：编译器 `consteval` 按优先级得分（`Alias` 3 > `Rename` 2 > `Origin` 1）跨异构结构体匹配并拷贝兼容字段。
4. **`generate_schema<T>(mem)`（别名 `gen_schema<T>`）**：读取结构体与成员注解，自动生成可供 `Validator::from_adata()` 编译的 `AData` Schema（对象级约束写入 `[ALIB6_OBJ]`）。

### 可用注解一览（`namespace alib6::attr`）

| 注解 | 作用域 | 作用 |
| :--- | :--- | :--- |
| `rename<"name">` | 成员 | 指定序列化/反序列化/Schema 映射名 |
| `alias<"a", "b">` | 成员 | 反序列化与 `fill_matching` 多别名匹配（最高优先级） |
| `fill_by<"src">` / `fill_from<"src">` | 成员 | 在 `from_adata` 阶段从同结构体另一源成员 `src` 执行 `fill_matching` |
| `skip` / `seri::skip` / `deseri::skip` / `schema::skip` | 成员 | 在全部或指定阶段跳过该字段 |
| `seri::omit_empty` | 成员 | 当 `optional` 为空或字符串/容器 `.empty()` 时省略序列化 |
| `schema::optional` / `schema::required` / `schema::fallback` | 类 / 成员 | 生成 `OPTIONAL` / `REQUIRED` / `OVERRIDE_CONFLICT` |
| `schema::range{min, max}` | 成员 | 生成 `MIN` / `MAX` 数值或长度约束（`no_range` 表示单侧不限） |
| `schema::validate<"fn">` / `schema::validate_args<"fn", "a1", ...>` | 成员 | 生成 `VALIDATE fn` 或带参 `VALIDATE fn ( "a1" ... )` |
| `schema::default_value{ref}` / `schema::extra<"dsl">` / `schema::mapping<"dsl">` | 类 / 成员 | 注入默认值、追加任意 DSL 串或字典规则 |

```cpp
import std;
import alib6;

using namespace alib6;

enum class Role { Guest, Admin };

struct DbConfig {
    [[=attr::schema::required{}]]
    std::string host{"localhost"};

    [[=attr::rename<"db_port">]]
    [[=attr::schema::range{.min = 1, .max = 65535}]]
    int port{5432};

    [[=attr::seri::omit_empty{}]]
    std::optional<std::string> password;

    Role role{Role::Admin};
};

int main() {
    DbConfig db{.host = "10.0.0.1", .port = 3306, .password = std::nullopt, .role = Role::Admin};
    AData doc = to_adata(db);
    AData schema = generate_schema<DbConfig>();

    Validator v(schema);
    auto res = v.validate(doc);
    if (res.success) {
        DbConfig restored = from_adata<DbConfig>(doc);
        std::println("host={}, port={}", restored.host, restored.port);
    }
}
```

---

## 5. 多语言国际化组件 (`:translator`)

`Translator` 继承自 `GenericTranslator`，支持加载多语言 JSON（`Validator` 自动校验必选字段 `id` 与 `title`）、运行时切换语言（`switch_language`）、路径查询（`get_key_value` JSON Pointer 与 `get_key_value_dots` 点分路径）以及通过 `flatten_dots` / `flatten_jsonp` 导出只读、线程安全、连续内存缓冲的 `FlattenTranslator` 快照：

```cpp
import std;
import alib6;

using namespace alib6;

int main() {
    Translator tr;
    tr.load_from_memory(R"({
        "id": "zh_cn",
        "title": "简体中文",
        "server": { "ready": "就绪", "start": "服务 {} 端口 {}" }
    })");
    tr.load_from_memory(R"({
        "id": "en_us",
        "title": "English",
        "server": { "ready": "Ready", "start": "Service {} on port {}" }
    })");

    tr.switch_language("zh_cn");
    std::println("{}", tr.translate("/server/start", "Auth", 8080));

    // 生成只读扁平快照（O(1) 查表，支持多线程并发只读）
    if (auto flat = tr.flatten_dots("en_us")) {
        std::println("{}", flat->translate("server.start", "Auth", 8080));
    }
}
```

---

## 6. 性能基准实测 (`g++ 16.2.1` Release)

数据采自 [`bench6_after.txt`](../benchmarks.md#32-维度-a-2-data-数据处理基准)（全部基准均注入 `perf::do_not_optimize`）：

| 测试项 | 迭代次数 | Average | CV |
| :--- | :--- | :--- | :--- |
| `AData Single-Level Access` | 1,000,000 | **`19.460068 ns`** | `3.4830%` |
| `AData 3-Level Nested Access` | 1,000,000 | **`33.700705 ns`** | `3.0559%` |
| `AData jump_ptr("/metrics/limits/cpu")` | 250,000 | **`59.731352 ns`** | `4.1545%` |
| `AData JSON Parse (pool)` | 250,000 | **`1.089294 us`** | `2.1667%` |
| `AData JSON Dump (pool)` | 250,000 | **`657.439160 ns`** | `0.8428%` |
| `AData TOML Parse (pool)` | 60,000 | **`2.123233 us`** | `0.7134%` |
| `AData TOML Dump (pool)` | 60,000 | **`1.134735 us`** | `1.2234%` |
| `AData Flat Dump (pool)` | 250,000 | **`460.938820 ns`** | `1.7925%` |
| `Translator::get_key_value("/server/ready")` | 500,000 | **`63.625744 ns`** | `4.5459%` |
| `FlattenTranslator(JsonP)::get_key_value` | 2,500,000 | **`3.500199 ns`** | `5.7149%` |
| `FlattenTranslator(Dots)::get_key_value` | 2,500,000 | **`3.526795 ns`** | `7.3427%` |

- **PMR 画像**（`AData JSON Parse+Dump` 单次迭代）：`alloc_count=43`，`alloc_bytes=10694 B`；在 64KB 栈上 `monotonic_buffer_resource` 下平均耗时 **`2.720452 us`**（`CV: 1.9285%`）。
