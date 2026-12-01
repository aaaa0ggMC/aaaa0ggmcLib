/**
 * @file manip_table.h
 * @author aaaa0ggmc (lovelinux@yslwd.eu.org)
 * @brief ASCII table manipulator for the logger: multi-line cells, colors, nesting and alignment. / 一个简单的表格系统,用于logger显示表格数据,支持多行,颜色,嵌套,对齐等功能
 * @version 5.0
 * @date 2026-03-20
 * 
 * @copyright Copyright (c) 2026
 * 
 */
#ifndef ALIB5_LOG_MANIP_TABLE
#define ALIB5_LOG_MANIP_TABLE
#include <alib5/autil.h>
#include <alib5/log/manipulator.h>
#include <alib5/log/streamed_context.h>
#include <alib5/log/kernel.h>
#include <map>
#include <cstdlib>

namespace alib5{
    /**
     * @brief Line and column width metrics computed for a cell's text content. / 字符串换行切片与行/列显示宽度统计信息。
     */
    struct StringCalcInfo{
        /// @brief Individual lines split on `'\\n'`. / 按 `'\\n'` 切分后的每一行视图。
        std::vector<std::string_view> lines;
        /// @brief Display width (column count) of each line. / 每一行占用的显示宽度。
        std::vector<size_t> cols;
        /// @brief Maximum display width across all lines in @ref cols. / @ref cols 中的最大宽度。
        size_t max_cols;
    };
    /**
     * @brief Default ASCII/UTF-8 byte-based line & width calculator. / 默认字符串尺寸计算函数（当前按字节宽度计算）。
     * @param sv Input string view to measure. / 待测量的字符串视图。
     * @return Computed StringCalcInfo metrics. / 计算得到的行列尺寸信息。
     */
    StringCalcInfo ALIB5_API _default_string_calc(std::string_view sv);

    /// @brief Horizontal alignment mode within a table column. / 表格列水平对齐方式。
    enum class ColAlign{
        Left,   ///< Align cell text to the left edge. / 左对齐。
        Center, ///< Center cell text horizontally. / 水平居中。
        Right   ///< Align cell text to the right edge. / 右对齐。
    };
    /// @brief Vertical alignment mode within a table row. / 表格行垂直对齐方式。
    enum class RowAlign{
        Top,    ///< Align cell lines to the top edge. / 顶部对齐。
        Center, ///< Center cell lines vertically. / 垂直居中。
        Bottom  ///< Align cell lines to the bottom edge. / 底部对齐。
    }; 

    struct log_table;
    namespace detail{
        /**
         * @brief Mock LogFactory bridging cell StreamedContext formatting to an owning LogFactory's PMR pools. / 模拟 LogFactory，使单元格流式上下文复用宿主 LogFactory 的 PMR 内存池与格式化配置。
         */
        struct LogTableMockFactory{
            /// @brief Backing real LogFactory reference. / 宿主真实 LogFactory 引用。
            LogFactory & fac;

            /// @brief Construct a mock factory wrapping @p real. / 构造包装 @p real 的模拟工厂。
            LogTableMockFactory(LogFactory & real)
            :fac(real){}

            /// @brief Forward message string allocator from the backing logger. / 返回宿主 Logger 的消息字符串分配器。
            auto& get_msg_str_alloc(){
                return fac.logger.msg_str_alloc;
            }
            /// @brief Forward tag vector allocator from the backing logger. / 返回宿主 Logger 的标签向量分配器。
            auto& get_tag_alloc(){
                return fac.logger.tag_alloc;
            }
            /// @brief Forward message formatting config from the backing LogFactory. / 返回宿主 LogFactory 的消息配置。
            auto& get_msg_config(){
                return fac.cfg.msg;
            }

            /// @brief No-op sink preventing StreamedContext destruction from emitting independent log records. / 空写出接口，防止单元格临时上下文析构时独立触发日志输出。
            bool log_pmr(int level,std::pmr::string & pmr_data,const LogMsgConfig & mcfg,std::pmr::vector<LogCustomTag> & tags){
                return false;
            }
        };

        /**
         * @brief Single cell entry holding formatted text, custom tags, and cached line metrics. / 单个表格单元格，保存流式上下文、标签与尺寸缓存。
         */
        struct Item{
            // 十分不建议直接使用context
            /// @brief Embedded streamed formatting context (avoid touching directly). / 内嵌流式格式化上下文（不建议直接外部操作）。
            StreamedContext<detail::LogTableMockFactory> context;
            /// @brief Cached line/width metrics for @ref context.cache_str. / 对缓存文本计算得到的行列尺寸信息。
            StringCalcInfo info;
            /// @brief Whether @ref info is up to date. / @ref info 是否已计算有效。
            bool calced = false;

