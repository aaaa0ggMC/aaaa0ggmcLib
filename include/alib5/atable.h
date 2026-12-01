/**
 * @file atable.h
 * @brief 现代化表格生成与排版引擎（alib6.table 回移版，头文件式）。/ Modern table
 *        generation & layout engine (backport of alib6.table, header-only interface).
 * @author aaaa0ggmc (lovelinux@yslwd.eu.org)
 * @version 5.0
 * @date 2026-10-26
 *
 * @copyright Copyright (c) 2026
 *
 * @par 回移说明
 * 本文件是 `include/alib6/table/table.cppm` 的 alib5 头文件式回移：
 *  - 去掉 module/import，改为传统包含与 include guard；
 *  - `alib6::table` -> `alib5::table`，`alib6::log::*` 直接用 alib5 既有实现
 *    （`alib5::LogCustomTag` / `alib5::log_tag` / `alib5::log_nop` / `alib5::lot::color`，
 *    不另起一套），`alib6::perf` -> `alib5::perf`；
 *  - 行为（七个 TableConfig 预设、对齐/合并/换行/颜色标签/嵌套表格）与 alib6 完全一致，
 *    实现位于 `modules/alib5/atable.cpp`。
 *  - 顶层只导出 `alib5::Table` / `alib5::TableConfig`：`alib5::ColAlign`、`alib5::RowAlign`
 *    与 `alib5::make_table` 已被日志表格（compact/manip_table.h、compact/make_table.h）占用，
 *    故不再重复导出，沿用 `alib5::table::` 限定名（与 alib6 的 table 子命名空间一致）。
 */
#ifndef ALIB5_ATABLE_H
#define ALIB5_ATABLE_H

#include <alib5/autil.h>
#include <alib5/alogger.h>
#include <alib5/aperf.h>

#include <map>
#include <string>
#include <string_view>
#include <vector>
#include <optional>
#include <limits>
#include <tuple>
#include <type_traits>
#include <format>
#include <utility>

namespace alib5::table {

    namespace pmr = std::pmr;

    /// @brief Column horizontal alignment mode. / 列水平对齐模式。
    enum class ColAlign : u8 {
        Left,   ///< Align cell text to the left edge. / 左对齐。
        Center, ///< Center cell text horizontally. / 水平居中。
        Right   ///< Align cell text to the right edge. / 右对齐。
    };

    /// @brief Row vertical alignment mode. / 行垂直对齐模式。
    enum class RowAlign : u8 {
        Top,    ///< Align cell lines to the top edge. / 顶部对齐。
        Center, ///< Center cell lines vertically. / 垂直居中。
        Bottom  ///< Align cell lines to the bottom edge. / 底部对齐。
    };

    /**
     * @brief Line slicing and visual column-width metrics computed for a UTF-8 string. / 字符串行切片与终端视觉列宽计算信息。
     */
    struct StringCalcInfo {
        /// @brief Individual lines split on `'\\n'`. / 按 `'\\n'` 切分后的行视图列表。
        pmr::vector<std::string_view> lines;
        /// @brief Visual column width of each line. / 每一行对应的终端视觉列宽。
        pmr::vector<usize> cols;
        /// @brief Maximum visual width across all lines. / 所有行中的最大视觉列宽。
        usize max_cols{0};

        /**
         * @brief Construct StringCalcInfo using @p mem for its PMR vectors. / 使用内存资源 @p mem 构造 StringCalcInfo。
         * @param mem PMR memory resource (defaults to `get_default_resource()`). / PMR 内存资源。
         */
        explicit StringCalcInfo(memory_resource* mem = get_default_resource())
            : lines(mem), cols(mem) {}
    };

    /**
     * @brief Compute visual line count and per-line terminal display width for a UTF-8 string (CJK, Emoji, fullwidth aware). / 计算 UTF-8 字符串在终端中的真实视觉行数与列宽（精确支持中英文、CJK 汉字、Emoji 与全角符号）。
     * @param sv Input UTF-8 string view (must outlive returned `lines` views). / 输入 UTF-8 字符串视图（其生命周期需覆盖返回结果中的 `lines` 切片）。
     * @param mem PMR memory resource for the returned vectors (defaults to `get_default_resource()`). / 用于返回向量的 PMR 内存资源。
     * @return StringCalcInfo holding line slices, per-line visual widths, and maximum width. / 包含行切片、逐行列宽与最大宽度的 StringCalcInfo。
     */
    [[nodiscard]] ALIB5_API StringCalcInfo calc_string_dimensions(std::string_view sv, memory_resource* mem = get_default_resource());

    /**
     * @brief Table border glyphs, separators, padding, and default alignment settings. / 表格边框字符、分隔符、内边距与默认对齐排版配置。
     */
    struct TableConfig {
        bool enable_lborder{true};         ///< Enable left outer border. / 是否启用左外边框。
        bool enable_rborder{true};         ///< Enable right outer border. / 是否启用右外边框。
        bool enable_top_border{true};      ///< Enable top outer border. / 是否启用顶外边框。
        bool enable_bottom_border{true};   ///< Enable bottom outer border. / 是否启用底外边框。
        bool enable_mid_sep{true};         ///< Enable inner vertical column separators. / 是否启用列间垂直分隔符。
        bool enable_line_sep{true};        ///< Enable inner horizontal row separators. / 是否启用行间水平分隔线。

        std::string mid_column_sep{"│"};   ///< Inner vertical column separator glyph. / 列间垂直分隔符。
        std::string line_sep{"─"};         ///< Inner horizontal row separator glyph. / 行间水平分隔线。
        std::string mid_line_joint{"┼"};   ///< Junction glyph where row and column separators cross. / 行列分隔线交叉节点。

