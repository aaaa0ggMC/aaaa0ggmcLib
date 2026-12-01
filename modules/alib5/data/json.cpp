/**
 * @file json.cpp
 * @brief RapidJSON SAX parser bridge and iterative stack-based JSON dumper for `AData`. / 基于 RapidJSON SAX 解析器与迭代栈式 JSON 序列化器实现。
 */
#include <alib5/adata.h>
#include <rapidjson/rapidjson.h>
#include <rapidjson/reader.h>
#include <cmath>

using namespace alib5;
using namespace alib5::data;

namespace {
    /// JSON 合法转义（RFC 8259）：`"`、`\`、U+0000..U+001F（\b \f \n \r \t 用短形式，其余 \u00XX）。
    /// ensure_ascii=true 时非 ASCII 转为 \uXXXX（非 BMP 用代理对；非法 UTF-8 → U+FFFD）。
    /// 与 str::escape（C 风格：\a \v \e \xNN，非 JSON）区分开。
    std::pmr::string json_escape(std::string_view in,bool ensure_ascii,std::pmr::memory_resource* res = ALIB5_DEFAULT_MEMORY_RESOURCE){
        std::pmr::string out(res);
        out.reserve(in.size() + 8);
        constexpr const char* hex = "0123456789abcdef";
        auto put_u = [&](unsigned v){
            out += "\\u";
            for(int k = 12;k >= 0;k -= 4)out += hex[(v >> k) & 0xF];
        };
        for(size_t i = 0;i < in.size();++i){
            const auto c = static_cast<unsigned char>(in[i]);
            switch(c){
            case '"':  out += "\\\""; continue;
            case '\\': out += "\\\\"; continue;
            case '\b': out += "\\b"; continue;
            case '\f': out += "\\f"; continue;
            case '\n': out += "\\n"; continue;
            case '\r': out += "\\r"; continue;
            case '\t': out += "\\t"; continue;
            default: break;
            }
            if(c < 0x20){ put_u(c); continue; }
            if(c < 0x80 || !ensure_ascii){ out += static_cast<char>(c); continue; }
            // ensure_ascii 且为多字节：解码 UTF-8
            uint32_t cp = 0xFFFD;
            size_t extra = 0;
            if((c & 0xE0) == 0xC0){ cp = c & 0x1F; extra = 1; }
            else if((c & 0xF0) == 0xE0){ cp = c & 0x0F; extra = 2; }
            else if((c & 0xF8) == 0xF0){ cp = c & 0x07; extra = 3; }
            bool ok = extra != 0 && i + extra < in.size();
            if(ok){
                for(size_t k = 1;k <= extra;++k){
                    const auto cc = static_cast<unsigned char>(in[i + k]);
                    if((cc & 0xC0) != 0x80){ ok = false; break; }
                    cp = (cp << 6) | (cc & 0x3F);
                }
            }
            if(!ok || cp > 0x10FFFF || (cp >= 0xD800 && cp <= 0xDFFF)){ put_u(0xFFFD); continue; }
            i += extra;
            if(cp >= 0x10000){
                cp -= 0x10000;
                put_u(0xD800 + (cp >> 10));
                put_u(0xDC00 + (cp & 0x3FF));
            }else{
                put_u(cp);
            }
        }
        return out;
    }
}

/// @brief RapidJSON SAX event handler constructing an `AData` tree iteratively via `stack`. / RapidJSON SAX 事件处理器，通过显式栈迭代构造 `AData` 树。
struct ADataHandler{
    // 与 alib6 一致：解析过程中的临时容器也使用 AData 的分配器，
    // 避免 parse 阶段逸出到全局堆。
    std::pmr::vector<AData*> stack;
    std::pmr::string last_key;

    ADataHandler(AData& root)
    :stack(root.get_allocator()), last_key(root.get_allocator()){
        stack.push_back(&root);
    }

    AData& current(){ return *stack.back(); }

    AData& prepare_node() {
        AData& c = current();
        if(c.get_type() == AData::TObject){
            return c[last_key];
        }else if(c.get_type() == AData::TArray){
            return c.array().values.emplace_back(c.get_allocator());
        }
        return c;
    }

    // --- RapidJSON Events ---
    bool Null() { prepare_node().set<std::monostate>(); return true; }
    bool Bool(bool b){ prepare_node() = b; return true; }
    bool Int(int i){ prepare_node() = (int64_t)i; return true; }
    bool Uint(unsigned u){ prepare_node() = (int64_t)u; return true; }
    bool Int64(int64_t i){ prepare_node() = i; return true; }
    bool Uint64(uint64_t u){ prepare_node() = (int64_t)u; return true; }
    bool Double(double d){ prepare_node() = d; return true; }
    