            /// @brief Optional per-cell horizontal alignment override. / 可选单元格级水平对齐覆盖。
            std::optional<ColAlign> col_align;
            /// @brief Optional per-cell vertical alignment override. / 可选单元格级垂直对齐覆盖。
            std::optional<RowAlign> row_align;

            /// @brief Construct an empty Item bound to @p fac. / 构造绑定到 @p fac 的单元格条目。
            Item(detail::LogTableMockFactory & fac)
            :context(0,fac){}

            /**
             * @brief Stream @p val into this cell's formatting context, resetting `context_used` if needed. / 向单元格写入 @p val，必要时复位 `context_used` 状态。
             * @tparam T Streamable value or manipulator type. / 可流式写入的值或操纵子类型。
             * @param val Value or tag to append. / 待写入的值或标签。
             * @return Reference to `*this`. / 返回 `*this`。
             */
            template<class T>
            Item& operator<<(T && val){
                // 复位context
                // 几乎没有人会在表格里面endlog吧,太不合理了
                if(context.context_used)[[unlikely]] context.context_used = false;
                std::move(context) << std::forward<T>(val);
                return *this;
            }

            /// @brief Return a read-only view of the cell's rendered text buffer. / 返回单元格当前文本缓冲的只读视图。
            std::string_view view() const { return context.cache_str; }
        };

        /// @brief Packed `(row, col)` cell coordinate union. / 压缩表示 `(row, col)` 的单元格坐标联合体。
        union Pos {
            uint64_t composed { 0 }; ///< Packed 64-bit representation. / 64 位组合键。
            struct {
                uint32_t row; ///< Zero-based row index. / 从 0 开始的行号。
                uint32_t col; ///< Zero-based column index. / 从 0 开始的列号。
            };

            /// @brief Three-way lexicographical comparison by `(row, col)`. / 按 `(row, col)` 字典序三路比较。
            auto operator<=>(const Pos & a){
                return std::tie(row,col) <=> std::tie(a.row,a.col);
            }
        };
        /// @brief Strict weak ordering comparator for @ref Pos ordered by `(row, col)`. / 按 `(row, col)` 排序的 @ref Pos 比较器。
        struct PosCompare{
            bool operator()(const Pos & a,const Pos b) const {
                return std::tie(a.row, a.col) < std::tie(b.row, b.col);
            }
        };
        /// @brief PMR-backed sparse cell map ordered by `(row, col)`. / 基于 PMR 的稀疏单元格映射表。
        using data_t = std::pmr::map<
            Pos,
            detail::Item,
            PosCompare
        >;

        /**
         * @brief Mutable builder proxy passed to OperatorFn for populating cells, alignments, and view bounds. / 传递给 OperatorFn 的表格构建代理，用于写入单元格、设置对齐与固定视图边界。
         */
        struct Operator{
        private:
            friend class alib5::log_table;

            data_t & data;
            std::optional<detail::LogTableMockFactory> factory;
            size_t top { std::variant_npos };
            size_t left { std::variant_npos };
            size_t right { 0 };
            size_t bottom { 0 };
            bool view_fixed { false };
            std::optional<Item> default_value;

        public:
            /// @brief Construct an Operator manipulating @p data. / 构造操作 @p data 的表格构建代理。
            Operator(data_t & data)
            :data(data){}
            
            /// @brief Row proxy returned by `Operator::operator[](row)`. / `Operator::operator[](row)` 返回的行代理。
            struct Row{
            private:
                Operator & op;
                uint32_t row;
            public:
                /// @brief Construct a Row proxy for @p r. / 构造指向第 @p r 行的行代理。
                Row(uint32_t r,Operator& op)
                :row(r)
                ,op(op){}

                /// @brief Column/cell proxy returned by `Row::operator[](col)`. / `Row::operator[](col)` 返回的单元格代理。
                struct Col{
                private:
                    Operator & op;
                    uint32_t row;
                    uint32_t col;
                public:

                    /// @brief Construct a Col proxy for cell `(row, col)`. / 构造指向 `(row, col)` 的单元格代理。
                    Col(uint32_t row,uint32_t col,Operator & op)
                    :row(row),col(col),op(op){}
                
