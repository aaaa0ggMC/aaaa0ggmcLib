/**
 * @file acommand.cpp
 * @brief Command dispatcher and option/prefix extraction implementation. / 命令分发器与选项/前缀提取实现。
 */
#include <alib5/acommand.h>
#include <algorithm>

using namespace alib5;

std::string_view Command::CommandInput::validate(const std::unordered_set<std::string_view> & allow) const ALIB5_NOEXCEPT{
    if(depth < opts.size()){
        for(auto v : opts[depth]){
            if(allow.find(v) == allow.end())return v;
        }
    }
    if(depth < prefixes.size()){
        for(auto [k,v] : prefixes[depth]){
            if(allow.find(k) == allow.end())return k;
        }
    }
    // 根层选项同样要过校验
    for(auto v : root_opts){
        if(allow.find(v) == allow.end())return v;
    }
    for(auto [k,v] : root_prefixes){
        if(allow.find(k) == allow.end())return k;
    }
    return "";
}

pvalue_t Command::CommandInput::get(std::string_view d,int depth) const ALIB5_NOEXCEPT{
    auto lookup = [&](int layer) -> pvalue_t{
        if(layer >= prefixes.size())return false;
        auto it = prefixes[layer].find(d);
        if(it != prefixes[layer].end())return it->second;
        // 如果只是检测option的话
        if(layer < opts.size() && opts[layer].contains(d)){
            auto it3 = defaults.find(d);
            if(it3 != defaults.end())return it3->second;
            return "";
        }
        return false;
    };

    if(depth < 0){
        // 近者优先: 当前层 -> 更浅层 -> 根层(第一个路由 token 之前的选项)
        // 与 alib6 的跨层可见语义对齐
        for(int i = static_cast<int>(this->depth);i >= 0;--i){
            if(auto val = lookup(i))return val;
        }
        auto it = root_prefixes.find(d);
        if(it != root_prefixes.end())return it->second;
        if(root_opts.contains(d)){
            auto it3 = defaults.find(d);
            if(it3 != defaults.end())return it3->second;
            return "";
        }
        return false;
    }
    return lookup(depth);
}

