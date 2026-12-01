/**
 * @file cmd.cpp
 * @author aaaa0ggmc (lovelinux@yslwd.eu.org)
 * @brief Implementation of CLI Command interpreter, hierarchical option scoping, and help tree rendering / 命令行 CLI 解释与分发引擎实现 (alib6.core)
 * @version 6.0
 * @date 2026-08-26
 * 
 * @copyright Copyright (c) 2026
 * 
 */
module;
#include <alib6/config.h>

module alib6.core;
import std;

namespace pmr = std::pmr;

namespace alib6 {

namespace {
    /// 参与「命令行 token 匹配」的键。规范名 name 只在没有 long_name/short_name 时才参与：
    /// 否则 `.name="instance"` 会把同名的子命令 token 当成选项吞掉（路由名与选项名撞车）。
    template<class T>
    std::array<std::string_view, 3> token_keys(const T& x) {
        if (x.long_name.empty() && x.short_name.empty()) return {x.name, std::string_view{}, std::string_view{}};
        return {x.long_name, x.short_name, std::string_view{}};
    }
}

    Command::Command(memory_resource* mem)
        : parser(mem)
        , router(mem)
        , registered_options(mem)
        , registered_toggles(mem)
        , alias_to_opt_idx(mem)
        , alias_to_toggle_idx(mem)
        , dispatchers(mem) {}

    void Command::register_option(Option opt) {
        usize idx = registered_options.size();
        registered_options.push_back(opt);

        auto mem = alias_to_opt_idx.get_allocator().resource();
        if (!opt.name.empty()) alias_to_opt_idx.insert_or_assign(pmr::string(opt.name, mem), idx);
        if (!opt.short_name.empty()) alias_to_opt_idx.insert_or_assign(pmr::string(opt.short_name, mem), idx);
        if (!opt.long_name.empty()) alias_to_opt_idx.insert_or_assign(pmr::string(opt.long_name, mem), idx);
    }

    void Command::register_toggle(Toggle tog) {
        usize idx = registered_toggles.size();
        registered_toggles.push_back(tog);

        auto mem = alias_to_toggle_idx.get_allocator().resource();
        if (!tog.name.empty()) alias_to_toggle_idx.insert_or_assign(pmr::string(tog.name, mem), idx);
        if (!tog.short_name.empty()) alias_to_toggle_idx.insert_or_assign(pmr::string(tog.short_name, mem), idx);
        if (!tog.long_name.empty()) alias_to_toggle_idx.insert_or_assign(pmr::string(tog.long_name, mem), idx);
    }

    bool Command::Input::has(std::string_view name) const noexcept {
        auto it = cmd.alias_to_toggle_idx.find(name);
        if (it != cmd.alias_to_toggle_idx.end()) {
            const auto& tog = cmd.registered_toggles[it->second];
            for (const auto& layer : found_toggles) {
                if ((!tog.name.empty() && layer.contains(tog.name)) ||
                    (!tog.short_name.empty() && layer.contains(tog.short_name)) ||
                    (!tog.long_name.empty() && layer.contains(tog.long_name))) {
                    return true;
                }
            }
        }

        // 兼容在 toggles 中直接按原始字符串查找
        for (const auto& layer : found_toggles) {
            if (layer.contains(name)) return true;
        }
        return false;
    }

    pvalue_t Command::Input::get(std::string_view name) const noexcept {
        auto it = cmd.alias_to_opt_idx.find(name);
        if (it != cmd.alias_to_opt_idx.end()) {
            const auto& opt = cmd.registered_options[it->second];
            // 从当前层级向上回溯搜索
            for (auto layer_it = found_options.rbegin(); layer_it != found_options.rend(); ++layer_it) {
                if (!opt.long_name.empty()) {
                    auto match = layer_it->find(opt.long_name);
                    if (match != layer_it->end()) return match->second;
                }
                if (!opt.short_name.empty()) {
                    auto match = layer_it->find(opt.short_name);
                    if (match != layer_it->end()) return match->second;
                }
                if (!opt.name.empty()) {
                    auto match = layer_it->find(opt.name);
                    if (match != layer_it->end()) return match->second;
                }
            }

            if (!opt.default_val.empty()) {
                return pvalue_t(opt.default_val);
            }
        }

        for (auto layer_it = found_options.rbegin(); layer_it != found_options.rend(); ++layer_it) {
            auto match = layer_it->find(name);
            if (match != layer_it->end()) return match->second;
        }

        return pvalue_t(false);
    }

