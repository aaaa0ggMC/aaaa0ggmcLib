# `alib5::adata` — 多态数据树、序列化策略、Validator DSL 与 C++26 静态反射

> **头文件 / Header**: `#include <alib5/adata.h>`（聚合 `data/kernel.h`、`data/validator.h`、`data/data_json.h`、`data/data_toml.h`、`data/data_flat.h`，并在定义 `ALIB5_ENABLE_REFLECTION` 时自动包含 `data/reflect.h`）  
> **测试覆盖 / Tests**: `tests/alib5/test_adata.cpp`, `tests/alib5/test_validator.cpp`, `tests/alib5/test_reflect.cpp`, `tests/alib5/test_compact.cpp`

---

## 1. 数据树模型与标量值策略 (`kernel.h`)

`BasicAData<ValueType>` 是 `alib5` 的动态树状通用数据节点（默认别名 `AData = BasicAData<CacheValue>`），底层通过 `std::variant<std::monostate, ValueType, Object, Array>` 表示 4 种核心节点类型：

| `BasicAData::Type` | 底层存储 | 说明 |
| :--- | :--- | :--- |
| `TNull` | `std::monostate` | 空值节点；唯一允许经由 `operator=` / `operator[]` 自动提升为其他三大类的状态 |
| `TValue` | `CacheValue` / `ConstableValue` | 动态标量值（`STRING`, `INT`, `FLOATING`, `BOOL`） |
| `TObject` | `Object`（`ecs::detail::LinearStorage<data_type>` + 透明哈希 `object_mapper`） | 键值对对象（键为 `std::pmr::string`，支持 `std::string_view` 零分配查找） |
| `TArray` | `Array`（`std::pmr::vector<data_type>`） | 有序数组，支持负数索引与自动扩容（`conf_array_auto_expand = 4`） |

### 1.1 `CacheValue` vs `ConstableValue`（`AData` vs `ConstableAData`）

- **`CacheValue`（默认 `AData`）**：
  - 内部维护 `mutable std::pmr::string data` 与 `mutable bool data_dirt`。当以数值/布尔存储并调用 `to<std::string_view>()` 或 `expect<std::string_view>()` 时，会延迟同步到内部 `data` 缓存。
  - **线程安全注意**：即便仅调用 `const` 读取方法，若触发 `back_sync()` / `sync_to_string()` 仍可能修改 `mutable` 成员；因此 **`AData` 对同一实例的任何多线程访问（含只读）都必须由外部加锁**。
- **`ConstableValue`（`ConstableAData = BasicAData<ConstableValue>`）**：
  - `const` 操作绝不修改对象内部状态（数值转字符串视图借用 `thread_local` 临时缓冲 `stringify_buffer()`，注意返回的 `std::string_view` 生命周期在下一次同线程转串前有效）。
  - 跨实例 `const` 读取无数据竞争；同实例读写并发仍需外部同步。
  - 可通过 `migrate(dest, src)` / `migrate<ConstableValue>(src)` 在 `AData` 与 `ConstableAData` 之间进行迭代 BFS 迁移。

### 1.2 严格类型转换边界与安全访问

- **禁止跨大类隐式转换**：`operator=`、`operator[](key)`、`operator[](index)` 仅允许 `TNull -> 目标类型` 或同大类赋值。若对已是 `TObject` 的节点执行 `node = arr_node`（`TArray`），将直接触发 `panic_if(..., "Implicit type cast is forbidden.")`。
- **显式跨类别覆盖**：使用 `node.rewrite(val)` 可显式重置为 `TNull` 后赋值新类型（右值版本在同 `memory_resource*` 下直接移动）。
- **标量转换与探测**：
  - `to<T>()`：无副作用转换，失败时调用 `invoke_error(err_format_error, ...)`。
  - `expect<T>()`：返回 `std::pair<Result, bool>`，不触发错误回调（全串匹配校验）。
  - `try_to<T>()` / `try_expect<T>()`：若当前节点非 `TValue` 则返回 `std::nullopt`。
  - `value().transform<T>()`：原地转换标量类型并返回可写引用（如 `doc["count"].value().transform<int>()++`）。
- **结构比较 (`CompareStrategy`)**：
  - `Strict`：严格要求 `Value::Type` 与值完全一致。
  - `BoolStrict`：允许 `INT`/`FLOATING` 间比较（使用 `conf_value_compare_epsilon = 1e-12` 浮点容差），`BOOL` 仅与 `0`/`1` 匹配。
  - `Lesser`：允许数值与 `BOOL` 间按 C/C++ 布尔真值语义比较。
  - `Fuzzy`：进一步允许数字/`bool` 与字符串（如 `"true"`, `"TRUE"`, `"1"`, `"yes"`, `"YES"`）模糊比较。