                    /// @brief Access (or lazily emplace) the underlying Item at `(row, col)` or the placeholder slot. / 获取或惰性创建 `(row, col)`（或占位格）对应的 Item。
                    detail::Item& get(){
                        if(row == std::numeric_limits<uint32_t>::max() ||
                           col == std::numeric_limits<uint32_t>::max()
                        ){
                            return op.get_placeholder_item();
                        }else{
                            auto [it, _] = op.data.try_emplace(
                                Pos{.row = row, .col = col}, 
                                *op.factory
                            );
                            return it->second;
                        }
                    }

                    /// @brief Override horizontal alignment for this cell. / 覆盖本单元格的水平对齐方式。
                    auto& col_align(ColAlign align){
                        get().col_align.emplace(align);
                        return *this;
                    }

                    /// @brief Override vertical alignment for this cell. / 覆盖本单元格的垂直对齐方式。
                    auto& row_align(RowAlign align){
                        get().row_align.emplace(align);
                        return *this;
                    }
                    
                    /// @brief Clear cell text, tags, and formatting state. / 清空单元格文本、标签与格式状态。
                    void clear(){
                        auto & v = get();
                        v.context.tags.clear();
                        v.context.cache_str.clear();
                        v.context.fmt_tmp = true;
                        v.context.fmt_str = "";
                    }

                    /// @brief Replace cell contents with string-like @p val. / 用类字符串 @p val 覆盖写入本单元格。
                    template<IsStringLike T>
                    auto& operator=(T && val){
                        clear();
                        get().context.cache_str = std::string_view(val);
                        return *this;
                    }

                    /// @brief Stream @p val into this cell. / 向本单元格流式追加 @p val。
                    template<class T>
                    auto& operator<<(T && val){
                        return (get() << std::forward<T>(val));
                    }
                };

                /// @brief Select column @p i in this row, expanding horizontal bounds unless view is fixed. / 选中本行第 @p i 列，未固定视图时自动扩展列边界。
                Col operator[](uint32_t i){
                    if(!op.view_fixed){
                        if(i < op.left)op.left = i;
                        if(i > op.right)op.right = i;
                    }
                    return Col(row,i,op);
                }
            };

            /// @brief Select row @p i, expanding vertical bounds unless view is fixed. / 选中第 @p i 行，未固定视图时自动扩展行边界。
            Row operator[](uint32_t i){
                if(!view_fixed){
                    if(i < top)top = i;
                    if(i > bottom)bottom = i;
                }
                return Row(i,*this);
            }

            /**
             * @brief Fix the rendered rectangular viewport to `[row, row + row_l] x [col, col + col_l]`. / 固定表格渲染视口范围。
             * @param row Top row index. / 起始行索引。
             * @param col Left column index. / 起始列索引。
             * @param row_l Row span offset added to @p row to form @ref bottom. / 加到 @p row 上形成 @ref bottom 的行跨度偏移。
             * @param col_l Column span offset added to @p col to form @ref right. / 加到 @p col 上形成 @ref right 的列跨度偏移。
             */
            void set_view(uint32_t row,uint32_t col,uint32_t row_l,uint32_t col_l){
                top = row;
                left = col;
                right = col + col_l;
                bottom = row + row_l;

                view_fixed = true;
            }

            /**
             * @brief Swap all populated cells between @p row_a and @p row_b in-place by re-keying map nodes. / 通过重设 map 节点键，原地交换 @p row_a 与 @p row_b 的所有单元格。
             * @param row_a First row index. / 第一个行索引。
             * @param row_b Second row index. / 第二个行索引。
             */
            void swap_rows(uint32_t row_a, uint32_t row_b){
                if(row_a == row_b)return;
                uint32_t start_row = std::min(row_a, row_b);
                uint32_t end_row = std::max(row_a, row_b);

                if(!view_fixed){
                    top = std::min({(uint32_t)top, row_a, row_b});
                    bottom = std::max({(uint32_t)bottom, row_a, row_b});
                }

                std::vector<data_t::node_type> nodes_a;
                std::vector<data_t::node_type> nodes_b;
                for(auto it = data.lower_bound(Pos{.row = start_row, .col = 0}); 
                    it != data.end() && it->first.row <= end_row;){
                    if(it->first.row == row_a){
                        auto node = data.extract(it++);
                        node.key().row = row_b;
                        nodes_a.push_back(std::move(node));
                    }else if(it->first.row == row_b) {
                        auto node = data.extract(it++);
                        node.key().row = row_a;
                        nodes_b.push_back(std::move(node));
                    }else{
                        ++it;
                    }
                }
                for(auto& n : nodes_a) data.insert(std::move(n));
                for(auto& n : nodes_b) data.insert(std::move(n));
            }

