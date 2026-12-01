/**
 * @file toml.cpp
 * @brief `toml++` parser and serializer implementation for `AData`. / 基于 `toml++` 的 AData TOML 解析与序列化实现。
 */
#include <alib5/adata.h>
#include <toml++/toml.hpp>
#include <sstream>

using namespace alib5;
using namespace alib5::data;

namespace {
    void append_toml_array(toml::array& out, const dadata_t::Array& arr);

    /// @brief Recursively convert an `AData::Object` into a `toml::table` (skips `TNull` entries). / 递归将 `AData::Object` 转为 `toml::table`（跳过 null 项）。
    void populate_toml_table(toml::table& tbl, const dadata_t::Object& obj) {
        for (auto proxy : obj) {
            const std::string_view key = proxy.first();
            const dadata_t& val = proxy.second();
            switch (val.get_type()) {
                case dadata_t::TNull:
                    // TOML does not represent null values; skip null entries cleanly.
                    break;
                case dadata_t::TValue: {
                    const auto& v = val.value();
                    switch (v.get_type()) {
                        case CacheValue::INT:
                            tbl.insert_or_assign(key, v.to<int64_t>());
                            break;
                        case CacheValue::FLOATING:
                            tbl.insert_or_assign(key, v.to<double>());
                            break;
                        case CacheValue::BOOL:
                            tbl.insert_or_assign(key, v.to<bool>());
                            break;
                        default:
                            tbl.insert_or_assign(key, std::string(v.to<std::string_view>()));
                            break;
                    }
                    break;
                }
                case dadata_t::TArray: {
                    toml::array sub_arr;
                    append_toml_array(sub_arr, val.array());
                    tbl.insert_or_assign(key, std::move(sub_arr));
                    break;
                }
                case dadata_t::TObject: {
                    toml::table sub_tbl;
                    populate_toml_table(sub_tbl, val.object());
                    tbl.insert_or_assign(key, std::move(sub_tbl));
                    break;
                }
            }
        }
    }

    /// @brief Recursively convert an `AData::Array` into a `toml::array` (skips `TNull` entries). / 递归将 `AData::Array` 转为 `toml::array`（跳过 null 项）。
    void append_toml_array(toml::array& out, const dadata_t::Array& arr) {
        for (const auto& elem : arr.values) {
            switch (elem.get_type()) {
                case dadata_t::TNull:
                    break;
                case dadata_t::TValue: {
                    const auto& v = elem.value();
                    switch (v.get_type()) {
                        case CacheValue::INT:
                            out.push_back(v.to<int64_t>());
                            break;
                        case CacheValue::FLOATING:
                            out.push_back(v.to<double>());
                            break;
                        case CacheValue::BOOL:
                            out.push_back(v.to<bool>());
                            break;
                        default:
                            out.push_back(std::string(v.to<std::string_view>()));
                            break;
                    }
                    break;
                }
                case dadata_t::TArray: {
                    toml::array nested_arr;
                    append_toml_array(nested_arr, elem.array());
                    out.push_back(std::move(nested_arr));
                    break;
                }
                case dadata_t::TObject: {
                    toml::table nested_tbl;
                    populate_toml_table(nested_tbl, elem.object());
                    out.push_back(std::move(nested_tbl));
                    break;
                }
            }
        }
    }
}

bool TOML::parse(std::string_view data,dadata_t & node){
    try{
        const toml::table table = toml::parse(data);
        struct Frame{
            dadata_t * node;
            const toml::node * table;
        };
        struct ObjFrame{
            size_t index;
            const toml::node * node;
        };
        std::deque<Frame> frames;
        std::vector<ObjFrame> obj_frames;
        frames.emplace_back(&node,&table);

        while(!frames.empty()){
            Frame f = frames.back();
            frames.pop_back();

            // DFS SYNC
            f.table->visit([&](auto&& el) {
                using T = std::decay_t<decltype(el)>;
                if constexpr (toml::is_string<T> || toml::is_integer<T> || toml::is_floating_point<T> || toml::is_boolean<T>) {
                    f.node->rewrite(*el); 
                }else if constexpr (toml::is_date<T> || toml::is_time<T> || toml::is_date_time<T>){
                    // 无奈之举?
                    std::stringstream ss;
                    ss << el;
                    f.node->rewrite(ss.str());
                }else if constexpr (toml::is_table<T>){
                    const toml::table & tb = *f.table->as_table();
                    f.node->set<dobject_t>();
                    auto & obj = f.node->object();
                    obj_frames.clear();
                    for(auto & c : tb){
                        obj_frames.emplace_back(obj.ensure_node(c.first).second,&c.second);
                    }
                    for(int i = obj_frames.size() - 1;i >= 0;--i){
                        frames.emplace_back(&obj.children[obj_frames[i].index],obj_frames[i].node);
                    }
                }else if constexpr(toml::is_array<T>) {
                    const toml::array & tarr = *f.table->as_array();
                    f.node->set<darray_t>();
                    auto & arr = f.node->array();
                    arr.ensure(tarr.size());
                    for(size_t i = 0;i < tarr.size();++i){
                        frames.emplace_back(&arr[i],&tarr[i]);
                    }
                }
            });
        }
    }catch(const toml::parse_error & err){
        return false;
    }
    return true;
}

void ALIB5_API TOML::__internal_dump(__dump_fn fn,void * p,const dadata_t & root) const {
    if (!root.is_object()) {
        invoke_error(err_format_error, "TOML::dump requires an Object root node.");
        return;
    }
    toml::table root_tbl;
    populate_toml_table(root_tbl, root.object());
    std::ostringstream oss;
    oss << root_tbl;
    const std::string serialized = oss.str();
    fn(serialized, p);
}