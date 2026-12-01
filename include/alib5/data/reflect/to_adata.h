/**
 * @file to_adata.h
 * @author aaaa0ggmc (lovelinux@yslwd.eu.org)
 * @brief Serialization to AData support.
 * 
 * \par Original Comment
 * English: tooooooooo
 * Chinese: tooooooooo
 * 
 * @version 5.0
 * @date 2026-06-10
 * @copyright Copyright (c) 2026
 */
#ifndef ALIB5_ADATA_REFLECT_TO_ADATA
#define ALIB5_ADATA_REFLECT_TO_ADATA
#include <alib5/data/reflect/kernel.h>

namespace alib5::detail {

    /**
     * @brief Converts a base C++ structure/value into an AData representation. / 将 C++ 对象或值序列化为 AData 树。
     * 
     * @tparam cfg Configuration struct for conversion. / 转换配置。
     * @tparam N Number of annotations. / 注解数量。
     * @tparam annotations Compile-time array of meta annotations. / 编译期元信息注解数组。
     * @tparam LoggerType Type of the debug logger. / 调试日志类型。
     * @tparam InT Type of the input base structure. / 输入源对象类型。
     * @param base The base input value to convert. / 待转换的源值。
     * @param debug_logger Optional logger for debugging. / 可选调试日志器。
     * @param res Memory resource used to allocate the returned AData tree. / 返回 AData 树使用的 PMR 内存资源。
     * @return dadata_t The resulting serialized data. / 序列化生成的 AData。
     */
    template<
        ToADataConfig cfg = default_to_adata_config,
        size_t N = 0,
        std::array<std::meta::info, N> annotations = {},
        class LoggerType = std::nullptr_t,
        class InT
    > 
    dadata_t _to_adata(InT && base, LoggerType * debug_logger = nullptr,
        std::pmr::memory_resource * res = ALIB5_DEFAULT_MEMORY_RESOURCE);

}

namespace alib5::detail {

