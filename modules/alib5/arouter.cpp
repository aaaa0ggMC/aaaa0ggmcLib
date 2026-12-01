/**
 * @file arouter.cpp
 * @brief Trie-based command router construction (`Group`, BFS `add_route` merge) implementation. / 基于前缀树的命令路由器构建与 BFS 合并实现。
 */
#include <alib5/arouter.h>
#include <deque>

using namespace alib5;

Router::Node Router::Node::Group(std::string_view name,std::optional<RouterNode::Dispatcher> dispatch){
    // alib6 parity: release 下同样生效
    panic_if(!parent,"Invalid group context");
    [[unlikely]] if(!parent)return {NULL};
    if(name.empty())return {parent};

    auto rulep = RouterNode::Full;
    RouterNode * n = nullptr;
    // alib6 parity: 至少两个字符才可能是 {xxx}
    if(name.size() >= 2 && name.front() == '{' && name.back() == '}'){
        name = name.substr(1,name.size()-2);
        rulep = RouterNode::Any;
    }
    std::pmr::string pname (str::unescape(name,parent->children.get_allocator().resource()),parent->children.get_allocator().resource());
    auto it = parent->children.find(pname);
    if(it == parent->children.end()){
        n = &parent->children.emplace(pname,RouterNode(parent->children.get_allocator().resource())).first->second;
        n->rule = rulep;
    }else{
        n = &it->second;
    }
    if(dispatch)n->dispatcher = *dispatch;
    return {n};
}

bool Router::add_route(std::span<const std::string_view> path,RouterNode::Dispatcher dispatcher) ALIB5_NOEXCEPT {
    if(path.empty())return false;
    auto* mem = root.children.get_allocator().resource();
    RouterNode root_temp(mem);
    auto name = path[0];
    if(name.empty())return false;
    if(name.size() >= 2 && name.front() == '{' && name.back() == '}'){
        name = name.substr(1,name.size() - 2);
        root_temp.rule = RouterNode::Any;
    }else root_temp.rule = RouterNode::Follow;
    RouterNode * focus = &root_temp;
    
    for(auto d : path.subspan(1)){
        [[unlikely]] if(d.empty())continue;
        auto rule = RouterNode::Follow;

        if(d.size() >= 2 && d.front() == '{' && d.back() == '}'){
            d = d.substr(1,d.size() - 2);
            rule = RouterNode::Any;
        }
        
        focus = &focus->children.emplace(
            str::unescape(d,mem),
            RouterNode{mem}
        ).first->second;

        focus->rule = rule;
    }

    focus->dispatcher = dispatcher;
    if (focus->rule == RouterNode::Follow) {
        focus->rule = RouterNode::Full;
    }

    return add_route(str::unescape(name,mem),root_temp);
}

bool Router::add_route(std::string_view node_name,const RouterNode & nodes) ALIB5_NOEXCEPT {
    auto* mem = root.children.get_allocator().resource();
    std::pmr::deque<const RouterNode*> current_layer(mem);
    std::pmr::deque<const RouterNode*> next_layer(mem);

    std::pmr::deque<RouterNode*> appender(mem);
    std::pmr::deque<RouterNode*> next_appender(mem);
    {
        RouterNode * current_focus = nullptr;
        /// 先检测是否已经有children了
        auto it = root.children.find(node_name);
        if(it != root.children.end()){
            current_focus = &it->second;
            if(nodes.rule != RouterNode::Follow && nodes.rule != it->second.rule){
                /// 规则冲突
                invoke_error(err_conflict_router,"Conflict root route rule {}",node_name);
                return false;
            }
            if(nodes.rule != RouterNode::Follow || nodes.dispatcher.id != 0)current_focus->dispatcher = nodes.dispatcher;
        }
        if(!current_focus){
            if (nodes.rule == RouterNode::Any && root.find_any().second != nullptr) {
                invoke_error(err_conflict_router,"Root node would have 2 ANY leaves, which is forbidden! {}",node_name);
                return false;
            }
            current_focus = 
                &(root.children.emplace(
                    std::pmr::string(node_name, mem),
                    nodes
                ).first->second);
        }
        appender.push_back(current_focus);
    }

    /// 标记作用，意味着到了下一个appender的领域
    current_layer.push_back(nullptr);
    current_layer.push_back(&nodes);
    
    while(!current_layer.empty()){
        RouterNode * current = nullptr;
        while(!current_layer.empty()){
            auto val = current_layer.front();
            current_layer.pop_front();
            // 换层了，同时防止出现意外
            if(val == nullptr){
                if(!appender.empty()){
                    current = appender.front();
                    appender.pop_front();
                }
                continue;
            }
            
            bool has_any = current->find_any().second != nullptr;

            for(auto & [name,t] : val->children){
                auto it = current->children.find(name);
                if(it == current->children.end()){
                    if(t.rule == RouterNode::Any && has_any){
                        invoke_error(err_conflict_router,"A node would have 2 ANY leaves,which is forbidden! {}",name);
                        return false;
                    }
                    // 这是一个新的节点，直接照着emplace就行
                    auto & v = current->children.emplace(
                        name,
                        t
                    ).first->second;
                }else{
                    // 这是已经存在的节点，检查规则是否冲突
                    RouterNode & r = it->second;
                    if(t.rule != RouterNode::Follow && r.rule != t.rule){
                        invoke_error(err_conflict_router,"Conflict route rule {}",name);
                        return false;
                    }
                    if(t.rule != RouterNode::Follow || t.dispatcher.id != 0)r.dispatcher = t.dispatcher;
                    // 不冲突的话就可以迭代下一层级了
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