### 1.3 PMR 内存隔离与树级操作

- **PMR 注入与零逃逸**：`BasicAData` 持有 `std::pmr::memory_resource* allocator`，所有子节点、`Object::children`、`Object::object_mapper`、`Array::values` 与字符串均绑定至该 `allocator`。通过 `get_allocator()` 可获取底层资源指针；`adata_from_memory<Policy>(mem, res)` 直接在指定内存池中构造并解析树。在 `alib6` 镜像验证中，`ADataTest.ZeroGlobalHeapAllocations` 全局堆逃逸为 **0**。
- **数组自动扩展**：`arr[index]` 支持负索引（`index = size + index`），写入越界容忍上限为 `values.size() + conf_array_auto_expand`（默认 `+4`），超出则 `panic`；批量预分配可使用 `arr.ensure(n)`。
- **JSON Pointer 路径跳转**：
  - `jump_ptr(path, invoke_err)`：支持 `/a/b/0` 与 RFC 6901 转义（`~0` -> `~`，`~1` -> `/`），找不到返回 `nullptr`。
  - `jump(path, invoke_err)`：返回引用，缺失则 `panicf_if`。
- **树变换操作**：
  - `merge(other, fn)`：迭代 BFS 合并（默认 `MergeOperation::Override`，也可返回 `MergeOperation::Skip`；支持右值移动）。
  - `diff(other, &added_or_modified, &src_lack_of, fn)`：迭代计算两棵树的增删改差异。
  - `prune<PruneArray>(fn)`：自底向上递归裁剪空节点（默认裁剪 `TNull`、空 `TArray` 与空 `TObject`；`PruneArray = true` 时一并清理数组内部匹配元素）。
  - `detach()`：返回独立深拷贝；同时同树自赋值/移动（如 `doc = doc["child"]`）已通过内部安全移动/克隆链保护。

---

## 2. 序列化策略 (`JSON` / `TOML` / `Flat`)

`AData` 通过编译期 Concept 区分解析与转储能力：
- `IsDataParser<T, Data>`：要求 `t.parse(std::string_view, Data&)`
- `IsDataDumper<T, Data>`：要求 `t.dump(std::pmr::string&, const Data&)`
- `IsDataPolicy<T, Data>`：`IsDataParser && IsDataDumper`

统一入口：`load_from_memory` / `load_from_entry` / `load_from_file` 与 `dump` / `dump_to_string` / `dump_to_entry` / `dump_to_file` / `str()`。

> **注意**：当前内置提供 **`data::JSON`**、**`data::TOML`** 与 **`data::Flat`** 三种策略；**YAML** 暂未提供内置策略，如需支持可通过实现满足 `IsDataPolicy` 的自定义策略类接入。

### 2.1 `data::JSON` (`include/alib5/data/data_json.h`)

基于 RapidJSON SAX 解析与 RFC 8259 合规转储，支持细粒度 `data::JSONConfig`：

| 字段 / Field | 默认值 | 说明 |
| :--- | :--- | :--- |
| `dump_indent` / `dump_indent_char` | `2` / `' '` | 缩进字符数与缩进字符 |
| `compact_lines` / `compact_spaces` | `false` / `false` | 是否省略换行 / 省略冒号等空白 |
| `ensure_ascii` | `false` | 非 ASCII 字符转义为 `\uXXXX`（含 UTF-16 代理对） |
| `warn_when_nan` | `true` | 遇到 `NaN` / `Inf` 时触发警告，并返回 `JSON::DumpResult`（`Success` / `EncounteredNAN` / `EncounteredINF`） |
| `float_precision` | `-1` | 浮点输出精度（`-1` 为默认） |
| `sort_object` | `nullptr` | 对象键排序比较器，内置 `JSONConfig::sort_asc` 与 `JSONConfig::sort_dsc` |
| `filter` | `nullptr` | 动态过滤回调 `(key, node) -> FilterOp::{Keep, Discard}` |
| `rapidjson_recursive` | `true` | `true` 使用 RapidJSON 递归解析，`false` 改用迭代模拟栈 |
| `allow_comments` | `false` | 解析时允许 JSON 注释 |

### 2.2 `data::TOML` (`include/alib5/data/data_toml.h`)