        std::string lborder{"│"};          ///< Left outer border glyph. / 左外边框字符。
        std::string rborder{"│"};          ///< Right outer border glyph. / 右外边框字符。
        std::string lline_joint{"├"};      ///< Left outer border junction for row separators. / 左外边框行分隔连接符。
        std::string rline_joint{"┤"};      ///< Right outer border junction for row separators. / 右外边框行分隔连接符。

        std::string top_border{"─"};       ///< Top outer border horizontal glyph. / 顶外边框水平字符。
        std::string top_joint{"┬"};        ///< Top outer border column junction glyph. / 顶外边框列连接符。
        std::string top_left{"╭"};         ///< Top-left corner glyph. / 左上角字符。
        std::string top_right{"╮"};        ///< Top-right corner glyph. / 右上角字符。

        std::string bottom_border{"─"};    ///< Bottom outer border horizontal glyph. / 底外边框水平字符。
        std::string bottom_joint{"┴"};     ///< Bottom outer border column junction glyph. / 底外边框列连接符。
        std::string bottom_left{"╰"};      ///< Bottom-left corner glyph. / 左下角字符。
        std::string bottom_right{"╯"};     ///< Bottom-right corner glyph. / 右下角字符。

        usize base_padding{1};             ///< Horizontal padding spaces on both sides of each cell. / 单元格左右基础留白空格数。
        bool wrap_new_line{false};         ///< Emit a trailing `'\\n'` after the bottom border if true. / 是否在底边框后追加换行。
        ColAlign col_align{ColAlign::Left}; ///< Default column horizontal alignment. / 默认列水平对齐模式。
        RowAlign row_align{RowAlign::Top};  ///< Default row vertical alignment. / 默认行垂直对齐模式。

        /// @brief Rounded-corner Unicode box preset (default). / 圆角边框风格（默认）。
        static ALIB5_API TableConfig unicode_rounded();
        /// @brief Classic sharp-corner Unicode box preset. / 经典直角 Unicode 边框风格。
        static ALIB5_API TableConfig unicode_box();
        /// @brief Double-line Unicode box preset. / 双线高亮边框风格。
        static ALIB5_API TableConfig double_line();
        /// @brief Dotted-separator modern style preset. / 虚线点缀风格。
        static ALIB5_API TableConfig modern_dot();
        /// @brief Markdown pipe-table compatible preset. / Markdown 表格兼容格式。
        static ALIB5_API TableConfig markdown();
        /// @brief Minimalist borderless style preset. / 极简现代风格（无外边框）。
        static ALIB5_API TableConfig minimal();
        /// @brief Pure-ASCII cross-platform terminal compatible preset. / 纯 ASCII 跨平台终端兼容风格。
        static ALIB5_API TableConfig ascii_classic();
    };

    /// @brief Zero-based `(row, col)` cell coordinates. / 单元格行列坐标。
    struct Pos {
        u32 row{0}; ///< Zero-based row index. / 行号（从 0 开始）。
        u32 col{0}; ///< Zero-based column index. / 列号（从 0 开始）。

        /// @brief Lexicographical three-way comparison by `(row, col)`. / 按 `(row, col)` 字典序三路比较。
        constexpr auto operator<=>(const Pos& other) const noexcept {
            return std::tie(row, col) <=> std::tie(other.row, other.col);
        }
        /// @brief Equality comparison of row and column indices. / 行列坐标相等性比较。
        constexpr bool operator==(const Pos& other) const noexcept {
            return row == other.row && col == other.col;
        }
    };

    /// @brief Strict-weak-order comparator ordering @ref Pos keys by `(row, col)`. / 按 `(row, col)` 排序的 @ref Pos 比较器。
    struct PosCompare {
        constexpr bool operator()(const Pos& a, const Pos& b) const noexcept {
            return std::tie(a.row, a.col) < std::tie(b.row, b.col);
        }
    };

    class Table;

    /**
     * @brief Table cell supporting streamed formatting, color/style tag injection, alignment overrides, nested tables, and multi-line layout. / 表格单元格（支持流式写入、标签注入、对齐覆盖、嵌套表格与多行排版）。
     * @note PMR: `cache_str`, `tags`, and `info` allocate using the memory resource passed to the constructor. / PMR：`cache_str`、`tags` 与 `info` 均通过构造函数传入的 `mem` 分配。
     */
    struct Cell {
        pmr::string cache_str;                      ///< Accumulated cell text buffer. / 累积的单元格文本缓冲。
        pmr::vector<alib5::LogCustomTag> tags;      ///< Inline log tags positioned within @ref cache_str. / 嵌入文本偏移处的日志标签列表。
        StringCalcInfo info;                        ///< Cached line/width metrics for @ref cache_str. / @ref cache_str 的缓存尺寸信息。
        bool calced{false};                         ///< Whether @ref info is up to date. / @ref info 缓存是否有效。
        std::optional<ColAlign> col_alignment;      ///< Optional per-cell horizontal alignment override. / 可选单元格水平对齐覆盖。
        std::optional<RowAlign> row_alignment;      ///< Optional per-cell vertical alignment override. / 可选单元格垂直对齐覆盖。

        /**
         * @brief Construct an empty Cell backed by @p mem. / 使用内存资源 @p mem 构造空单元格。
         * @param mem PMR memory resource (defaults to `get_default_resource()`). / PMR 内存资源。
         */
        explicit Cell(memory_resource* mem = get_default_resource())
            : cache_str(mem)
            , tags(mem)
            , info(mem) {}

