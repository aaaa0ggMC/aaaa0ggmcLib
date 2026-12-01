/**
 * @file acommand.h
 * @brief Tree-routed command-line interpreter with options, toggles, prefixes and help generator.
 * 简单的命令行解释器
 * @author aaaa0ggmc
 * @date 2026/12/01
 * @version 5.0
 * @copyright Copyright(c) 2026
 */
#ifndef ALIB5_ACOMMAND
#define ALIB5_ACOMMAND
#include <alib5/arouter.h>
#include <alib5/alogger.h>
#include <alib5/ecs/linear_storage.h>
#include <unordered_set>

namespace alib5{
    namespace detail{
        /**
         * @brief Descriptor for a named command option with an optional default value and help description. / 带默认值与帮助描述的命名命令行选项描述符。
         */
        struct BundleWithDefault{
            /// @brief Option prefix name (e.g. `"--port"`). / 选项名称（如 `"--port"`）。
            std::string_view name;
            /// @brief Default option value string (empty means no default). / 选项默认值字符串（空串表示无默认值）。
            std::string_view value {"" };
            /// @brief Human-readable description shown in help output. / 帮助信息中展示的说明文本。
            std::string_view description {""};
        };
        /**
         * @brief Descriptor for a boolean flag/toggle with an optional help description. / 带可选帮助描述的开关型命令行标志描述符。
         */
        struct Toggle{ 
            /// @brief Toggle flag name (e.g. `"--verbose"`). / 开关标志名称（如 `"--verbose"`）。
            std::string_view name;
            /// @brief Human-readable description shown in help output. / 帮助信息中展示的说明文本。
            std::string_view description {""};
        };
        /// @brief Concept matching `BundleWithDefault` after cv-ref decay. / 匹配去除 cv-ref 后为 `BundleWithDefault` 的类型概念。
        template<typename T>
        concept IsBundle = std::same_as<std::remove_cvref_t<T>, BundleWithDefault>;

        /**
         * @brief Concept requiring a route handler callable with `(const Cin&)` returning a type convertible to `Cout`. / 约束路由处理器类型：可接收 `(const Cin&)` 调用且返回值可转换为 `Cout`。
         * @tparam T Candidate handler type. / 候选处理器类型。
         * @tparam Cout Expected return type (`CommandOutput`). / 期望返回类型。
         * @tparam Cin Expected input parameter type (`CommandInput`). / 期望输入参数类型。
         */
        template<class T,class Cout,class Cin>
        concept IsRouteHandler = requires(T & t,const Cin & in){
            { t(in) } -> std::convertible_to<Cout>;
        };
    };

    /**
     * @brief Tree-routed command-line interpreter managing options, toggles, defaults, route handlers, and tree-formatted help output. / 树形路由命令行解释器，统一管理开关、带值选项、默认值、路由回调与帮助信息生成。
     *
     * @note PMR & lifetime: constructor memory resource @p __a backs `parser`, `router`, `registered_options`, `registered_prefixes`, `defaults`, `default_values`, and `descriptions`. Registered `BundleWithDefault` / `Toggle` names and descriptions are copied into internal PMR strings, so temporary string literals/views passed to `register_*` do not need to outlive registration. Not thread-safe for concurrent mutation and dispatch. / PMR 与生命周期：构造传入的 @p __a 驱动所有内部 PMR 容器（`parser`、`router`、选项/默认值/描述表）；注册的选项与描述会拷贝至内部 PMR 字符串，无需外部长期持有；并发修改与分发非线程安全。
     * @par Original Comment:
     * 支持读取命令
     * 命令的形式比较古板(因为我不想写复杂的judger了)
     * 就是你去准备一个池子给我就行了
     */
    struct ALIB5_API Command{
        /// @brief Embedded command-line tokenizer. / 内嵌命令行词法解析器。
        Parser parser;
        /// @brief Embedded tree path router. / 内嵌树形路径路由器。
        Router router;
        /// @brief Set of recognized toggle flags (and defaulted option names). / 已注册的开关标志（及带默认值选项名）集合。
        std::pmr::unordered_set<
            std::pmr::string,
            detail::TransparentStringHash,
            detail::TransparentStringEqual
        > registered_options;
        /// @brief Set of registered value-bearing option prefixes (matched with `"="` separator). / 已注册的带值选项前缀集合（默认分隔符 `"="`）。
        std::pmr::unordered_set<std::pmr::string> registered_prefixes;
        /// @brief Default values keyed by views into @ref registered_prefixes. / 默认值映射表（键指向 @ref registered_prefixes）。
        std::pmr::unordered_map<std::string_view, pvalue_t> defaults;
        /// @brief Owning string pool backing @ref defaults value views. / 保存默认值字符串的存储池（支撑 @ref defaults 视图）。
        std::pmr::unordered_set<std::pmr::string> default_values;
        /// @brief Help description strings keyed by toggle/option name. / 开关与选项的帮助描述映射表。
        std::pmr::unordered_map<
            std::pmr::string, 
            std::pmr::string,
            detail::TransparentStringHash,
            detail::TransparentStringEqual
        > descriptions;