    bool String(const char* str, rapidjson::SizeType length, bool copy){
        prepare_node() = std::string_view(str, length);
        return true;
    }

    bool StartObject(){
        AData& node = prepare_node();
        node.set<AData::Object>();
        stack.push_back(&node);
        return true;
    }

    bool Key(const char* str, rapidjson::SizeType length, bool copy){
        last_key = std::string_view(str, length);
        return true;
    }

    bool EndObject(rapidjson::SizeType memberCount) {
        stack.pop_back();
        return true;
    }

    bool StartArray() {
        AData& node = prepare_node();
        node.set<AData::Array>();
        stack.push_back(&node);
        return true;
    }

    bool EndArray(rapidjson::SizeType elementCount) {
        stack.pop_back();
        return true;
    }

    // 原始内容交给rapidjson自己处理
    bool RawNumber(const char* str, rapidjson::SizeType length, bool copy) {
        return false; 
    }
};

bool JSON::parse(std::string_view v,dadata_t & root){
    root.set<std::monostate>();
    using namespace rapidjson;

    char localBuffer[16 * 1024];
    MemoryPoolAllocator<> stackAlloc(localBuffer, sizeof(localBuffer));

    GenericReader<UTF8<>,UTF8<>,MemoryPoolAllocator<>> reader(&stackAlloc);
    MemoryStream ss(v.data(), v.size());
    ADataHandler handler(root);

    ParseResult res;
    if(cfg.rapidjson_recursive){
        if(cfg.allow_comments)res = reader.Parse<kParseDefaultFlags | rapidjson::kParseCommentsFlag>(ss, handler);
        else res = reader.Parse<kParseDefaultFlags>(ss, handler);
    }else{
        if(cfg.allow_comments)res = reader.Parse<kParseIterativeFlag | rapidjson::kParseCommentsFlag>(ss, handler);
        else res = reader.Parse<kParseIterativeFlag >(ss, handler);
    }
    return (bool)res;
}

