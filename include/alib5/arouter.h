/**
 * @file arouter.h
 * @brief Tree-based path router with full/any match rules, cursor-driven traversal and configurable dispatch results.
 * 简单的路径分发器
 * @author aaaa0ggmc
 * @date 2026/12/01
 * @version 5.0
 * @copyright Copyright(c) 2026
 */
#ifndef ALIB5_AROUTER
#define ALIB5_AROUTER
#include <alib5/aparser.h>
#include <optional>

namespace alib5{
    /**
     * @brief Concept requiring a router judge functor callable with `pcursor_t*` and convertible to `panalyser_t`. / 约束路由节点判定函数：接收 `pcursor_t*` 并返回可转换为 `panalyser_t` 的结果。
     * @tparam T Candidate judge callable type. / 候选判定函数类型。
     */
    template<class T> concept JudgeFn = requires(T&&t,pcursor_t & cursor){
        { t(&cursor) } -> std::convertible_to<panalyser_t>;
    };
    /**
     * @brief Concept requiring a remainder-roamer functor callable with `panalyser_t*`. / 约束剩余参数漫游处理函数：接收 `panalyser_t*`。
     * @tparam T Candidate roamer callable type. / 候选漫游函数类型。
     */
    template<class T> concept RoamerFn = requires(T&&t,panalyser_t & cursor){
        { t(&cursor) } -> std::convertible_to<void>;
    };

    /**
     * @brief Tree node inside Router storing a match rule, dispatcher id, and PMR-backed child nodes. / 路由树节点，存储匹配规则、分发器标识与 PMR 管理的子节点映射。
     * @note PMR & lifetime: `children` uses the injected `std::pmr::memory_resource*`; `RouterNode` supports allocator-aware copy/move construction and resets its internal `any_cache` on copy/move to avoid dangling pointers. / PMR 与生命周期：`children` 使用构造注入的 PMR 内存资源；拷贝/移动时自动重置 `any_cache` 以防悬垂指针。
     */
    struct ALIB5_API RouterNode{
        /// @brief PMR polymorphic allocator alias enabling uses-allocator construction in PMR containers. / PMR 多态分配器别名，支持 PMR 容器的 uses-allocator 构造。
        using allocator_type = std::pmr::polymorphic_allocator<std::byte>;

        /**
         * @brief Route dispatcher identifier wrapper (`0` denotes unset or default dispatcher). / 路由分发器标识包装（`0` 表示未指定或使用默认分发器）。
         */
        struct ALIB5_API Dispatcher{
            /// @brief Numeric dispatcher id (`0` = none/default). / 分发器数值标识（`0` 表示无/默认）。
            int64_t id;
            /// @brief Implicitly construct a Dispatcher from an integer id (defaults to `0`). / 从整数标识构造分发器（默认 `0`）。
            Dispatcher(int64_t i = 0):id(i){}
            /// @brief Implicit conversion to underlying `int64_t` id. / 隐式转换为底层 `int64_t` 标识。
            operator int64_t(){return id;}

            /// @brief Write a formatted representation into a log-like target. / 写入日志目标（alib6 对齐）。
            template<class Target>
            void write_to_log(Target& target) const {
                std::format_to(std::back_inserter(target), "Dispatcher({})", id);
            }
        };
        /**
         * @brief Token matching rule applied at a router tree level. / 路由树节点匹配规则枚举。
         *
         * @par Original Comment:
         * 此处路径的规则，目前分两种
         * Any 表示此处随意匹配
         * Full 表示此处匹配完整的name
         * 对于any匹配，如果存在name则会把name视为匹配规则的id存储到dispatchresult的unordered_map中
         * 如果不存在则不管
         * 而对于command line的使用场景也没关系，除了每个层级的options匹配，dispatch_result还会返回一个
         * remains analyser来告诉你还没有处理完毕的数据
         * 那这里你就会问了，这个follow不是第三个吗？
         * 其实这个follow只是拿给add_route使用的，实际的树中出现follow默认为Full
         * 只有full和any
         * 同时一层只允许一个any
         */
        enum MatchRule{
            Follow, ///< Keep existing rule when updating an existing node in `add_route` (treated as `Full` in matching). / 保持既有规则（实际匹配中视为 `Full`）。
            Full,   ///< Require exact token name match. / 完整精确匹配节点名称。
            Any     ///< Wildcard capture matching any token (at most one `Any` child per parent). / 通配捕获任意 token（同层最多允许一个 `Any` 子节点）。
        };
        