        /**
         * @brief Construct a Command interpreter bound to PMR memory resource @p __a. / 使用 PMR 内存资源 @p __a 构造命令行解释器。
         * @param __a PMR memory resource (defaults to `ALIB5_DEFAULT_MEMORY_RESOURCE`). / PMR 内存资源。
         */
        Command(std::pmr::memory_resource * __a = ALIB5_DEFAULT_MEMORY_RESOURCE):
        parser(__a),
        router(__a),
        registered_options(__a),
        registered_prefixes(__a),
        defaults(__a),
        default_values(__a),
        descriptions(__a){}

        /**
         * @brief Execution context passed to each matched route handler during command dispatch. / 分发命令时传递给各命中路由处理器的上下文视图。
         */
        struct CommandInput{
            /// @brief True if this invocation corresponds to the terminal/deepest matched handler. / 当前回调是否为最深层的终端命中处理器。
            bool main;
            /// @brief Zero-based depth of this handler along the matched route path. / 当前处理器在命中路由中的深度（从 0 开始）。
            size_t depth;
            /// @brief Per-depth toggle sets parsed along the route. / 各路由层级解析到的开关标志集合。
            std::pmr::vector<std::pmr::unordered_set<std::string_view>> & opts;
            /// @brief Per-depth prefix option maps parsed along the route. / 各路由层级解析到的带值选项映射。
            std::pmr::vector<std::pmr::unordered_map<std::string_view,pvalue_t>> & prefixes;
            /// @brief Toggles appearing before the first route token; queried as fallback when absent at deeper levels. / 根层（第一个路由 token 之前）的开关，当前层级缺席时回退查找。
            std::pmr::unordered_set<std::string_view> & root_opts;
            /// @brief Prefix options appearing before the first route token; queried as fallback when absent at deeper levels. / 根层（第一个路由 token 之前）的选项，当前层级缺席时回退查找。
            std::pmr::unordered_map<std::string_view,pvalue_t> & root_prefixes;
            /// @brief Registered default option values. / 已注册的选项默认值表。
            std::pmr::unordered_map<std::string_view, pvalue_t> & defaults;
            /// @brief Wildcard `{key}` captures populated by the router. / 路由通配符 `{key}` 捕获的键值表。
            std::pmr::unordered_map<
                std::pmr::string,
                std::pmr::string,
                detail::TransparentStringHash,
                detail::TransparentStringEqual
            > & keys;
            /// @brief Unconsumed trailing tokens after route matching. / 路由匹配完成后剩余未消费的参数 token 切片。
            std::span<std::string_view> remains;
            /// @brief Matched route segment names along the path. / 沿路径命中的路由段名列表。
            std::span<std::string_view> routes;
            /// @brief Reference to the owning Command instance. / 所属 Command 实例引用。
            Command & cmd;

            /**
             * @brief Verify that all toggles/options used at the current scope appear in @p allow. / 二次校验当前作用域下的开关与选项是否均在允许集合 @p allow 中。
             * @param allow Set of permitted option/toggle names. / 允许出现的开关/选项名集合。
             * @return First disallowed option/toggle name, or empty view if all are allowed. / 首个非法选项名；全部合法则返回空 `string_view`。
             */
            ALIB5_API std::string_view validate(const std::unordered_set<std::string_view> & allow) const ALIB5_NOEXCEPT;