    template<
        ToADataConfig cfg,
        size_t N,
        std::array<std::meta::info, N> annotations,
        class LoggerType,
        class InT
    > 
    inline dadata_t _to_adata(InT && base, LoggerType * debug_logger, std::pmr::memory_resource * res) {
        using T = std::decay_t<InT>;
        constexpr std::meta::info t_info = ^^T;
        constexpr std::meta::access_context context = std::meta::access_context::unchecked();

        dadata_t root(res);

        constexpr auto target_is_direct = [&]() consteval -> bool {
            return requires {
                root = std::forward<InT>(base);
            };
        };
        constexpr auto target_is_object = [&](std::meta::info info) consteval -> bool {
            return std::meta::is_class_type(info);
        };

        if constexpr(std::is_enum_v<std::decay_t<T>>) {
            auto & mapper = get_enum_string_mapper<std::decay_t<T>>();

            if(auto it = mapper.find(base); it != mapper.end()) {
                root = it->second;
            } else {
#ifdef ALIB5_ENABLE_STRICT_REFLECTION
                panicf("Unmappable enum value for type {}", std::meta::display_string_of(^^T));
#endif
            }
        } else if constexpr(detail::is_optional_v<T>) {
            // alib6 parity: optional 有值 -> 递归写值；无值 -> 写 NULL 节点。
            // 之前这里没有分支，std::optional 会掉进 target_is_object 反射 libstdc++ 内部成员。
            if(base.has_value()) {
                root = std::move(_to_adata<cfg>(*base, debug_logger, res));
            }
        } else if constexpr(target_is_direct()) {
            root = std::forward<InT>(base);

            if constexpr(cfg.debug) {
                if(debug_logger) [[likely]] {
                    *debug_logger << "Type  : " << std::meta::display_string_of(^^InT) << fls;
                    *debug_logger << "Value : " << base << "\n" << fls;
                }
            }
        } else if constexpr(detail::is_map_like_v<T>) {
            // 关联容器写成对象。必须先于数组分支：字符串键的 map 也能通过
            // target_is_array 的 size()/[0] 探测（0 会退化成空键），
            // 误判为数组会写出错误数据。
            root.set<dobject_t>();
            for(auto && [key, value] : base) {
                root[std::string_view(key)] = std::move(_to_adata<cfg>(value, debug_logger, res));
            }
        } else if constexpr(detail::target_is_array< ^^base >()) {
            root.set<darray_t>();
            size_t size = std::forward<InT>(base).size();
            
            if(size) root.array().reserve(size);

            if constexpr(cfg.debug) {
                if(debug_logger) [[likely]] {
                    bool has_pass = false;
                    if constexpr(
                        detail::has_annotation_with_trait<attr::AttributeTraits::InnerAttributes, N, annotations>()
                    ) {
                        has_pass = true;
                    }
                    
                    *debug_logger << "Type          : " << std::meta::display_string_of(^^InT) << fls;
                    if constexpr(
                        requires {
                            typename InT::value_type;
                        }
                    ) {
                        using ValueType = typename InT::value_type;
                        *debug_logger << "ValueType     : " << std::meta::display_string_of(^^ValueType) << fls;
                    }
                    *debug_logger << "InnerAttribute : " << has_pass << "\n" << fls;
                }
            }

            for(size_t i = 0; i < size; ++i) {
                constexpr static auto result = annotation_do_if_trait<
                    attr::AttributeTraits::InnerAttributes,
                    N,
                    annotations
                >();

                if constexpr(not_found_annotation(result)) {
                    root[i] = std::move(
                        _to_adata<cfg>(
                            std::forward<InT>(base)[i], debug_logger, res
                        )
                    );
                } else {
                    constexpr static auto array_annotations = result.to_annotation_array();

                    root[i] = std::move(
                        _to_adata<
                            cfg,
                            array_annotations.size(),
                            array_annotations
                        >(
                            std::forward<InT>(base)[i], debug_logger, res
                        )
                    );
                }
            }                
        } else if constexpr(target_is_object(t_info)) {
            constexpr static auto items = 
            std::define_static_array(
                std::meta::nonstatic_data_members_of(
                    t_info,
                    context
                )
            );
            constexpr size_t item_size = items.size();

            root.set<dobject_t>();
            root.object().reserve(item_size);

            template for(constexpr auto item : items) {
                // Check if it is static. (Original: 检查是不是static的)
                constexpr auto item_type = std::meta::type_of(item);

                if constexpr(!std::meta::is_reference_type(item_type)) {
                    constexpr auto original_name = std::meta::identifier_of(item);
                    using Inspector = MemberInspector<item>;

                    std::string_view name = Inspector::get_name();

                    constexpr static auto child_annotations = std::define_static_array(
                        std::meta::annotations_of(item)
                    );
                    constexpr static auto array_annotations = detail::ranges_to_array<std::meta::info, child_annotations.size()>(
                        child_annotations
                    );

                    if constexpr(!Inspector::is_seri_skip()) {
                        constexpr bool need_omit = Inspector::is_omit_empty();

                        // Cast first if possible. (Original: 如果能cast就先cast)
                        if constexpr(requires{ root[name] = std::forward<InT>(base).[: item :]; }) {
                            auto & node = root[name];
                            node = std::forward<InT>(base).[: item :];               
                            
                            if constexpr(cfg.debug) {
                                if(debug_logger) [[likely]] {
                                    *debug_logger << "Type         : " << std::meta::display_string_of(^^InT) << fls
                                                  << "OriginalName : " << original_name << fls
                                                  << "MappingName  : " << name << fls
                                                  << "Value        : " << node.to<std::string_view>() << fls
                                                  << "OmitEmpty    : " << need_omit << fls;
                                }
                            }

                            bool omitted = false;
                            if constexpr(need_omit) {
                                // Because I don't know what it is after the data is formatted... Although it is basic data, extra steps are still needed.
                                // Original: 因为我不知道数据格式化进去后是啥玩意儿。。。。 虽然是基础数据，但是还是需要额外的步骤
                                if(node.is_value() && node.value().get_type() == Value::Type::STRING && node.to<std::string_view>() == "") {
                                    root.object().remove(name);
                                    omitted = true;
                                }
                            }

                            if constexpr(cfg.debug) {
                                if(debug_logger) [[likely]] *debug_logger << "Omitted      : " << omitted << "\n" << fls;
                            }
                        } else {
                            auto&& forwarded_member = std::forward<InT>(base).[: item :];
                            bool cond = true;

                            if constexpr(detail::target_is_array< ^^forwarded_member >()
                                && !detail::is_map_like_v<std::decay_t<decltype(forwarded_member)>> && need_omit) {
                                if(!forwarded_member.size()) cond = false;
                            }

                            if constexpr(cfg.debug) {
                                if(debug_logger) [[likely]] {
                                    *debug_logger << "Type         : " << std::meta::display_string_of(^^InT) << fls
                                                  << "OriginalName : " << original_name << fls
                                                  << "MappingName  : " << name << fls
                                                  << "OmitEmpty    : " << need_omit << fls;
                                }
                            }

                            if(cond) {
                                root[name] = std::move(_to_adata<cfg, child_annotations.size(), array_annotations>(std::forward<decltype(forwarded_member)>(forwarded_member), debug_logger, res));
                                if constexpr(cfg.debug) if(debug_logger) [[likely]] *debug_logger << "Omitted      : " << false << "\n" << fls;
                            } else {
                                if constexpr(cfg.debug) if(debug_logger) [[likely]] *debug_logger << "Omitted      : " << true << "\n" << fls;
                            }
                        }
                    }
                }
            }
        } else {
#ifdef ALIB5_ENABLE_STRICT_REFLECTION
            static_assert(
                std::meta::is_class_type(t_info),
                "Unsupported Structure!"
            );
#else
            return root;
#endif
        }

        return root;
    }

}
#endif