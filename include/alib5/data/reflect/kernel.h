/**
 * @file kernel.h
 * @author aaaa0ggmc (lovelinux@yslwd.eu.org)
 * @brief Kernel components for reflection support.
 * 
 * \par Original Comment
 * English: Some supporting contents.
 * Chinese: 一些支持性质的内容
 * 
 * @version 5.0
 * @date 2026-05-11
 * @copyright Copyright (c) 2026
 */
#ifndef ALIB5_ADATA_REFLECT_KERNEL
#define ALIB5_ADATA_REFLECT_KERNEL
#include <alib5/data/reflect/attributes.h>
#include <alib5/autil.h>
#include <meta>
#include <utility>
#include <array>
#include <type_traits>
#include <cstddef>
#include <concepts>
#include <iterator>
#include <string_view>
#include <string>

namespace alib5 {
    namespace detail {

        /// @brief Detect std::array<T,N> (fixed-size) vs dynamic sequence containers.
        template<class T> struct is_std_array : std::false_type {};
        template<class T, std::size_t N> struct is_std_array<std::array<T, N>> : std::true_type {};
        template<class T> inline constexpr bool is_std_array_v = is_std_array<std::decay_t<T>>::value;

        /// @brief Detect string-keyed associative containers (std::map / std::unordered_map …).
        /// @note 与 alib6 的 IsMapLike 对齐：有 key_type/mapped_type，键可转 string_view。
        ///       JSON 中表现为「键字符串 -> 值」的对象，而不是数组。
        template<class T>
        concept IsMapLike = requires(T t) {
            typename T::key_type;
            typename T::mapped_type;
            { t.begin() } -> std::input_or_output_iterator;
            { t.end() } -> std::input_or_output_iterator;
            requires std::convertible_to<const typename T::key_type &, std::string_view>;
        };

        template<class T> inline constexpr bool is_map_like_v = IsMapLike<std::decay_t<T>>;

        /**
         * @brief Detect optional-like types (std::optional and friends).
         *
         * @note alib6 parity (`detail::refl::IsOptional`). Must stay ahead of the
         * sequence/map/class probes: `std::optional<T>` exposes neither `value_type`
         * (in the container sense) nor a usable `size()/[0]`, so it used to fall through
         * to the reflection branch and either hit libstdc++'s internal `_M_payload`
         * member or trip the "Unsupported Structure" static_assert.
         */
        template<class T>
        concept IsOptional = requires(T t) {
            typename T::value_type;
            { t.has_value() } -> std::convertible_to<bool>;
            { *t } -> std::same_as<typename T::value_type&>;
        };

        template<class T> inline constexpr bool is_optional_v = IsOptional<std::decay_t<T>>;

        /**
         * @brief Configuration for converting from AData.
         */
        struct FromADataConfig {
            /**
             * @brief Debug flag.
             * 
             * \par Original Comment
             * English: Uses ALogger, so it is required.
             * Chinese: Uses ALogger, so it is required.
             */
            bool debug {false};
        };

        /**
         * @brief Configuration for converting to AData.
         */
        struct ToADataConfig {
            /**
             * @brief Debug flag.
             * 
             * \par Original Comment
             * English: Uses ALogger, so it is required.
             * Chinese: Uses ALogger, so it is required.
             */
            bool debug {false};
        };

        /**
         * @brief Empty struct representing that a trait was not found.
         * 
         * \par Original Comment
         * English: The return value when annotation_do_if_trait does not find the trait.
         * Chinese: annotation_do_if_trait在没有找到trait的时候的返回值
         */
        struct TraitNotFound {};

        constexpr FromADataConfig default_from_adata_config = FromADataConfig();
        constexpr ToADataConfig default_to_adata_config = ToADataConfig();