基于 `toml++` 提供完整的 **TOML 双向解析与序列化**（`parse()` 与 `dump()` / `__internal_dump()` 均已完整实现）：
- **解析 (`parse`)**：支持 TOML 表、数组、标量及日期/时间节点（日期时间转为字符串）。
- **转储 (`dump`)**：由于 TOML 规范要求顶层必须是表且无 null 字面量：
  - 根节点必须为 `AData::TObject`（否则触发 `invoke_error(err_format_error, ...)`）。
  - 序列化时遇到 `TNull` 条目会自动跳过。

### 2.3 `data::Flat` (`include/alib5/data/data_flat.h`)

将树展平为单行 `a.b=1,c=2` 文本（控制台/日志友好格式），可配置 `FlatConfig`（`key_value_sep`, `path_sep`, `item_sep`, `array_open`, `array_close`, `array_bracket`, `null_text`, `sort_keys`, `always_quote_string`, `quote_when_needed`, `float_precision`）。
- **有损提示**：解析无法区分字符串 `"123"` 与整数 `123`，亦无法区分空容器与 `null`，仅建议用于调试展示或可接受类型推断损失的场景。

```cpp
#include <alib5/adata.h>
using namespace alib5;

int main() {
    AData doc;
    doc.load_from_memory(R"({"server": {"host": "127.0.0.1", "port": 8080}, "secret": 42})");

    // 1. JSON 过滤与排序输出
    data::JSONConfig jcfg{
        .sort_object = data::JSONConfig::sort_asc,
        .filter = [](std::string_view key, const AData&) {
            return key == "secret" ? data::JSONConfig::Discard : data::JSONConfig::Keep;
        }
    };
    auto json_text = doc.str(data::JSON(jcfg));

    // 2. TOML 双向往返
    auto toml_text = doc.str(data::TOML());
    AData from_toml;
    from_toml.load_from_memory<data::TOML>(toml_text);

    // 3. Flat 单行摘要
    auto flat_text = doc.str<data::Flat>(); // "secret=42,server.host=127.0.0.1,server.port=8080"
}
```

---

## 3. Validator 与 Schema DSL 完整规范 (`validator.h`)

`Validator` 用于将描述性 `AData` Schema 编译为校验树（`Validator::from_adata`），对输入 `AData` 执行结构检查、枚举/范围/自定义函数校验以及缺失默认值注入（`Validator::validate`）。

### 3.1 权威 Validator DSL EBNF 文法

以下 EBNF 直接对应 `modules/alib5/data/validator.cpp`（`from_adata` 与 `parse_restriction`）及 `modules/alib5/aparser.cpp`（`Parser::parse`）的真实实现：

