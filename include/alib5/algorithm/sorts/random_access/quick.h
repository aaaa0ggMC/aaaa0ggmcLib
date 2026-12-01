/**
 * @file quick.h
 * @author aaaa0ggmc (lovelinux@yslwd.eu.org)
 * @brief Iterative quicksort with pluggable Lomuto, Hoare, and Median-of-Three partitioners. / 迭代式快速排序，支持 Lomuto、Hoare 与三数取中三种分区策略。
 * @version 5.0
 * @date 2026-07-15
 * 
 * @copyright Copyright (c) 2026
 * 
 */
#ifndef ALIB5_AALGO_SORT_QUICK
#define ALIB5_AALGO_SORT_QUICK
#include <alib5/algorithm/sorts/base.h>
#include <vector>

namespace alib5::algo::sort{
     /**
     * @brief Quicksort Lomuto partitioning strategy. / 快速排序 Lomuto 分区策略。
     * 
     * @par Algorithm Rules / 算法规律记录
     * @code
     * Fast and slow pointer approach. Initially, both pointers start at the front. `cur` continuously checks if it's greater than `high`.
     * If `cur` is less than `high`, place `cur` at the front and move `i` forward by one slot.
     * Finally, swap `i` and `high`.
     * Now, everything to the left of `high` is smaller, and to the right is larger.
     * / 快慢指针处理,开始两个指针都在最前面,cur不断往下检查是否大于high
     * 如果 cur小于high那么此时把cur放到前方,i往前面移动一个格子
     * 最后执行完毕时交换i和high
     * 此时 high 数据的左侧都是比high小的,右侧都是比high大的
     * @endcode
     */
    struct PartitionLomuto {
        /// @brief Partition `[low, high]` using Lomuto scheme and push pending sub-ranges onto @p nodes. / 使用 Lomuto 方案对 `[low, high]` 分区并将子区间压入 @p nodes。
        template<IsRandomAccessIterator IterType, class CompareFn, class InjectFn, class Node> 
        static void partition(IterType low, IterType high, CompareFn& compare, bool reverse, InjectFn& inject, std::vector<Node>& nodes, IterType begin, IterType end);
    };

    /**
     * @brief Quicksort Hoare partitioning strategy with pivot-index tracking. / 快速排序 Hoare 分区策略（附带枢轴位置追踪）。
     * 
     * @par Algorithm Rules / 算法规律记录
     * @code
     * First, establish three positions: `low`, `high`, and a simple `pivot` median.
     * Both cursors move towards the pivot, ensuring elements before `low'` are smaller and after `high'` are larger.
     * Then swap `low'` and `high'` to maintain order properties until they collide (finishing the partition).
     * The collision point defines the partition.
     * Theoretically, duplicate elements (copies) can appear, which is risky for unknown types, so pivot tracking is injected here.
     * / 先找三个位置low high 以及简单的中位数 pivot
     * 两边游标不断往pivot,那么就保证了low' 前面的都小于pivot, high' 后面的都大于pivot
     * 那么此时便尝试对low' high'交换,这样就保证了有序性质
     * 直到l h碰撞说明分完区了
     * 此时按照碰撞位置进行分区
     * 理论上来讲普通hoare排序运行过程中会出现重复元素,也就是copy
     * 这在不知道数据类型的情况下还是比较难绷的,因此这里加入了对pivot的追踪
     * @endcode
     */
    struct PartitionHoare {
        /// @brief Partition `[low, high]` using Hoare scheme and push pending sub-ranges onto @p nodes. / 使用 Hoare 方案对 `[low, high]` 分区并将子区间压入 @p nodes。
        template<IsRandomAccessIterator IterType, class CompareFn, class InjectFn, class Node>
        static void partition(IterType low, IterType high, CompareFn& compare, bool reverse, InjectFn& inject, std::vector<Node>& nodes, IterType begin, IterType end);
    };

    /**
     * @brief Median-of-three partitioning strategy delegating to PartitionHoare after ordering `(low, mid, high)`. / 三数取中分区策略，在重排 `(low, mid, high)` 后委托 PartitionHoare 分区。
     * 
     * @par Algorithm Rules / 算法规律记录
     * @code
     * A simple improvement to Hoare's algorithm. It ensures the median order on both left and right sides to facilitate partitioning.
     * / 简单改良的hoare算法,保证了左侧右侧中位数的顺序性,方便分区
     * @endcode
     */
    struct PartitionMedianThree {
        /// @brief Sort `(low, mid, high)` endpoints and delegate partitioning to PartitionHoare. / 预排序 `(low, mid, high)` 三点并委托 PartitionHoare 分区。
        template<IsRandomAccessIterator IterType, class CompareFn, class InjectFn, class Node>
        static void partition(IterType low, IterType high, CompareFn& compare, bool reverse, InjectFn& inject, std::vector<Node>& nodes, IterType begin, IterType end);
    };

