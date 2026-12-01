/**
 * @file from_adata.h
 * @author aaaa0ggmc (lovelinux@yslwd.eu.org)
 * @brief Deserialization from AData support.
 * 
 * \par Original Comment
 * English: frommm
 * Chinese: frommm
 * 
 * @version 5.0
 * @date 2026-06-10
 * @copyright Copyright (c) 2026
 */
#ifndef ALIB5_ADATA_REFLECT_FROM_ADATA
#define ALIB5_ADATA_REFLECT_FROM_ADATA
#include <alib5/data/reflect/kernel.h>
#include <alib5/data/reflect/fill_matching.h>
#include <alib5/data/kernel.h>

namespace alib5::detail {
    
    /**
     * @brief Loads data from an AData structure into a C++ object. / 从 AData 节点反序列化填充 C++ 对象。
     * 
     * \par Original Comment
     * English: Load from data.
     * Chinese: 从数据中加载
     * 
     * @tparam cfg Configuration struct for conversion. / 转换配置。
     * @tparam N Number of annotations. / 注解数量。
     * @tparam annotations Compile-time array of meta annotations. / 编译期注解数组。
     * @tparam LoggerType Type of the debug logger. / 调试日志类型。
     * @tparam InT Type of the data object to be filled. / 目标填充对象类型。
     * @tparam Data AData-compatible node type. / AData 节点类型。
     * @param fill_data The data object to be populated. / 待填充的目标对象。
     * @param root The source AData node. / 源 AData 节点。
     * @param debug_logger Optional logger for debugging. / 可选调试日志器。
     */
    template<
        FromADataConfig cfg = default_from_adata_config,
        size_t N = 0,
        std::array<std::meta::info, N> annotations = {},
        class LoggerType = std::nullptr_t,
        class InT,
        class Data
    > 
    void _from_adata(InT & fill_data, const Data & root, LoggerType * debug_logger = nullptr);

}

namespace alib5::detail {