```bnf
(* 1. AData Schema 文档结构 — 由 Validator::from_adata 解析 *)
schema-doc      = schema-node ;
schema-node     = null-node
                | restriction-str
                | array-schema
                | object-schema ;

null-node       = (* AData::TNull: 跳过，保持对应 Node 不变 *) ;
restriction-str = (* AData::TValue 字符串，按 restriction-expr 解析 *) ;

(* Array 节点：长度必须 >= 1，且 element[0] 必须为 TValue *)
array-schema    = "[" , restriction-str , "]"
                | "[" , list-kw , "," , restriction-str , [ "," , list-tail ] , "]"
                | "[" , restriction-str , "," , list-tail , "]"   (* elem[0] 非 LIST/TUPLE 时简写为 LIST *)
                | "[" , tuple-kw , "," , schema-node , { "," , schema-node } , "]" ;

list-tail       = default-value   (* 当解析出的 TYPE != ARRAY 时：作为默认值并校验其 TYPE 与 ENUM *)
                | schema-node ;   (* 当解析出的 TYPE == ARRAY 时：作为元素子 Schema -> array_subs[0] *)

(* Object 节点：可选的 "[ALIB5_OBJ]" magic key 约束对象自身 *)
object-schema   = "{" , [ obj-magic-pair , "," ] , { member-pair } , "}" ;
obj-magic-pair  = '"[ALIB5_OBJ]"' , ":" , restriction-str ;  (* TYPE 只能保持 NONE 或 OBJECT *)
member-pair     = string-key , ":" , schema-node ;

(* array[0] 中的关键字不区分 ASCII 大小写 *)
list-kw         = (* case-insensitive *) "LIST" ;
tuple-kw        = (* case-insensitive *) "TUPLE" ;

(* 2. 规则表达式字符串 — 由 Parser::parse 分词后经 parse_restriction 解析 *)
(* 词法规则：
   - 空白字符分隔 token；双引号字符串 "..." 支持 '\' 转义并保留内部空格。
   - '(' 与 ')' 为 Parser 元字符，会自动切分为独立 token（因此可紧凑或带空格书写）。
   - 所有指令关键字与类型名均不区分 ASCII 大小写；遇到未知指令会主动报错返回失败。 *)
restriction-expr = [ directive , { directive } ] ;
directive        = kw-optional
                 | kw-required
                 | kw-override-conflict
                 | type-directive
                 | validate-directive
                 | enum-directive
                 | min-directive
                 | max-directive ;

kw-optional          = (* case-insensitive *) "OPTIONAL" ;
kw-required          = (* case-insensitive *) "REQUIRED" ;
kw-override-conflict = (* case-insensitive *) "OVERRIDE_CONFLICT" ;

type-directive   = (* case-insensitive *) "TYPE" , type-name ;
type-name        = (* case-insensitive *)
                   ( "NONE" | "NULL" | "INT" | "DOUBLE" | "STRING"
                   | "VALUE" | "OBJECT" | "ARRAY" | "BOOL" ) ;

validate-directive = (* case-insensitive *) "VALIDATE" , method-token , [ "(" , { arg-token } , ")" ] ;
enum-directive     = (* case-insensitive *) "ENUM" , "(" , { enum-item } , ")" ;
                   (* 将 TYPE NONE/VALUE 自动收窄为 STRING；其他 TYPE 会报错 *)
min-directive      = (* case-insensitive *) "MIN" , number-token ;
max-directive      = (* case-insensitive *) "MAX" , number-token ;
                   (* number-token 必须能解析为 double；同时存在时要求 MIN <= MAX *)

method-token     = token ;              (* 非空 Parser token *)
arg-token        = token - ")" ;        (* 除 ")" 外的任意 Parser token *)
enum-item        = token - ")" ;        (* 除 ")" 外的任意 Parser token *)
number-token     = token ;              (* 可解析为 double *)
```

### 3.2 关键语义说明

- **`TYPE VALUE`**：表示任意标量（`INT`/`DOUBLE`/`STRING`/`BOOL` 均匹配）。
- **`MIN` / `MAX` 的多态含义**：
  - 作用于 `ARRAY`：限制数组元素个数 `[min, max]`；作用于 `OBJECT`：限制成员数量；作用于 `STRING`：限制字节长度。
  - 作用于 `INT` / `DOUBLE` / `BOOL`：按 `double` 比较数值闭区间 `[min, max]`。
- **`[ALIB5_OBJ]` (`magic_key_for_schema_restr`)**：在 Object Schema 中为对象自身挂载 `OPTIONAL`、`REQUIRED`、`MIN`、`MAX`、`VALIDATE` 等约束；普通成员则继续写在对象键值对中。
- **`OPTIONAL` 与结构化子树**：可选结构体/数组在输入缺失时会补出空壳并下钻填充子字段的 `default_value`，且整个子树进入 `relaxed_missing` 模式，不会因缺席而误报子字段 `REQUIRED`。
- **`TUPLE`**：严格要求输入数组长度与元素规则数一致（`min_length = max_length = elements.size()`），超长时记录错误到 `Result` 并中止该节点而非 `panic`。
- **`VALIDATE` 自定义钩子**：通过 `emplace_validate_method(name, fn)` 注册 `bool(AData& node, std::pmr::vector<std::pmr::string>& args)`；钩子既可校验也可原位规整 `node`。未注册的钩子若 `Result::enable_missing == true` 会记录至 `Result::missings`。
- **诊断输出**：`Validator::Result` 支持 `write_to_log()` 与 `std::format("{}", result)`；`debug::print_validator(validator.root)` 可递归打印编译后的 Schema 树。

```cpp
AData schema;
schema.load_from_memory(R"({
    "[ALIB5_OBJ]": "TYPE OBJECT MIN 1",
    "mode": ["TYPE STRING ENUM ( \"fast\" \"safe\" )", "fast"],
    "port": ["TYPE INT MIN 1 MAX 65535 OVERRIDE_CONFLICT", 8080],
    "tags": ["LIST", "TYPE ARRAY MIN 1", ["TYPE STRING VALIDATE non_empty"]]
})");

Validator vl;
vl.emplace_validate_method("non_empty", [](AData& node, auto&) {
    return node.is_value() && !node.to<std::string_view>().empty();
});
auto compile_err = vl.from_adata(schema);
panic_if(!compile_err.empty(), compile_err);

AData input;
input.load_from_memory(R"({"port": "bad_type", "tags": ["prod"]})");
auto res = vl.validate(input); // port 被 OVERRIDE_CONFLICT 覆盖为 8080，mode 注入 "fast"
```

