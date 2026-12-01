/**
 * @file aparser.h
 * @brief Command-line tokenizer and progressive analyser with transactional cursors. / 命令行词法解析器，提供渐进式分析与事务性游标。
 * @author aaaa0ggmc
 * @date 2026/12/01
 * @version 5.0
 * @copyright Copyright(c) 2026
 *
 * @par Original Comment:
 * 简单的命令行词法解析器，上一个版本语法比较诡异
 */
#ifndef ALIB5_APARSER
#define ALIB5_APARSER
#include <memory_resource>
#include <alib5/autil.h>
#include <alib5/aerror.h>
#include <string_view>
#include <alib5/adebug.h>
#include <cstring>

namespace alib5{
    /**
     * @brief Command-line tokenizer holding parsed `head`, `arg_full`, and `args` tokens on a PMR memory resource. / 命令行词法解析器，在 PMR 内存资源上保存解析后的命令头、尾部原文与参数列表。
     * @note PMR & lifetime: `resource` is declared first and backs `head`, `arg_full`, `args`, and derived `Analyser` buffers. `Analyser` and `Cursor` store `std::string_view` slices referencing `Parser::args` (which must not be mutated or destroyed while an `Analyser` is active). / PMR 与生命周期：`resource` 声明于首位，供 `head`、`arg_full`、`args` 及派生 `Analyser` 分配；`Analyser` 与 `Cursor` 持有的 `string_view` 指向 `Parser` 内部存储，分析期间勿销毁或重解析 `Parser`。
     */
    struct ALIB5_API Parser{
        /// @brief PMR memory pool; declared first so other fields can reference it. / PMR 内存池，声明在最前以便后续字段引用。
        std::pmr::memory_resource * resource;
        /// @brief Command head token; held as owning string because reordering transfers may occur. / 命令头（因涉及语序转移而独立持有字符串）。
        ///
        /// @par Original Comment:
        /// 由于涉及到转移语序，这里不得不持有新的数据
        std::pmr::string head;
        /// @brief Tail portion of the command after the head; stored as owning string. / 命令头之后的尾部字符串。
        std::pmr::string arg_full;
        /// @brief Split argument tokens (first element typically mirrors command head when parsed). / 切分后的参数 token 列表。
        std::pmr::vector<std::pmr::string> args;

        /**
         * @brief Construct parser bound to memory resource @p __a. / 构造绑定到内存资源 @p __a 的解析器。
         * @param __a PMR memory resource (defaults to `ALIB5_DEFAULT_MEMORY_RESOURCE`). / PMR 内存资源。
         */
        ALIB5_API Parser(std::pmr::memory_resource * __a = ALIB5_DEFAULT_MEMORY_RESOURCE);

        /**
         * @brief Tokenize a full command line @p cmd; optionally split the tail into @ref args. / 解析完整命令行字符串 @p cmd，可选是否将参数切分为 @ref args。
         * @param cmd Input command line string. / 输入命令行文本。
         * @param slice_args If true, tokenize arguments into @ref args; otherwise only extract @ref head and @ref arg_full. / 若为 true 则切分参数至 @ref args，否则仅分离头尾。
         */
        void ALIB5_API parse(std::string_view cmd,bool slice_args = true);
        /**
         * @brief Populate @ref head, @ref arg_full, and @ref args from `main(argc, argv)`. / 从命令行参数 `(argc, argv)` 装载解析结果。
         * @param argc Argument count. / 参数个数。
         * @param argv Argument vector. / 参数数组。
         */
        void ALIB5_API from_args(int argc,const char * argv[]) ALIB5_NOEXCEPT;

        /// @brief Return true if @ref head equals @p chead. / 判断命令头是否等于 @p chead。
        [[nodiscard]] inline bool match(std::string_view chead) const noexcept {return chead == head;}
        /// @brief Return true if @ref head matches any candidate in @p cheads. / 判断命令头是否匹配 @p cheads 中的任一项。
        [[nodiscard]] inline bool match(std::span<const std::string_view> cheads) const noexcept {
            for(auto h : cheads){
                if(match(h))return true;
            }
            return false;
        }
        /// @brief Convenience overload accepting an `initializer_list` of candidate heads. / `initializer_list` 便捷重载，判断命令头是否匹配任一候选。
        [[nodiscard]] inline bool match(std::initializer_list<std::string_view> data) const noexcept {
            return match(std::span(data.begin(),data.end()));
        }