        /// @brief Clear cell text and tags, invalidating cached dimensions. / 清空单元格文本与标签，并使尺寸缓存失效。
        void clear() {
            cache_str.clear();
            tags.clear();
            calced = false;
        }

        /// @brief Override horizontal alignment and return `*this`. / 设置单元格水平对齐方式并返回 `*this`。
        Cell& align(ColAlign ca) noexcept { col_alignment = ca; return *this; }
        /// @brief Override vertical alignment and return `*this`. / 设置单元格垂直对齐方式并返回 `*this`。
        Cell& align(RowAlign ra) noexcept { row_alignment = ra; return *this; }
        /// @brief Override both horizontal and vertical alignments and return `*this`. / 同时设置水平与垂直对齐方式并返回 `*this`。
        Cell& align(ColAlign ca, RowAlign ra) noexcept { col_alignment = ca; row_alignment = ra; return *this; }

        /// @brief Return a read-only view of @ref cache_str. / 返回单元格文本缓冲的只读视图。
        [[nodiscard]] std::string_view view() const noexcept { return cache_str; }

        /**
         * @brief Inject a `log_tag` (e.g. color/style) at the current end of @ref cache_str. / 在当前文本末尾位置注入日志标签（如颜色或样式）。
         * @param t Tag descriptor to attach. / 待注入的标签描述。
         * @return Reference to `*this`. / 返回 `*this`。
         */
        Cell& operator<<(alib5::log_tag t) {
            // alib5 的 LogCustomTag 是聚合类型（无 (cat,payload) 构造函数），逐字段赋值
            auto& tag = tags.emplace_back();
            tag.category = t.category;
            tag.payload = t.payload;
            tag.set_pos(cache_str.size());
            return *this;
        }

        /// @brief No-op stream manipulator overload; returns `*this`. / 空操作流操纵子重载，直接返回 `*this`。
        Cell& operator<<(alib5::log_nop) noexcept {
            return *this;
        }

        /// @brief Render a nested mutable `Table` directly into this cell. / 将嵌套的可变 `Table` 渲染写入当前单元格。
        Cell& operator<<(Table& inner_tbl);
        /// @brief Render a nested const `Table` directly into this cell. / 将嵌套的只读 `Table` 渲染写入当前单元格。
        Cell& operator<<(const Table& inner_tbl);

        /// @brief Replace cell content with a rendered nested mutable `Table`. / 清空当前单元格并写入嵌套可变 `Table`。
        Cell& operator=(Table& inner_tbl) {
            clear();
            return (*this << inner_tbl);
        }
        /// @brief Replace cell content with a rendered nested const `Table`. / 清空当前单元格并写入嵌套只读 `Table`。
        Cell& operator=(const Table& inner_tbl) {
            clear();
            return (*this << inner_tbl);
        }

        /**
         * @brief Stream arbitrary string-like, `write_to_log`-aware, or `std::formattable` values into this cell. / 向单元格流式追加字符串、支持 `write_to_log` 的对象或可格式化值。
         * @tparam T Value type to append. / 待追加的值类型。
         * @param val Value to format/append. / 待格式化并写入的值。
         * @return Reference to `*this`. / 返回 `*this`。
         */
        template<class T>
            requires (!std::same_as<std::decay_t<T>, alib5::log_tag> &&
                      !std::same_as<std::decay_t<T>, alib5::log_nop> &&
                      !std::same_as<std::decay_t<T>, Table>)
        Cell& operator<<(T&& val) {
            if constexpr (std::is_convertible_v<T, std::string_view>) {
                cache_str.append(std::string_view(val));
            } else if constexpr (requires(T&& v, pmr::string& s) { v.write_to_log(s); }) {
                val.write_to_log(cache_str);
            } else {
                std::format_to(std::back_inserter(cache_str), "{}", std::forward<T>(val));
            }
            calced = false;
            return *this;
        }
    };

    /**
     * @brief PMR-aware Unicode/ASCII table builder and layout renderer. / 现代化表格生成与排版器（全面支持 PMR、UTF-8 宽字符排版与嵌套表格）。
     * @note PMR & thread safety: all internal containers (`cells`, `restore_tags`, and scratch layout buffers) allocate from @ref resource. Not thread-safe for concurrent mutation or rendering. / PMR 与线程安全：内部容器与临时排版缓冲均使用 @ref resource 分配；并发修改或渲染非线程安全。
     */
    class Table {
    public:
        /// @brief Sparse PMR map storing populated cells keyed by `(row, col)`. / 基于 PMR 的稀疏单元格映射表。
        using data_t = pmr::map<Pos, Cell, PosCompare>;

        TableConfig config;                         ///< Active border, padding, and alignment settings. / 当前边框、留白与对齐配置。
        data_t cells;                               ///< Sparse cell storage. / 稀疏单元格映射表。
        memory_resource* resource;                  ///< PMR memory resource backing cells and rendering scratchpads. / 底层 PMR 内存资源。
        std::optional<Cell> default_cell;           ///< Optional default cell template (reserved). / 可选默认单元格模板（预留）。

        usize top_row{std::numeric_limits<usize>::max()};   ///< Minimum active row bound. / 当前有效起始行边界。
        usize left_col{std::numeric_limits<usize>::max()};  ///< Minimum active column bound. / 当前有效起始列边界。
        usize bottom_row{0};                                ///< Maximum active row bound (inclusive). / 当前有效结束行边界（含）。
        usize right_col{0};                                 ///< Maximum active column bound (inclusive). / 当前有效结束列边界（含）。
        bool view_fixed{false};                             ///< Whether viewport bounds were pinned via set_view(). / 是否通过 set_view() 固定了视口边界。