            /**
             * @brief Retrieve an option value by name @p d at @p depth (falls back to root level and defaults when `depth < 0`). / 按名称 @p d 获取选项值（`depth < 0` 时按当前层 -> 根层 -> 默认值顺序回退）。
             * @param d Option name. / 选项名。
             * @param depth Target route depth (`< 0` selects current depth with root fallback; out-of-range returns invalid `pvalue_t(false)`). / 目标层级（`< 0` 表示当前层并支持回退；越界返回无效值）。
             * @return Resolved `pvalue_t` (evaluates to false if absent). / 解析到的 `pvalue_t`。
             */
            ALIB5_API pvalue_t get(std::string_view d,int depth = -1) const ALIB5_NOEXCEPT;

            /**
             * @brief Scan depths `[begin, end)` for option @p d, returning `(value, matched_depth)`. / 在层级区间 `[begin, end)` 内查找选项 @p d，返回 `(值, 命中层级)`。
             * @param d Option name. / 选项名。
             * @param begin Starting depth (`< 0` defaults to `this->depth`). / 起始层级（`< 0` 时取 `this->depth`）。
             * @param end Exclusive upper depth bound. / 结束层级上限（不含）。
             * @return Pair of `(resolved_value, depth)`, or `{false, -1}` if not found. / `(值, 层级)` 对；未找到时为 `{false, -1}`。
             */
            inline std::pair<pvalue_t,int> gets(std::string_view d,int begin = -1,int end = std::numeric_limits<int>::max()) const {
                if(begin < 0)begin = static_cast<int>(depth);
                for(int i = begin;i < std::min(end,(int)prefixes.size());++i){
                    if(auto val = get(d,i)){
                        return {val,i};
                    }
                }
                return {false,-1};
            }

            /**
             * @brief Look up a captured `{key}` wildcard value from the router. / 获取路由器捕获的 `{key}` 通配符参数值。
             * @param d Wildcard key name. / 通配键名。
             * @return Captured `pvalue_t`, or invalid `pvalue_t(false)` if absent. / 捕获到的 `pvalue_t`；不存在则返回无效值。
             */
            inline pvalue_t key(std::string_view d) const ALIB5_NOEXCEPT{
                auto it = keys.find(d);
                if(it != keys.end()){
                    return it->second;
                }
                return false;
            }

            /**
             * @brief Check whether toggle @p d is enabled (`depth < 0` searches nearest-first from current depth up to `root_opts`). / 检查开关 @p d 是否启用（`depth < 0` 时按近者优先从当前层回溯至 `root_opts`）。
             * @param d Toggle name. / 开关名。
             * @param depth Specific depth to inspect, or `< 0` for hierarchical lookup. / 指定层级，或 `< 0` 进行跨层回溯查找。
             * @return True if the toggle is present. / 存在则返回 true。
             */
            inline bool check(std::string_view d,int depth = -1) const ALIB5_NOEXCEPT{
                if(depth < 0){
                    // 近者优先: 当前层 -> 更浅层 -> 根层(第一个路由 token 之前的开关)
                    // 与 alib6 的跨层可见语义对齐
                    for(int i = static_cast<int>(this->depth);i >= 0;--i){
                        if(i < opts.size() && opts[i].find(d) != opts[i].end())return true;
                    }
                    return root_opts.find(d) != root_opts.end();
                }
                if(depth >= opts.size())return false;
                return opts[depth].find(d) != opts[depth].end();
            }

            /**
             * @brief Scan depths `[begin, end)` for toggle @p d, returning `(found, matched_depth)`. / 在层级区间 `[begin, end)` 内查找开关 @p d，返回 `(是否启用, 命中层级)`。
             * @param d Toggle name. / 开关名。
             * @param begin Starting depth (`< 0` defaults to `this->depth`). / 起始层级。
             * @param end Exclusive upper depth bound. / 结束层级上限（不含）。
             * @return Pair of `(true, depth)` if found, or `{false, -1}` otherwise. / 命中返回 `{true, 层级}`，否则返回 `{false, -1}`。
             */
            inline std::pair<bool,int> checks(std::string_view d,int begin = -1,int end = std::numeric_limits<int>::max()) const {
                if(begin < 0)begin = static_cast<int>(depth);
                for(int i = begin;i < std::min(end,(int)opts.size());++i){
                    if(check(d,i)){
                        return {true,i};
                    }
                }
                return {false,-1};
            }
        };