            /// @brief Return a proxy addressing the shared placeholder Item used to fill empty cells. / 返回用于填充空缺单元格的共享占位格代理。
            Row::Col placeholder(){
                return Row::Col(std::numeric_limits<uint32_t>::max(),0,*this);
            }

            /// @brief Lazily construct and return the shared placeholder Item. / 惰性构造并返回共享占位 Item。
            Item& get_placeholder_item(){
                // factory会在lambda中构建
                if(!default_value){
                    default_value.emplace(*factory);
                }
                return *default_value;
            }
        };
    }


    /// @brief Callback type measuring lines and column widths of a cell string. / 测量单元格文本行数与列宽的回调函数类型。
    using StringCalcFn = std::function<StringCalcInfo(std::string_view)>;
    /**
     * @brief Custom tag-merging hook invoked per tag inside a cell when non-null. / 自定义单元格标签合并钩子。
     * @note Do not erase entries before `slot_begin` unless you understand the renderer's tag-slot layout; when provided, `log_table` delegates tag merging to this callback. / 十分不建议删除 `slot_begin` 之前的数据；提供此回调时 `log_table` 将由用户自行控制标签合并。
     */
    using TagMergeFn = std::function<bool(const LogCustomTag & incoming,std::pmr::vector<LogCustomTag> & tags,size_t & slot_begin)>;
    /// @brief User callback populating cells through `detail::Operator&`. / 通过 `detail::Operator&` 填充表格内容的回调函数类型。
    using OperatorFn = std::function<void(detail::Operator&)>;

    /**
     * @brief Streamable ASCII/Unicode table manipulator for `alogger`. / 面向 `alogger` 的流式表格操纵子，支持多行单元格、颜色标签、对齐与边框样式预设。
     * @note PMR: @ref restore_tags allocates from @p allocator; rendered cell buffers use the target logger's `msg_str_alloc` / `tag_alloc` during `self_forward()`. / PMR：@ref restore_tags 使用 @p allocator 分配；渲染期间单元格缓冲使用目标 Logger 的 `msg_str_alloc` 与 `tag_alloc`。
     */
    struct ALIB5_API log_table{
        /// @brief Table border, separator, padding, and default alignment settings. / 表格边框字符、分隔符、内边距与默认对齐配置。
        struct cfg{
            /// @brief Enable vertical separator between adjacent columns. / 是否启用列间垂直分隔符。
            bool enable_mid_sep { true };
            /// @brief Column separator string. / 列间分隔符字符。
            std::string mid_column_sep { '|' };
            /// @brief Enable horizontal separator between rows. / 是否启用行间水平分隔线。
            bool enable_line_sep { true };
            std::string line_sep { '-' }; ///< Horizontal row-separator glyph. / 行间分隔符字符。
            std::string mid_line_joint { '+' }; ///< Intersection glyph where column and row separators meet. / 行列分隔线交点字符。
            /// @brief Enable left outer border. / 是否启用左外边框。
            bool enable_lborder { true };
            /// @brief Left outer border glyph. / 左外边框字符。
            std::string lborder { '|' };
            /// @brief Left border junction glyph on row-separator lines. / 行分隔线与左边框交点字符。
            std::string lline_joint { '+' };
            
            /// @brief Enable right outer border. / 是否启用右外边框。
            bool enable_rborder { true };
            /// @brief Right outer border glyph. / 右外边框字符。
            std::string rborder { '|' };
            /// @brief Right border junction glyph on row-separator lines. / 行分隔线与右边框交点字符。
            std::string rline_joint { '+' };
            /// @brief Top border horizontal fill glyph. / 顶边框水平填充字符。
            std::string top_border { '-' };
            /// @brief Top border column junction glyph. / 顶边框与列分隔符交点字符。
            std::string top_joint { '+' };
            /// @brief Top-left corner glyph. / 左上角字符。
            std::string top_left { '+' };
            /// @brief Top-right corner glyph. / 右上角字符。
            std::string top_right { '+' };
            /// @brief Enable bottom outer border. / 是否启用底外边框。
            bool enable_bottom_border { true };
            /// @brief Bottom border horizontal fill glyph. / 底边框水平填充字符。
            std::string bottom_border { '-' };
            /// @brief Bottom border column junction glyph. / 底边框与列分隔符交点字符。
            std::string bottom_joint { '+' };
            /// @brief Bottom-left corner glyph. / 左下角字符。
            std::string bottom_left { '+' };
            /// @brief Bottom-right corner glyph. / 右下角字符。
            std::string bottom_right { '+' };
            /// @brief Horizontal padding spaces on both sides of each cell. / 单元格左右基础留白宽度。
            size_t base_padding { 1 };
            /// @brief Append a trailing `'\\n'` after the bottom border if true. / 是否在底边框后追加换行符。
            bool wrap_new_line { false };
            /// @brief Default column horizontal alignment. / 默认列水平对齐方式。
            ColAlign col_align { ColAlign::Left };
            /// @brief Default row vertical alignment. / 默认行垂直对齐方式。
            RowAlign row_align { RowAlign::Top };

