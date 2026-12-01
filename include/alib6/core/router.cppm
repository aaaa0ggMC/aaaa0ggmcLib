/**
 * @file router.cppm
 * @author aaaa0ggmc (lovelinux@yslwd.eu.org)
 * @brief Prefix-tree command/path router with `{param}` wildcard extraction and PMR storage / 基于前缀树的命令与路径分发路由器 (alib6.core:router)
 * @version 6.0
 * @date 2026-08-26
 * 
 * @copyright Copyright (c) 2026
 * 
 */
module;
#include <alib6/config.h>

export module alib6.core:router;
import std;
import :types;
import :memory;
import :concepts;
import :error;
import :debug;
import :bstd;
import :str;
import :parser;

namespace pmr = std::pmr;

export namespace alib6 {

    template<class T>
    concept JudgeFn = requires(T&& t, pcursor_t& cursor) {
        { t(&cursor) } -> std::convertible_to<panalyser_t>;
    };

    template<class T>
    concept RoamerFn = requires(T&& t, panalyser_t& cursor) {
        { t(&cursor) } -> std::convertible_to<void>;
    };

    /**
     * @brief Prefix-tree route node supporting exact (`Full`), intermediate (`Follow`), and wildcard (`Any`) matching / 前缀树路由节点
     * @note `any_cache` and `any_name` are lazily populated and intentionally cleared on copy/move to avoid dangling internal pointers / `any_cache` 与 `any_name` 为惰性缓存，拷贝或移动时会重置为空以避免悬垂
     */
    struct RouterNode {
        struct Dispatcher {
            i64 id{0};
            constexpr Dispatcher(i64 i = 0) noexcept : id(i) {}
            constexpr operator i64() const noexcept { return id; }

            template<class Target>
            void write_to_log(Target& target) const {
                std::format_to(std::back_inserter(target), "Dispatcher({})", id);
            }
        };

        enum class MatchRule : u8 {
            Follow,
            Full,
            Any
        };

        MatchRule rule{MatchRule::Follow};
        Dispatcher dispatcher{0};
        pmr::unordered_map<
            pmr::string,
            RouterNode,
            TransparentStringHash,
            TransparentStringEqual
        > children;

    private:
        mutable RouterNode* any_cache{nullptr};
        mutable std::string_view any_name{""};

    public:
        using allocator_type = pmr::polymorphic_allocator<std::byte>;

        explicit RouterNode(memory_resource* mem = get_default_resource())
            : children(mem) {}

        RouterNode(const allocator_type& alloc)
            : RouterNode(alloc.resource()) {}

        RouterNode(const RouterNode& other, memory_resource* mem = get_default_resource())
            : rule(other.rule)
            , dispatcher(other.dispatcher)
            , children(other.children, mem)
            , any_cache(nullptr)
            , any_name("") {}

        RouterNode(const RouterNode& other, const allocator_type& alloc)
            : RouterNode(other, alloc.resource()) {}

        RouterNode(RouterNode&& other) noexcept
            : rule(other.rule)
            , dispatcher(other.dispatcher)
            , children(std::move(other.children))
            , any_cache(nullptr)
            , any_name("") {
            other.any_cache = nullptr;
            other.any_name = "";
        }

        RouterNode(RouterNode&& other, memory_resource* mem)
            : rule(other.rule)
            , dispatcher(other.dispatcher)
            , children(std::move(other.children), mem)
            , any_cache(nullptr)
            , any_name("") {
            other.any_cache = nullptr;
            other.any_name = "";
        }

        RouterNode(RouterNode&& other, const allocator_type& alloc)
            : RouterNode(std::move(other), alloc.resource()) {}

        RouterNode& operator=(const RouterNode& other) {
            if (this != &other) {
                rule = other.rule;
                dispatcher = other.dispatcher;
                children = other.children;
                any_cache = nullptr;
                any_name = "";
            }
            return *this;
        }

        RouterNode& operator=(RouterNode&& other) {
            if (this != &other) {
                rule = other.rule;
                dispatcher = other.dispatcher;
                children = std::move(other.children);
                any_cache = nullptr;
                any_name = "";
                other.any_cache = nullptr;
                other.any_name = "";
            }
            return *this;
        }

        std::pair<std::string_view, RouterNode*> find_any() const {
            if (any_cache) {
                return {any_name, any_cache};
            }
            for (auto& [name, v] : children) {
                if (v.rule == MatchRule::Any) {
                    any_cache = const_cast<RouterNode*>(&v);
                    any_name = name;
                    return {any_name, any_cache};
                }
            }
            return {"", nullptr};
        }
    };

    using rdispatcher_t = RouterNode::Dispatcher;

    /**
     * @brief Prefix-tree path and command dispatcher / 路径与命令分发路由器
     * @note All route nodes, dynamic keys, and dispatch results allocate from the PMR resource passed to the constructor / 所有节点与匹配结果均使用构造时注入的 PMR 内存资源
     */
    struct Router {
        RouterNode root;

        explicit Router(memory_resource* mem = get_default_resource())
            : root(mem) {}

        struct DispatchResult {
            pmr::vector<RouterNode::Dispatcher> dispatches;
            pmr::unordered_map<
                pmr::string,
                pmr::string,
                TransparentStringHash,
                TransparentStringEqual
            > keys;
            pmr::vector<panalyser_t> depth_analysers;
            pmr::vector<std::string_view> remains;
            pmr::vector<std::string_view> routes;

            explicit DispatchResult(memory_resource* mem = get_default_resource())
                : dispatches(mem), keys(mem), depth_analysers(mem), remains(mem), routes(mem) {}