        /**
         * @brief Return status produced by a route handler, encoding exit code, validity, and pipeline-termination request. / 路由处理器返回值，携带退出码、有效性标志与是否中止后续链路标志。
         */
        struct CommandOutput{
            /// @brief User-defined status/exit code. / 状态/退出码。
            int code { 0 };
            /// @brief False when created via `no_output()` / `CommandOutput(false)`. / 是否为有效输出（`no_output()` 为 false）。
            bool valid { true };
            /// @brief If true, stops executing deeper route handlers in the chain. / 若为 true 则停止执行后续路由处理器。
            bool should_terminate { false };

            /**
             * @brief Construct an empty/invalid output (debug-panics if @p v is `true`). / 构造无效空输出（传入 `true` 时在 debug 下触发 panic）。
             * @param v Must be `false`. / 必须为 `false`。
             */
            CommandOutput(bool v){
                panic_debug(v, "Why return true to signal this output is empty?");
                valid = false;
            }
            /// @brief Construct a valid output carrying exit code @p v. / 使用状态码 @p v 构造有效输出。
            CommandOutput(int v){
                code = v;
            }
            /// @brief Truthiness test returning @ref valid. / 基于 @ref valid 的布尔转换。
            operator bool(){return valid;}
        
            /// @brief Build a valid output requesting early termination of the handler chain with @p code. / 构造请求提前终止后续路由链路的输出。
            static inline CommandOutput terminate(int code = 0){
                CommandOutput co = code;
                co.valid = true;
                co.should_terminate = true;
                return co;
            }

            /// @brief Build a valid output with exit code @p code without halting deeper handlers. / 构造携带状态码 @p code 且不终止链路的输出。
            static inline CommandOutput with_code(int code){
                CommandOutput co = code;
                return co;
            }

            /// @brief Build an empty (`valid == false`) output omitted from dispatch results. / 构造将被忽略的空输出（`valid == false`）。
            static inline CommandOutput no_output(){
                return false;
            }
        };

        /// @brief Registered handler table keyed by positive dispatcher id. / 按正整数分发器 id 索引的处理器映射表。
        std::unordered_map<int64_t,std::function<CommandOutput(const CommandInput &)>> dispatchers;
        /// @brief Fallback handler invoked when a route has no specific dispatcher or fails to match. / 未匹配或无专属分发器时调用的默认处理器。
        std::function<CommandOutput(const CommandInput &)> default_dispatcher;
        
    private:
        size_t dispatch_max_id {0};

        /// 实际上我们的analyser用不到depth_analysers,因为是线性的直接搞下去就行了
        panalyser_t ALIB5_API judge_fn(pcursor_t * cursor,std::pmr::unordered_set<std::string_view> & o,std::pmr::unordered_map<std::string_view,pvalue_t> & p,bool& opt_terminated);

        /// 分发命令给函数
        std::pmr::vector<CommandOutput> ALIB5_API __dispatch(bool rm);

        /// 注册函数
        inline rdispatcher_t __register_handler(std::function<CommandOutput(const CommandInput &)> fn){
            int64_t id = ++dispatch_max_id;
            dispatchers[id] = std::move(fn);
            return id;
        }
        inline rdispatcher_t __register_default_handler(std::function<CommandOutput(const CommandInput&)> fn){
            // dispatchers[0] = fn;
            default_dispatcher = std::move(fn);
            return 0;
        }
    public:
        /**
         * @brief Streamable help-tree renderer listing all routes, toggles, and options with defaults. / 可流式输出的命令帮助树渲染器，展示路由树、开关与带默认值选项。
         * @tparam has_color Emit ANSI/logger color tags when true. / 为 true 时注入日志颜色标签。
         */
        template<bool has_color = false> struct ALIB5_API HelpMessage{
            /// @brief Reference to the documented Command instance. / 目标 Command 实例引用。
            Command & cmd;

            /// @brief Return a colorized HelpMessage view. / 返回启用彩色输出的 HelpMessage。
            inline HelpMessage<true> color(){
                HelpMessage<true> h = { cmd };
                return h;
            }

            /// @brief Render the help tree and option tables into streamed context @p ctx. / 将帮助树与选项列表渲染写入流式上下文 @p ctx。
            template<class CTX> CTX&& self_forward(CTX&& ctx) ALIB5_NOEXCEPT;
        };

        /// @brief Generate a plain (uncolored) HelpMessage streamable into `alogger`. / 生成无颜色的帮助信息对象。
        HelpMessage<false> help(){
            return HelpMessage<false>{*this };
        }

