/**
 * @file router.cpp
 * @author aaaa0ggmc (lovelinux@yslwd.eu.org)
 * @brief Implementation of prefix-tree Router construction and route merging / 路由节点构建与前缀树路由合并实现 (alib6.core)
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

    Router::Node Router::Node::Group(std::string_view name, std::optional<RouterNode::Dispatcher> dispatch) {
        if (!parent) return {nullptr};
        if (name.empty()) return {parent};

        auto rulep = RouterNode::MatchRule::Full;
        RouterNode* n = nullptr;
        if (name.size() >= 2 && name.front() == '{' && name.back() == '}') {
            name = name.substr(1, name.size() - 2);
            rulep = RouterNode::MatchRule::Any;
        }

        pmr::string pname(str::unescape(name, parent->children.get_allocator().resource()));
        auto it = parent->children.find(pname);
        if (it == parent->children.end()) {
            n = &parent->children.emplace(pname, RouterNode{parent->children.get_allocator().resource()}).first->second;
            n->rule = rulep;
        } else {
            n = &it->second;
        }
        if (dispatch) n->dispatcher = *dispatch;
        return {n};
    }

    bool Router::add_route(std::span<const std::string_view> path, RouterNode::Dispatcher dispatcher, ErrorWrapper err) {
        if (path.empty()) return false;
        auto* mem = root.children.get_allocator().resource();
        RouterNode root_temp(mem);
        auto name = path[0];
        if (name.empty()) return false;

        if (name.size() >= 2 && name.front() == '{' && name.back() == '}') {
            name = name.substr(1, name.size() - 2);
            root_temp.rule = RouterNode::MatchRule::Any;
        } else {
            root_temp.rule = (path.size() == 1) ? RouterNode::MatchRule::Full : RouterNode::MatchRule::Follow;
        }
        RouterNode* focus = &root_temp;

        const auto tail = path.subspan(1);
        for (usize idx = 0; idx < tail.size(); ++idx) {
            auto d = tail[idx];
            if (d.empty()) continue;
            auto rule = (idx + 1 == tail.size()) ? RouterNode::MatchRule::Full : RouterNode::MatchRule::Follow;

            if (d.size() >= 2 && d.front() == '{' && d.back() == '}') {
                d = d.substr(1, d.size() - 2);
                rule = RouterNode::MatchRule::Any;
            }

            focus = &focus->children.emplace(
                str::unescape(d, mem),
                RouterNode{mem}
            ).first->second;

            focus->rule = rule;
        }

        focus->dispatcher = dispatcher;
        return add_route(str::unescape(name, mem), root_temp, err);
    }

    bool Router::add_route(std::string_view node_name, const RouterNode& nodes, ErrorWrapper err) {
        auto* mem = root.children.get_allocator().resource();
        pmr::deque<const RouterNode*> current_layer(mem);
        pmr::deque<const RouterNode*> next_layer(mem);

        pmr::deque<RouterNode*> appender(mem);
        pmr::deque<RouterNode*> next_appender(mem);
        {
            RouterNode* current_focus = nullptr;
            auto it_root = root.children.find(node_name);
            if (it_root != root.children.end()) {
                current_focus = &it_root->second;
                if (nodes.rule != RouterNode::MatchRule::Follow && current_focus->rule != RouterNode::MatchRule::Follow && nodes.rule != current_focus->rule) {
                    err.report("Router: Conflict root route rule for '{}'", node_name);
                    return false;
                }
                if (nodes.rule == RouterNode::MatchRule::Full && current_focus->rule == RouterNode::MatchRule::Follow) {
                    current_focus->rule = RouterNode::MatchRule::Full;
                }
                if (nodes.dispatcher.id != 0 || nodes.rule == RouterNode::MatchRule::Full) {
                    current_focus->dispatcher = nodes.dispatcher;
                }
            } else {
                if (nodes.rule == RouterNode::MatchRule::Any && root.find_any().second != nullptr) {
                    err.report("Router: Root cannot have 2 ANY leaves! ('{}')", node_name);
                    return false;
                }
                current_focus = &(root.children.emplace(
                    pmr::string(node_name, mem),
                    RouterNode(nodes, mem)
                ).first->second);
            }
            appender.push_back(current_focus);
        }

        current_layer.push_back(nullptr);
        current_layer.push_back(&nodes);

        while (!current_layer.empty()) {
            RouterNode* current = nullptr;
            while (!current_layer.empty()) {
                auto val = current_layer.front();
                current_layer.pop_front();
                if (val == nullptr) {
                    if (!appender.empty()) {
                        current = appender.front();
                        appender.pop_front();
                    }
                    continue;
                }

                if (!current) continue;
                bool has_any = current->find_any().second != nullptr;

                for (auto& [name, t] : val->children) {
                    auto it = current->children.find(name);
                    if (it == current->children.end()) {
                        if (t.rule == RouterNode::MatchRule::Any && has_any) {
                            err.report("Router: A node cannot have 2 ANY leaves! ('{}')", name);
                            return false;
                        }
                        if (t.rule == RouterNode::MatchRule::Any) has_any = true;
                        current->children.emplace(pmr::string(name, mem), RouterNode(t, mem));
                    } else {
                        RouterNode& r = it->second;
                        if (t.rule != RouterNode::MatchRule::Follow && r.rule != RouterNode::MatchRule::Follow && r.rule != t.rule) {
                            err.report("Router: Conflict route rule for '{}'", name);
                            return false;
                        }
                        if (t.rule == RouterNode::MatchRule::Full && r.rule == RouterNode::MatchRule::Follow) {
                            r.rule = RouterNode::MatchRule::Full;
                        }
                        if (t.dispatcher.id != 0 || t.rule == RouterNode::MatchRule::Full) {
                            r.dispatcher = t.dispatcher;
                        }
                        next_appender.push_back(&r);
                        next_layer.push_back(nullptr);
                        next_layer.push_back(&t);
                    }
                }
            }

            current_layer = std::move(next_layer);
            appender = std::move(next_appender);
            next_appender.clear();
            next_layer.clear();
        }
        return true;
    }

} // namespace alib6