    /**
     * @brief [R] Iterative quick sort. Average time complexity `O(n log n)`. Tier: B. / 迭代式快速排序，平均时间复杂度 `O(n log n)`。
     *
     * @tparam PartitionMethod Partition policy (`PartitionMedianThree`, `PartitionHoare`, or `PartitionLomuto`). / 分区策略类型。
     * @tparam IterType Random-access iterator type. / 随机访问迭代器类型。
     * @tparam CompareFn Comparator functor type satisfying `IsCompareFn`. / 满足 `IsCompareFn` 的比较器类型。
     * @tparam InjectFn Swap-notification hook type satisfying `IsInjectFn`. / 满足 `IsInjectFn` 的交换注入回调类型。
     * @param i_begin Start of the range to sort. / 待排序区间起始迭代器。
     * @param i_end End of the range to sort. / 待排序区间结束迭代器。
     * @param i_compare Binary strict-weak-order comparator. / 二元比较函数。
     * @param reverse Sort in descending order if true. / 若为 true 则按逆序排序。
     * @param i_inject Optional hook invoked with swapped indices. / 可选交换回调，传入发生交换的两个元素索引。
     * @note Allocates its explicit traversal stack via `std::vector` (non-PMR, reserved to 256 nodes). / 显式遍历栈使用标准 `std::vector` 分配（非 PMR，预留 256 个节点）。
     * 
     * @par Algorithm Rules / 算法规律记录
     * @code
     * Continually partition to ensure elements in the left partition are always smaller than those in the right.
     * Recursively apply this until partitions have only two elements, then perform a simple swap.
     * Details are handled in the partition method.
     * / 通过不断遍历分区保证左边分区的内容始终小于右边的内容
     * 之后递归直到只有两个元素,此时简单swap就行
     * 具体的处理见partition的分区方式
     * @endcode
     */
    template<
        class PartitionMethod = PartitionMedianThree, IsRandomAccessIterator IterType,
        IsCompareFn<typename std::iterator_traits<IterType>::value_type> CompareFn,
        IsInjectFn InjectFn = std::nullptr_t
    > 
    void quick(IterType i_begin, IterType i_end, CompareFn&& i_compare, bool reverse = false, InjectFn&& i_inject = nullptr){
        auto compare = wrap_compare(std::forward<CompareFn>(i_compare));
        auto inject = wrap_inject(std::forward<InjectFn>(i_inject));
        
        auto begin = make_inject_iterator(i_begin, i_inject, 0);
        auto end = make_inject_iterator(i_end, i_inject, std::distance(i_begin, i_end));

        if (std::distance(begin, end) <= 1) return;
    
        struct Node {
            decltype(begin) low;
            decltype(begin) high;
            Node(decltype(begin) l, decltype(begin) h) : low{l}, high{h} {}
        };

        std::vector<Node> stack;
        stack.reserve(256);

        stack.emplace_back(begin, end - 1);
        while (!stack.empty()) {
            Node poped = stack.back();
            stack.pop_back();

            auto low = poped.low;
            auto high = poped.high;

            PartitionMethod::partition(low, high, compare, reverse, inject, stack, begin, end);
        }
    }
}

namespace alib5::algo::sort{
    template<IsRandomAccessIterator IterType, class CompareFn, class InjectFn, class Node> 
    void PartitionLomuto::partition(IterType low, IterType high, CompareFn& compare, bool reverse, InjectFn& inject, std::vector<Node>& nodes, IterType begin, IterType end) {
        IterType i = low;

        for (IterType cur = low; cur < high; ++cur) {
            if (compare(*cur, *high, reverse)) {
                if (i != cur) {
                    std::swap(*i, *cur);
                    inject(i.get_index(), cur.get_index());
                }
                ++i;
            }
        }
        std::swap(*i, *high);
        inject(i.get_index(), high.get_index());
        
        if (i - low > 1) {
            nodes.emplace_back(low, i - 1);
        }
        if (high - i > 1) {
            nodes.emplace_back(i + 1, high);
        }
    }

    template<IsRandomAccessIterator IterType, class CompareFn, class InjectFn, class Node>
    void PartitionHoare::partition(IterType low, IterType high, CompareFn& compare, bool reverse, InjectFn& inject, std::vector<Node>& nodes, IterType begin, IterType end) {
        using value_t = typename std::iterator_traits<IterType>::value_type;
        IterType pivot = (low + (high - low) / 2);

        IterType l = low;
        IterType h = high;

        while (l <= h) {
            while (compare(*l, *pivot, reverse)) ++l;
            while (compare(*pivot, *h, reverse)) --h;
            
            if (l <= h) {
                if (l != h) {
                    [[unlikely]] if (l == pivot) {
                        pivot = h;
                    } else [[unlikely]] if (h == pivot) {
                        pivot = l;
                    }

                    std::swap(*l, *h);
                    inject(l.get_index(), h.get_index());
                    ++l;
                    if (h > low) --h;
                    else { break; }
                } else {
                    ++l;
                    if (h > low) --h;
                    else { break; }
                }
            }
        }

        if (low < h) {
            nodes.emplace_back(low, h);
        }
        if (l < high) {
            nodes.emplace_back(l, high);
        }
    }

    template<IsRandomAccessIterator IterType, class CompareFn, class InjectFn, class Node>
    void PartitionMedianThree::partition(IterType low, IterType high, CompareFn& compare, bool reverse, InjectFn& inject, std::vector<Node>& nodes, IterType begin, IterType end) {
        IterType pivot = (low + (high - low) / 2);

        if (compare(*pivot, *low, reverse)) {
            std::swap(*low, *pivot);
            inject(low.get_index(), pivot.get_index());
        }
        if (compare(*high, *low, reverse)) {
            std::swap(*low, *high);
            inject(low.get_index(), high.get_index());
        }
        if (compare(*high, *pivot, reverse)) {
            std::swap(*pivot, *high);
            inject(pivot.get_index(), high.get_index());
        }

        PartitionHoare::partition(low, high, compare, reverse, inject, nodes, begin, end);
    }
}

#endif