        /// @brief Write a formatted summary into a log-like target (alib6 parity). / 写入日志目标（alib6 对齐）。
        template<class Target>
        void write_to_log(Target& target) const {
            std::format_to(
                std::back_inserter(target),
                "Parser(head=\"{}\", args_count={})", head, args.size()
            );
        }

        /// @brief Progressive analyser over parser inputs supporting transactional cursors. / 渐进式命令行分析器，支持事务性游标遍历与回溯提交。
        struct ALIB5_API Analyser{
            /// @brief Reference to the owning Parser. / 绑定的宿主 Parser 引用。
            Parser & parser;
            /// @brief Current working input slice (mutated as cursors commit). / 当前剩余待分析的 token 视图列表（随 Cursor 提交而缩减）。
            std::pmr::vector<std::string_view> inputs;
        private:
            friend class Parser;

            /// @brief Internal constructor building a sub-analyser from a cursor span. / 内部构造函数：由游标切片生成子分析器。
            Analyser(Parser & p,std::span<std::string_view> i):
            parser(p),
            inputs(i.begin(),i.end(),parser.resource){}
        public:
            /// @brief Lightweight value wrapper carrying validity and a `string_view` payload; supports typed casts and validation. / 轻量级参数值包装器，携带有效性标志与 `string_view` 载荷，支持类型转换与校验。
            ///
            /// @par Original Comment:
            /// 数值，提供简单的分析以及cast，虽然和未来计划的aconf中的value功能重合了
            /// 但是这个命令行解释器本来也不是配置文件，不需要提供修改功能，因此单独出来
            struct Value{
                /// @brief Whether the value carries valid data. / 值是否有效。
                bool valid { false };
                /// @brief Underlying string view payload. / 底层字符串视图载荷。
                std::string_view data { "" };

                /// @brief Default-construct an invalid Value (alib6 parity). / 默认构造无效 Value（alib6 对齐）。
                Value() = default;

                /// @brief Construct a valid value from any string-like input. / 从类字符串输入构造有效 Value。
                template<IsStringLike T> Value(T&& s):data(std::forward<T>(s)){
                    valid = true;
                }
                /// @brief Construct an invalid value (ignores @p s value and marks `valid = false`). / 构造无效 Value（忽略布尔参数实值并将 `valid` 置为 `false`）。
                Value(bool s):data(""){
                    valid = false;
                }
                /// @brief Truthiness test backed by @ref valid. / 基于 @ref valid 的显式布尔转换。
                [[nodiscard]] explicit operator bool() const{
                    return valid;
                }

                /// @brief Return the underlying `std::string_view` payload. / 返回底层 `std::string_view` 载荷。
                [[nodiscard]] std::string_view view() const {
                    return data;
                }

                /**
                 * @brief Convert payload to @p T, invoking `invoke_error` if invalid or unparseable. / 将载荷转换为类型 @p T，无效或解析失败时触发 `invoke_error`。
                 * @tparam T Target type supported by `ext::to_T`. / `ext::to_T` 支持的目标类型。
                 * @return Parsed value of type @p T (or converted view). / 解析得到的 @p T 值。
                 */
                template<class T> auto as(){
                    if(!valid){
                        invoke_error(err_format_error,"Value is invalid!");
                    }
                    return ext::to_T<T>(data);
                }

