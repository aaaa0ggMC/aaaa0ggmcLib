# 现代化表格渲染引擎 (`alib6.table`)

> 🧭 [alib6 总览](./index.md) · [仓库文档首页](../index.md) · [全维性能基准](../benchmarks.md)

`alib6.table` 是主力生产库 `alib5` 表格引擎的 **C++26 模块化前瞻移植版（Forecast Port）**，支持通过 `import alib6;` 或独立子模块 `import alib6.table;` 引入。它提供了全套 Unicode/ASCII 边框预设、UTF-8 视觉宽度测量（精确处理 CJK 全角字符、Emoji 与组合音标）、多行单元格对齐、日志自定义标签（`log_tag`）跨行透传、任意深度嵌套子表格以及全链路 PMR 缓冲复用。

---

## 1. 模块与导出符号 (`alib6.table`)

| 类别 | 导出符号（位于 `alib6::table` 并重导出至 `alib6`） | 说明 |
| :--- | :--- | :--- |
| **对齐枚举** | `ColAlign` (`Left`, `Center`, `Right`), `RowAlign` (`Top`, `Center`, `Bottom`) | 列水平对齐与行垂直对齐模式 |
| **宽度计算** | `StringCalcInfo`, `calc_string_dimensions(sv, mem)` | UTF-8 多行拆分与终端显示列宽测量 |
| **边框配置** | `TableConfig` | 7 套内置边框预设及细粒度边框/内边距开关 |
| **坐标与单元格** | `Pos`, `PosCompare`, `Cell` | 稀疏坐标键、支持流式写入/标签/嵌套表的单元格 |
| **核心渲染器** | `Table`, `std::formatter<alib6::table::Table>` | 稀疏矩阵构建、视图裁剪、行列交换与排版渲染 |
| **基准表助手** | `make_table`, `make_table_compare`, `make_table_compare_bench` | 将 `alib6::perf::BenchmarkResults` 渲染为统计对比表 |

---

## 2. `TableConfig` 边框预设与排版配置

`TableConfig` 提供 **7 个**静态预设工厂方法（`include/alib6/table/table.cppm` / `modules/alib6/table/table.cpp`）：

| 预设方法 | 风格说明 | 外框示例 |
| :--- | :--- | :--- |
| `TableConfig::unicode_rounded()` | **默认**圆角 Unicode 边框 | `╭─┬─╮` / `╰─┴─╯` |
| `TableConfig::unicode_box()` | 经典直角 Unicode 边框 | `┌─┬─┐` / `└─┴─┘` |
| `TableConfig::double_line()` | 双线高亮 Unicode 边框 | `╔═╦═╗` / `╚═╩═╝` |
| `TableConfig::modern_dot()` | 粗外框配点线内分割 | `┏━┳━┓` / `┗━┻━┛` |
| `TableConfig::markdown()` | Markdown 管道表格（关闭顶底边框） | `\| col \| col \|` |
| `TableConfig::minimal()` | 极简无外框风格（`base_padding = 2`） | 无左右/顶底外框 |
| `TableConfig::ascii_classic()` | 纯 ASCII 跨平台兼容风格 | `+-+-+` / `\|` |

常用排版控制字段：
- `base_padding`（默认 `1`）：单元格左右内边距空格数。
- `wrap_new_line`（默认 `false`）：是否在底部边框后额外追加换行符 `\n`。
- `col_align`（默认 `ColAlign::Left`）与 `row_align`（默认 `RowAlign::Top`）：全局默认对齐策略。
- `enable_lborder` / `enable_rborder` / `enable_top_border` / `enable_bottom_border` / `enable_mid_sep` / `enable_line_sep`：边框与分隔线独立开关。

---

## 3. 核心 API 与使用模式

### 3.1 基础建表、多行对齐与嵌套子表格

`Table` 内部使用 `pmr::map<Pos, Cell, PosCompare>` 稀疏存储单元格，可通过 `tbl[row][col]` 按需访问和构造：

```cpp
import std;
import alib6;

using namespace alib6;

int main() {
    // 1. 创建圆角 Unicode 表格（默认使用 get_default_resource()）
    Table tbl(TableConfig::unicode_rounded());
    tbl[0][0] = "模块名";
    tbl[0][1] = "功能特性";
    tbl[0][2] = "健康度";

    tbl[1][0] = "alib6.core";
    tbl[1][1] = "PMR 内存 / ErrorWrapper / 路由与解析";
    tbl[1][2] = "100% ✓";

    // 2. 多行单元格与单元格级对齐覆盖
    tbl[2][0] = "alib6.table";
    tbl[2][1] = "多行排版\nCJK 宽度校准\n嵌套表格支持";
    tbl[2][2] = "100% 🚀";
    tbl[2][2].align(ColAlign::Center, RowAlign::Center);

    // 3. 创建嵌套子表格
    Table sub_tbl(TableConfig::unicode_box());
    sub_tbl[0][0] = "指标"; sub_tbl[0][1] = "数值";
    sub_tbl[1][0] = "延迟"; sub_tbl[1][1] = "1.42us";
    sub_tbl[2][0] = "分配"; sub_tbl[2][1] = "7 allocs";

    tbl[3][0] = "子系统详情";
    tbl[3][1] = sub_tbl;
    tbl[3][2] = "运行中 🟢";

    // 4. std::format / std::println 直接输出（或调用 tbl.str()）
    std::println("{}", tbl);
    return 0;
}
```