        /**
         * @brief Checks if the provided object is an array.
         * 
         * \par Original Comment
         * English: Check if the passed object is an array.
         * Chinese: 判断传入的object是否是一个数组
         * 
         * @tparam object Reflection info of the object.
         * @return constexpr bool True if the object behaves like an array.
         */
        template<std::meta::info object>
        constexpr bool target_is_array() {
            return requires {
                { std::forward<decltype([: object :])>([: object :]).size() } -> std::convertible_to<size_t>;
                std::forward<decltype([: object :])>([: object :])[0];
            };
        }

        /**
         * @brief Checks if the corresponding object has an annotation with the specified trait.
         * 
         * \par Original Comment
         * English: Check if the corresponding object contains the annotation of the corresponding trait.
         * Chinese: 检查对应的对象是否含有对应trait的annotation
         * 
         * @tparam trait The trait to check for.
         * @tparam N The number of annotations.
         * @tparam annotations The array of annotations.
         * @return constexpr bool True if found, false otherwise.
         */
        template<
            attr::AttributeTraits trait,
            std::size_t N,
            std::array<
                std::meta::info,
                N
            > annotations
        > constexpr
        bool has_annotation_with_trait() {
            template for(constexpr auto anno : annotations) {
                constexpr auto anno_type_info = std::meta::type_of(anno);
                using AnnotationType = [: anno_type_info :];
                using AnnotationBaseType = std::decay_t<AnnotationType>;                

                if constexpr(
                    requires {
                        AnnotationBaseType::attribute_trait;
                    }
                ) {
                    if constexpr(AnnotationBaseType::attribute_trait == trait) {
                        return true;
                    }
                }
            }

            return false;
        }

        /**
         * @brief Checks the return value of annotation_do_if_trait.
         * 
         * \par Original Comment
         * English: Check the return value of annotation_do_if_trait. Returns true if not found, false if found.
         * Chinese: 检查annotation_do_if_trait的返回值 如果没找到返回true,找到了返回false
         * 
         * @tparam T Type to check.
         * @param val Value to check.
         * @return consteval bool True if it is TraitNotFound.
         */
        template<class T> consteval
        bool not_found_annotation(T && val) {
            using TT = std::decay_t<T>;
            return std::is_same_v<TT, TraitNotFound>;
        }

        /**
         * @brief Performs a check, and if the trait is found, returns the mapped value.
         * 
         * \par Original Comment
         * English: Perform a check, and if found, return the converted value_mapping.
         * Chinese: 进行检查，如果找到了，那么就返回转化后得到的value_mapping
         * 
         * @tparam trait The trait to look for.
         * @tparam N The number of annotations.
         * @tparam annotations The array of annotations.
         * @return constexpr auto The value mapping or TraitNotFound{}.
         */
        template<
            attr::AttributeTraits trait,
            std::size_t N,
            std::array<
                std::meta::info,
                N
            > annotations
        > constexpr
        auto annotation_do_if_trait() {
            if constexpr(!has_annotation_with_trait<trait, N, annotations>()) {
                return TraitNotFound{};
            }

            template for(constexpr auto anno : annotations) {
                constexpr auto anno_type_info = std::meta::type_of(anno);
                using AnnotationType = [: anno_type_info :];
                using AnnotationBaseType = std::decay_t<AnnotationType>;                
                constexpr static auto value_mapping = [: std::meta::constant_of(anno) :];

                if constexpr(
                    requires {
                        AnnotationBaseType::attribute_trait;
                    }
                ) {
                    if constexpr(AnnotationBaseType::attribute_trait == trait) {
                        return value_mapping;
                    }
                }
            }
        }

        /**
         * @brief Converts various range-like types to std::array.
         * 
         * \par Original Comment
         * English: Converts various range-like types to std::array, similar to what std::define_static_array does. But std converts to span, which cannot pass data.
         * Chinese: 把各种类ranges类型转换成std::array,类似std::define_static_array干的事情 但是std是转换成span,无法进行数据传递
         * 
         * @tparam T Type of the array elements.
         * @tparam N Size of the array.
         * @tparam K The range-like type.
         * @param val The range object.
         * @return constexpr auto The resulting std::array.
         */
        template<
            typename T, 
            std::size_t N,
            class K
        >
        constexpr auto ranges_to_array(K && val) -> std::array<T, N> {
            return [&]<std::size_t... Is>(std::index_sequence<Is...>) {
                return std::array<T, N>{ std::forward<K>(val)[Is]... };
            }(std::make_index_sequence<N>{});
        }