    panalyser_t Command::judge_fn(
        pcursor_t* cursor,
        pmr::unordered_set<std::string_view>& found_t,
        pmr::unordered_map<std::string_view, pvalue_t>& found_o,
        bool& opt_terminated
    ) {
        pvalue_t nval;
        while (*cursor && (nval = cursor->peek())) {
            bool matched = false;

            // 0. "--" 终止符：吞掉它，此后（含更深的路由层与 remains）不再解析选项/开关
            if (opt_terminated) break;
            if (nval.data == "--") {
                cursor->next();
                opt_terminated = true;
                break;
            }

            // 1. 尝试匹配 Option (如 --port=8080, --port 8080, -p 8080, -p8080)
            for (const auto& opt : registered_options) {
                std::array<std::string_view, 3> keys = token_keys(opt);
                for (auto k : keys) {
                    if (k.empty()) continue;
                    if (nval.data.starts_with(k)) {
                        const bool is_short = (k.size() == 2 && k[0] == '-' && k[1] != '-');
                        if (!is_short && nval.data.size() > k.size() && nval.data[k.size()] != '=') {
                            continue;
                        }
                        cursor->next();
                        if (is_short && nval.data.size() > k.size() && nval.data[k.size()] != '=') {
                            found_o.insert_or_assign(k, pvalue_t(nval.data.substr(k.size())));
                        } else {
                            auto bundle = cursor->next_value_bundle("=");
                            found_o.insert_or_assign(k, bundle.second);
                        }
                        matched = true;
                        break;
                    }
                }
                if (matched) break;
            }
            if (matched) continue;

            // 2. 尝试匹配 Toggle Flag (如 --verbose, -v)
            for (const auto& tog : registered_toggles) {
                std::array<std::string_view, 3> keys = token_keys(tog);
                for (auto k : keys) {
                    if (!k.empty() && nval.data == k) {
                        found_t.emplace(k);
                        cursor->next();
                        matched = true;
                        break;
                    }
                }
                if (matched) break;
            }
            if (matched) continue;

            break;
        }

        if (*cursor) return cursor->commit();
        return cursor->invalid();
    }