        /// @brief Match rule for this node. / 本节点的匹配规则。
        MatchRule rule { Follow };
        /// @brief Dispatcher associated with this node. / 本节点关联的分发器。
        Dispatcher dispatcher { 0 };
        /// @brief Transparent-hash PMR map of child route nodes keyed by segment name. / 按路径段名索引的透明哈希 PMR 子节点映射表。
        std::pmr::unordered_map<
            std::pmr::string,
            RouterNode,
            detail::TransparentStringHash, 
            detail::TransparentStringEqual
        > children;

        /// @brief Construct an empty RouterNode backed by @p __a. / 使用 PMR 内存资源 @p __a 构造空路由节点。
        RouterNode(std::pmr::memory_resource * __a = ALIB5_DEFAULT_MEMORY_RESOURCE):children(__a){}

        /// @brief Copy constructor (clears cached wildcard pointer so it re-resolves lazily). / 拷贝构造（清空 `any_cache` 以便在新节点上惰性重建）。
        RouterNode(const RouterNode& other)
            : rule(other.rule), dispatcher(other.dispatcher), children(other.children) {}

        /// @brief Allocator-extended copy constructor using `alloc.resource()`. / 分配器扩展拷贝构造函数。
        RouterNode(const RouterNode& other, const allocator_type& alloc)
            : rule(other.rule), dispatcher(other.dispatcher), children(other.children, alloc.resource()) {}

        /// @brief Move constructor (nulls source's `any_cache`). / 移动构造函数（重置源节点的 `any_cache`）。
        RouterNode(RouterNode&& other) noexcept
            : rule(other.rule), dispatcher(other.dispatcher), children(std::move(other.children)) {
            other.any_cache = nullptr;
            other.any_name = "";
        }

        /// @brief Allocator-extended move constructor using `alloc.resource()`. / 分配器扩展移动构造函数。
        RouterNode(RouterNode&& other, const allocator_type& alloc)
            : rule(other.rule), dispatcher(other.dispatcher), children(std::move(other.children), alloc.resource()) {
            other.any_cache = nullptr;
            other.any_name = "";
        }

        /// @brief Copy assignment (clears local `any_cache`). / 拷贝赋值运算符。
        RouterNode& operator=(const RouterNode& other) {
            if (this == &other) return *this;
            rule = other.rule;
            dispatcher = other.dispatcher;
            any_cache = nullptr;
            any_name = "";
            children = other.children;
            return *this;
        }

        /// @brief Move assignment (clears both local and source `any_cache`). / 移动赋值运算符。
        RouterNode& operator=(RouterNode&& other) {
            if (this == &other) return *this;
            rule = other.rule;
            dispatcher = other.dispatcher;
            any_cache = nullptr;
            any_name = "";
            other.any_cache = nullptr;
            other.any_name = "";
            children = std::move(other.children);
            return *this;
        }
    
    private:
        RouterNode* any_cache { nullptr }; 
        std::string_view any_name { "" };
    public:
        /**
         * @brief Find (and lazily cache) the single `Any` wildcard child under this node, if any. / 查找并惰性缓存当前节点下唯一的 `Any` 通配子节点。
         * @return Pair of `(wildcard_key_name, node_ptr)`, or `("", nullptr)` if none exists. / 返回 `(通配键名, 节点指针)`，不存在时返回 `("", nullptr)`。
         * @note Safe to cache pointers because the tree does not support node deletion. / 树不提供删除节点接口，因此指针缓存安全。
         */
        std::pair<std::string_view,RouterNode*> find_any(){
            if(any_cache){
                return {any_name,any_cache};
            }else{
                for(auto & [name,v] : children){
                    if(v.rule == Any){
                        any_cache = &v;
                        any_name = name;
                        return {any_name,&v};
                    }
                }
            }
            return {"",nullptr};
        }
    };