    template<
        FromADataConfig cfg,
        size_t N,
        std::array<std::meta::info, N> annotations,
        class LoggerType,
        class InT,
        class Data
    > 
    inline void _from_adata(InT & fill_data, const Data & root, LoggerType * debug_logger) {   
        constexpr std::meta::access_context context = std::meta::access_context::unchecked(); 
        
        if constexpr(std::is_enum_v<std::decay_t<InT>>) {
           panic_if(!root.is_value(), "Enum deserialization requires a value node");
           auto & mapper = get_enum_mapper<std::decay_t<InT>>();

           const std::string_view enum_name = root.template to<std::string_view>();
           if(auto it = mapper.find(enum_name); it != mapper.end()) {
                fill_data = it->second;
           } else {
                // 忽略大小写回退："SSBO" / "Ssbo" / "ssbo" 都能命中枚举名
                auto & lower_mapper = get_enum_mapper_lower<std::decay_t<InT>>();
                auto lower = lower_mapper.find(to_ascii_lower(enum_name));
                if(lower != lower_mapper.end()) {
                    fill_data = lower->second;
                } else {
#ifdef ALIB5_ENABLE_STRICT_REFLECTION
                    panicf("Unknown enum value '{}' for type {}", enum_name, std::meta::display_string_of(^^InT));
#endif
                }
           }
        } else if constexpr(detail::is_optional_v<InT>) {
            // alib6 parity: NULL 节点 -> 置空；否则递归填充内部值。
            // 之前这里没有分支，std::optional 会被当成 class 反射 libstdc++ 内部成员。
            if(root.is_null()) {
                fill_data.reset();
            } else {
                fill_data.emplace();
                _from_adata<cfg>(*fill_data, root, debug_logger);
            }
        } else if constexpr(IsNodeValue<InT>) {
            panic_if(
                !root.is_value(),
                "Node is not a value!"
            );

            fill_data = root.template to<InT>();

            if constexpr(cfg.debug) {
                if(debug_logger) [[likely]] {
                    *debug_logger << "Type  : " << std::meta::display_string_of(^^InT) << fls;
                    *debug_logger << "Value : " << fill_data << "\n" << fls;
                }
            }
        } else if constexpr(detail::is_map_like_v<InT>) {
            // 关联容器：键是对象成员名，值是 mapped_type。
            // schema 侧只约束为 OBJECT，因此这里必须按真实类型逐个反序列化。
            panic_if(
                !root.is_object(),
                "Node is not an object!"
            );
            fill_data.clear();
            using key_t = typename InT::key_type;
            for(auto proxy : root.object()) {
            typename InT::mapped_type value{};
            _from_adata<cfg>(value, proxy.second(), debug_logger);
            if constexpr(requires { key_t(std::string_view(proxy.first()), fill_data.get_allocator()); }) {
                fill_data.emplace(
                    key_t(std::string_view(proxy.first()), fill_data.get_allocator()),
                    std::move(value)
                );
            } else {
                fill_data.emplace(key_t(std::string_view(proxy.first())), std::move(value));
            }
            }
        } else if constexpr(
            requires {
                typename InT::value_type;
                typename InT::value_type();
            }
            &&
            requires(typename InT::value_type & val) {
                fill_data.clear();
                fill_data.push_back(val);
                { fill_data.back() } -> std::convertible_to<typename InT::value_type &>;
            }
        ) {
            panic_if(
                !root.is_array(),
                "Node is not an array!"
            );
            auto & arr = root.array();

            // Check if pre-reserve is supported. (Original: 是否支持提前reserve)
            if constexpr(requires{ fill_data.reserve((size_t)1); }) {
                fill_data.reserve(arr.size());
            }

            using ValueType = typename InT::value_type;

            if constexpr(cfg.debug) {
                if(debug_logger) [[likely]] {
                    *debug_logger << "Type      : " << std::meta::display_string_of(^^InT) << fls;
                    *debug_logger << "ValueType : " << std::meta::display_string_of(^^ValueType) << "\n" << fls;
                }
            }

            fill_data.clear();
            for(size_t i = 0; i < arr.size(); ++i) {
                fill_data.push_back(ValueType());

                constexpr static auto result = annotation_do_if_trait<
                    attr::AttributeTraits::InnerAttributes,
                    N,
                    annotations
                >();

                if constexpr(not_found_annotation(result)) {
                    _from_adata<cfg>(fill_data.back(), arr[i], debug_logger);
                } else {
                    constexpr static auto array_annotations = result.to_annotation_array();

                        _from_adata<
                        cfg,
                        array_annotations.size(),
                        array_annotations
                    >(fill_data.back(), arr[i], debug_logger);
                }
            }
        } else if constexpr(detail::is_std_array_v<InT>) {
            // 定长数组（std::array<T,N>）：从 JSON 数组读入固定 N 个元素。
            // 长度不匹配由 schema(TUPLE) 在 validate 阶段判为 validation 失败；
            // 此处防御性限制 i<N，避免越界/abort（对齐 alib6 SequenceContainer 行为）。
            panic_if(
                !root.is_array(),
                "Node is not an array!"
            );
            auto & arr = root.array();
            constexpr std::size_t arr_n = std::tuple_size<std::decay_t<InT>>::value;
            for(std::size_t i = 0; i < arr.size() && i < arr_n; ++i) {
                _from_adata<cfg>(fill_data[i], arr[i], debug_logger);
            }
        } else if constexpr(std::meta::is_class_type(^^InT)) {
            panic_if(
                !root.is_object(),
                "Node is not an object!"
            );

            template for(
                constexpr auto item :
                std::define_static_array(
                    std::meta::nonstatic_data_members_of(^^InT, context)
                )
            ) {
                constexpr auto element_type_info = std::meta::type_of(item);

                if constexpr(!std::meta::is_reference_type(element_type_info)) {
                    constexpr auto original_name = std::meta::identifier_of(item);
                    using Inspector = MemberInspector<item>;
                    std::string_view name = Inspector::get_name();

                    constexpr static auto child_annotations = std::define_static_array(
                        std::meta::annotations_of(item)
                    );
                    constexpr static auto array_annotations = detail::ranges_to_array<std::meta::info, child_annotations.size()>(
                        child_annotations
                    );

                    if constexpr(!Inspector::is_deseri_skip()) {
                        if constexpr(cfg.debug) {
                            if(debug_logger) [[likely]] {
                                *debug_logger << "Type         : " << std::meta::display_string_of(^^InT) << fls
                                              << "OriginalName : " << original_name << fls
                                              << "MappingName  : " << name << "\n" << fls
                                              << "ExistInData  : " << root.object().contains(name) << "\n" << fls;
                            }
                        }

                        if(root.object().contains(name)) {
                            _from_adata<
                                cfg,
                                array_annotations.size(),
                                array_annotations
                            >(fill_data.[: item :], root[name], debug_logger);
                        } else {
                            // 映射名缺席时尝试别名匹配 (alias)
                            for(auto proxy : root.object()) {
                                if(Inspector::matches_name(proxy.first())) {
                                    _from_adata<
                                        cfg,
                                        array_annotations.size(),
                                        array_annotations
                                    >(fill_data.[: item :], proxy.second(), debug_logger);
                                    break;
                                }
                            }
                        }
                    }
                }
            }

            // 后置阶段：执行 fill_by 异类填充
            template for(
                constexpr auto m_tgt :
                std::define_static_array(
                    std::meta::nonstatic_data_members_of(^^InT, context)
                )
            ) {
                using TgtInspector = MemberInspector<m_tgt>;
                if constexpr(TgtInspector::has_fill_by()) {
                    constexpr auto src_name = TgtInspector::get_fill_by_source();
                    template for(
                        constexpr auto m_src :
                        std::define_static_array(
                            std::meta::nonstatic_data_members_of(^^InT, context)
                        )
                    ) {
                        using SrcInspector = MemberInspector<m_src>;
                        if constexpr(std::meta::identifier_of(m_src) == src_name || SrcInspector::get_name() == src_name) {
                            fill_matching(fill_data.[: m_tgt :], fill_data.[: m_src :]);
                        }
                    }
                }
            }

        } else {
#ifdef ALIB5_ENABLE_STRICT_REFLECTION
            static_assert(std::meta::is_class_type(^^InT), "Unsupported Structure!");
#else
            return;
#endif
        }
    }   
}

#endif