            /// @brief Default ASCII box style constructor. / 默认 ASCII 边框风格构造函数。
            cfg(){}
        };

        /// @brief Table population callback invoked during rendering. / 渲染时调用的表格填充回调。
        OperatorFn func;
        /// @brief Line/width measurement callback. / 字符串尺寸计算回调。
        StringCalcFn calc;
        /// @brief Optional custom tag-merging hook. / 可选自定义标签合并回调。
        TagMergeFn merge_tag;
        /// @brief Active border/alignment configuration. / 当前边框与对齐配置。
        cfg config; 
        /// @brief PMR memory resource for @ref restore_tags. / @ref restore_tags 使用的 PMR 内存资源。
        std::pmr::memory_resource * allocator;
        /// @brief Tags automatically appended after any cell containing custom tags (e.g. color reset). / 当单元格含自定义标签时在其末尾自动追加的恢复标签（如颜色重置）。
        std::pmr::vector<LogCustomTag> restore_tags;

        /**
         * @brief Construct a `log_table` manipulator. / 构造 `log_table` 流式表格操纵子。
         * @param fn Callback populating cells via `detail::Operator&`. / 填充表格内容的回调。
         * @param calc String dimension calculator (defaults to `_default_string_calc`). / 文本尺寸计算函数。
         * @param merge_tag Optional custom tag-merging hook (defaults to `nullptr`). / 可选自定义标签合并回调。
         * @param c Border and alignment configuration. / 边框与对齐配置。
         * @param allocator PMR memory resource for @ref restore_tags. / PMR 内存资源。
         */
        log_table(
            OperatorFn fn,
            StringCalcFn calc = _default_string_calc,
            TagMergeFn merge_tag = nullptr,
            const cfg& c = cfg(),
            std::pmr::memory_resource * allocator = ALIB5_DEFAULT_MEMORY_RESOURCE
        ):func(fn)
        ,config(c)
        ,allocator(allocator)
        ,calc(calc)
        ,merge_tag(merge_tag)
        ,restore_tags(allocator){}

        /// @brief Stream this table into a standard logger `StreamedContext<LogFactory>`. / 向标准日志流式上下文渲染输出本表格。
        StreamedContext<LogFactory>&& self_forward(StreamedContext<LogFactory> && ctx);
        /// @brief Stream this table into a nested-table `StreamedContext<LogTableMockFactory>`. / 向嵌套表格模拟日志流式上下文渲染输出本表格。
        StreamedContext<detail::LogTableMockFactory>&& self_forward(StreamedContext<detail::LogTableMockFactory> && ctx);

        /// @brief Shared template rendering implementation backing both `self_forward` overloads. / `self_forward` 两个重载共用的模板渲染实现。
        template<class Lg>
        StreamedContext<Lg>&& _self_forward(StreamedContext<Lg> && ctx);

        /**
         * @brief Register a restore tag (e.g. `LOG_COLOR1(None)`) emitted at the end of tagged cells. / 添加恢复标签（仅当单元格实际包含至少一个 tag 时才会注入）。
         * @param tag Tag descriptor to emit after tagged cell text. / 单元格文本结束时追加的恢复标签。
         * @note Only emitted if the Item contains at least one tag. / 只有 Item 中真的有至少一个 tags 才会尝试插入 restore tags。
         */
        inline void add_restore_tag(log_tag tag){
            restore_tags.emplace_back(LogCustomTag{
                .pos = 0,
                .category = tag.category,
                .payload = tag.payload
            });
        }
    
        /// @brief Rounded-corner Unicode box preset (`╭─╮`). / 圆角 Unicode 边框预设。
        static ALIB5_API cfg unicode_rounded();
        /// @brief Minimal borderless preset. / 极简无外边框预设。
        static ALIB5_API cfg minimal();
        /// @brief Double-line Unicode box preset (`╔═╗`). / 双线 Unicode 边框预设。
        static ALIB5_API cfg double_line();
        /// @brief Dotted-separator modern style preset. / 虚线分隔现代风格预设。
        static ALIB5_API cfg modern_dot();
    };
}

#endif