---

## 4. C++26 静态反射 (`data/reflect.h`) & 配置一条龙 (`compact/load_config.h`)

在 GCC 16 (`-std=c++26 -freflection` + `ALIB5_ENABLE_REFLECTION`) 下，`alib5` 提供基于 `<meta>` 的零侵入结构体映射：

- **核心函数**：
  - `to_adata(obj, res)`：将 C++ 结构体/容器/枚举/`std::optional` 转为 `AData`（全节点从 `res` 分配）。
  - `from_adata<T>(doc)` / `from_adata(target, doc)`：将 `AData` 反序列化为 C++ 对象（枚举支持大小写不敏感回退）。
  - `generate_schema<T>(res)`：编译期扫描类型成员及注解，自动生成可交由 `Validator::from_adata` 编译的 Schema（`std::array` 自动生成 `TUPLE`；类级成员注解写入 `[ALIB5_OBJ]`）。
  - `fill_matching(target, source)`：异类结构体按字段自动匹配填充，确定性优先级 **`Alias (3) > Rename (2) > Origin (1)`**，且校验目标可赋值/可构造。
- **注解表 (`alib5::attr`)**：
  - 通用 `[SDSc]`：`attr::rename<"new">`, `attr::alias<"a", "b">`, `attr::fill_by<"src">`（别名 `fill_from`）, `attr::element_attr<...>{...}`, `attr::skip`
  - 仅反序列化：`attr::deseri::skip`
  - 仅序列化：`attr::seri::omit_empty`, `attr::seri::skip`
  - 仅 Schema：`attr::schema::{optional, required, extra<"...">, fallback, skip, range{min, max}, validate<"fn">, validate_args<"fn", "a1">, default_value{constexpr_ref}}`
- **配置装载一条龙 (`<alib5/compact/load_config.h>`)**：
  - `compact::load_config_from_{adata,memory,entry,file}` 将 `读取 -> 解析 -> generate_schema -> compile -> validate -> from_adata` 压缩为单次调用，支持三种重载：返回 `Validator::Result`（出参 `T&`）、返回 `T`（失败通过 `invoke_error` 上报）、返回 `T` + `ErrorWrapper`。

---

## 5. 实测性能指标 (`bench5` Release `-O3 -DNDEBUG`)

| 基准项 | 测试规模 | Stage 7 优化后 (`bench5_v3`) | 凉机基线 (`bench5_after`) |
| :--- | :--- | :--- | :--- |
| `AData` 单层访问 (`Single-Level Access`) | 1,000,000 次 | `27.66 ns` (`Shortest: 19.12 ns`) | **16.24 ns** |
| `AData` 三层嵌套访问 (`3-Level Nested`) | 1,000,000 次 | `42.17 ns` (`Shortest: 31.60 ns`) | **28.50 ns** |
| `AData::jump_ptr("/metrics/limits/cpu")` *(Stage 7 零拆分扫描)* | 250,000 次 | **`83.21 ns`** (`Shortest: 66.76 ns`) | 110.52 ns |
| `AData` JSON Parse (pool) | 250,000 次 | `1.76 μs` (`Shortest: 1.24 μs`) | **1.11 μs** |
| `AData` JSON Dump (pool) | 250,000 次 | `833.42 ns` (`Shortest: 693.95 ns`) | **603.45 ns** |
| `AData` TOML Parse (pool) | 60,000 次 | `3.58 μs` (`Shortest: 2.86 μs`) | **2.24 μs** |
| `AData` TOML Dump (pool) | 60,000 次 | `1.43 μs` (`Shortest: 1.23 μs`) | **1.15 μs** |
| `AData` Flat Dump (pool) | 250,000 次 | `586.73 ns` (`Shortest: 411.24 ns`) | **382.68 ns** |
| `AData` JSON Parse+Dump PMR 画像 | 单次迭代 | `alloc_count = 37`, `alloc_bytes = 9728 B` | `alloc_count = 37`, `alloc_bytes = 9728 B` |
| `AData` JSON Parse+Dump (`new_delete` / `monotonic 64KB` / `unsync_pool`) | 30,000 次 | `4.95 μs` / `4.68 μs` / `6.01 μs` | **2.72 μs** / **2.94 μs** / **3.73 μs** |
