/**
 * @file gen_schema.h
 * @author aaaa0ggmc (lovelinux@yslwd.eu.org)
 * @brief Schema generation support.
 * 
 * \par Original Comment
 * English: gennnnn
 * Chinese: gennnnn
 * 
 * @version 5.0
 * @date 2026-06-10
 * @copyright Copyright (c) 2026
 */
#ifndef ALIB5_ADATA_REFLECT_GEN_SCHEMA
#define ALIB5_ADATA_REFLECT_GEN_SCHEMA
#include <alib5/data/reflect/kernel.h>
#include <alib5/data/reflect/to_adata.h>

namespace alib5::detail {
    
    /**
     * @brief Generates an AData schema representation for a given type. / 为给定 C++ 类型生成 AData Schema 描述树。
     * 
     * @tparam T Type to generate the schema for. / 目标类型。
     * @tparam N Number of annotations. / 注解数量。
     * @tparam annotations Compile-time array of meta annotations. / 编译期注解数组。
     * @param res Memory resource used to allocate the generated schema tree. / 生成 Schema 树使用的 PMR 内存资源。
     * @return dadata_t The generated schema object. / 生成的 Schema 描述对象。
     */
    template<class T, size_t N = 0, std::array<std::meta::info, N> annotations = {}>
    dadata_t _generate_schema(std::pmr::memory_resource * res = ALIB5_DEFAULT_MEMORY_RESOURCE);

}

namespace alib5::detail {

