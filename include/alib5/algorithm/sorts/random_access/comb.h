/**
 * @file comb.h
 * @author aaaa0ggmc (lovelinux@yslwd.eu.org)
 * @brief Comb sort (gap-shrinking improvement over bubble sort). / 梳排序（基于步长收缩的冒泡排序改进）。
 * @version 5.0
 * @date 2026-07-15
 * 
 * @copyright Copyright (c) 2026
 * 
 */
#ifndef ALIB5_AALGO_SORT_COMB
#define ALIB5_AALGO_SORT_COMB
#include <alib5/algorithm/sorts/base.h>

namespace alib5::algo::sort{
    /**
     * @brief [R] Comb sort. Bubble sort improvement with configurable shrink factor. / 梳排序，支持自定义步长收缩因子。
     *
     * @tparam GapFactor Shrink factor strictly greater than 1 (default `1.247f`). / 步长收缩因子，必须大于 1（默认 `1.247f`）。
     * @tparam IterType Random-access iterator type. / 随机访问迭代器类型。
     * @tparam CompareFn Comparator functor type satisfying `IsCompareFn`. / 满足 `IsCompareFn` 的比较器类型。
     * @tparam InjectFn Swap-notification hook type satisfying `IsInjectFn`. / 满足 `IsInjectFn` 的交换注入回调类型。
     * @param i_begin Start of the range to sort. / 待排序区间起始迭代器。
     * @param i_end End of the range to sort. / 待排序区间结束迭代器。
     * @param i_compare Binary strict-weak-order comparator. / 二元比较函数。
     * @param reverse Sort in descending order if true. / 若为 true 则按逆序排序。
     * @param i_inject Optional hook invoked with swapped indices `(i, i + gap)`. / 可选交换回调，传入 `(i, i + gap)`。
     * 
     * @par Algorithm Rules / 算法规律记录
     * A Bubble sort improvement utilizing a fixed shrink gap factor of 1.247.
     * / 依旧冒泡改良,梳排序. 选择了一个固定步长比例 1.247
     */
    template<
        float GapFactor = 1.247f,
        IsRandomAccessIterator IterType,
        IsCompareFn<typename std::iterator_traits<IterType>::value_type> CompareFn,
        IsInjectFn InjectFn = std::nullptr_t
    > 
    void comb(IterType i_begin, IterType i_end, CompareFn&& i_compare, bool reverse = false, InjectFn&& i_inject = nullptr){
        static_assert(GapFactor > 1, "Gap factor is required to be bigger than 1!");
        auto compare = wrap_compare(std::forward<CompareFn>(i_compare));
        auto inject = wrap_inject(std::forward<InjectFn>(i_inject));

        auto begin = make_inject_iterator(i_begin, i_inject, 0);
        auto end = make_inject_iterator(i_end, i_inject, std::distance(i_begin, i_end));

        if (begin == end) return;
        size_t len = std::distance(begin, end);
        size_t gap = len;

        bool swapped = true;
        while (gap > 1 || swapped) {
            swapped = false;
            gap /= GapFactor;
            if (gap < 1) gap = 1;

            for (auto i = begin; i < end - gap; ++i) {
                if (compare(*(i + gap), *i, reverse)) {
                    std::swap(*i, *(i + gap));
                    inject(i.get_index(), (i + gap).get_index());
                    swapped = true;
                }
            }
        }
    }
}

#endif