                /**
                 * @brief Convert payload to @p T, reporting diagnostics through `ErrorWrapper` (alib6 shape). / 将载荷转换为类型 @p T，通过 `ErrorWrapper` 上报错误（alib6 形状）。
                 * @tparam T Target type supported by `ext::to_T`. / 目标类型。
                 * @param err ErrorWrapper receiving conversion diagnostics. / 接收诊断信息的 ErrorWrapper。
                 * @return Parsed value on success, or `T{}` on failure. / 成功返回解析值，失败返回 `T{}`。
                 */
                template<class T> auto as(ErrorWrapper err){
                    if(!valid){
                        err.report("Parser::Value is invalid!");
                        return T{};
                    }
                    return ext::to_T<T>(data,err);
                }

                /**
                 * @brief Convert payload to @p T, returning @p default_val when invalid or unparseable. / 将载荷转换为类型 @p T，无效或解析失败时回退为 @p default_val。
                 * @tparam T Target type. / 目标类型。
                 * @param default_val Fallback value returned on failure. / 失败时的默认回退值。
                 * @return Parsed value or fallback. / 解析结果或默认值。
                 */
                template<class T> auto value_or(T && default_val){
                    if constexpr(std::is_arithmetic_v<T>){
                        if(!valid)return default_val;
                        std::from_chars_result r{};
                        auto v = ext::to_T<T>(data,&r);
                        if(r.ec != std::errc() || (r.ptr) != data.data() + data.size()){
                            return default_val;
                        }
                        return v;
                    }else{
                        if(!valid)return decltype(ext::to_T<T>(data))(default_val);
                        return ext::to_T<T>(data);
                    }
                }

                /**
                 * @brief Attempt conversion to `std::optional<T>`, returning `std::nullopt` if invalid or unparseable. / 尝试转换为 `std::optional<T>`，无效或解析失败时返回 `std::nullopt`。
                 * @tparam T Target type. / 目标类型。
                 * @return `std::optional<T>` containing parsed value or `std::nullopt`. / 包含解析结果的 `std::optional<T>` 或 `std::nullopt`。
                 */
                template<class T> std::optional<T> expect(){
                    if(!valid)return std::nullopt;
                    if constexpr(std::is_arithmetic_v<T>){
                        std::from_chars_result r{};
                        auto v = ext::to_T<T>(data,&r);
                        if(r.ec != std::errc() || (r.ptr) != data.data() + data.size()){
                            return std::nullopt;
                        }
                        return { v };
                    }
                    return { as<T>() };
                }

                /// @brief Write payload (or `<invalid>`) into a log-like target. / 写入日志目标（无效时输出 `<invalid>`）。
                template<class Target>
                void write_to_log(Target& target) const {
                    if(valid) {
                        target.append(data);
                    } else {
                        target.append("<invalid>");
                    }
                }

                /// @todo 留一个slot给validate
                /// @brief Run `v.validate(data)`; invalid values always return `false`. / 调用 `v.validate(data)` 校验；无效值恒返回 `false`。
                template<class Validator> bool validate(Validator && v){
                    if(!valid)return false;
                    return v.validate(data);
                }
            };

            /// @brief Transactional cursor over a span of inputs; supports peek/next/commit/abort. / 输入切片上的事务性游标，支持预读、步进、提交与中止。
            ///
            /// @note Do NOT duplicate a Cursor and call `commit()` on both copies, as that corrupts parent `Analyser::inputs` indices. / 注意：Cursor 是一种事务，切勿复制成两份后分别执行提交操作。
            struct Cursor{
                /// @brief Owning analyser. / 所属分析器。
                Analyser & m_analyser;
                /// @brief Span of inputs this cursor walks. / 当前游标遍历的输入视图切片。
                std::span<std::string_view> data;

                /// @brief Index into the parent analyser's inputs where this cursor's span begins. / 本游标在父分析器 `inputs` 中的起始索引。
                size_t parent_index { 0 };
                /// @brief Current cursor position; advances forward only. / 当前游标位置，仅向前步进。
                size_t cursor { 1 };

                // 关于prefix
                /// @brief Prefix content influencing how `next()` extracts tokens. / 前缀字符串（影响 `next()` 的提取行为）。
                std::string_view prefix { "" };
                /// @brief Optional separator string following the prefix. / 可选的分隔符字符串（如 `"="`）。
                std::string_view opt_str { "" };

