/**
 * @file bozo.h
 * @author aaaa0ggmc (lovelinux@yslwd.eu.org)
 * @brief Bozo sort variant using random element swaps. / 猴子排序变体（随机交换版本）。
 * @version 5.0
 * @date 2026-07-15
 * 
 * @copyright Copyright (c) 2026
 * 
 */
#ifndef ALIB5_AALGO_SORT_BOZO
#define ALIB5_AALGO_SORT_BOZO
#include <alib5/algorithm/sorts/base.h>
#include <random>

namespace alib5::algo::sort{
    /**
     * @brief [R] Bozo sort (random-swap variant). Unbounded expected runtime `O(n * n!)`. / 猴子排序（随机交换版）。
     *
     * @tparam SwapsBetweenChecks Number of random swaps executed before re-checking sortedness (prefer odd numbers so 2-element ranges do not cancel out). / 每轮校验前的随机交换次数（建议取奇数，避免仅两元素时偶数次交换抵消）。
     * @tparam IterType Random-access iterator type. / 随机访问迭代器类型。
     * @tparam CompareFn Comparator functor type satisfying `IsCompareFn`. / 满足 `IsCompareFn` 的比较器类型。
     * @tparam InjectFn Swap-notification hook type satisfying `IsInjectFn`. / 满足 `IsInjectFn` 的交换注入回调类型。
     * @param i_begin Start of the range to sort. / 待排序区间起始迭代器。
     * @param i_end End of the range to sort. / 待排序区间结束迭代器。
     * @param i_compare Binary strict-weak-order comparator. / 二元比较函数。
     * @param reverse Sort in descending order if true. / 若为 true 则按逆序排序。
     * @param i_inject Optional hook invoked with swapped indices `(idx_b, idx_a)`. / 可选交换回调，传入 `(idx_b, idx_a)`。
     * @note Thread safety: creates per-call `std::mt19937`; avoid large ranges in production without a timeout/exception inside `i_inject`. / 线程安全：每次调用独立构造 RNG；建议在 `i_inject` 中加入超时校验并抛出异常以便外部中止。
     * 
     * @par Notes / 备注:
     * Since `std::shuffle` cannot execute an injection hook, random swapping is used instead.
     * It is recommended to add a timeout check in the inject function and throw an exception to be caught externally.
     * Also, `SwapsBetweenChecks` should ideally be an odd number, otherwise when there are only two elements, an even number of swaps results in no change.
     * / 猴子排序,交换版本,主要是shuffle无法进行inject
     * 建议inject函数加入一个超时检测然后 throw exception,这样外部就可以捕捉异常了
     * 同时建议swapbetchecks为奇数,不然只有两个元素时换了一轮和没有一样
     */
    template<
        size_t SwapsBetweenChecks = 31,
        IsRandomAccessIterator IterType,
        IsCompareFn<typename std::iterator_traits<IterType>::value_type> CompareFn,
        IsInjectFn InjectFn = std::nullptr_t
    > 
    void bozo(IterType i_begin, IterType i_end, CompareFn&& i_compare, bool reverse = false, InjectFn&& i_inject = nullptr){
         auto compare = wrap_compare(std::forward<CompareFn>(i_compare));
        auto inject = wrap_inject(std::forward<InjectFn>(i_inject));

        auto begin = make_inject_iterator(i_begin, i_inject, 0);
        auto end = make_inject_iterator(i_end, i_inject, std::distance(i_begin, i_end));

        if (begin == end) return;
        bool mess = true;

        std::random_device rd;
        std::mt19937 generator(rd());
        std::uniform_int_distribution<size_t> dist(0, std::distance(begin, end) - 1);

        while (true) {
            mess = false;
            for (auto i = begin; i < end - 1; ++i) {
                if (compare(*(i + 1), *i, reverse)) {
                    mess = true;
                    break;
                }
            }
            if (!mess) break;

            for (size_t i = 0; i < SwapsBetweenChecks; ++i) {
                size_t a = dist(generator);
                size_t b = dist(generator);
                while (b == a) [[unlikely]] b = dist(generator);

                std::swap(*(begin + b), *(begin + a));
                inject(b, a);
            }
        }
    }
}

#endif