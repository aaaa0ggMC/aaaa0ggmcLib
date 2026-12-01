/**
 * @file kmp.h
 * @author aaaa0ggmc (lovelinux@yslwd.eu.org)
 * @brief Knuth-Morris-Pratt (KMP) substring/sequence search over random-access iterators. / KMP 模式匹配算法实现（仅支持随机访问迭代器）。
 * @version 5.0
 * @date 2026-07-16
 * 
 * @copyright Copyright (c) 2026
 * 
 */
#ifndef ALIB5_AALGO_SEARCH_KMP
#define ALIB5_AALGO_SEARCH_KMP
#include <alib5/algorithm/searches/base.h>
#include <memory_resource>
#include <vector>

namespace alib5::algo::search{
    
    /**
     * @brief KMP pattern pre-computation context storing the prefix-function (`next`) table. / KMP 模式匹配预计算上下文，保存前缀函数（`next`）表。
     * 
     * @tparam T Random-access iterator type for the pattern sequence. / 模式序列的随机访问迭代器类型。
     * @note PMR & lifetime: `next` allocates from @p mem passed to the constructor; caller must keep the pattern range `[pattern_begin, pattern_end)` valid while this context is used. / PMR 与生命周期：`next` 表通过构造函数注入的 `mem` 分配；调用方需确保 `[pattern_begin, pattern_end)` 在使用期间持续有效。
     */
    template<
        IsRandomAccessIterator T
    >
    struct KmpContext {
        /// @brief Precomputed LPS / prefix-function jump table. / 预计算的最长公共前后缀跳转表。
        std::pmr::vector<size_t> next;
        /// @brief Start iterator of the pattern sequence. / 模式序列起始迭代器。
        T pattern_begin;
        /// @brief End iterator of the pattern sequence. / 模式序列结束迭代器。
        T pattern_end;

        /**
         * @brief Construct a KmpContext and compute the prefix table for `[begin, end)`. / 构造 KmpContext 并计算 `[begin, end)` 的前缀跳转表。
         * @param begin Pattern start iterator. / 模式起始迭代器。
         * @param end Pattern end iterator. / 模式结束迭代器。
         * @param mem PMR memory resource used for `next` (defaults to `std::pmr::get_default_resource()`). / 用于 `next` 表的 PMR 内存资源。
         */
        KmpContext(T begin, T end, std::pmr::memory_resource* mem = std::pmr::get_default_resource());
        /// @brief (Re)compute the `next` prefix-function table from `[pattern_begin, pattern_end)`. / 根据 `[pattern_begin, pattern_end)` 重新计算 `next` 表。
        void calculate();
    };


    /**
     * @brief Execute KMP pattern matching using a precomputed KmpContext in `O(N)` time. / 使用预计算的 KmpContext 执行 `O(N)` 时间复杂度的 KMP 模式匹配。
     * 
     * @tparam T1 Random-access iterator type for the haystack sequence. / 主序列随机访问迭代器类型。
     * @tparam T2 Random-access iterator type for the pattern sequence. / 模式序列随机访问迭代器类型。
     * @param data_begin Start of the haystack range. / 主序列起始迭代器。
     * @param data_end End of the haystack range. / 主序列结束迭代器。
     * @param context Precomputed KMP context for the pattern. / 预计算的 KMP 模式上下文。
     * @return Iterator to the first match in `[data_begin, data_end)`, `data_begin` if pattern is empty, or `data_end` if not found. / 首个匹配位置；若模式为空返回 `data_begin`，未找到返回 `data_end`。
     * @note Thread safety: `context` is read-only here and safe to share concurrently across threads. / 线程安全：`context` 在此只读，可安全并发共享。
     * @par Notes / 备注:
     * Knuth-Morris-Pratt algorithmic processing logic. / KMP处理
     */
    template<
        IsRandomAccessIterator T1,
        IsRandomAccessIterator T2
    >
    requires IsComparableIterators<T1, T2>
    T1 kmp(T1 data_begin, T1 data_end, const KmpContext<T2>& context){
        T2 pattern_begin = context.pattern_begin;
        T2 pattern_end = context.pattern_end;
        size_t pattern_size = context.next.size();
        auto& next = context.next;

        size_t data_size = std::distance(data_begin, data_end);
        if (pattern_size > data_size) {
            return data_end;
        }
        if (pattern_size == 0) {
            return data_begin;
        }

        size_t j = 0;
        for (size_t i = 0; i < data_size;) {
            if (*(data_begin + i) == *(pattern_begin + j)) {
                ++i;
                ++j;
                if (j == pattern_size) {
                    return data_begin + (i - j);
                }
            } else if (j > 0) {
                j = next[j - 1];
            } else {
                ++i;
            }
        }
        return data_end;
    }

    /**
     * @brief Convenience KMP search overload that builds a temporary KmpContext using the default PMR resource. / 便捷 KMP 搜索重载，内部使用默认 PMR 内存资源临时构造 KmpContext。
     *
     * @tparam T1 Random-access iterator type for the haystack sequence. / 主序列随机访问迭代器类型。
     * @tparam T2 Random-access iterator type for the pattern sequence. / 模式序列随机访问迭代器类型。
     * @param data_begin Start of the haystack range. / 主序列起始迭代器。
     * @param data_end End of the haystack range. / 主序列结束迭代器。
     * @param pattern_begin Start of the pattern range. / 模式序列起始迭代器。
     * @param pattern_end End of the pattern range. / 模式序列结束迭代器。
     * @return Iterator to the first match in `[data_begin, data_end)`, or `data_end` if not found. / 首个匹配位置，未找到返回 `data_end`。
     * @note For repeated searches with the same pattern or custom PMR arenas, construct KmpContext once and call the context overload. / 若需重复匹配同一模式或指定自定义 PMR 内存池，请预构造 KmpContext 并调用上下文重载。
     */
    template<
        IsRandomAccessIterator T1,
        IsRandomAccessIterator T2
    >
    requires IsComparableIterators<T1, T2>
    T1 kmp(T1 data_begin, T1 data_end, T2 pattern_begin, T2 pattern_end){
        return kmp<T1, T2>(data_begin, data_end, KmpContext<T2>(pattern_begin, pattern_end));
    }
}

namespace alib5::algo::search{
    template<IsRandomAccessIterator T>
    KmpContext<T>::KmpContext(T begin, T end, std::pmr::memory_resource* mem)
        : next(mem), pattern_begin(begin), pattern_end(end) {
        calculate();
    }

    template<IsRandomAccessIterator T>
    void KmpContext<T>::calculate() {
        next.resize(std::distance(pattern_begin, pattern_end), 0);
        size_t pattern_size = next.size();

        size_t j = 0;
        for (size_t i = 1; i < pattern_size; ++i) {
            while (j > 0 && *(pattern_begin + i) != *(pattern_begin + j)) {
                j = next[j - 1];
            }
            if (*(pattern_begin + i) == *(pattern_begin + j)) {
                ++j;
            }
            next[i] = j;
        }
    }
}

#endif