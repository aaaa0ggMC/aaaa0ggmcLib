/**
 * @file bubble.cppm
 * @author aaaa0ggmc (lovelinux@yslwd.eu.org)
 * @brief Bubble sort with early-exit flag and swap-hook injection / 冒泡排序 (alib6.algo:sort.bubble)
 * @version 6.0
 * @date 2026-08-26
 * 
 * @copyright Copyright (c) 2026
 * 
 */
module;
#include <alib6/config.h>
#include <iterator>
#include <utility>

export module alib6.algo:sort.bubble;

import :base;

export namespace alib6::algo {

    /**
     * @brief Sort `[i_begin, i_end)` using bubble sort / 使用冒泡排序对 `[i_begin, i_end)` 排序
     * @param i_begin Start iterator / 起始迭代器
     * @param i_end Past-the-end iterator / 结束迭代器
     * @param i_compare Binary comparator `comp(a, b)` / 二元比较谓词
     * @param reverse Sort in reversed comparator order when true / 为 true 时逆序排列
     * @param i_inject Optional swap index callback `void(size_t, size_t)` / 可选交换下标注入回调
     */
    template<
        IsRandomAccessIterator IterType,
        IsCompareFn<typename std::iterator_traits<IterType>::value_type> CompareFn,
        IsInjectFn InjectFn = std::nullptr_t
    > 
    void bubble_sort(IterType i_begin, IterType i_end, CompareFn&& i_compare, bool reverse = false, InjectFn&& i_inject = nullptr) {
        auto compare = wrap_compare(std::forward<CompareFn>(i_compare));
        auto inject = wrap_inject(std::forward<InjectFn>(i_inject));

        auto begin = make_inject_iterator(i_begin, i_inject, 0);
        auto end = make_inject_iterator(i_end, i_inject, std::distance(i_begin, i_end));

        if (begin == end) return;
        bool swapped = true;
    
        for (auto current = begin; current < (end - 1) && swapped; ++current) {
            swapped = false;
            for (auto i_current = begin; i_current < (end - 1 - (current.get_index())); ++i_current) {
                if (compare(*(i_current + 1), *i_current, reverse)) {
                    std::swap(*i_current, *(i_current + 1));
                    inject(i_current.get_index(), (i_current + 1).get_index());
                    swapped = true;
                }
            }
        }
    }

    /**
     * @brief Sort `[i_begin, i_end)` using bubble sort with default `std::less` comparator / 使用默认 `std::less` 比较器的冒泡排序
     * @param i_begin Start iterator / 起始迭代器
     * @param i_end Past-the-end iterator / 结束迭代器
     * @param reverse Sort in descending order when true / 为 true 时降序排列
     * @param i_inject Optional swap index callback `void(size_t, size_t)` / 可选交换下标注入回调
     */
    template<
        IsRandomAccessIterator IterType,
        IsInjectFn InjectFn = std::nullptr_t
    > 
    void bubble_sort(IterType i_begin, IterType i_end, bool reverse = false, InjectFn&& i_inject = nullptr) {
        bubble_sort(i_begin, i_end, std::less<typename std::iterator_traits<IterType>::value_type>{}, reverse, std::forward<InjectFn>(i_inject));
    }

    template<class Range, class Comp = std::less<>, class Inject = std::nullptr_t>
    void bubble_sort(Range& r, Comp comp = {}, bool reverse = false, Inject inject = nullptr) {
        bubble_sort(std::begin(r), std::end(r), std::move(comp), reverse, std::move(inject));
    }

} // namespace alib6::algo