        pmr::vector<alib5::LogCustomTag> restore_tags;      ///< Tags appended at the end of tagged cells (defaults to color reset). / 含标签单元格末尾追加的恢复标签（默认含颜色重置）。

        /// @brief Row proxy returned by `Table::operator[](row)`. / `Table::operator[](row)` 返回的行索引代理。
        struct RowProxy {
            Table& tbl; ///< Owning Table reference. / 所属 Table 引用。
            u32 row;    ///< Target zero-based row index. / 目标行号（从 0 开始）。

            /// @brief Column/cell proxy returned by `RowProxy::operator[](col)`. / `RowProxy::operator[](col)` 返回的单元格代理。
            struct ColProxy {
                Table& tbl; ///< Owning Table reference. / 所属 Table 引用。
                u32 row;    ///< Target row index. / 目标行号。
                u32 col;    ///< Target column index. / 目标列号。

                /// @brief Access or lazily emplace the Cell at `(row, col)` using `tbl.resource`. / 获取或惰性创建 `(row, col)` 处的 Cell（使用 `tbl.resource`）。
                [[nodiscard]] Cell& get() {
                    auto [it, _] = tbl.cells.try_emplace(
                        Pos{.row = row, .col = col},
                        tbl.resource
                    );
                    return it->second;
                }

                /// @brief Override cell horizontal alignment and return `*this`. / 设置单元格水平对齐并返回 `*this`。
                ColProxy& align(ColAlign ca) { get().align(ca); return *this; }
                /// @brief Override cell vertical alignment and return `*this`. / 设置单元格垂直对齐并返回 `*this`。
                ColProxy& align(RowAlign ra) { get().align(ra); return *this; }
                /// @brief Override cell horizontal and vertical alignment and return `*this`. / 同时设置单元格水平与垂直对齐并返回 `*this`。
                ColProxy& align(ColAlign ca, RowAlign ra) { get().align(ca, ra); return *this; }

                /// @brief Clear the cell's text and tags. / 清空单元格内容与标签。
                void clear() { get().clear(); }

                /// @brief Stream @p val into the cell and return `*this`. / 向单元格流式追加 @p val 并返回 `*this`。
                template<class T>
                ColProxy& operator<<(T&& val) {
                    get() << std::forward<T>(val);
                    return *this;
                }

                /// @brief Clear the cell, stream @p val, and return `*this`. / 清空单元格后写入 @p val 并返回 `*this`。
                template<class T>
                ColProxy& operator=(T&& val) {
                    clear();
                    get() << std::forward<T>(val);
                    return *this;
                }
            };

            /// @brief Select column @p col in this row, expanding horizontal bounds unless `view_fixed`. / 选中本行第 @p col 列，未固定视口时自动扩展列边界。
            ColProxy operator[](u32 col) {
                if (!tbl.view_fixed) {
                    if (col < tbl.left_col) tbl.left_col = col;
                    if (col > tbl.right_col) tbl.right_col = col;
                }
                return ColProxy{tbl, row, col};
            }
        };

    public:
        /**
         * @brief Construct an empty Table with @p cfg and PMR memory resource @p mem. / 使用配置 @p cfg 与内存资源 @p mem 构造空表格。
         * @param cfg Table border and alignment preset (defaults to `TableConfig::unicode_rounded()`). / 表格样式与对齐配置。
         * @param mem PMR memory resource (defaults to `get_default_resource()`). / PMR 内存资源。
         */
        explicit Table(
            TableConfig cfg = TableConfig::unicode_rounded(),
            memory_resource* mem = get_default_resource()
        ) : config(cfg)
          , cells(mem)
          , resource(mem)
          , restore_tags(mem) {
            add_restore_tag(alib5::lot::color(alib5::lot::Color::None));
        }

        /**
         * @brief Construct a Table and immediately populate it via callback `fn(*this)`. / 构造表格并立即调用回调 `fn(*this)` 填充内容。
         * @tparam Fn Invocable accepting `Table&`. / 接收 `Table&` 的可调用对象类型。
         * @param fn Builder callback invoked with `*this`. / 表格构建回调。
         * @param cfg Table style preset. / 表格样式配置。
         * @param mem PMR memory resource. / PMR 内存资源。
         */
        template<class Fn>
            requires std::invocable<Fn, Table&>
        explicit Table(
            Fn&& fn,
            TableConfig cfg = TableConfig::unicode_rounded(),
            memory_resource* mem = get_default_resource()
        ) : Table(cfg, mem) {
            fn(*this);
        }

        /// @brief Select row @p row, expanding vertical bounds unless `view_fixed`. / 选中第 @p row 行，未固定视口时自动扩展行边界。
        RowProxy operator[](u32 row) {
            if (!view_fixed) {
                if (row < top_row) top_row = row;
                if (row > bottom_row) bottom_row = row;
            }
            return RowProxy{*this, row};
        }