std::pmr::vector<Command::CommandOutput> Command::__dispatch(bool rm){
    std::pmr::vector<std::pmr::unordered_set<std::string_view>> find_opts { parser.resource };
    std::pmr::vector<std::pmr::unordered_map<std::string_view,pvalue_t>> find_prefixes { parser.resource };
    std::pmr::vector<CommandOutput> cs ( parser.resource );

    bool opt_terminated = false;

    // 根层（第一个路由 token 之前）的选项/开关，如 `prog -j -i /x mods list`。
    // Router::match 只在每个路由 token 之后才调用 judge_fn，根节点此前没有这一步，
    // 导致前置选项把整条路由挤成 remains。这里单独收集，避免打乱各层级与 depth 的对应关系。
    std::pmr::unordered_set<std::string_view> root_opts(parser.resource);
    std::pmr::unordered_map<std::string_view,pvalue_t> root_prefixes(parser.resource);
    panalyser_t ana = parser.analyse();
    {
        size_t i = rm ? 1 : 0;
        while(i < ana.inputs.size()){
            const std::string_view tok = ana.inputs[i];
            if(tok == "--"){
                ana.inputs.erase(ana.inputs.begin() + static_cast<std::ptrdiff_t>(i));
                opt_terminated = true;
                break;
            }
            bool matched = false;
            for(auto & v : registered_prefixes){
                if(!tok.starts_with(v))continue;
                if(tok.size() > v.size() && tok[v.size()] != '=')continue;
                size_t eat = 1;
                if(tok.size() > v.size()){
                    root_prefixes.insert_or_assign(v,pvalue_t(tok.substr(v.size() + 1)));
                }else if(i + 1 < ana.inputs.size()){
                    root_prefixes.insert_or_assign(v,pvalue_t(ana.inputs[i + 1]));
                    eat = 2;
                }else{
                    root_prefixes.insert_or_assign(v,pvalue_t(false));
                }
                ana.inputs.erase(
                    ana.inputs.begin() + static_cast<std::ptrdiff_t>(i),
                    ana.inputs.begin() + static_cast<std::ptrdiff_t>(i + eat)
                );
                matched = true;
                break;
            }
            if(!matched){
                if(auto it1 = registered_options.find(tok);it1 != registered_options.end()){
                    root_opts.emplace(*it1);
                    ana.inputs.erase(ana.inputs.begin() + static_cast<std::ptrdiff_t>(i));
                    matched = true;
                }
            }
            // 第一个非选项 token（路由名/位置参数）：预扫描结束
            if(!matched)break;
        }
    }

    Router::DispatchResult result = router.match<
        {.analyser = false}
    >(
        std::move(ana),
        [&](pcursor_t * p){
            return judge_fn(
                p,
                find_opts.emplace_back(),
                find_prefixes.emplace_back(),
                opt_terminated
            );
        },
        [&](panalyser_t * ana){
            // remains 里的选项提取：已终止则整体跳过；否则只处理第一个 "--" 之前的部分，
            // "--" 自身移除，其后的 token 原样保留为位置参数。inputs[0] 是占位的 "--REMAINS--"。
            if(opt_terminated)return;
            std::pmr::vector<std::string_view> tail(parser.resource);
            bool had_dashdash = false;
            {
                auto it = std::find(ana->inputs.begin() + 1,ana->inputs.end(),std::string_view("--"));
                if(it != ana->inputs.end()){
                    had_dashdash = true;
                    tail.assign(it + 1,ana->inputs.end());
                    ana->inputs.erase(it,ana->inputs.end());
                }
            }
            struct TailRestore{
                panalyser_t * a;
                std::pmr::vector<std::string_view> * t;
                bool on;
                ~TailRestore(){
                    if(on)a->inputs.insert(a->inputs.end(),t->begin(),t->end());
                }
            } restore{ana,&tail,had_dashdash};

            std::pmr::unordered_set<std::string_view> * last_opts;
            std::pmr::unordered_map<std::string_view,pvalue_t> * last_pfx;
            
            if(find_opts.size())last_opts = &find_opts.back();
            else last_opts = &find_opts.emplace_back();

            if(find_prefixes.size())last_pfx = &find_prefixes.back();
            else last_pfx = &find_prefixes.emplace_back();
            
            for(auto & v : registered_prefixes){
                auto vec = ana->extract_options(v,"=");
                if(vec.size()){
                    // 取最后一个
                    last_pfx->insert_or_assign(
                        v,
                        vec.back()
                    );
                }
                
            }

            for(auto &v : registered_options){
                // 可能是option
                auto has = ana->extract_flag(v);
                if(has){
                    // 取最后一个
                    last_opts->emplace(
                        v
                    );
                }
            }
        },
        rm);

    if(result.dispatches.size() == 0){
        result.dispatches.push_back(0);
    }
    for(size_t i = 0;i < result.dispatches.size();++i){
        std::function<CommandOutput(const CommandInput &)> * func = nullptr;
        if(result.dispatches[i].id){
            auto m = dispatchers.find(result.dispatches[i].id);
            if(m != dispatchers.end())func = &m->second;
        }else if(default_dispatcher){
            func = &default_dispatcher;
        }

        if(func){
            CommandOutput co = (*func)(
                CommandInput{
                    (i+1 == result.dispatches.size()),
                    i,
                    find_opts,
                    find_prefixes,
                    root_opts,
                    root_prefixes,
                    defaults,
                    result.keys,
                    result.remains,
                    result.routes,
                    *this
                }
            );
            if(co){
                cs.emplace_back(co);
            }
            if(co.should_terminate)break;
        }
    }
    if(cs.empty())cs.emplace_back(CommandOutput::no_output());
    return cs;
}

panalyser_t Command::judge_fn(pcursor_t * cursor,std::pmr::unordered_set<std::string_view> & o,std::pmr::unordered_map<std::string_view,pvalue_t> & p,bool& opt_terminated){
    pvalue_t nval = "";
    while(*cursor && (nval = cursor->peek())){
        /// 标记一下bool就行
        /// 这个流程意味着如果你想要prefix有默认值
        /// 可以往opt和prefix中塞入同样的字符串
        bool fnd = false;

        // 0. "--" 终止符：吞掉它，此后（含更深的路由层与 remains）不再解析选项/开关
        if(opt_terminated)break;
        if(nval.data == "--"){
            cursor->next();
            opt_terminated = true;
            break;
        }

        for(auto & v : registered_prefixes){
            if(nval.data.starts_with(v)){
                if(nval.data.size() > v.size()  && nval.data[v.size()] != '='){
                    continue;
                }
                cursor->next();
                p.insert_or_assign(
                    v,
                    cursor->next_value_bundle("=").second
                );
                fnd = true;
                break;
            }
        }
        if(fnd)continue;

        auto it1 = registered_options.find(nval.data);
        if(it1 != registered_options.end()){
            o.emplace(*it1);
            cursor->next();
            continue;
        }
        
        /// 什么都没抓到,退出
        break;
    }
    if(*cursor)return cursor->commit();
    return cursor->invalid();
}