    /**
     * @brief Tree-based path router supporting exact segments, `{any}` captures, and per-depth cursor analysis. / 基于前缀树的路径路由器，支持精确段匹配、`{any}` 通配捕获与逐层游标分析。
     * @note PMR & thread safety: all nodes under @ref root allocate from the `memory_resource*` bound to `root`; `match()` allocates `DispatchResult` from the same resource. Concurrent `add_route()` and `match()` require external synchronization. / PMR 与线程安全：路由树节点及 `match()` 返回的 `DispatchResult` 均使用 `root` 绑定的 PMR 内存资源；并发修改与匹配需外部同步。
     */
    struct ALIB5_API Router{
        /// @brief Root node of the routing tree. / 路由树根节点。
        RouterNode root;

        /**
         * @brief Collected route-matching output (dispatchers, captured `{any}` keys, per-depth analysers, remains, and matched route names). / 路由匹配结果集，包含命中分发器链、通配键值、每层分析器、剩余参数与匹配路径。
         */
        struct ALIB5_API DispatchResult{
            /// @brief Dispatcher sequence collected along matched tree depths. / 沿匹配路径收集的分发器序列。
            std::pmr::vector<RouterNode::Dispatcher> dispatches;
            /// @brief Key-value map of captured `{any}` wildcard segments. / `{any}` 通配节点捕获的键值映射。
            std::pmr::unordered_map<
                std::pmr::string,
                std::pmr::string,    
                detail::TransparentStringHash,
                detail::TransparentStringEqual
            > keys;
            /// @brief Per-depth sub-analysers emitted by the judge callback. / 各层由判定回调生成的子分析器列表。
            std::pmr::vector<panalyser_t> depth_analysers;
            /// @brief Unconsumed trailing tokens (head starts at the last matched depth). / 未被路由消耗的剩余 token 切片。
            std::pmr::vector<std::string_view> remains; // head为最后一个层级的起始子
            /// @brief Matched route segment names along the traversal path. / 遍历命中的各层路由段名。
            std::pmr::vector<std::string_view> routes;

            /// @brief Construct a PMR-backed DispatchResult bound to @p __a. / 构造绑定到 @p __a 的 PMR 路由匹配结果（alib6 对齐）。
            explicit DispatchResult(std::pmr::memory_resource* __a = ALIB5_DEFAULT_MEMORY_RESOURCE)
                : dispatches(__a), keys(__a), depth_analysers(__a), remains(__a), routes(__a) {}

            /// @brief Write a formatted summary into a log-like target. / 写入日志目标。
            template<class Target>
            void write_to_log(Target& target) const {
                std::format_to(
                    std::back_inserter(target),
                    "DispatchResult(dispatches={}, keys={}, remains={})",
                    dispatches.size(), keys.size(), remains.size()
                );
            }
        };

        /**
         * @brief Compile-time flags controlling which fields `Router::match()` populates in `DispatchResult`. / 控制 `Router::match()` 填充哪些 `DispatchResult` 字段的编译期开关。
         */
        struct MatchSettings{
            /// @brief Capture `{any}` wildcard key-value pairs into `DispatchResult::keys`. / 是否生成 `{any}` 节点对应的 k-v。
            bool keys = true;
            /// @brief Store per-depth sub-analysers returned by `Judge` into `DispatchResult::depth_analysers`. / 是否保存每层的解析器。
            bool analyser = true;
            /// @brief Populate unconsumed trailing tokens into `DispatchResult::remains`. / 是否生成最终剩余数据。
            bool remains = true;
            /// @brief Record traversed dispatchers into `DispatchResult::dispatches`. / 是否保存走过的 dispatcher。
            bool dispatchers = true;
            /// @brief Record matched segment names into `DispatchResult::routes`. / 是否保存走过的路径段名。
            bool routes = true;
        };
        /// @brief Default match settings enabling all result fields. / 默认开启全部结果字段的匹配设置。
        constexpr static MatchSettings default_match_settings = MatchSettings{
            true,true,true,true,true
        };
        