    pmr::vector<Command::Output> Command::dispatch_pipeline(bool remove_head) {
        auto mem = parser.resource;
        pmr::vector<pmr::unordered_set<std::string_view>> find_toggles(mem);
        pmr::vector<pmr::unordered_map<std::string_view, pvalue_t>> find_options(mem);
        pmr::vector<Output> outputs(mem);

        bool opt_terminated = false;

        // 根层（main 层）预扫描：吃掉「第一个路由 token 之前」的选项/开关，如 `prog -j -i /x mods list`。
        panalyser_t ana = parser.analyse();
        {
            auto& root_t = find_toggles.emplace_back();
            auto& root_o = find_options.emplace_back();
            usize i = remove_head ? 1 : 0;
            while (i < ana.inputs.size()) {
                const std::string_view tok = ana.inputs[i];
                if (tok == "--") {
                    ana.inputs.erase(ana.inputs.begin() + static_cast<std::ptrdiff_t>(i));
                    opt_terminated = true;
                    break;
                }
                bool matched = false;
                for (const auto& opt : registered_options) {
                    std::array<std::string_view, 3> keys = token_keys(opt);
                    for (auto k : keys) {
                        if (k.empty() || !tok.starts_with(k)) continue;
                        const bool is_short = (k.size() == 2 && k[0] == '-' && k[1] != '-');
                        if (!is_short && tok.size() > k.size() && tok[k.size()] != '=') continue;
                        usize eat = 1;
                        if (tok.size() > k.size()) {
                            usize offset = (tok[k.size()] == '=') ? (k.size() + 1) : k.size();
                            root_o.insert_or_assign(k, pvalue_t(tok.substr(offset)));
                        } else if (i + 1 < ana.inputs.size()) {
                            root_o.insert_or_assign(k, pvalue_t(ana.inputs[i + 1]));
                            eat = 2;
                        } else {
                            root_o.insert_or_assign(k, pvalue_t(false));
                        }
                        ana.inputs.erase(ana.inputs.begin() + static_cast<std::ptrdiff_t>(i),
                                         ana.inputs.begin() + static_cast<std::ptrdiff_t>(i + eat));
                        matched = true;
                        break;
                    }
                    if (matched) break;
                }
                if (!matched) {
                    for (const auto& tog : registered_toggles) {
                        std::array<std::string_view, 3> keys = token_keys(tog);
                        for (auto k : keys) {
                            if (!k.empty() && tok == k) {
                                root_t.emplace(k);
                                ana.inputs.erase(ana.inputs.begin() + static_cast<std::ptrdiff_t>(i));
                                matched = true;
                                break;
                            }
                        }
                        if (matched) break;
                    }
                }
                if (!matched) break;  // 第一个非选项 token（路由名/位置参数）：预扫描结束
            }
        }

        Router::DispatchResult result = router.match<
            Router::MatchSettings{.analyser = false}
        >(
            std::move(ana),
            [&](pcursor_t* p) {
                return judge_fn(
                    p,
                    find_toggles.emplace_back(),
                    find_options.emplace_back(),
                    opt_terminated
                );
            },
            [&](panalyser_t* rem_ana) {
                // remains 里的选项提取：已终止则整体跳过；否则只处理第一个 "--" 之前的部分，
                // "--" 自身移除，其后的 token 原样保留为位置参数。inputs[0] 是占位的 "--REMAINS--"。
                if (opt_terminated) return;
                pmr::vector<std::string_view> tail(parser.resource);
                bool had_dashdash = false;
                {
                    auto it = std::find(rem_ana->inputs.begin() + 1, rem_ana->inputs.end(), std::string_view("--"));
                    if (it != rem_ana->inputs.end()) {
                        had_dashdash = true;
                        tail.assign(it + 1, rem_ana->inputs.end());
                        rem_ana->inputs.erase(it, rem_ana->inputs.end());
                    }
                }
                struct TailRestore {
                    panalyser_t* a; pmr::vector<std::string_view>* t; bool on;
                    ~TailRestore() { if (on) a->inputs.insert(a->inputs.end(), t->begin(), t->end()); }
                } restore{rem_ana, &tail, had_dashdash};

                pmr::unordered_set<std::string_view>* last_t = nullptr;
                pmr::unordered_map<std::string_view, pvalue_t>* last_o = nullptr;

                if (!find_toggles.empty()) last_t = &find_toggles.back();
                else last_t = &find_toggles.emplace_back();

                if (!find_options.empty()) last_o = &find_options.back();
                else last_o = &find_options.emplace_back();

                for (const auto& opt : registered_options) {
                    std::array<std::string_view, 3> keys = token_keys(opt);
                    for (auto k : keys) {
                        if (k.empty()) continue;
                        auto vec = rem_ana->extract_options(k, "=");
                        if (!vec.empty()) {
                            last_o->insert_or_assign(k, vec.back());
                        }
                    }
                }

                for (const auto& tog : registered_toggles) {
                    std::array<std::string_view, 3> keys = token_keys(tog);
                    for (auto k : keys) {
                        if (!k.empty() && rem_ana->extract_flag(k)) {
                            last_t->emplace(k);
                        }
                    }
                }
            },
            remove_head
        );

        if (result.dispatches.empty()) {
            result.dispatches.push_back(rdispatcher_t(0));
        }

        for (usize i = 0; i < result.dispatches.size(); ++i) {
            std::function<Output(const Input&)>* func = nullptr;
            i64 disp_id = result.dispatches[i].id;

            if (disp_id != 0) {
                auto it = dispatchers.find(disp_id);
                if (it != dispatchers.end()) func = &it->second;
            } else if (default_dispatcher) {
                func = &default_dispatcher;
            }

            if (func) {
                Input in{
                    (i + 1 == result.dispatches.size()),
                    i,
                    find_toggles,
                    find_options,
                    result.keys,
                    result.remains,
                    result.routes,
                    *this
                };
                Output co = (*func)(in);
                if (co) {
                    outputs.emplace_back(co);
                }
                if (co.should_terminate) break;
            }
        }

        if (outputs.empty()) {
            outputs.emplace_back(Output::no_output());
        }
        return outputs;
    }