        /**
         * @brief Register a route handler callable and return its unique `rdispatcher_t` id. / 注册路由处理器并返回其唯一的 `rdispatcher_t` 标识。
         * @tparam Fn Handler callable satisfying `detail::IsRouteHandler<Fn, CommandOutput, CommandInput>`. / 满足 `IsRouteHandler` 的可调用类型。
         * @param f Handler callable. / 路由处理回调。
         * @return Newly assigned dispatcher id (`>= 1`). / 分配的分发器 id（`>= 1`）。
         */
        template<detail::IsRouteHandler<CommandOutput,CommandInput> Fn> 
        inline rdispatcher_t register_handler(Fn && f){
            if constexpr (std::is_same_v<std::remove_cvref_t<Fn>, std::function<CommandOutput(const CommandInput&)>>) {
                return __register_handler(f);
            }else{
                return __register_handler(
                    [func = std::forward<Fn>(f)](const CommandInput & in) mutable -> CommandOutput {
                        return func(in);
                    }
                );
            }
        }

        /**
         * @brief Register the fallback default handler (dispatcher id `0`). / 注册默认回退处理器（分发器 id 为 `0`）。
         * @tparam Fn Handler callable satisfying `detail::IsRouteHandler<Fn, CommandOutput, CommandInput>`. / 满足 `IsRouteHandler` 的可调用类型。
         * @param f Default handler callable. / 默认处理回调。
         * @return Dispatcher id `0`. / 返回分发器 id `0`。
         */
        template<detail::IsRouteHandler<CommandOutput,CommandInput> Fn> 
        inline rdispatcher_t register_default_handler(Fn && f){
            if constexpr (std::is_same_v<std::remove_cvref_t<Fn>, std::function<CommandOutput(const CommandInput&)>>) {
                return __register_default_handler(f);
            }else{
                return __register_default_handler(
                    [func = std::forward<Fn>(f)](const CommandInput & in) mutable -> CommandOutput {
                        return func(in);
                    }
                );
            }
        }

        /**
         * @brief Register boolean toggle flags and their optional help descriptions. / 批量注册开关型标志及其可选帮助描述。
         * @param list Initializer list of `detail::Toggle` descriptors. / `detail::Toggle` 初始化列表。
         */
        void register_toggles(std::initializer_list<detail::Toggle> list) {
            auto res = ALIB5_DEFAULT_MEMORY_RESOURCE;
            for (auto const& bundle : list) {
                registered_options.emplace(bundle.name);
                if(bundle.description != ""){
                    descriptions.emplace(bundle.name,bundle.description);
                }
            }
        }

        /**
         * @brief Register value options, optional default values, and help descriptions. / 批量注册带值选项、可选默认值与帮助描述。
         * @param list Initializer list of `detail::BundleWithDefault` descriptors. / `detail::BundleWithDefault` 初始化列表。
         */
        void register_options(std::initializer_list<detail::BundleWithDefault> list) {
            auto res = ALIB5_DEFAULT_MEMORY_RESOURCE;
            for (auto const& bundle : list) {
                auto rp = registered_prefixes.emplace(bundle.name);
                if(bundle.value != ""){
                    registered_options.emplace(bundle.name);
                    defaults.emplace(*rp.first, *default_values.emplace(bundle.value).first);
                }
                if(bundle.description != ""){
                    descriptions.emplace(bundle.name,bundle.description);
                }
            }
        }

        /// @brief Create or access a top-level route group on @ref router. / 在 @ref router 下创建或获取顶级路由组。
        inline rgroup_t Group(std::string_view n,std::optional<rdispatcher_t> disp = std::nullopt){
            return router.Group(n,disp);
        }

        /// @brief Remove all registered routes from @ref router. / 清空 @ref router 中的全部已注册路由。
        inline void clear_routes(){
            router.clear();
        }

        /**
         * @brief Register a slash-delimited route string (e.g. `"server/{id}/start"`) bound to @p disp. / 注册以 `/` 分隔的路由路径（支持 `{id}` 通配符）并绑定分发器 @p disp。
         * @param path Route pattern string. / 路由模式字符串。
         * @param disp Registered dispatcher id. / 已注册的分发器 id。
         * @return True on success, false on conflict or empty path. / 成功返回 true，冲突或空路径返回 false。
         */
        inline bool add_route(std::string_view path,rdispatcher_t disp){
            return router.add_route(path,disp);
        }