        /**
         * @brief Gets a static unordered map for enum mapping.
         * 
         * \par Original Comment
         * English: Get a static umap.
         * Chinese: 获取一个静态的umap
         * 
         * @tparam T Enum type.
         * @return const std::unordered_map<std::string, T, detail::TransparentStringHash, detail::TransparentStringEqual>& 
         */
        template<class T>
        requires std::is_enum_v<T>
        const std::unordered_map<
            std::string,
            T,
            detail::TransparentStringHash,
            detail::TransparentStringEqual
        >& get_enum_mapper() {
            static std::unordered_map<
                std::string,
                T,
                detail::TransparentStringHash,
                detail::TransparentStringEqual
            > data;
            static bool init = [&] {
                template for(
                    constexpr auto item :
                    std::define_static_array(std::meta::enumerators_of(
                        ^^T
                    ))
                ) {
                    data.emplace(std::meta::identifier_of(item), [: item :]);
                }
                return true;
            }();
            return data;
        }

        /// @brief ASCII 小写副本；枚举名大小写不敏感查找使用（不受 locale 影响）。
        [[nodiscard]] inline std::string to_ascii_lower(std::string_view value) {
            std::string result(value);
            for(auto& ch : result) {
                if(ch >= 'A' && ch <= 'Z') ch = static_cast<char>(ch - 'A' + 'a');
            }
            return result;
        }

        /**
         * @brief Gets a static unordered map of lowercased enum names for case-insensitive lookup.
         *
         * 枚举的规范名仍由 get_enum_mapper() 提供（大小写敏感，用于序列化/建 schema）；
         * 反序列化时若精确匹配失败，再查本表。两个枚举名仅大小写不同时，前者按插入顺序胜出。
         */
        template<class T>
        requires std::is_enum_v<T>
        const std::unordered_map<
            std::string,
            T,
            TransparentStringHash,
            TransparentStringEqual
        >& get_enum_mapper_lower() {
            static std::unordered_map<
                std::string,
                T,
                TransparentStringHash,
                TransparentStringEqual
            > data;
            static bool init = [&] {
                template for(
                    constexpr auto item :
                    std::define_static_array(std::meta::enumerators_of(
                        ^^T
                    ))
                ) {
                    data.emplace(to_ascii_lower(std::meta::identifier_of(item)), [: item :]);
                }
                return true;
            }();
            return data;
        }

        /**
         * @brief Gets a reverse static unordered map mapping enums to strings.
         * 
         * \par Original Comment
         * English: Look at it in reverse.
         * Chinese: 反着看
         * 
         * @tparam T Enum type.
         * @return const std::unordered_map<T, std::string>& 
         */
        template<class T>
        requires std::is_enum_v<T>
        const std::unordered_map<
            T,
            std::string
        >& get_enum_string_mapper() {
            static std::unordered_map<
                T,
                std::string
            > data;
            static bool init = [&] {
                template for(
                    constexpr auto item :
                    std::define_static_array(std::meta::enumerators_of(
                        ^^T
                    ))
                ) {
                    data.emplace([: item :], std::meta::identifier_of(item));
                }
                return true;
            }();
            return data;
        }