        /**
         * @brief Fluent builder handle referencing a `RouterNode` for creating nested route groups. / 用于流式构建路由子树节点的句柄。
         */
        struct Node{
            // 恰好routernode是长时间引用
            /// @brief Non-owning pointer to the wrapped RouterNode (must remain valid while Node is used). / 指向底层 RouterNode 的非拥有指针。
            RouterNode * parent;

            /**
             * @brief Create or select a child route node named @p name, optionally assigning @p dispatch. / 创建或获取名为 @p name 的子节点，可选设置分发器。
             * @param name Segment name (or `{key}` for wildcard). / 子路径段名。
             * @param dispatch Optional dispatcher id to assign. / 可选分发器标识。
             * @return Builder Node handle for the child. / 子节点构建句柄。
             */
            Node ALIB5_API Group(std::string_view name,std::optional<RouterNode::Dispatcher> dispatch = std::nullopt);

            /**
             * @brief Assign dispatcher @p disp to the wrapped node (panics if invalid). / 为当前节点设置分发器 @p disp。
             * @param disp Dispatcher identifier. / 分发器标识。
             */
            inline void dispatch(RouterNode::Dispatcher disp){
                // alib6 parity: release 下同样生效（panic_debug 在 NDEBUG 下会被移除）
                panic_if(!parent,"Invalid group context");
                [[unlikely]] if(!parent)return;
                parent->dispatcher = disp;
            }

            /**
             * @brief Set match rule @p rule on the wrapped node (panics if invalid). / 设置当前节点的匹配规则 @p rule。
             * @param rule MatchRule (`Full`, `Any`, or `Follow`). / 匹配规则。
             */
            inline void rule(RouterNode::MatchRule rule){
                panic_if(!parent,"Invalid group context");
                [[unlikely]] if(!parent)return;
                parent->rule = rule;
            }

            /// @brief Shorthand assignment delegating to dispatch(). / 赋值操作符语法糖，等价于 dispatch()。
            inline void operator=(RouterNode::Dispatcher disp){
                dispatch(disp);
            }

            /// @brief Assign via a custom object exposing `v.dispatch(*this)`. / 通过支持 `v.dispatch(*this)` 的自定义对象进行分发绑定。
            template<class T> inline void operator=(T && v) requires
            requires(T & t){
                t.dispatch(*this);
            }{
                v.dispatch(*this);
            }
        };

        /// @brief Remove all routes while preserving `root`'s PMR memory resource. / 清空全部路由并保留 `root` 原有的 PMR 内存资源。
        inline void clear(){
            // alib6 parity: 清空时保留原分配器
            root = RouterNode{root.children.get_allocator().resource()};
        }

        /**
         * @brief Create or access a top-level route group under `root`. / 在根节点下创建或获取顶级路由组。
         * @param name Child segment name. / 子路径段名。
         * @param dispatch Optional dispatcher identifier. / 可选分发器标识。
         * @return Builder Node handle for the child. / 子节点构建句柄。
         */
        inline Node Group(std::string_view name,std::optional<RouterNode::Dispatcher> dispatch = std::nullopt){
            return Node{&root}.Group(name,dispatch);
        }

