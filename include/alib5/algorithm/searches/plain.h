/**
 * @file plain.h
 * @author aaaa0ggmc (lovelinux@yslwd.eu.org)
 * @brief Naive (brute-force) pattern matching algorithm over generic iterators. / 朴素模式匹配算法（支持前向/双向/随机访问通用迭代器）。
 * @version 5.0
 * @date 2026-07-16
 * 
 * @copyright Copyright (c) 2026
 * 
 */
#ifndef ALIB5_AALGO_SEARCH_PLAIN
#define ALIB5_AALGO_SEARCH_PLAIN
#include <alib5/algorithm/searches/base.h>
#include <memory>
#include <string_view>

namespace alib5::algo::search{
    /**
     * @brief Naive pattern matching algorithm with `O(N*M)` worst-case time and `O(1)` extra space. / 朴素模式匹配算法，最坏时间复杂度 `O(N*M)`，零堆内存分配。
     * 
     * @tparam T1 Generic iterator type for the haystack sequence. / 主序列通用迭代器类型。
     * @tparam T2 Generic iterator type for the pattern sequence. / 模式序列通用迭代器类型。
     * @tparam safe_mode Reserved template flag (currently unused by implementation). / 保留安全模式模板开关（当前实现未使用）。
     * @param data_begin Start of the haystack range. / 主序列起始迭代器。
     * @param data_end End of the haystack range. / 主序列结束迭代器。
     * @param pattern_begin Start of the pattern range. / 模式序列起始迭代器。
     * @param pattern_end End of the pattern range. / 模式序列结束迭代器。
     * @return Iterator to the first match in `[data_begin, data_end)`, `data_begin` if pattern is empty, or `data_end` if not found. / 首个匹配位置；若模式为空返回 `data_begin`，未找到返回 `data_end`。
     * @par Notes / 备注:
     * Naive pattern matching. / 朴素的模式匹配
     */
    template<
        IsGenericIterator T1, 
        IsGenericIterator T2,
        bool safe_mode = true
    >
    requires IsComparableIterators<T1, T2>
    T1 plain_pattern(T1 data_begin, T1 data_end, T2 pattern_begin, T2 pattern_end){
        if(pattern_begin == pattern_end){
            return data_begin;
        }

        /// 当长度计算代价是O(1)的时候(iterator之间支持减法)
        if constexpr(
            std::sized_sentinel_for<T1,T1> && 
            std::sized_sentinel_for<T2, T2>
        ){
            auto data_size = std::distance(data_begin,data_end);
            auto pattern_size = std::distance(pattern_begin,pattern_end);

            if(pattern_size > data_size){
                return data_end;
            }
        }

        if constexpr(
            std::contiguous_iterator<T1> &&
            std::contiguous_iterator<T2> &&
            std::same_as<std::iter_value_t<T1>, char> &&
            std::same_as<std::iter_value_t<T2>, char>
        ){
            const auto p_len = static_cast<size_t>(std::distance(pattern_begin, pattern_end));
            if(p_len >= 16){
                const auto d_len = static_cast<size_t>(std::distance(data_begin, data_end));
                std::string_view hay(std::to_address(data_begin), d_len);
                std::string_view pat(std::to_address(pattern_begin), p_len);
                size_t pos = hay.find(pat);
                return (pos == std::string_view::npos) ? data_end : (data_begin + static_cast<std::iter_difference_t<T1>>(pos));
            }
        }

        for(T1 current = data_begin; current != data_end; ++current){
            T1 match_current = current;
            T2 pattern_current = pattern_begin;

            while(true){
                if (pattern_current == pattern_end) {
                    return current;
                }
                if(match_current == data_end){
                    return data_end; 
                }
                if(*match_current != *pattern_current) {
                    break;
                }

                ++match_current;
                ++pattern_current;
            }
        }
        return data_end;
    }
}

#endif