JSON::DumpResult JSON::__internal_dump(__dump_fn fn,void * p, const dadata_t & root) const {
    struct Frame{
        const dadata_t* data;
        int depth;
        std::optional<std::string_view> name;
        int index;
        bool last_child;
        enum Action{
            PROCESS,
            WRITE_CLOSE_OBJ,
            WRITE_CLOSE_ARR
        };
        Action action {PROCESS};
    };
    
    // 与 alib6 一致：dump 的队列与缩进缓冲走 root 的分配器（原先用全局堆）。
    std::pmr::vector<Frame> queue(root.get_allocator());
    std::pmr::string indents(root.get_allocator());
    DumpResult rt = Success;
    std::pmr::string double_cache(root.get_allocator());

    std::string_view place_comma = cfg.compact_lines ? "," : ",\n";
    std::string_view place_next = cfg.compact_lines ? (cfg.compact_spaces?"":" ") : "\n";
    std::string_view arr_new = "";
    std::string_view obj_new = "";

    if(cfg.compact_lines){
        if(cfg.compact_spaces){
            arr_new = "[";
            obj_new = "{";
        }else{
            arr_new = "[ ";
            obj_new = "{ ";
        }
    }else{
        arr_new = "[\n";
        obj_new = "{\n";
    }

    auto get_indent = [this,&indents](int indent) -> std::string_view{
        if(indent < 0)indent = 0;
        if(indents.size() < indent){
            indents.resize(indent,cfg.dump_indent_char);
        }
        return std::string_view(indents.begin(),indents.begin() + indent);
    };
    
    queue.push_back({
        &root,
        0,
        std::nullopt,
        -1,
        true
    });

    auto place = [&](Frame & current){
        /// 最后一行不处理
        if(queue.empty())return;
        if(!current.last_child){
            fn(place_comma, p);
        }else{
            fn(place_next, p);
        }
    };

    struct ObjFrame {
        std::string_view name;
        const AData * node;
    };
    std::vector<ObjFrame> frames;

    while(!queue.empty()){
        Frame current = queue.back();
        queue.pop_back();

        if(current.action == Frame::WRITE_CLOSE_OBJ){
            if(!cfg.compact_lines)fn(get_indent(current.depth * cfg.dump_indent),p);
            
            fn("}",p);
            place(current);
            continue;
        }else if(current.action == Frame::WRITE_CLOSE_ARR){
            if(!cfg.compact_lines)fn(get_indent(current.depth * cfg.dump_indent),p);
            fn("]",p);
            place(current);
            continue;
        }

        // 先到达indent
        if(!cfg.compact_lines)fn(get_indent(current.depth * cfg.dump_indent),p);
        if(current.name){
            // object 处理逻辑
            fn("\"",p);
            fn(json_escape(*current.name,cfg.ensure_ascii),p);
            if(cfg.compact_spaces) fn("\":",p);
            else fn("\" : ",p);
        }
        if(current.data->is_null()){
            fn("null",p);
            place(current);
        }else if(current.data->is_value()){
            auto & v = current.data->value();
            if(v.get_type() != v.STRING){
                if(v.get_type() == v.BOOL){
                    fn(v.to<bool>() ? "true" : "false",p);
                }else if(v.get_type() == v.FLOATING){
                    double val = v.to<double>();
                    if(cfg.warn_when_nan && std::isnan(val)){
                        invoke_error(err_dump_error,"Encountered nan when dumping!");
                        if(!rt)rt = EncounteredNAN;
                    }else if(cfg.warn_when_nan && std::isinf(val)){
                        invoke_error(err_dump_error,"Encountered inf when dumping!");
                        if(!rt)rt = EncounteredINF;
                    }
                    if(cfg.float_precision >= 0){
                        if(double_cache.capacity() < 16)double_cache.reserve(16);
                        double_cache.clear();

                        std::vformat_to(
                            std::back_inserter(double_cache),
                            "{:.{}f}",
                            std::make_format_args(
                                val,
                                cfg.float_precision
                            )
                        );
                        fn(double_cache,p);
                    }
                }
                if(v.get_type() != v.BOOL && (cfg.float_precision < 0 || v.get_type() != v.FLOATING))
                    fn(v.to<std::string>(),p);
            }else{
                fn("\"",p);
                fn(json_escape(v.to<std::string_view>(),cfg.ensure_ascii),p);
                fn("\"",p);
            }
            place(current);
        }else if(current.data->is_array()){
            int index = 0;
            size_t sz = current.data->array().size();
            fn(arr_new,p);
            queue.push_back({
                nullptr,
                current.depth,
                std::nullopt,
                -1,
                current.last_child,
                Frame::WRITE_CLOSE_ARR
            });
            auto & arr = current.data->array();
            for(size_t i = arr.size();i > 0;--i){
                queue.push_back({
                    &arr[i-1],
                    current.depth + 1,
                    std::nullopt,
                    (int)(i-1),
                    (i == sz),
                    Frame::PROCESS
                });
            }
        }else if(current.data->is_object()){
            size_t sz = current.data->object().size();
            int index = sz;
            fn(obj_new,p);
            queue.push_back({
                nullptr,
                current.depth,
                std::nullopt,
                -1,
                current.last_child,
                Frame::WRITE_CLOSE_OBJ
            });
            if(cfg.sort_object){
                frames.clear();
                for(auto proxy : current.data->object()){
                    /// 过滤节点
                    if(cfg.filter && cfg.filter(proxy.first(),proxy.second()) == JSONConfig::FilterOp::Discard)
                        continue;
                    frames.emplace_back(ObjFrame{
                        proxy.first(),
                        &proxy.second()
                    });
                }
                std::sort(frames.begin(),frames.end(),[this](const ObjFrame & a,const ObjFrame & b){
                    return cfg.sort_object(b.name,a.name);
                });
                /// 倒着插入
                // 这里把filter影响除去
                index = sz = frames.size();
                for(auto proxy : frames){
                    queue.push_back({
                        proxy.node,
                        current.depth + 1,
                        proxy.name,
                        -1,
                        (index == sz)
                    });
                    --index;
                }
            }else{
                for(auto proxy : current.data->object()){
                    /// 过滤节点,这个地方是一定会变化的,因此不用管
                    /// 所以它并不是最后一个
                    if(cfg.filter && cfg.filter(proxy.first(),proxy.second()) == JSONConfig::FilterOp::Discard){
                        continue;
                    }
                    queue.push_back({
                        &proxy.second(),
                        current.depth + 1,
                        proxy.first(),
                        -1,
                        (index == sz)
                    });
                    --index;
                }
            }
        }
    }
    return rt;
}