        /**
         * @brief Checks if a specific type exists in the annotation list.
         * 
         * \par Original Comment
         * English: Unused, but kept anyway. Check if a specific type exists in the annotation list.
         * Chinese: 虽然没用上，但还是留着 检查annotation列表中是否存在特定的类型
         * 
         * @tparam T The type to check for.
         * @tparam N The number of annotations.
         * @tparam annotations The array of annotations.
         * @return constexpr bool True if the type exists.
         */
        template<
            class T,
            size_t N = 0,
            std::array<
                std::meta::info,
                N
            > annotations
        > constexpr
        bool has_annotation_of_type() {
            template for(constexpr auto anno : annotations) {
                constexpr auto a_type_info = std::meta::type_of(anno);
                using AnnoType = [: a_type_info :];

                if constexpr(
                    std::is_same_v<
                        T,
                        std::decay_t<AnnoType>
                    >
                ) {
                    return true;
                }
            }
            return false;
        }

    /**
     * @brief 反射注解提取辅助：以 std::meta::info 为键统一查询成员注解.
     * 
     * \par Original Comment
     * English: Reflection annotation helpers keyed by std::meta::info.
     * Chinese: 反射注解提取辅助，以std::meta::info为键
     */
    namespace refl {

        /**
         * @brief 提取单个数据成员上的注解信息（别名/填充/跳过/命名匹配等）.
         */
        template<std::meta::info Member>
        struct MemberAnnotationInspector {
            /// 是否含有指定 trait 的注解
            template<attr::AttributeTraits Tr>
            static constexpr bool has_trait() noexcept {
                static constexpr auto annos = std::define_static_array(std::meta::annotations_of(Member));
                template for(constexpr auto anno : annos) {
                    constexpr auto anno_type = std::meta::type_of(anno);
                    using AnnoT = [: anno_type :];
                    using Decayed = std::decay_t<AnnoT>;

                    if constexpr (requires { Decayed::attribute_trait; }) {
                        if constexpr (Decayed::attribute_trait == Tr) {
                            return true;
                        }
                    }
                }
                return false;
            }

            /// 映射名：有 rename 用 rename，否则用原始标识符
            static constexpr std::string_view get_name() noexcept {
                static constexpr auto annos = std::define_static_array(std::meta::annotations_of(Member));
                template for(constexpr auto anno : annos) {
                    constexpr auto anno_type = std::meta::type_of(anno);
                    using AnnoT = [: anno_type :];
                    using Decayed = std::decay_t<AnnoT>;

                    if constexpr (requires { Decayed::attribute_trait; }) {
                        if constexpr (Decayed::attribute_trait == attr::AttributeTraits::Rename) {
                            return AnnoT::new_name();
                        }
                    }
                }
                return std::meta::identifier_of(Member);
            }

            /// 是否声明了 fill_by / fill_from
            static constexpr bool has_fill_by() noexcept {
                return has_trait<attr::AttributeTraits::FillBy>();
            }

            /// fill_by 声明的源成员名
            static constexpr std::string_view get_fill_by_source() noexcept {
                static constexpr auto annos = std::define_static_array(std::meta::annotations_of(Member));
                template for(constexpr auto anno : annos) {
                    constexpr auto anno_type = std::meta::type_of(anno);
                    using AnnoT = [: anno_type :];
                    using Decayed = std::decay_t<AnnoT>;

                    if constexpr (requires { Decayed::attribute_trait; }) {
                        if constexpr (Decayed::attribute_trait == attr::AttributeTraits::FillBy) {
                            return AnnoT::source_name();
                        }
                    }
                }
                return "";
            }

            /// 序列化时跳过（含 fill_by 成员，其值来自异类填充而非自身数据）
            static constexpr bool is_seri_skip() noexcept {
                return has_trait<attr::AttributeTraits::GeneralSkip>() ||
                       has_trait<attr::AttributeTraits::SeriSkip>() ||
                       has_fill_by();
            }

            /// 反序列化时跳过（含 fill_by 成员）
            static constexpr bool is_deseri_skip() noexcept {
                return has_trait<attr::AttributeTraits::GeneralSkip>() ||
                       has_trait<attr::AttributeTraits::DeseriSkip>() ||
                       has_fill_by();
            }