        /**
         * @brief Attach a pre-built subtree @p nodes under top-level segment @p node_name. / 在顶层路径 @p node_name 下挂载预构建的子树 @p nodes。
         * @param node_name Segment name under `root`. / 根节点下的子路径名。
         * @param nodes Subtree to copy/attach. / 待挂载的子树。
         * @return True on success, false on route conflict. / 成功返回 true，发生冲突返回 false。
         */
        bool ALIB5_API add_route(std::string_view node_name,const RouterNode & nodes) ALIB5_NOEXCEPT;
        /**
         * @brief Match tokens from @p parser against the routing tree using @p Fn per level and @p Rn for trailing tokens. / 从 @p parser 逐层匹配路由树，每层调用 @p Fn 消费选项，剩余 token 交由 @p Rn 处理。
         * @tparam settings Compile-time MatchSettings controlling populated result fields. / 控制填充字段的编译期匹配选项。
         * @tparam Judge Per-level cursor judge callable satisfying `JudgeFn`. / 满足 `JudgeFn` 的逐层判定回调。
         * @tparam Roamer Trailing-token consumer callable satisfying `RoamerFn`. / 满足 `RoamerFn` 的剩余参数漫游回调。
         * @param parser Analyser providing input tokens. / 提供输入 token 序列的分析器。
         * @param Fn Judge callback invoked at each matched node. / 每个命中节点调用的判定函数。
         * @param Rn Roamer callback invoked when unconsumed tokens remain. / 存在剩余 token 时调用的漫游函数。
         * @param remove_head If true, drops the first token (e.g. executable name in argv) before routing. / 是否移除首个元素（如 CLI 的程序名），关系到树的正确索引。
         * @return DispatchResult allocated from `root`'s PMR resource. / 使用 `root` 同一 PMR 内存资源分配的匹配结果。
         */
        template<
            MatchSettings settings = default_match_settings,
            JudgeFn Judge,
            RoamerFn Roamer
        >  DispatchResult match(panalyser_t parser,Judge && Fn,Roamer && Rn,bool remove_head) ALIB5_NOEXCEPT;
        /**
         * @brief Convenience overload constructing an Analyser from @p parser before matching. / 便捷重载：从 @p parser 构造 Analyser 后执行路由匹配。
         * @tparam settings Compile-time MatchSettings. / 编译期匹配选项。
         * @tparam Judge Per-level judge callable satisfying `JudgeFn`. / 逐层判定回调类型。
         * @tparam Roamer Trailing-token consumer callable satisfying `RoamerFn`. / 剩余参数漫游回调类型。
         * @param parser Parsed command tokens. / 已解析的命令对象。
         * @param Fn Judge callback. / 判定回调。
         * @param Rn Roamer callback. / 漫游回调。
         * @param remove_head Whether to strip the leading head token (defaults to `true`). / 是否移除首部命令头（默认 `true`）。
         * @return DispatchResult populated according to @p settings. / 按 @p settings 填充的匹配结果。
         */
        template<
            MatchSettings settings = default_match_settings,
            JudgeFn Judge,
            RoamerFn Roamer
        > inline DispatchResult match(Parser & parser,Judge && Fn,Roamer && Rn,bool remove_head = true) ALIB5_NOEXCEPT{
            return match<settings>(parser.analyse(),std::forward<Judge>(Fn),std::forward<Roamer>(Rn),remove_head);
        }

        /**
         * @brief Register a route from an explicit segment span @p path with terminal @p dispatcher. / 按路径段切片 @p path 注册路由并绑定终端分发器 @p dispatcher。
         * @param path Ordered route segments (e.g. `{"server", "{id}", "start"}`; `{...}` denotes `Any`). / 有序路径段切片（`{...}` 表示 `Any` 通配）。
         * @param dispatcher Dispatcher attached to the final segment. / 绑定到末端节点的分发器。
         * @return True if inserted without conflict, false otherwise. / 无冲突插入成功返回 true，否则返回 false。
         */
        bool ALIB5_API add_route(std::span<const std::string_view> path,RouterNode::Dispatcher dispatcher) ALIB5_NOEXCEPT;

        /**
         * @brief Register a slash-delimited route string (e.g. `"server/{id}/start"`), treating `{name}` segments as `Any`. / 通过 `/` 分隔的路径字符串注册路由（如 `"server/{id}/start"`），花括号包裹的段自动视为 `Any`。
         * @param path Slash-separated route pattern (leading `/` segments are skipped). / `/` 分隔的路由模式（会自动跳过前导空段）。
         * @param dispatcher Dispatcher attached to the terminal node. / 绑定到末端节点的分发器。
         * @return True if registered without conflict, false if empty or conflicted. / 成功返回 true，路径为空或冲突返回 false。
         */
        inline bool add_route(std::string_view path,RouterNode::Dispatcher dispatcher){
            size_t valid = 0;
            auto c = str::split(path,'/');
        
            for(auto v : c){
                if(v.empty())++valid;
                else break;
            }
            if(valid == c.size())return false;
            return add_route(std::span(c.begin() + valid,c.end()),dispatcher);
        }
    };

