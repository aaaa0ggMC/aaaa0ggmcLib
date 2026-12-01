/**
 * @file odd_even.h
 * @author aaaa0ggmc (lovelinux@yslwd.eu.org)
 * @brief Odd-even transposition sort (parallelizable bubble sort variant). / 奇偶排序（可并行化的冒泡排序变体）。
 * @version 5.0
 * @date 2026-07-15
 * 
 * @copyright Copyright (c) 2026
 * 
 */
#ifndef ALIB5_AALGO_SORT_ODD_EVEN
#define ALIB5_AALGO_SORT_ODD_EVEN
#include <alib5/algorithm/sorts/base.h>

namespace alib5::algo::sort{
    /**
     * @brief [R] Odd-even sort (two-phase bubble sort variation). Time complexity `O(n^2)`. / 奇偶排序（分偶/奇两阶段冒泡变体），时间复杂度 `O(n^2)`。
     *
     * @tparam IterType Random-access iterator type. / 随机访问迭代器类型。
     * @tparam CompareFn Comparator functor type satisfying `IsCompareFn`. / 满足 `IsCompareFn` 的比较器类型。
     * @tparam InjectFn Swap-notification hook type satisfying `IsInjectFn`. / 满足 `IsInjectFn` 的交换注入回调类型。
     * @param i_begin Start of the range to sort. / 待排序区间起始迭代器。
     * @param i_end End of the range to sort. / 待排序区间结束迭代器。
     * @param i_compare Binary strict-weak-order comparator. / 二元比较函数。
     * @param reverse Sort in descending order if true. / 若为 true 则按逆序排序。
     * @param i_inject Optional hook invoked with swapped indices `(i + 1, i)`. / 可选交换回调，传入 `(i + 1, i)`。
     */
    template<
        IsRandomAccessIterator IterType,
        IsCompareFn<typename std::iterator_traits<IterType>::value_type> CompareFn,
        IsInjectFn InjectFn = std::nullptr_t
    > 
    void odd_even(IterType i_begin, IterType i_end, CompareFn&& i_compare, bool reverse = false, InjectFn&& i_inject = nullptr){
        auto compare = wrap_compare(std::forward<CompareFn>(i_compare));
        auto inject = wrap_inject(std::forward<InjectFn>(i_inject));

        auto begin = make_inject_iterator(i_begin, i_inject, 0);
        auto end = make_inject_iterator(i_end, i_inject, std::distance(i_begin, i_end));

        if (begin == end) return;
        bool swapped = true;
    
        while (swapped) {
            swapped = false;
            for (auto i = begin; i < end - 1; i += 2) {
                if (compare(*(i + 1), *i, reverse)) {
                    std::swap(*(i + 1), *i);
                    inject((i + 1).get_index(), i.get_index());
                    swapped = true;
                }
            }
            for (auto i = begin + 1; i < end - 1; i += 2) {
                if (compare(*(i + 1), *i, reverse)) {
                    std::swap(*(i + 1), *i);
                    inject((i + 1).get_index(), i.get_index());
                    swapped = true;
                }
            }
        }
    }
}
#endif