    template<class T, size_t N, std::array<std::meta::info, N> annotations>
    inline dadata_t _generate_schema(std::pmr::memory_resource * res) {
        using decayed_T = std::decay_t<T>;
        constexpr auto context = std::meta::access_context::unchecked(); 

        dadata_t root(res);

        bool add_constraint = true;
        // 对象型(类)节点没有 node[0] 规则串, 成员级约束只能追加到 [ALIB5_OBJ] magic key 上
        bool obj_restraint = false;
        // TUPLE 形态标记: root[1] 已被"第 0 个元素的子 schema"占用,
        // DefaultValue 不能再往 root[1] 写 (缺陷 12)
        bool is_tuple_node = false;

        if constexpr(std::is_enum_v<std::decay_t<T>>) {
            root[0] = "TYPE STRING ENUM ( ";

            auto & val = root[0].value().transform<std::string_view>();
            template for(
                constexpr auto item :
                std::define_static_array(std::meta::enumerators_of(
                    ^^std::decay_t<T>
                ))
            ) {
                val += "\"";
                val += std::meta::identifier_of(item);
                val += "\" ";
            }

            val += ") ";
        } else if constexpr(std::is_same_v<std::decay_t<T>, bool>) {
            root[0] = "TYPE BOOL";
        } else if constexpr(detail::is_optional_v<decayed_T>) {
            // alib6 parity: optional 的 schema 就是内部类型的 schema 再加 " OPTIONAL"，并保留成员注解。
            root = std::move(
                _generate_schema<typename decayed_T::value_type, N, annotations>(res)
            );
            add_constraint = false;
            if(root.is_array()) {
                // 标量/数组/TUPLE 形态: node[0] 是规则串
                root[0].value().transform<std::string_view>() += " OPTIONAL";
            } else if(root.is_object()) {
                // 对象型形态: 约束统一追加到 [ALIB5_OBJ] magic key
                dadata_t & magic = root[magic_key_for_schema_restr];
                if(!magic.is_value()) magic = "TYPE OBJECT";
                magic.value().transform<std::string_view>() += " OPTIONAL";
            }
        } else if constexpr(std::is_integral_v<std::decay_t<T>>) {
            root[0] = "TYPE INT";
        } else if constexpr(std::is_floating_point_v<std::decay_t<T>>) {
            root[0] = "TYPE DOUBLE";
        } else if constexpr(IsStringLike<std::decay_t<T>> || IsStringLike<T>) {
            root[0] = "TYPE STRING";
        } else if constexpr(detail::is_map_like_v<decayed_T>) {
            // 关联容器：JSON 中是「任意键 -> 值」的对象。与 alib6 一致，schema 只约束为
            // OBJECT（键集合由数据决定），具体值的类型在 from_adata 侧按真实类型反序列化。
            // 对象型节点没有 node[0] 规则串，必须关掉 add_constaint，
            // 否则后续 append_restraints 会用整数下标访问 root[0] 而 panic。
            add_constraint = false;
            obj_restraint = true;
            root[magic_key_for_schema_restr] = "TYPE OBJECT";
        } else if constexpr(detail::is_std_array_v<decayed_T>) {
            // 定长数组：TUPLE schema（严格 min=max=N），validate 阶段即可将长度不符判为失败。
            root[0] = "TUPLE";
            is_tuple_node = true;
            constexpr static auto result = annotation_do_if_trait<
                attr::AttributeTraits::InnerAttributes,
                N,
                annotations
            >();
            constexpr std::size_t arr_n = std::tuple_size<decayed_T>::value;
            for(std::size_t i = 0; i < arr_n; ++i) {
                if constexpr(not_found_annotation(result)) {
                    root[i + 1] = std::move(
                        _generate_schema<typename decayed_T::value_type>(res)
                    );
                } else {
                    constexpr static auto array_annotations = result.to_annotation_array();
                    root[i + 1] = std::move(
                        _generate_schema<
                            typename decayed_T::value_type,
                            array_annotations.size(),
                            array_annotations
                        >(res)
                    );
                }
            }
        } else if constexpr(
            requires {
                { std::declval<decayed_T>().size() } -> std::convertible_to<std::size_t>;
                std::declval<decayed_T>()[0];
                typename decayed_T::value_type;
            }
        ) {
            root[0] = "TYPE ARRAY";
            constexpr static auto result = annotation_do_if_trait<
                attr::AttributeTraits::InnerAttributes,
                N,
                annotations
            >();

            if constexpr(not_found_annotation(result)) {
                root[1] = std::move(
                    _generate_schema<typename decayed_T::value_type>(res)
                );
            } else {
                constexpr static auto array_annotations = result.to_annotation_array();

                root[1] = std::move(
                    _generate_schema<
                        typename decayed_T::value_type,
                        array_annotations.size(),
                        array_annotations
                    >(res)
                );
            }
        } else if constexpr(std::meta::is_class_type(^^decayed_T)) {
            add_constraint = false;
            obj_restraint = true;

            template for(
                constexpr auto item
                :
                std::define_static_array(
                    std::meta::nonstatic_data_members_of(^^decayed_T, context)
                )
            ) {

                constexpr auto element_type_info = std::meta::type_of(item);

                if constexpr(!std::meta::is_reference_type(element_type_info)) {
                    using Inspector = MemberInspector<item>;
                    std::string_view name = Inspector::get_name();
                    using ValueType = [: std::meta::type_of(item) :];

                    constexpr static auto child_annotations = std::define_static_array(
                        std::meta::annotations_of(item)
                    );
                    constexpr static auto array_annotations = detail::ranges_to_array<std::meta::info, child_annotations.size()>(
                        child_annotations
                    );

                    // Directly skip if needed. (Original: 对于需要skip的直接进行skip)
                    if constexpr(!Inspector::is_schema_skip()) {
                        root[name] = std::move(
                            _generate_schema<ValueType, array_annotations.size(), array_annotations>(res)
                        );
                    }
                }
            }
        } else {
#ifdef ALIB5_ENABLE_STRICT_REFLECTION
            static_assert(std::meta::is_class_type(^^decayed_T), "Unsupported Structure!");
#else
            return root;
#endif
        }

        if(add_constraint || obj_restraint) {
            // 约束统一走这个 lambda 收集, 目标由节点形态决定:
            // 标量/数组 -> node[0] 规则串; 对象型节点 -> [ALIB5_OBJ] magic key
            auto append_restraints = [&](std::pmr::string & restraint){
                // Here we check the constraint. (Original: 这里是检测constraint)
                template for(constexpr auto anno : annotations) {
                    constexpr auto anno_type_info = std::meta::type_of(anno);
                    using AnnotationType = [: anno_type_info :];
                    using AnnotationBaseType = std::decay_t<AnnotationType>;                

                    if constexpr(requires{ AnnotationBaseType::attribute_trait; }) {
                        constexpr static auto value_mapping = [: std::meta::constant_of(anno) :];
                        
                        if constexpr(AnnotationBaseType::attribute_trait == attr::AttributeTraits::SchemaRange) {
                            if(value_mapping.min != attr::no_range) {
                                restraint += " MIN ";
                                restraint += std::to_string(value_mapping.min);
                            }
                            if(value_mapping.max != attr::no_range) {
                                restraint += " MAX ";
                                restraint += std::to_string(value_mapping.max);
                            }
                        } else if constexpr(AnnotationBaseType::attribute_trait == attr::AttributeTraits::SchemaValidate) {
                            restraint += " VALIDATE ";
                            restraint += AnnotationBaseType::validate_function();
                        } else if constexpr(AnnotationBaseType::attribute_trait == attr::AttributeTraits::ValidateWithArgs) {
                            restraint += " VALIDATE ";
                            restraint += AnnotationBaseType::validate_function();

                            if constexpr(AnnotationBaseType::ArgCount) {
                                restraint += " ( ";

                                auto append = [&restraint]<detail::fixed_string & S> {
                                    restraint += "\"";
                                    restraint += S.view();
                                    restraint += "\"";
                                };

                                [&append]<std::size_t... Is>(std::index_sequence<Is...>) {
                                    (... , append.template operator()<
                                        AnnotationBaseType::template get_arg<Is>()
                                    >() );
                                }(std::make_index_sequence<AnnotationBaseType::ArgCount>{});

                                restraint += " ) ";
                            }
                        } else if constexpr(AnnotationBaseType::attribute_trait == attr::AttributeTraits::DefaultValue) {
                            // 缺陷 12：默认值不能无脑写 root[1]。
                            //  - LIST / 标量形态：root[0] 是规则串，root[1] 是默认值槽，
                            //    这是历史约定，必须保留。
                            //  - TUPLE 形态：root[1] 已经被"第 0 个元素的子 schema"占用，
                            //    写进去会直接覆盖元素 schema，让 min/max 与元素规则全部失真。
                            //  - 对象形态：根本没有 node[0] 规则串，默认值无处安放。
                            // 这里只在 LIST/标量形态下写 root[1]，TUPLE 与对象形态保持沉默，
                            // 至少不得因 TUPLE 分支放大破坏面。
                            if(!is_tuple_node && !obj_restraint) {
                                root[1] = std::move(
                                    _to_adata(value_mapping.value, static_cast<std::nullptr_t*>(nullptr), res)
                                );
                            }
                        } else if constexpr(AnnotationBaseType::attribute_trait == attr::AttributeTraits::OverrideIfConflict) {
                            restraint += " OVERRIDE_CONFLICT";
                        } else if constexpr(AnnotationBaseType::attribute_trait == attr::AttributeTraits::Optional) {
                            restraint += " OPTIONAL";
                        } else if constexpr(AnnotationBaseType::attribute_trait == attr::AttributeTraits::Required) {
                            restraint += " REQUIRED";
                        } else if constexpr(AnnotationBaseType::attribute_trait == attr::AttributeTraits::Extra) {
                            restraint += " ";
                            restraint += AnnotationBaseType::extra_restraints();
                        }
                    }
                }
            };

            if(add_constraint) {
                append_restraints(root[0].value().transform<std::string_view>());
            }else{
                // 对象型 schema 节点: 约束追加到 magic key 上
                // (旧实现直接丢弃, 导致结构体成员上的 optional/required 不生效)
                std::pmr::string extra(res);
                append_restraints(extra);
                if(!extra.empty()) {
                    dadata_t & magic = root[magic_key_for_schema_restr];
                    if(!magic.is_value()) magic = "TYPE OBJECT";
                    magic.value().transform<std::string_view>() += extra;
                }
            }
        }

        return root;
    }

}

#endif