### 3.2 视图窗口 (`set_view`)、行列交换与日志颜色透传

- **视图窗口裁剪**：`tbl.set_view(row, col, row_count, col_count)` 锁定渲染窗口；当 `row_count == 0 || col_count == 0` 时安全收口为空视图（无符号减法零下溢）。
- **行列交换**：`tbl.swap_rows(r1, r2)` 与 `tbl.swap_cols(c1, c2)` 直接抽取并重插红黑树节点，避免单元格字符串和标签拷贝。
- **日志颜色与标签续传**：向 `Cell` 写入 `alib6::log::log_tag`（如 `alib6::log::color(alib6::log::Color::Green)`）后，`Table` 在接入 `Logger` 上下文渲染（`fac << tbl << alib6::log::endlog`）时会自动：
  1. 在每行正确位置重映射标签偏移，跨行延续未被覆盖的样式标签；
  2. 在单元格内容末尾注入 `restore_tags`（构造函数默认预置 `Color::None` 重置标签，可通过 `add_restore_tag()` 追加）。
- **`Cell` 流式追加**：向 `Cell` 追加内容（`log_tag`、嵌套 `Table` 或泛型值）时会自动重置 `calced = false`，确保后续渲染精确重新测量宽度。

### 3.3 性能对比表生成助手 (`make_table*`)

`alib6.table` 与 `alib6.perf` 联动，可直接把基准结果渲染为终端统计表：

```cpp
import std;
import alib6;

int main() {
    auto r1 = alib6::perf::bench("FastPath", 1000, 10, [] {
        int x = 1 + 1;
        alib6::perf::do_not_optimize(x);
    });
    auto r2 = alib6::perf::bench("SlowPath", 1000, 10, [] {
        int y = 2 * 3;
        alib6::perf::do_not_optimize(y);
    });

    // 生成带 Relative Diff (A vs B) 对比行的统计表格
    auto cmp_tbl = alib6::make_table_compare(r1, r2);
    std::println("{}", cmp_tbl);
    return 0;
}
```

---

## 4. PMR 内存隔离与缓冲复用架构

`Table`、`Cell` 与 `StringCalcInfo` 全链路接受 `memory_resource* mem = get_default_resource()`：

- **零每格临时堆分配**：在 `render_into_context()` 内部，`col_widths`、`row_heights`、`space_buf`（空格复用缓冲）与 `rep_buf`（横线分隔符复用缓冲）全部绑定 `this->resource`，渲染过程中按需扩容并跨单元格复用。
- **`str(memory_resource* mem = nullptr)`**：传入非空 `mem` 时将输出字符串分配至指定资源池；传入 `nullptr` 时自动沿用表格自身的 `resource`。

```cpp
#include <memory_resource>
#include <array>
import alib6;

void render_with_stack_arena() {
    std::array<std::byte, 16384> buf{};
    std::pmr::monotonic_buffer_resource arena(buf.data(), buf.size());

    alib6::Table tbl(alib6::TableConfig::unicode_rounded(), &arena);
    tbl[0][0] = "Key";
    tbl[0][1] = "Value";
    tbl[1][0] = "Status";
    tbl[1][1] = "Zero-Leak PMR";

    auto rendered = tbl.str(&arena);
}
```

> 单测 `TableTest.PMRMemoryIsolationAndLeakCheck`（`tests/alib6/test_table.cpp`）验证了 `Table` 构造、填充、渲染与析构后 `CountingMemoryResource::live_bytes() == 0` 且无泄漏。

---

## 5. GCC 16.2.1 性能基准与 PMR 分配画像

测试环境：Arch Linux x86_64 · AMD Ryzen 9 8945HX · `g++ (GCC) 16.2.1 20260810` (`-std=c++26 -freflection`, XMake Release `-O3 -DNDEBUG`)。完整数据见 [`bench6_after.txt`](../benchmarks.md)。

| 基准项 | 测试规模 | `alib6` 平均耗时 | `alib6` CV | `alib5` 对照均值 |
| :--- | :--- | :--- | :--- | :--- |
| `Table 5x4 Render (pool)` | 60,000 次 | **1.423055 us** | `4.1648%` | `1.117380 us` |
| `Table 50x6 CJK Multiline Render (pool)` | 6,000 次 | **26.700106 us** | `3.2076%` | `19.035201 us` |

- **PMR 分配画像**（`Table 10x4 Render` 单次迭代，来自 `benchmarks/alib6/main.cpp`）：
  - `alloc_count = 7`
  - `alloc_bytes = 4579 B`
  - （与 `alib5` `Table 10x4 Render` 的 `alloc_count=7, alloc_bytes=4579 B` 完全一致，验证缓冲复用优化已实现同级别最小分配次数。）