    pmr::string Command::generate_help_string(memory_resource* mem, bool color) const {
        pmr::string buf(mem);

        constexpr std::string_view STEP = "    ";
        constexpr std::string_view BAR  = "│   ";
        constexpr std::string_view TEE  = "├── ";
        constexpr std::string_view ELB  = "└── ";

        const std::string_view c_cyan   = color ? "\033[36m" : "";
        const std::string_view c_yellow = color ? "\033[33m" : "";
        const std::string_view c_green  = color ? "\033[32m" : "";
        const std::string_view c_reset  = color ? "\033[0m" : "";

        // 1. 递归输出路由树 (DFS，按键字典序排序保证确定性输出)
        struct NodeEntry {
            const RouterNode* node{nullptr};
            std::string_view name;
        };

        pmr::vector<NodeEntry> stack(mem);
        auto push_sorted_children = [&](const auto& children_map) {
            usize start_idx = stack.size();
            for (const auto& [k, v] : children_map) {
                stack.push_back(NodeEntry{&v, k});
            }
            // 按降序排列使 pop_back() 时按字典序输出
            std::sort(stack.begin() + start_idx, stack.end(), [](const NodeEntry& a, const NodeEntry& b) {
                return a.name > b.name;
            });
        };
        push_sorted_children(router.root.children);

        pmr::vector<bool> is_last_at_depth(16, false, mem);
        usize depth = 0;

        while (!stack.empty()) {
            auto current = stack.back();
            stack.pop_back();

            if (current.node == nullptr) {
                if (depth > 0) --depth;
                continue;
            }

            // 输出前缀缩进
            for (usize i = 0; i + 1 < depth; ++i) {
                buf.append(is_last_at_depth[i + 1] ? STEP : BAR);
            }

            if (depth + 1 >= is_last_at_depth.size()) {
                is_last_at_depth.resize(depth + 8, false);
            }
            if (depth >= 1) {
                if (stack.empty() || stack.back().node == nullptr) {
                    buf.append(ELB);
                    is_last_at_depth[depth] = true;
                } else {
                    buf.append(TEE);
                    is_last_at_depth[depth] = false;
                }
            }

            // 输出节点名称
            if (current.node->rule == RouterNode::MatchRule::Any) {
                std::format_to(std::back_inserter(buf), "{}{{{}}}{}\n", c_yellow, current.name, c_reset);
            } else {
                std::format_to(std::back_inserter(buf), "{}{}{}\n", c_cyan, current.name, c_reset);
            }

            if (!current.node->children.empty()) {
                stack.push_back(NodeEntry{nullptr, ""});
                push_sorted_children(current.node->children);
                ++depth;
            }
        }

        auto format_names = [&](const auto& item, pmr::string& out) {
            out.clear();
            if (!item.short_name.empty()) {
                out.append(item.short_name);
                if (!item.long_name.empty()) out.append(", ");
            }
            if (!item.long_name.empty()) {
                out.append(item.long_name);
            }
            if (out.empty()) out.assign(item.name);
        };

        pmr::string names(mem);
        pmr::string def_str(mem);

        // 2. 输出支持的选项列表
        if (!registered_options.empty()) {
            std::format_to(std::back_inserter(buf), "\n{}Supported options:{}\n", c_green, c_reset);
            usize max_len = 0;
            for (const auto& opt : registered_options) {
                format_names(opt, names);
                if (names.size() > max_len) max_len = names.size();
            }
            max_len += 2;

            for (const auto& opt : registered_options) {
                format_names(opt, names);
                def_str.clear();
                if (!opt.default_val.empty()) {
                    std::format_to(std::back_inserter(def_str), "[default: {}]", opt.default_val);
                }

                std::format_to(
                    std::back_inserter(buf),
                    "  {}{:<{}}{} {:<16} {}\n",
                    c_cyan, names, max_len, c_reset,
                    def_str,
                    opt.description
                );
            }
        }

        // 3. 输出支持的开关列表
        if (!registered_toggles.empty()) {
            std::format_to(std::back_inserter(buf), "\n{}Supported toggles:{}\n", c_green, c_reset);
            usize max_len = 0;
            for (const auto& tog : registered_toggles) {
                format_names(tog, names);
                if (names.size() > max_len) max_len = names.size();
            }
            max_len += 2;

            for (const auto& tog : registered_toggles) {
                format_names(tog, names);
                std::format_to(
                    std::back_inserter(buf),
                    "  {}{:<{}}{} {}\n",
                    c_cyan, names, max_len, c_reset,
                    tog.description
                );
            }
        }

        return buf;
    }

} // namespace alib6