        /**
         * @brief Pin the rendered viewport to `[row, row + row_count) x [col, col + col_count)`. / 固定表格渲染视口范围。
         * @param row Starting row index. / 起始行号。
         * @param col Starting column index. / 起始列号。
         * @param row_count Number of rows to render (0 yields an empty view). / 渲染行数（0 表示空视图）。
         * @param col_count Number of columns to render (0 yields an empty view). / 渲染列数（0 表示空视图）。
         */
        void set_view(u32 row, u32 col, u32 row_count, u32 col_count) noexcept {
            if (row_count == 0 || col_count == 0) {
                top_row = std::numeric_limits<usize>::max();
                left_col = std::numeric_limits<usize>::max();
                bottom_row = 0;
                right_col = 0;
                view_fixed = true;
                return;
            }
            top_row = row;
            left_col = col;
            bottom_row = static_cast<usize>(row) + row_count - 1;
            right_col = static_cast<usize>(col) + col_count - 1;
            view_fixed = true;
        }

        /// @brief Swap all cells between rows @p r1 and @p r2 in-place. / 原地交换第 @p r1 行与第 @p r2 行的所有单元格。
        void ALIB5_API swap_rows(u32 r1, u32 r2);
        /// @brief Swap all cells between columns @p c1 and @p c2 in-place. / 原地交换第 @p c1 列与第 @p c2 列的所有单元格。
        void ALIB5_API swap_cols(u32 c1, u32 c2);

        /**
         * @brief Register a restore tag emitted at the end of any cell containing tags. / 添加恢复标签（当单元格包含标签时在其末尾自动追加）。
         * @param tag Tag descriptor to append to @ref restore_tags. / 待追加的恢复标签。
         */
        void add_restore_tag(alib5::log_tag tag) {
            auto& t = restore_tags.emplace_back();
            t.category = tag.category;
            t.payload = tag.payload;
        }

        /**
         * @brief Render the table to a `pmr::string` using @p mem (defaults to `this->resource`). / 将表格渲染为 `pmr::string`（默认使用表格自身的 `resource`）。
         * @param mem PMR memory resource for the returned string (`nullptr` uses `this->resource`). / 返回字符串使用的 PMR 内存资源（`nullptr` 表示使用 `this->resource`）。
         * @return Rendered table string. / 渲染后的表格字符串。
         * @note Mutates lazy cell dimension caches via `const_cast` internally; not safe for concurrent `str()` calls on the same `Table` without external synchronization. / 内部通过 `const_cast` 更新单元格尺寸缓存，并发调用 `str()` 需外部同步。
         */
        [[nodiscard]] pmr::string str(memory_resource* mem = nullptr) const {
            if (!mem) mem = resource;
            pmr::string buf(mem);
            struct StringContext {
                pmr::string& s;
                void append(std::string_view sv) { s.append(sv); }
            } ctx{buf};

            const_cast<Table*>(this)->render_into_context(ctx);
            return buf;
        }

        /// @brief Append `str()` into a log-like target exposing `append()`. / 将渲染结果追加到支持 `append()` 的日志目标。
        template<class Target>
        void write_to_log(Target& tg) const {
            tg.append(str());
        }

        /// @brief StreamedContext adaptor forwarding rendered output and custom tags into @p ctx. / 流式上下文适配器，将表格内容与标签渲染输出到 @p ctx。
        template<class CTX>
        CTX&& self_forward(CTX&& ctx) {
            render_into_context(ctx);
            return std::move(ctx);
        }