                /// @brief Whether this cursor is currently in a matched state. / 当前游标是否处于有效匹配状态。
                bool matched = false;
                /// @brief Whether the prefix has already been consumed. / 前缀是否已被消费处理。
                bool processed {false};
                /// @brief Whether this cursor's changes have been committed. / 本游标是否已提交。
                bool applied {false};

                /// @brief Lazily-populated cache of consumed tokens. / 惰性缓存的已消费 token 列表。
                std::optional<std::pmr::vector<std::string_view>> cached_data {std::nullopt};

                /// @brief Construct a cursor bound to @p ana over span @p d with parent index, matched flag, and start offset. / 构造绑定到 @p ana 的游标。
                Cursor(Analyser & ana,std::span<std::string_view> d,size_t pi,bool mt,size_t beg = 1):
                m_analyser{ana},
                data(d),
                parent_index(pi),
                matched(mt),
                cursor(beg){}

                /// @brief Truthiness: cursor is usable while matched and not past the end. / 游标是否有效（已匹配且未越界）。
                operator bool() const ALIB5_NOEXCEPT {
                    /// 理论上可以走到end(),因为subspan不包含end
                    return matched && cursor <= data.size();
                }

                /// @brief Pick the matched cursor between this and @p c (must share analyser). / 组合两个同源游标，若当前未匹配而 @p c 匹配则返回 @p c。
                Cursor operator ||(const Cursor & c) ALIB5_NOEXCEPT {
                    panic_debug((intptr_t)&(c.m_analyser) != (intptr_t)&(m_analyser),"Conflict analyser source!");
                    if(c.matched && !matched){
                        return c;
                    }
                    return *this;
                }

                /// @brief Return the head (first element) of the span, or an invalid Value if span is empty (alib6 parity). / 获取当前切片的“头”元素；空 span 时返回 invalid 值。
                inline Value head() ALIB5_NOEXCEPT {return data.empty()? Value(false) : Value(data[0]);}
                /// @brief Mark this cursor as no longer matched (abort transaction). / 中止当前事务，将游标标记为未匹配。
                inline void abort(){
                    matched = false;
                }

                /// @brief Peek the next token and compare against @p data. / 预读下一个 token 并检查是否等于 @p data。
                inline bool match(std::string_view data){
                    auto p = peek();
                    return p && p.data == data;
                }
                /// @brief Overload matching the next token against any entry in @p data. / 判断下一个 token 是否匹配 @p data 中的任意一项。
                inline bool match(std::span<const std::string_view> data){
                    for(auto c : data){
                        if(match(c))return true;
                    }
                    return false;
                }
                /// @brief `initializer_list` overload of match(). / `initializer_list` 重载。
                inline bool match(std::initializer_list<std::string_view> data){
                    return match(std::span(data.begin(),data.end()));
                }

                /// @brief True when the cursor has reached the end of its span. / 游标是否已到达切片末尾。
                inline bool reached_end(){ return cursor >= data.size(); }

                /// @brief Return an invalid (empty) analyser. / 返回一个失效（空）的 Analyser。
                Analyser ALIB5_API invalid() ALIB5_NOEXCEPT;

                /// @brief Advance and return the next token. / 步进并返回下一条数据。
                Value ALIB5_API next() ALIB5_NOEXCEPT;
                /**
                 * @brief Advance and return a `(key, optional_value)` bundle split by @p opt. / 步进并返回按 @p opt 分隔的 `(键, 可选值)` 组合。
                 * @param opt Separator string (e.g. `"="`). / 分隔符字符串。
                 * @return Pair of parsed Value entries. / 解析得到的键值对。
                 */
                std::pair<Value,Value> ALIB5_API next_value_bundle(std::string_view opt) ALIB5_NOEXCEPT;
                /// @brief Return the next token without advancing. / 预读下一条数据而不移动游标。
                Value ALIB5_API peek() const ALIB5_NOEXCEPT;
                /// @brief Peek a `(key, optional_value)` bundle for the upcoming token without advancing. / 预读下一条数据的 `(键, 可选值)` 组合而不步进。
                std::pair<Value,Value> ALIB5_API peek_value_bundle(std::string_view opt) ALIB5_NOEXCEPT;