            template<class Target>
            void write_to_log(Target& target) const {
                std::format_to(
                    std::back_inserter(target),
                    "DispatchResult(dispatches={}, keys={}, remains={})",
                    dispatches.size(), keys.size(), remains.size()
                );
            }
        };

        struct MatchSettings {
            bool keys{true};
            bool analyser{true};
            bool remains{true};
            bool dispatchers{true};
            bool routes{true};
        };

        constexpr static MatchSettings default_match_settings{true, true, true, true, true};

        struct Node {
            RouterNode* parent{nullptr};

            Node Group(std::string_view name, std::optional<RouterNode::Dispatcher> dispatch = std::nullopt);

            void dispatch(RouterNode::Dispatcher disp) {
                if (!parent) panic("Invalid group context");
                parent->dispatcher = disp;
            }

            void rule(RouterNode::MatchRule r) {
                if (!parent) panic("Invalid group context");
                parent->rule = r;
            }

            void operator=(RouterNode::Dispatcher disp) {
                dispatch(disp);
            }

            template<class T>
            void operator=(T&& v) requires requires(T& t) { t.dispatch(*this); } {
                v.dispatch(*this);
            }
        };

        void clear() {
            root = RouterNode{root.children.get_allocator().resource()};
        }

        Node Group(std::string_view name, std::optional<RouterNode::Dispatcher> dispatch = std::nullopt) {
            return Node{&root}.Group(name, dispatch);
        }

        bool add_route(std::string_view node_name, const RouterNode& nodes, ErrorWrapper err = {});
        bool add_route(std::span<const std::string_view> path, RouterNode::Dispatcher dispatcher, ErrorWrapper err = {});

        bool add_route(std::string_view path, RouterNode::Dispatcher dispatcher, ErrorWrapper err = {}) {
            auto segments = str::split(path, '/', root.children.get_allocator().resource());
            usize valid = 0;
            for (auto v : segments) {
                if (v.empty()) ++valid;
                else break;
            }
            if (valid == segments.size()) return false;
            return add_route(std::span<const std::string_view>(segments.data() + valid, segments.size() - valid), dispatcher, err);
        }

        template<
            MatchSettings settings = default_match_settings,
            JudgeFn Judge,
            RoamerFn Roamer
        >
        DispatchResult match(panalyser_t parser, Judge&& fn, Roamer&& rn, bool remove_head = true) {
            DispatchResult result(root.children.get_allocator().resource());
            if (remove_head && !parser.inputs.empty()) {
                parser.inputs.erase(parser.inputs.begin());
            }

            std::optional<pcursor_t> c_opt;
            c_opt.emplace(parser.as_cursor());
            RouterNode* focus = &root;

            while (parser && *c_opt && !focus->children.empty()) {
                auto& c = *c_opt;
                auto token = c.head();
                auto it = focus->children.find(token.data);
                if (it != focus->children.end() && it->second.rule != RouterNode::MatchRule::Any) {
                    focus = &(it->second);
                    if constexpr (settings.routes) {
                        result.routes.emplace_back(it->first);
                    }
                } else {
                    auto [any_k, any_node] = focus->find_any();
                    if (any_node) {
                        focus = any_node;
                        if constexpr (settings.keys) {
                            result.keys.emplace(any_k, token.data);
                        }
                        if constexpr (settings.routes) {
                            result.routes.emplace_back(any_k);
                        }
                    } else {
                        break;
                    }
                }

                if constexpr (settings.dispatchers) {
                    result.dispatches.push_back(focus->dispatcher);
                }
                if constexpr (settings.analyser) {
                    result.depth_analysers.push_back(fn(&c));
                } else {
                    fn(&c);
                }

                if (c) c.commit();
                c_opt.emplace(parser.as_cursor());
            }

            bool need_build = true;
            if (parser.inputs.size() == 1) {
                auto it = focus->children.find(parser.inputs[0]);
                RouterNode::Dispatcher disp;

                if (it != focus->children.end() && it->second.rule != RouterNode::MatchRule::Any) {
                    need_build = false;
                    disp = it->second.dispatcher;
                    if constexpr (settings.routes) {
                        result.routes.emplace_back(it->first);
                    }
                } else {
                    auto [any_k, any_node] = focus->find_any();
                    if (any_node) {
                        if constexpr (settings.keys) {
                            result.keys.emplace(any_k, parser.inputs[0]);
                        }
                        disp = any_node->dispatcher;
                        need_build = false;
                        if constexpr (settings.routes) {
                            result.routes.emplace_back(any_k);
                        }
                    }
                }

                if (!need_build) {
                    auto cc = parser.as_cursor();
                    if constexpr (settings.dispatchers) {
                        result.dispatches.push_back(disp);
                    }
                    if constexpr (settings.analyser) {
                        result.depth_analysers.emplace_back(fn(&cc));
                    } else {
                        fn(&cc);
                    }
                    if constexpr (settings.remains) {
                        result.remains = {};
                    }
                }
            }

            if constexpr (settings.remains) {
                if (need_build && !parser.inputs.empty()) {
                    parser.inputs.insert(parser.inputs.begin(), "--REMAINS--");
                    rn(&parser);
                    if (parser.inputs.size() > 1) {
                        result.remains.insert(result.remains.begin(), parser.inputs.begin() + 1, parser.inputs.end());
                    }
                }
            }
            return result;
        }

        template<
            MatchSettings settings = default_match_settings,
            JudgeFn Judge,
            RoamerFn Roamer
        >
        DispatchResult match(Parser& parser, Judge&& fn, Roamer&& rn, bool remove_head = true) {
            return match<settings>(parser.analyse(), std::forward<Judge>(fn), std::forward<Roamer>(rn), remove_head);
        }
    };

    using rgroup_t = Router::Node;

} // namespace alib6