        /// @brief Register a route from an explicit segment span @p paths bound to @p disp. / 按路径段切片 @p paths 注册路由并绑定分发器 @p disp。
        inline bool add_route(std::span<const std::string_view> paths,rdispatcher_t disp){
            return router.add_route(paths,disp);
        }
        /**
         * @brief Register a slash-delimited route string directly with handler callable @p fn. / 注册以 `/` 分隔的路由路径并直接绑定处理回调 @p fn。
         * @tparam Fn Route handler type satisfying `detail::IsRouteHandler`. / 满足 `IsRouteHandler` 的处理器类型。
         * @param path Route pattern string (e.g. `"server/{id}/start"`). / 路由模式字符串。
         * @param fn Handler callable. / 处理回调。
         * @return True on success, false on conflict or empty path. / 成功返回 true。
         */
        template<detail::IsRouteHandler<CommandOutput,CommandInput> Fn> 
        inline bool add_route(std::string_view path,Fn && fn){
            return router.add_route(path,register_handler(std::forward<Fn>(fn)));
        }

        /// @brief Register a route from segment span @p paths directly with handler callable @p fn. / 按路径段切片 @p paths 注册路由并直接绑定处理回调 @p fn。
        template<detail::IsRouteHandler<CommandOutput,CommandInput> Fn> 
        inline bool add_route(std::span<const std::string_view> paths,Fn && fn){
            return router.add_route(paths,register_handler(std::forward<Fn>(fn)));
        }

        /**
         * @brief Parse @p commands string and dispatch matched handlers (keeps leading token as route head). / 解析命令行字符串并分发命中处理器（保留首部 token 作为路由起点）。
         * @param commands Command line string to parse and dispatch. / 待解析并分发的命令行字符串。
         * @return PMR vector of valid CommandOutput results from executed handlers. / 执行命中处理器返回的 CommandOutput 列表。
         */
        inline std::pmr::vector<CommandOutput> from_str(std::string_view commands){
            parser.parse(commands);
            return __dispatch(false);
        }
        /**
         * @brief Parse `main(argc, argv)` arguments and dispatch matched handlers (strips `argv[0]` program name). / 解析 `(argc, argv)` 并分发命中处理器（自动剥离程序名 `argv[0]`）。
         * @param argc Argument count. / 参数个数。
         * @param argv Argument vector. / 参数数组。
         * @return PMR vector of valid CommandOutput results from executed handlers. / 执行命中处理器返回的 CommandOutput 列表。
         */
        inline std::pmr::vector<CommandOutput> from_args(int argc,const char ** argv){
            parser.from_args(argc, argv);
            return __dispatch(true);
        }
    };

    /// @brief Shorthand parameter type for route handlers (`const Command::CommandInput&`). / 路由处理器输入参数类型别名。
    using command_in_t = const Command::CommandInput &;
    /// @brief Shorthand return type for route handlers (`Command::CommandOutput`). / 路由处理器返回类型别名。
    using command_out_t = Command::CommandOutput;
};