        /**
         * @brief Render the table directly into @p ctx (string sink, `CellContext`, or `StreamedContext`), forwarding inline tags where supported. / 将表格直接渲染至 @p ctx，并在目标支持时同步映射与重置内联日志标签。
         * @tparam CTX Sink context type. / 目标输出上下文类型。
         * @param ctx Output context receiving chunks and optional tags. / 接收文本片段与可选标签的输出上下文。
         */
        template<class CTX>
        void render_into_context(CTX& ctx) {
            if (cells.empty()) return;
            if (right_col < left_col || bottom_row < top_row) return;

            auto access_row = [this](usize r) -> usize { return r - top_row; };
            auto access_col = [this](usize c) -> usize { return c - left_col; };

            usize total_rows = access_row(bottom_row) + 1;
            usize total_cols = access_col(right_col) + 1;

            pmr::vector<usize> col_widths(total_cols, 0, resource);
            pmr::vector<usize> row_heights(total_rows, 0, resource);

            // 预处理所有单元格字符串尺寸
            for (auto& [pos, cell] : cells) {
                if (pos.row < top_row || pos.row > bottom_row) continue;
                if (pos.col < left_col || pos.col > right_col) continue;

                if (!cell.calced) {
                    cell.info = calc_string_dimensions(cell.view(), resource);
                    cell.calced = true;
                }

                usize c_idx = access_col(pos.col);
                usize r_idx = access_row(pos.row);

                if (cell.info.max_cols > col_widths[c_idx]) {
                    col_widths[c_idx] = cell.info.max_cols;
                }
                if (cell.info.lines.size() > row_heights[r_idx]) {
                    row_heights[r_idx] = cell.info.lines.size();
                }
            }

            // 保证每行至少有高度 1
            for (auto& h : row_heights) {
                if (h == 0) h = 1;
            }

            pmr::string space_scratch(64, ' ', resource);
            pmr::string rep_scratch(resource);
            std::string_view rep_pattern{};

            auto make_spaces = [&](usize count) -> std::string_view {
                if (count == 0) return {};
                if (count > space_scratch.size()) {
                    space_scratch.resize(count, ' ');
                }
                return std::string_view(space_scratch.data(), count);
            };

            auto repeat_str = [&](std::string_view pattern, usize count) -> std::string_view {
                if (pattern.empty() || count == 0) return {};
                const usize need = pattern.size() * count;
                if (rep_pattern != pattern) {
                    rep_scratch.clear();
                    rep_pattern = pattern;
                }
                const usize current = rep_scratch.size() / pattern.size();
                if (current < count) {
                    rep_scratch.reserve(need);
                    for (usize i = current; i < count; ++i) {
                        rep_scratch.append(pattern);
                    }
                }
                return std::string_view(rep_scratch.data(), need);
            };

            auto append_chunk = [&](std::string_view s) {
                if constexpr (requires { ctx.cache_str.append(s); }) {
                    ctx.cache_str.append(s);
                } else if constexpr (requires { ctx.append(s); }) {
                    ctx.append(s);
                } else {
                    std::move(ctx) << s;
                }
            };

            // 1. 顶部边框
            if (config.enable_top_border) {
                if (config.enable_lborder) append_chunk(config.top_left);
                for (usize c = 0; c < total_cols; ++c) {
                    if (col_widths[c] == 0) continue;
                    usize seg_w = col_widths[c] + 2 * config.base_padding;
                    append_chunk(repeat_str(config.top_border, seg_w));
                    if (config.enable_mid_sep && c + 1 != total_cols) {
                        append_chunk(config.top_joint);
                    }
                }
                if (config.enable_rborder) append_chunk(config.top_right);
                append_chunk("\n");
            }

            // 2. 数据行生成
            for (usize r = 0; r < total_rows; ++r) {
                usize actual_row = top_row + r;
                usize line_count = row_heights[r];

                for (usize l = 0; l < line_count; ++l) {
                    if (config.enable_lborder) append_chunk(config.lborder);

                    for (usize c = 0; c < total_cols; ++c) {
                        usize actual_col = left_col + c;
                        usize col_w = col_widths[c];
                        if (col_w == 0) continue;

                        // 单元格 padding
                        append_chunk(make_spaces(config.base_padding));

                        auto it = cells.find(Pos{.row = static_cast<u32>(actual_row), .col = static_cast<u32>(actual_col)});
                        if (it != cells.end()) {
                            auto& cell = it->second;
                            RowAlign r_align = cell.row_alignment.value_or(config.row_align);
                            ColAlign c_align = cell.col_alignment.value_or(config.col_align);

                            usize start_l = 0;
                            usize end_l = cell.info.lines.size();
                            if (r_align == RowAlign::Bottom) {
                                start_l = line_count - cell.info.lines.size();
                                end_l = line_count;
                            } else if (r_align == RowAlign::Center) {
                                start_l = (line_count - cell.info.lines.size()) / 2;
                                end_l = start_l + cell.info.lines.size();
                            }

                            if (l >= start_l && l < end_l) {
                                usize line_idx = l - start_l;
                                std::string_view text_line = cell.info.lines[line_idx];
                                usize text_w = cell.info.cols[line_idx];

                                usize space_left = 0;
                                usize space_right = col_w >= text_w ? col_w - text_w : 0;

                                if (c_align == ColAlign::Center) {
                                    space_left = space_right / 2;
                                    space_right -= space_left;
                                } else if (c_align == ColAlign::Right) {
                                    space_left = space_right;
                                    space_right = 0;
                                }

                                if (space_left > 0) append_chunk(make_spaces(space_left));

                                // 映射并记录标签 (如颜色)
                                if constexpr (requires { ctx.tags; ctx.cache_str; }) {
                                    usize line_start_pos = 0;
                                    for (usize li = 0; li < line_idx; ++li) {
                                        line_start_pos += cell.info.lines[li].size() + 1;
                                    }
                                    usize line_end_pos = line_start_pos + text_line.size();
                                    usize base_offset = ctx.cache_str.size();

                                    for (const auto& tag : cell.tags) {
                                        usize tpos = tag.get_pos();
                                        if (tpos >= line_start_pos && tpos <= line_end_pos) {
                                            auto t = tag;
                                            t.set_pos(base_offset + (tpos - line_start_pos));
                                            ctx.tags.push_back(t);
                                        } else if (line_idx > 0 && tpos < line_start_pos) {
                                            // 前一行生效的标签，若本行前未被覆盖则延续
                                            bool overridden = false;
                                            for (const auto& next_t : cell.tags) {
                                                if (next_t.category == tag.category && next_t.get_pos() > tpos && next_t.get_pos() <= line_start_pos) {
                                                    overridden = true;
                                                    break;
                                                }
                                            }
                                            if (!overridden) {
                                                auto t = tag;
                                                t.set_pos(base_offset);
                                                ctx.tags.push_back(t);
                                            }
                                        }
                                    }
                                }

                                append_chunk(text_line);

                                // 如果注入了标签，在单元格末尾追加重置标签
                                if constexpr (requires { ctx.tags; ctx.cache_str; }) {
                                    if (!cell.tags.empty()) {
                                        usize reset_pos = ctx.cache_str.size();
                                        for (auto rtag : restore_tags) {
                                            rtag.set_pos(reset_pos);
                                            ctx.tags.push_back(rtag);
                                        }
                                    }
                                }

                                if (space_right > 0) append_chunk(make_spaces(space_right));
                            } else {
                                append_chunk(make_spaces(col_w));
                            }
                        } else {
                            append_chunk(make_spaces(col_w));
                        }

                        append_chunk(make_spaces(config.base_padding));

                        if (c + 1 < total_cols) {
                            if (config.enable_mid_sep) append_chunk(config.mid_column_sep);
                        } else {
                            if (config.enable_rborder) append_chunk(config.rborder);
                        }
                    }
                    append_chunk("\n");
                }

                // 行间分割线
                if (config.enable_line_sep && r + 1 < total_rows) {
                    if (config.enable_lborder) append_chunk(config.lline_joint);
                    for (usize c = 0; c < total_cols; ++c) {
                        if (col_widths[c] == 0) continue;
                        usize seg_w = col_widths[c] + 2 * config.base_padding;
                        append_chunk(repeat_str(config.line_sep, seg_w));
                        if (config.enable_mid_sep && c + 1 != total_cols) {
                            append_chunk(config.mid_line_joint);
                        }
                    }
                    if (config.enable_rborder) append_chunk(config.rline_joint);
                    append_chunk("\n");
                }
            }

            // 3. 底部边框
            if (config.enable_bottom_border) {
                if (config.enable_lborder) append_chunk(config.bottom_left);
                for (usize c = 0; c < total_cols; ++c) {
                    if (col_widths[c] == 0) continue;
                    usize seg_w = col_widths[c] + 2 * config.base_padding;
                    append_chunk(repeat_str(config.bottom_border, seg_w));
                    if (config.enable_mid_sep && c + 1 != total_cols) {
                        append_chunk(config.bottom_joint);
                    }
                }
                if (config.enable_rborder) append_chunk(config.bottom_right);
                if (config.wrap_new_line) append_chunk("\n");
            }
        }
    };