    /// @brief Alias for `RouterNode::Dispatcher`. / `RouterNode::Dispatcher` 别名。
    using rdispatcher_t = RouterNode::Dispatcher;
    /// @brief Alias for `Router::Node`. / `Router::Node` 别名。
    using rgroup_t = Router::Node;
}

namespace alib5{
    template<
        Router::MatchSettings conf,
        JudgeFn Judge,
        RoamerFn Roamer 
    > inline Router::DispatchResult Router::match(panalyser_t parser,Judge && Fn,Roamer && Rn,bool remove_head) ALIB5_NOEXCEPT{
        DispatchResult result(root.children.get_allocator().resource());
        // 移除掉最开始的命令头
        // 一般为CLI的时候用到
        // 比如git remove XXX --> remove XXX
        // 这样的话就算程序改名字了还是可以锁定树的
        // 但是如果你是做带命令行的程序的话其实是不需要remove的
        // alib6 parity: inputs 为空时不得 erase(begin())，否则越界
        if(remove_head && !parser.inputs.empty())parser.inputs.erase(parser.inputs.begin());
        std::optional<pcursor_t> c;
        c.emplace(parser.as_cursor());
        RouterNode * focus = &root;

        // 如果早退,理论上parser.inputs.size() == 0,判断条件为 > 1,是合理的
        while(parser && c && *c && !focus->children.empty()){
            auto token = c->head();
            auto it = focus->children.find(token.data);
            if(it != focus->children.end() && it->second.rule != RouterNode::Any){
                focus = &(it->second);
                if constexpr(conf.routes){
                    result.routes.emplace_back(it->first);
                }
            }else{
                // 可能存在any
                auto t = focus->find_any();
                if(t.second){
                    focus = t.second;
                    // 存在any对象
                    if constexpr(conf.keys){
                        result.keys.emplace(
                            t.first,
                            token.data
                        );
                    }
                    if constexpr(conf.routes){
                        result.routes.emplace_back(t.first);
                    }
                }else{
                    // 连any都找不到那不就是到这里就结束了吗?
                    break;
                }
            }
            if constexpr(conf.dispatchers){
                result.dispatches.push_back(focus->dispatcher);
            }
            // 找到了,同时装载数据
            // 这里应该是直接把一大块全部拿走了
            if constexpr(conf.analyser){
                result.depth_analysers.push_back(Fn(&(*c)));
            }else Fn(&(*c));
            if(*c)c->commit();
            c.emplace(parser.as_cursor());
        }
        // 这里构造数据
        bool need_build = true;
        /// 一般来讲只有这个是异常
        if(parser.inputs.size() == 1){
            auto it = focus->children.find(parser.inputs[0]);
            RouterNode::Dispatcher disp;

            if(it != focus->children.end() && it->second.rule != RouterNode::Any){
                need_build = false;
                disp = it->second.dispatcher;
                if constexpr(conf.routes){
                    result.routes.emplace_back(it->first);
                }
            }else if(focus->find_any().second != nullptr){
                auto t = focus->find_any();
                if constexpr(conf.keys){
                    result.keys.emplace(
                        t.first,
                        parser.inputs[0]
                    );
                }
                disp = t.second->dispatcher;
                need_build = false;
                if constexpr(conf.routes){
                    result.routes.emplace_back(t.first);
                }
            }
            if(!need_build){
                auto cc = parser.as_cursor();
                if constexpr(conf.dispatchers){
                    result.dispatches.push_back(disp);
                }
                if constexpr(conf.analyser){
                    result.depth_analysers.emplace_back(Fn(&cc));
                }else Fn(&cc);
                if constexpr(conf.remains) {
                    result.remains = {};
                }
            }
        }
        if constexpr(conf.remains){
            if(need_build && parser.inputs.size()){
                parser.inputs.insert(
                    parser.inputs.begin(),"--REMAINS--");
                Rn(&parser);
                result.remains.insert(result.remains.begin(),parser.inputs.begin() + 1,parser.inputs.end());
            }
        }
        return result;
    }
}

#endif