namespace alib5{
    template<bool with_color> template<class CTX> inline CTX&& Command::HelpMessage<with_color>::self_forward(CTX&& ctx) ALIB5_NOEXCEPT{
        constexpr auto select_color = []<class T>(T && val){
            if constexpr(with_color){
                return std::forward<T>(val);
            }else{
                return log_nop{};
            }
        };
        
        static constexpr std::string_view STEP = "    ";
        static constexpr std::string_view BAR  = "│   ";
        static constexpr std::string_view TEE  = "├── ";
        static constexpr std::string_view ELB  = "└── ";
        constexpr auto c_lblue = select_color(LOG_COLOR1(LBlue));
        constexpr auto c_seps = select_color(LOG_COLOR3(Gray,None,Dim));
        constexpr auto c_reset = select_color(LOG_COLOR3(None,None,None));
        constexpr auto c_bwhite = select_color(LOG_COLOR3(White,None,Bold));
        constexpr auto c_yellow = select_color(LOG_COLOR1(Yellow));

        // 输出命令,DFS查询
        struct NN{
            RouterNode * val;
            std::string_view name;
        };
        std::deque<NN> nodes;
        ecs::detail::MonoticBitSet bits;
        
        for(auto & [key,value] : cmd.router.root.children){
            nodes.emplace_back(NN{&value,key});
        }

        int depth = 0;
        while(!nodes.empty()){
            NN n = nodes.back();
            nodes.pop_back();
            auto fn = [&]{
                std::move(ctx) << c_seps;
                for(int i = 0;i < depth -1;++i)
                    std::move(ctx) << (bits.get(i + 1) ? STEP : BAR);

                bits.ensure(depth + 1);
                if(depth >= 1){
                    if(nodes.empty() || nodes.back().val == nullptr){
                        std::move(ctx) << ELB;
                        bits.set(depth);
                    }else{
                        std::move(ctx) << TEE;
                        bits.reset(depth);
                    }
                }
                if(n.val->rule != RouterNode::Any){
                    std::move(ctx) << c_reset << 
                    (n.val->children.empty()?
                        c_lblue:
                        c_bwhite
                    )
                 << n.name << c_reset << "\n";
                }else{
                    std::move(ctx) << c_reset << c_yellow <<
                    "{" << n.name << "}" << c_reset << "\n";
                }
            };

            if(n.val == nullptr){
                --depth;
                continue;
            }

            fn();

            if(n.val->children.size()){
                nodes.emplace_back(NN{nullptr,""});
                /// 我觉得还是按照字母表排序吧
                std::size_t s1 = nodes.size();
                for(auto & [key,value] : (n.val)->children){
                    nodes.emplace_back(NN{&value,key});
                }
                std::sort(nodes.begin() + s1,nodes.end(),
                    [](const NN& a, const NN& b){
                        return a.name > b.name;
                    }
                );
                ++depth;
            }
        }
        // 移除多余的空行
        bool remove_more = true;
        
        if(cmd.registered_options.size()){
            remove_more = false;
            std::move(ctx) << c_bwhite << "\nSupport toggles:" << c_reset << "\n";
            std::vector<std::string_view> options;
            options.reserve(cmd.registered_options.size());
            int max_len = 0;
            for(auto & vv : cmd.registered_options){
                // 属于prefix
                if(cmd.registered_prefixes.find(vv) != cmd.registered_prefixes.end())continue;
                if(vv.size() > max_len)max_len = vv.size();
                options.emplace_back(vv);
            }

            std::sort(
                options.begin(),
                options.end(),
                [](const std::string_view& a, const std::string_view& b){
                    return a < b;
                }
            );
            
            
            max_len = max_len + 1;
            for(auto it = options.begin();it != options.end();){
                std::string_view desc = "";
                auto whit = cmd.descriptions.find(*it);
                if(whit != cmd.descriptions.end()){
                    desc = whit->second;       
                }
                std::move(ctx) << c_yellow << STEP << log_tfmt("{:<{}}") 
                << std::make_format_args(*it,max_len) << c_reset <<
                "| "
                << desc
                << ((++it == options.end())?"":"\n");
            }
        }

        if(cmd.registered_prefixes.size()){
            remove_more = false;
            std::move(ctx) << c_bwhite << "\nSupport options:" << c_reset << "\n";
            std::vector<std::string_view> prefixes;
            prefixes.reserve(cmd.registered_prefixes.size());
            int max_len = 0;
            int max_len_default = 0;
            for(auto & vv : cmd.registered_prefixes){
                if(vv.size() > max_len)max_len = vv.size();
                auto it = cmd.defaults.find(vv);
                if(it != cmd.defaults.end()){
                    if(it->second.data.length() > max_len_default)max_len_default = it->second.data.length();
                }
                prefixes.emplace_back(vv);
            }

            std::sort(
                prefixes.begin(),
                prefixes.end(),
                [](const std::string_view& a, const std::string_view& b){
                    return a < b;
                }
            );
            
            
            max_len = max_len + 1;
            max_len_default += 1;

            for(auto it = prefixes.begin();it != prefixes.end();){
                std::string_view desc = "";
                std::string_view defc = "";
                auto whit = cmd.descriptions.find(*it);
                if(whit != cmd.descriptions.end()){
                    desc = whit->second;       
                }
                auto def = cmd.defaults.find(*it);
                if(def != cmd.defaults.end()){
                    defc = def->second.data;
                }

                std::move(ctx) << c_yellow << STEP << log_tfmt("{:<{}}") 
                << std::make_format_args(*it,max_len) << c_reset <<
                "| " << log_tfmt("{:<{}}")
                << std::make_format_args(defc,max_len_default) <<
                "| "
                << desc
                << ((++it == prefixes.end())?"":"\n");
            }
        }
        
        if(remove_more)
            std::move(ctx) << log_erase(1);
        return std::move(ctx);
    }

}

#endif