    inline Cell& Cell::operator<<(Table& inner_tbl) {
        struct CellContext {
            Cell& cell;
            void append(std::string_view sv) { cell.cache_str.append(sv); }
            pmr::string& cache_str;
            pmr::vector<alib5::LogCustomTag>& tags;
        } ctx{*this, cache_str, tags};
        inner_tbl.render_into_context(ctx);
        calced = false;
        return *this;
    }

    inline Cell& Cell::operator<<(const Table& inner_tbl) {
        return (*this << const_cast<Table&>(inner_tbl));
    }

    // ==================== 基准测试结果表格生成助手 ====================

    /**
     * @brief Build a structured Table summarizing multiple `BenchmarkResults` entries. / 将多个 BenchmarkResults 生成结构化统计表格。
     * @tparam Fn Optional post-build callback type (`Fn(Table&)`). / 可选成品表格回调类型。
     * @tparam ForwardFn Optional callback type invoked before @p fn (`ForwardFn(Table&)`). / 可选前向追加回调类型。
     * @param results Vector of benchmark results to tabulate. / 基准测试结果集合。
     * @param fn Optional callback invoked with the populated Table. / 可选回调，接收填充完毕的表格。
     * @param ifwd Optional callback invoked prior to @p fn to inject extra rows/columns. / 可选回调，在 @p fn 之前注入额外行列。
     * @param cfg Table style configuration (defaults to `TableConfig::unicode_rounded()`). / 表格样式配置。
     * @param mem PMR memory resource for the returned Table (defaults to `get_default_resource()`). / 表格使用的 PMR 内存资源。
     * @return Constructed `Table`. / 构造完成的 `Table`。
     */
    template<class Fn = std::nullptr_t, class ForwardFn = std::nullptr_t>
    inline Table make_table(
        const std::vector<alib5::perf::BenchmarkResults>& results,
        Fn&& fn = nullptr,
        ForwardFn&& ifwd = nullptr,
        TableConfig cfg = TableConfig::unicode_rounded(),
        memory_resource* mem = get_default_resource()
    ) {
        Table table(cfg, mem);
        table.config.col_align = ColAlign::Center;
        table.config.row_align = RowAlign::Center;

        if (results.empty()) return table;

        // 表头
        table[0][0] << alib5::lot::color(alib5::lot::Color::Blue, alib5::lot::Color::None, alib5::lot::Style::Bold) << "Test";
        table[0][1] << "TimeCost";
        table[0][2] << "RunTimes";
        table[0][3] << "Average";
        table[0][4] << "ShortestAvg";
        table[0][5] << "LongestAvg";
        table[0][6] << "Stddev";
        table[0][7] << "CV";

        u32 current_row = 1;
        for (const auto& r : results) {
            if (r.results.empty()) continue;
            auto info = r.calculate();

            std::string fmt = std::format("{{:.{}f}}", r.m_precision);

            table[current_row][0] << alib5::lot::color(alib5::lot::Color::Blue) << r.m_name;
            table[current_row][1] << alib5::time::normalize_elapse(info.sum);
            table[current_row][2] << info.times;
            table[current_row][3] << alib5::time::normalize_elapse(info.global_aver);
            table[current_row][4] << alib5::time::normalize_elapse(info.shortest_avg);
            table[current_row][5] << alib5::time::normalize_elapse(info.longest_avg);
            table[current_row][6] << std::vformat(fmt, std::make_format_args(info.stddev));
            table[current_row][7] << std::format("{:.2f}%", info.cv);

            ++current_row;
        }

        if constexpr (std::invocable<ForwardFn, Table&>) {
            ifwd(table);
        }
        if constexpr (std::invocable<Fn, Table&>) {
            fn(table);
        }

        return table;
    }

    /**
     * @brief Convenience overload rendering a single `BenchmarkResults` into a Table. / 便捷重载：将单个 BenchmarkResults 渲染为表格。
     * @tparam Fn Optional callback type (`Fn(Table&)`). / 可选回调类型。
     * @param result Single benchmark result to tabulate. / 单个基准测试结果。
     * @param fn Optional callback invoked with the populated Table. / 可选表格回调。
     * @param cfg Table style configuration. / 表格样式配置。
     * @param mem PMR memory resource for the returned Table. / PMR 内存资源。
     * @return Constructed `Table`. / 构造完成的 `Table`。
     */
    template<class Fn = std::nullptr_t>
    inline Table make_table(
        const alib5::perf::BenchmarkResults& result,
        Fn&& fn = nullptr,
        TableConfig cfg = TableConfig::unicode_rounded(),
        memory_resource* mem = get_default_resource()
    ) {
        std::vector<alib5::perf::BenchmarkResults> vec = {result};
        return make_table(vec, std::forward<Fn>(fn), nullptr, cfg, mem);
    }

