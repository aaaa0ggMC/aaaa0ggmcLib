/**
 * @file fill_matching.h
 * @author aaaa0ggmc (lovelinux@yslwd.eu.org)
 * @brief 异类结构体静态反射自动对齐填充 (fill_matching).
 * 
 * \par Original Comment
 * English: Cross-struct static reflection matching fill.
 * Chinese: 异类结构体静态反射自动对齐填充
 * 
 * 从第三方大型结构体（如 Logger）中提取字段填充到配置结构体（如 LoggerConfig）：
 * 按 Alias (3) > Rename (2) > Origin (1) 的确定性优先级取最高分源成员，
 * 且仅在该源成员类型可赋值/可构造到目标成员时才填充，同分只填一次。
 * 
 * @version 5.0
 * @date 2026-10-23
 * @copyright Copyright (c) 2026
 */
#ifndef ALIB5_ADATA_REFLECT_FILL_MATCHING
#define ALIB5_ADATA_REFLECT_FILL_MATCHING
#include <alib5/data/reflect/kernel.h>
#include <type_traits>
#include <meta>
#include <string_view>

namespace alib5 {

    /**
     * @brief 把 @p source 的字段按静态反射匹配填充进 @p target .
     * 
     * \par Original Comment
     * English: Fill target from source by static reflection matching.
     * Chinese: 把source的字段按静态反射匹配填充进target
     * 
     * @tparam Target 目标结构体类型（被填充）
     * @tparam Source 源结构体类型
     * @param target 目标对象
     * @param source 源对象
     * 
     * @note 匹配优先级 Alias (3) > Rename (2) > Origin (1)，取最高分；
     *       只有类型可赋值/可构造的源成员才会参与，同分首个命中即填充。
     * @note 任一侧不是类类型时为空操作。
     */
    template<class Target,class Source>
    constexpr void fill_matching(Target & target,const Source & source) {
        using DecayedT = std::decay_t<Target>;
        using DecayedS = std::decay_t<Source>;

        if constexpr(std::meta::is_class_type(^^DecayedT) && std::meta::is_class_type(^^DecayedS)) {
            constexpr auto context = std::meta::access_context::unchecked();

            static constexpr auto tgt_members = std::define_static_array(
                std::meta::nonstatic_data_members_of(^^DecayedT,context)
            );
            static constexpr auto src_members = std::define_static_array(
                std::meta::nonstatic_data_members_of(^^DecayedS,context)
            );

            template for (constexpr auto m_tgt : tgt_members) {
                using TgtInspector = MemberInspector<m_tgt>;
                if constexpr (!TgtInspector::is_deseri_skip()) {
                    // 先求最高分：只有类型可赋值/可构造的源成员才参与评分
                    constexpr int max_score = []() consteval {
                        int highest = 0;
                        template for (constexpr auto m_src : src_members) {
                            using SrcInspector = MemberInspector<m_src>;
                            if constexpr (!SrcInspector::is_seri_skip()) {
                                using TgtT = [: std::meta::type_of(m_tgt) :];
                                using SrcT = [: std::meta::type_of(m_src) :];
                                if constexpr (std::is_assignable_v<TgtT&,const SrcT&> ||
                                              std::is_constructible_v<std::decay_t<TgtT>,const SrcT&>) {
                                    constexpr int sc = TgtInspector::template match_score<m_src>();
                                    if (sc > highest) highest = sc;
                                }
                            }
                        }
                        return highest;
                    }();

                    if constexpr (max_score > 0) {
                        bool assigned = false;
                        template for (constexpr auto m_src : src_members) {
                            using SrcInspector = MemberInspector<m_src>;
                            if constexpr (!SrcInspector::is_seri_skip()) {
                                using TgtT = [: std::meta::type_of(m_tgt) :];
                                using SrcT = [: std::meta::type_of(m_src) :];
                                if constexpr (std::is_assignable_v<TgtT&,const SrcT&> ||
                                              std::is_constructible_v<std::decay_t<TgtT>,const SrcT&>) {
                                    constexpr int sc = TgtInspector::template match_score<m_src>();
                                    if (sc == max_score && !assigned) {
                                        if constexpr (std::is_assignable_v<TgtT&,const SrcT&>) {
                                            target.[: m_tgt :] = source.[: m_src :];
                                            assigned = true;
                                        } else if constexpr (std::is_constructible_v<std::decay_t<TgtT>,const SrcT&>) {
                                            target.[: m_tgt :] = std::decay_t<TgtT>(source.[: m_src :]);
                                            assigned = true;
                                        }
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }
    }

}

#endif