                /// @brief Skip @p n tokens. / 跳过 @p n 条数据。
                inline void skip(size_t n = 1){
                    for(int i = 0;i < n;++i){
                        (void) next();
                    }
                }

                /// @brief Commit consumed tokens to the parent analyser and return a sub-analyser for further access. / 提交已消费的数据到父分析器，并生成子分析器用于后续访问。
                Analyser ALIB5_API commit() ALIB5_NOEXCEPT;

                /// @brief Build a sub-analyser without committing (non-destructive). / 不提交游标而直接生成子分析器（非破坏性）。
                Analyser ALIB5_API sub() ALIB5_NOEXCEPT;
            };

            /// @brief Construct an analyser bound to @p p, copying its @ref Parser::args views as inputs. / 构造绑定到 @p p 的分析器。
            Analyser(Parser & p):
            parser(p),
            inputs(parser.args.begin(),parser.args.end(),parser.resource){}

            /// @brief Build a cursor over inputs starting at @p beg. / 从索引 @p beg 开始构建游标以便操作。
            inline Cursor as_cursor(size_t beg = 0) ALIB5_NOEXCEPT {
                if(inputs.size() <= beg + 1) {
                    return Cursor{*this, inputs, 0, false};
                }
                return Cursor{
                    *this,
                    std::span(inputs.begin() + beg, inputs.end()),
                    beg,
                    true
                };
            }

            /// @brief Return the remaining inputs past the head (empty span if none, alib6 parity). / 获取除命令头之外的剩余输入切片（为空时返回空 span）。
            inline std::span<std::string_view> peek_remains() {
                if(inputs.size() <= 1)return {};
                return std::span(inputs.begin()+1,inputs.end());
            }

            /// @brief Const overload of peek_remains(). / `peek_remains()` 的 const 重载。
            inline std::span<const std::string_view> peek_remains() const {
                if(inputs.size() <= 1)return {};
                return std::span<const std::string_view>(inputs.begin()+1,inputs.end());
            }
            /// @brief Move remaining inputs out into a PMR vector on `parser.resource`, clearing them from `inputs`. / 提取剩余数据到使用 `parser.resource` 的 PMR 向量并清空内部缓存。
            inline std::pmr::vector<std::string_view> remains(){
                if(inputs.size() <= 1)return std::pmr::vector<std::string_view>(parser.resource);
                std::pmr::vector<std::string_view> v(inputs.begin()+1,inputs.end(),parser.resource);
                inputs.erase(inputs.begin()+1,inputs.end());
                return v;
            }
            /// @brief True when more than just the head remains. / 判断当前分析器是否还有剩余有效参数。
            [[nodiscard]] inline operator bool() const noexcept {
                return inputs.size() > 1;
            }

            /**
             * @brief Match a complete option token (e.g. `"--port"`) starting at index @p beg. / 从位置 @p beg 起匹配完整选项 token（如 `"--port"`）。
             * @param opt Exact option token to match. / 完整选项名。
             * @param beg Starting search index in @ref inputs (defaults to `1`). / 起始搜索下标（默认 `1`）。
             * @return Cursor positioned at the match (invalid if not found). / 定位到匹配处的 Cursor。
             */
            Cursor ALIB5_API with_opt(std::string_view opt,size_t beg = 1) ALIB5_NOEXCEPT;
            /**
             * @brief Match a prefix token followed by an optional separator @p opt (e.g. `"--port"` with `"="` matches `"--port=80"`, `"--port = 80"`, `"--port 80"`). / 匹配前缀选项及可选分隔符 @p opt。
             * @param data Prefix string (e.g. `"--port"` or `"-port="`). / 前缀字符串。
             * @param opt Optional separator string (defaults to `""`). / 可选分隔符字符串。
             * @param beg Starting search index in @ref inputs (defaults to `1`). / 起始搜索下标（默认 `1`）。
             * @return Cursor positioned at the matched option (invalid if not found). / 定位到匹配处的 Cursor。
             * @par Original Comment:
             * 匹配前缀，比如 data="--port" opt="="
             * 将会匹配 "--port=xxx" "--port = xxx" "--port xxx" "--port =xxx"
             * 如果希望一定要 "--port="连体并且不认"--port xxx"可以设置 data="-port=" opt=""
             */
            Cursor ALIB5_API with_prefix(std::string_view data,std::string_view opt = "",size_t beg = 1) ALIB5_NOEXCEPT;

