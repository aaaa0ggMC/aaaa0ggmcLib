/**
 * @file gnome.h
 * @author aaaa0ggmc (lovelinux@yslwd.eu.org)
 * @brief Gnome sort over random-access iterators. / 地精排序实现。
 * @version 5.0
 * @date 2026-07-15
 * 
 * @copyright Copyright (c) 2026
 * 
 */
#ifndef ALIB5_AALGO_SORT_GNOME
#define ALIB5_AALGO_SORT_GNOME
#include <alib5/algorithm/sorts/base.h>

namespace alib5::algo::sort{
    /**
     * @brief [R] Gnome sort. Time complexity `O(n^2)`. / 地精排序，时间复杂度 `O(n^2)`。
     *
     * @tparam IterType Random-access iterator type. / 随机访问迭代器类型。
     * @tparam CompareFn Comparator functor type satisfying `IsCompareFn`. / 满足 `IsCompareFn` 的比较器类型。
     * @tparam InjectFn Swap-notification hook type satisfying `IsInjectFn`. / 满足 `IsInjectFn` 的交换注入回调类型。
     * @param i_begin Start of the range to sort. / 待排序区间起始迭代器。
     * @param i_end End of the range to sort. / 待排序区间结束迭代器。
     * @param i_compare Binary strict-weak-order comparator. / 二元比较函数。
     * @param reverse Sort in descending order if true. / 若为 true 则按逆序排序。
     * @param i_inject Optional hook invoked with swapped indices `(cur, cur + 1)`. / 可选交换回调，传入 `(cur, cur + 1)`。
     * 
     * @par Algorithm Rules / 算法规律记录
     * If a > b, step forward. If a < b, swap and step backward.
     * / 树精排序 a > b 往前走, a < b 交换,往后走
     */
    template<
        IsRandomAccessIterator IterType,
        IsCompareFn<typename std::iterator_traits<IterType>::value_type> CompareFn,
        IsInjectFn InjectFn = std::nullptr_t
    > 
    void gnome(IterType i_begin, IterType i_end, CompareFn&& i_compare, bool reverse = false, InjectFn&& i_inject = nullptr){
        auto compare = wrap_compare(std::forward<CompareFn>(i_compare));
        auto inject = wrap_inject(std::forward<InjectFn>(i_inject));

        auto begin = make_inject_iterator(i_begin, i_inject, 0);
        auto end = make_inject_iterator(i_end, i_inject, std::distance(i_begin, i_end));

        if (begin == end) return;
        
        auto current = begin;
        while (current < end - 1) {
            if (compare(*(current + 1), *current, reverse)) {
                std::swap(*current, *(current + 1));
                inject(current.get_index(), (current + 1).get_index());
                if (current != begin) --current;
                else ++current;
            } else {
                ++current;
            }
        }
    }
}

#endif