    /**
     * @brief Build a comparison Table contrasting two `BenchmarkResults` with a relative-diff row. / 生成两个 BenchmarkResults 的对比表格并附带相对差异行。
     * @tparam Fn Optional callback type (`Fn(Table&)`). / 可选回调类型。
     * @param a First benchmark result (baseline candidate A). / 第一个基准测试结果。
     * @param b Second benchmark result (reference B). / 第二个基准测试结果。
     * @param precision Reserved precision parameter (percentage diff formats with 2 decimals). / 保留精度参数。
     * @param fn Optional callback invoked with the populated Table. / 可选表格回调。
     * @param cfg Table style configuration. / 表格样式配置。
     * @param mem PMR memory resource for the returned Table. / PMR 内存资源。
     * @return Constructed comparison `Table`. / 构造完成的对比表格。
     */
    template<class Fn = std::nullptr_t>
    inline Table make_table_compare(
        const alib5::perf::BenchmarkResults& a,
        const alib5::perf::BenchmarkResults& b,
        usize precision = 4,
        Fn&& fn = nullptr,
        TableConfig cfg = TableConfig::unicode_rounded(),
        memory_resource* mem = get_default_resource()
    ) {
        std::vector<alib5::perf::BenchmarkResults> results = {a, b};
        return make_table(results, std::forward<Fn>(fn), [&](Table& tbl) {
            auto calc_a = a.calculate();
            auto calc_b = b.calculate();

            u32 diff_row = 3;
            tbl[diff_row][0] << alib5::lot::color(alib5::lot::Color::Cyan, alib5::lot::Color::None, alib5::lot::Style::Bold)
                             << "Relative Diff (A vs B)";
            tbl[diff_row][1] << "-";
            tbl[diff_row][2] << "-";

            auto format_diff = [](double val_a, double val_b, bool lower_is_better = true) -> std::string {
                if (val_b == 0.0) return "-";
                double rel = (1.0 - (val_a / val_b)) * 100.0;
                return std::format("{:+.2f}%", rel);
            };

            tbl[diff_row][3] << format_diff(calc_a.global_aver, calc_b.global_aver, true);
            tbl[diff_row][4] << format_diff(calc_a.shortest_avg, calc_b.shortest_avg, true);
            tbl[diff_row][5] << format_diff(calc_a.longest_avg, calc_b.longest_avg, true);
            tbl[diff_row][6] << "-";
            tbl[diff_row][7] << format_diff(calc_a.cv, calc_b.cv, true);
        }, cfg, mem);
    }

    /**
     * @brief Benchmark two callables back-to-back and render a comparison Table. / 即时压测两个可调用对象并生成对比表格。
     * @tparam Times Iterations per turn (default 1000). / 每轮迭代次数（默认 1000）。
     * @tparam Turns Number of repeated turns (default 10). / 重复轮数（默认 10）。
     * @tparam Fn1 First callable type. / 第一个被测可调用对象类型。
     * @tparam Fn2 Second callable type. / 第二个被测可调用对象类型。
     * @tparam Fn Optional post-build callback type. / 可选表格回调类型。
     * @param name1 Display name for @p fn1. / @p fn1 显示名称。
     * @param fn1 First callable to benchmark. / 第一个被测可调用对象。
     * @param name2 Display name for @p fn2. / @p fn2 显示名称。
     * @param fn2 Second callable to benchmark. / 第二个被测可调用对象。
     * @param precision Reserved precision parameter forwarded to make_table_compare(). / 传递给 make_table_compare() 的精度参数。
     * @param fn Optional callback invoked with the built Table. / 可选表格回调。
     * @param cfg Table style configuration. / 表格样式配置。
     * @param mem PMR memory resource for the returned Table. / PMR 内存资源。
     * @return Constructed comparison `Table`. / 构造完成的对比表格。
     */
    template<usize Times = 1000, usize Turns = 10, class Fn1, class Fn2, class Fn = std::nullptr_t>
    inline Table make_table_compare_bench(
        std::string_view name1,
        Fn1&& fn1,
        std::string_view name2,
        Fn2&& fn2,
        usize precision = 4,
        Fn&& fn = nullptr,
        TableConfig cfg = TableConfig::unicode_rounded(),
        memory_resource* mem = get_default_resource()
    ) {
        auto res1 = alib5::perf::bench(name1, Times, Turns, std::forward<Fn1>(fn1));
        auto res2 = alib5::perf::bench(name2, Times, Turns, std::forward<Fn2>(fn2));
        return make_table_compare(res1, res2, precision, std::forward<Fn>(fn), cfg, mem);
    }

} // namespace alib5::table

namespace alib5 {
    using Table = alib5::table::Table;
    using TableConfig = alib5::table::TableConfig;
}

namespace std {
    /// @brief `std::formatter` specialization rendering `alib5::table::Table` via `tbl.str()`. / 将 `alib5::table::Table` 经 `tbl.str()` 格式化的 `std::formatter` 特化。
    template<>
    struct formatter<alib5::table::Table> : formatter<string_view> {
        auto format(const alib5::table::Table& tbl, format_context& ctx) const {
            auto s = tbl.str();
            return formatter<string_view>::format(s, ctx);
        }
    };
}

#endif