            //// 下面是一些包装函数 ////
            /// @brief Try multiple option tokens in order, returning the first matched Cursor. / 依次尝试多个完整选项，返回首个匹配的游标。
            inline Cursor with_opts(std::span<const std::string_view> opts,size_t beg = 1) ALIB5_NOEXCEPT{
                for(auto v : opts){
                    if(auto c = with_opt(v,beg))return c;
                }
                return Cursor{
                    *this,
                    inputs,
                    0,
                    false
                };
            }
            /// @brief `initializer_list` overload of with_opts(). / `with_opts()` 的 `initializer_list` 重载。
            inline Cursor with_opts(std::initializer_list<std::string_view> opts,size_t beg = 1) ALIB5_NOEXCEPT{
                return with_opts(std::span<const std::string_view>(opts.begin(),opts.end()),beg);
            }
            /// @brief Try multiple prefix tokens in order, returning the first matched Cursor. / 依次尝试多个前缀选项，返回首个匹配的游标。
            inline Cursor with_prefixes(std::span<const std::string_view> prefixes,std::string_view opt_str,size_t beg = 1) ALIB5_NOEXCEPT{
                for(auto v : prefixes){
                    if(auto c = with_prefix(v,opt_str,beg))return c;
                }
                return Cursor{
                    *this,
                    inputs,
                    0,
                    false
                };
            }
            /// @brief `initializer_list` overload of with_prefixes(). / `with_prefixes()` 的 `initializer_list` 重载。
            inline Cursor with_prefixes(std::initializer_list<std::string_view> prefixes,std::string_view opt_str,size_t beg = 1) ALIB5_NOEXCEPT{
                return with_prefixes(std::span(prefixes.begin(),prefixes.end()),opt_str,beg);
            }

            //// 提供懒人级别的api ////
            /// @brief Return true and consume the first occurrence of @p flag. / 若存在 @p flag 则消费首个匹配并返回 true。
            inline bool extract_first_flag(std::string_view flag,size_t beg = 1){
                if(auto c =  with_opt(flag,beg)){
                    c.commit();
                    return true;
                }
                return false;
            }
            /// @brief Repeatedly consume all occurrences of @p flag; returns true if at least one was present. / 提取并移除所有重复出现的 @p flag，至少存在一个则返回 true。
            inline bool extract_flag(std::string_view flag,size_t beg = 1){
                bool ret = false;
                while(extract_first_flag(flag,beg)){
                    ret = true;
                }
                return ret;
            }
            /// @brief Remove the first occurrence of any flag in @p flags. / 消费 @p flags 中首个出现的任意开关。
            inline bool extract_first_any_flag(std::span<const std::string_view> flags,size_t beg  = 1){
                for(auto c : flags){
                    if(extract_first_flag(c,beg))return true;
                }
                return false;
            }
            /// @brief Remove all occurrences of every flag in @p flags. / 移除 @p flags 中所有开关的全部出现。
            inline bool extract_any_flag(std::span<const std::string_view> flags,size_t beg = 1){
                bool val = false;
                for(auto c : flags){
                    val |= extract_flag(c,beg);
                }
                return val;
            }
            /// @brief `initializer_list` overload of extract_any_flag(). / `extract_any_flag()` 的 `initializer_list` 重载。
            inline bool extract_any_flag(std::initializer_list<const std::string_view> flags,size_t beg = 1){
                return extract_any_flag(std::span(flags.begin(),flags.end()),beg);
            }

