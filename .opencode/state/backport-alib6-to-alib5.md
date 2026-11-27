# 任务：把 alib6 新加入的 fix & feature 回移到 alib5

## 目标
将 alib6（C++26 modules，`include/alib6` + `modules/alib6`）自 2bbe77f 之后新增的修复与特性，
按 alib5（头文件库，`include/alib5` + `modules/alib5`）的风格回移，保持两库行为一致。

## 约束
- 不改动用户 WIP：`include/alib6/compact/load_config.cppm`、`modules/alib6_test/main.cpp`（禁止暂存/提交）。
- alib5 风格：`ALIB5_API`、`std::pmr` + `ALIB5_DEFAULT_MEMORY_RESOURCE`、Doxygen 注释、`.h` 自包含。

## 已完成（全部落地）
| alib6 提交 | 内容 | alib5 落点 |
| --- | --- | --- |
| 95601e8 | with_prefix 长选项不再按前缀匹配另一个长选项 | `modules/alib5/aparser.cpp` |
| 00ed09e | cmd 选项位置解析 + `--` 终止符 + 根层预扫描 | `include/alib5/acommand.h`, `modules/alib5/acommand.cpp` |
| 636e2d9 | JSON dump 转义改合法 RFC 8259 | `modules/alib5/data/json.cpp` |
| 10789c1 | reflect: SchemaRequired、对象型节点约束落 magic key；validator: relaxed_missing | `data/reflect/attributes.h`, `data/reflect/kernel.h`, `data/reflect/gen_schema.h`, `data/validator.h`, `modules/alib5/data/validator.cpp` |
| 8dc3920 + 657a5aa | fill_matching：Alias>Rename>Origin 评分 + 类型可赋值唯一填充 | 新增 `data/reflect/fill_matching.h`，改 `data/reflect/from_adata.h` |
| 28d9a34 | Validator::Result write_to_log + std::formatter | `include/alib5/data/validator.h` |
| a746101 | Flat 扁平文本策略 + IsDataPolicy 拆分 | 新增 `data/data_flat.h` + `modules/alib5/data/flat.cpp`，改 `data/kernel.h`、`adata.h` |
| 24db11b | compact load_config_from_* 流水线 | 新增 `compact/load_config.h`（+ generate_schema/to_adata 增加 allocator 形参） |
| 2bbe77f(fastfmt) | log write_to_log 快速格式化重载 | 新增 `log/fastfmt.h`（由 streamed_context.h 包含，与 alib6 `import :fastfmt` 对齐） |
| a951adc + a7e6559 | glm vec/qua write_to_log 重载（opt-in） | 新增 `log/glm_ext.h` |
| a98145c | log 模块 re-export（纯模块组织） | 不回移 |

附带的一致性修正（回移必需或 AGENTS.md §2 要求）：
- `acommand.h`：Command 增加 `memory_resource*` 构造；CommandInput 增加 root_opts/root_prefixes 引用
- `data/kernel.h`：`get_allocator()` 加 const；解析/转储 API 分别收敛到 IsDataParser/IsDataDumper
- `data_json.h` / `data_toml.h` + 实现：dump 改 const（满足 IsDataDumper）
- `streamed_context.h`：GoUniversal 重载加 `!CanForward` 约束（避免与 fastfmt 歧义，与 alib6 一致）
- `detail/aerr_id.h`：新增 `err_config_error`
- `reflect.h` / `to_adata.h` / `gen_schema.h`：`to_adata` / `generate_schema` 增加 allocator 形参

## 验收结果
- `xmake b aaaa0ggmcLib`：通过
- `xmake b gtest5 && xmake r gtest5`：39/39 通过（新增 tests/alib5 + xmake.lua gtest5 target）
- `xmake b aaaa0ggmcLib6`、`xmake b test6 && xmake r test6`：通过（alib6 未受影响）
- `xmake b bench_log`：清掉过期 BMI 缓存 `build/.gens/bench_log` 后通过

## 已知既有问题（非本次改动引入，未修复）
- alib6 `gtest6` 在 HEAD 即无法编译：`tests/alib6/test_log.cpp` 的 `fac << glm::vec3` 找不到
  `operator<<`（a951adc 把 glm 格式化迁到 opt-in `glm_ext.h` 后，自由函数无法被模块内
  `operator<<` 经 ADL 找到）。
- 主仓里缓存的旧 gtest6 二进制在 `CmdTest.DoubleDashTerminatesOptionParsing` 触发
  stack smashing（因上面那条无法重编译验证）。

## 提交拆分（已完成）
- 6c6e485 fix(cmd): 选项位置解析、"--" 终止符与长选项前缀匹配修复
- c83799b fix(data): JSON dump 转义改为合法 RFC 8259
- e96b8fc feat(data): 反射别名/fill_by/fill_matching、schema required、对象节点 magic key
- f9aa8e3 fix(data): validator 可选键缺席免检 + Result write_to_log/formatter
- a618072 feat(data): Flat 扁平化文本策略与 IsDataParser/IsDataDumper 拆分
- d4a9a2d feat(compact): load_config_from_* 配置装载流水线
- aadd295 feat(log): fastfmt 与 glm_ext write_to_log 重载
- 685b065 test(alib5): gtest5 回归测试套件 + 文档

用户 WIP（include/alib6/compact/load_config.cppm、modules/alib6_test/main.cpp）保持未暂存未提交。
任务状态：已完成并通过验收。