            /// schema 生成时跳过（含 fill_by 成员）
            static constexpr bool is_schema_skip() noexcept {
                return has_trait<attr::AttributeTraits::GeneralSkip>() ||
                       has_trait<attr::AttributeTraits::SchemaSkip>() ||
                       has_fill_by();
            }

            /// 是否声明了 omit_empty
            static constexpr bool is_omit_empty() noexcept {
                return has_trait<attr::AttributeTraits::OmitEmpty>();
            }

            /// 是否声明了 rename
            static constexpr bool has_rename() noexcept {
                return has_trait<attr::AttributeTraits::Rename>();
            }

            /// 候选名是否命中本成员的别名
            static constexpr bool matches_alias(std::string_view candidate) noexcept {
                if (candidate.empty()) return false;
                static constexpr auto annos = std::define_static_array(std::meta::annotations_of(Member));
                template for(constexpr auto anno : annos) {
                    constexpr auto anno_type = std::meta::type_of(anno);
                    using AnnoT = [: anno_type :];
                    using Decayed = std::decay_t<AnnoT>;

                    if constexpr (requires { Decayed::attribute_trait; }) {
                        if constexpr (Decayed::attribute_trait == attr::AttributeTraits::Alias) {
                            if (AnnoT::contains(candidate)) {
                                return true;
                            }
                        }
                    }
                }
                return false;
            }

            /// 候选名是否命中本成员（映射名 / 原始名 / 别名）
            static constexpr bool matches_name(std::string_view candidate) noexcept {
                if (candidate == get_name() || candidate == std::meta::identifier_of(Member)) {
                    return true;
                }
                return matches_alias(candidate);
            }

            /**
             * @brief 计算当前目标成员与源成员的匹配精准度得分 (Score)
             * 优先级: Alias (3) > Rename (2) > Origin (1) > No match (0)
             */
            template<std::meta::info OtherMember>
            static consteval int match_score() noexcept {
                using OtherInspector = MemberAnnotationInspector<OtherMember>;

                constexpr auto tgt_origin = std::meta::identifier_of(Member);
                constexpr auto tgt_rename = has_rename() ? get_name() : std::string_view{};
                constexpr auto src_origin = std::meta::identifier_of(OtherMember);
                constexpr auto src_rename = OtherInspector::has_rename() ? OtherInspector::get_name() : std::string_view{};

                // 1. Alias 匹配 (优先级最高: Score 3)
                if (OtherInspector::matches_alias(tgt_origin) || (!tgt_rename.empty() && OtherInspector::matches_alias(tgt_rename))) {
                    return 3;
                }
                if (matches_alias(src_origin) || (!src_rename.empty() && matches_alias(src_rename))) {
                    return 3;
                }

                // 2. Rename 匹配 (优先级第二: Score 2)
                if (!tgt_rename.empty() && !src_rename.empty() && tgt_rename == src_rename) {
                    return 2;
                }
                if (!src_rename.empty() && src_rename == tgt_origin) {
                    return 2;
                }
                if (!tgt_rename.empty() && tgt_rename == src_origin) {
                    return 2;
                }

                // 3. Origin 标识符原始名称匹配 (优先级基础: Score 1)
                if (tgt_origin == src_origin) {
                    return 1;
                }

                return 0;
            }

            /// 是否与另一成员匹配（score > 0）
            template<std::meta::info OtherMember>
            static consteval bool matches_member() noexcept {
                return match_score<OtherMember>() > 0;
            }
        };

    }

    }

    /**
     * @brief MemberAnnotationInspector 的命名空间级别名.
     * 
     * \par Original Comment
     * English: Namespace-level alias so templates can reference the inspector without
     *          hitting the `Ns::Ns::Template<dependent-arg>` parse ambiguity.
     * Chinese: 命名空间级别名，规避 `Ns::Ns::Template<依赖实参>` 的解析歧义
     */
    template<std::meta::info Member>
    using MemberInspector = detail::refl::MemberAnnotationInspector<Member>;
}
#endif