            //// 对于 XXX = 这种具有赋值意味的东西
            /**
             * @brief Extract the first value associated with @p key (e.g. `"--port=8080"`). / 提取单个带值选项（如 `"--port=8080"`）。
             * @param key Option prefix to match. / 选项前缀名。
             * @param opt Separator string (defaults to `"="`). / 分隔符（默认 `"="`）。
             * @param beg Starting search index in @ref inputs (defaults to `1`). / 起始搜索下标。
             * @return Extracted Value, or an empty `Value("")` if @p key was not found. / 提取到的 Value；未找到时返回空串 `Value("")`。
             */
            inline Value extract_an_option(std::string_view key,std::string_view opt = "=",size_t beg = 1){
                if(auto c = with_prefix(key,opt,beg)){
                    Value v = c.next();
                    c.commit();
                    return v;
                }
                return "";
            }
            /**
             * @brief Repeatedly extract all values for @p key into a PMR vector allocated from `parser.resource`. / 重复提取所有 @p key 对应的值，返回基于 `parser.resource` 的 PMR 向量。
             * @param key Option prefix to match. / 选项前缀名。
             * @param opt Separator string (defaults to `"="`). / 分隔符（默认 `"="`）。
             * @param beg Starting search index in @ref inputs (defaults to `1`). / 起始搜索下标。
             * @return PMR vector of extracted Value entries. / 提取到的 Value 向量。
             */
            inline std::pmr::vector<Value> extract_options(std::string_view key,std::string_view opt = "=",size_t beg = 1){
                std::pmr::vector<Value> ret (parser.resource);
                while(true){
                    if(auto c = with_prefix(key,opt,beg)){
                        ret.emplace_back(c.next());
                        c.commit();
                        continue;
                    }
                    break;
                }
                return ret;
            }

            /**
             * @brief Extract a value for the first matching alias in @p keys (e.g. `extract_any_option({"--port", "-p"}, "=")`). / 支持别名的选项提取（如 `extract_any_option({"--port", "-p"}, "=")`）。
             * @param keys Candidate option key aliases. / 候选选项别名列表。
             * @param opt Separator string (defaults to `"="`). / 分隔符（默认 `"="`）。
             * @param beg Starting search index in @ref inputs (defaults to `1`). / 起始搜索下标。
             * @return Extracted Value for the first matching alias, or `Value("")` if none matched. / 首个匹配别名的值；未命中时返回 `Value("")`。
             */
            inline Value extract_any_option(std::initializer_list<std::string_view> keys, std::string_view opt = "=",size_t beg = 1) {
                for(auto key : keys) {
                    if(auto c = with_prefix(key, opt,beg)) {
                        Value v = c.next();
                        c.commit();
                        return v;
                    }
                }
                return "";
            }
        };

        /// @brief Build an Analyser over this parser's parsed arguments. / 构造针对本 Parser 的分析器。
        inline Analyser analyse(){
            return Analyser(*this);
        }

        /// @brief Split the input on pipe (`|`) symbols and return one Analyser per pipeline segment on `resource`. / 按管道符拆分命令并为每段返回一个 Analyser（使用 `resource` 分配）。
        std::pmr::vector<Analyser> ALIB5_API analyse_pipe();

        /// @brief Shorthand operator returning `analyse()`. / `analyse()` 的快捷调用运算符。
        inline Analyser operator()(){
            return Analyser(*this);
        }
    };

    /// @brief Legacy typo alias for `Parser`. / `Parser` 的历史拼写别名。
    using pparset_t = Parser;
    /// @brief Alias for `Parser::Analyser`. / `Parser::Analyser` 别名。
    using panalyser_t = Parser::Analyser;
    /// @brief Alias for `Parser::Analyser::Cursor`. / `Parser::Analyser::Cursor` 别名。
    using pcursor_t = Parser::Analyser::Cursor;
    /// @brief Alias for `Parser::Analyser::Value`. / `Parser::Analyser::Value` 别名。
    using pvalue_t = Parser::Analyser::Value;
};

#endif
