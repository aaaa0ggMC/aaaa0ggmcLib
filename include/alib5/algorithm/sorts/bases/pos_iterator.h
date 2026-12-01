/**
 * @file pos_iterator.h
 * @author aaaa0ggmc (lovelinux@yslwd.eu.org)
 * @brief Iterator wrapper supporting position counting / 支持计数的迭代器
 * @version 5.0
 * @date 2026-05-08
 * 
 * @copyright Copyright (c) 2026
 * 
 */
#ifndef ALIB5_ALGO_SORT_POS_IT
#define ALIB5_ALGO_SORT_POS_IT

#include <iterator>
#include <type_traits>
#include <cstddef>

namespace alib5::algo::sort {

    /**
     * @brief Random-access iterator wrapper that tracks the logical element index for swap-injection hooks. / 支持记录元素位置索引的随机访问迭代器包装器，供排序交换注入回调使用。
     * 
     * @tparam IterType The underlying iterator type. / 底层迭代器类型。
     * @tparam Fn The injection hook type (specializes to a zero-overhead pass-through when `std::nullptr_t`). / 注入回调类型（为 `std::nullptr_t` 时特化为零开销直通包装）。
     */
    template<class IterType, class Fn> 
    struct InjectPosIterator {
        using iterator_concept  = std::random_access_iterator_tag;
        using iterator_category = typename std::iterator_traits<IterType>::iterator_category;
        using value_type        = typename std::iterator_traits<IterType>::value_type;
        using difference_type   = typename std::iterator_traits<IterType>::difference_type;
        using pointer           = typename std::iterator_traits<IterType>::pointer;
        using reference         = typename std::iterator_traits<IterType>::reference;

        /// @brief Wrapped underlying iterator. / 被包装的底层迭代器。
        IterType it {};
        /// @brief Tracked zero-based element index. / 当前追踪的元素位置索引（从 0 开始）。
        size_t data { 0 };

        /// @brief Default-construct an empty position iterator. / 默认构造位置迭代器。
        InjectPosIterator() = default;

        /**
         * @brief Construct from an underlying iterator, injection hook placeholder, and initial index. / 从底层迭代器、注入回调占位与初始位置构造。
         * @tparam R Injection hook type (ignored at construction, used for CTAD). / 注入回调类型（用于模板实参推导）。
         * @param it Underlying iterator. / 底层迭代器。
         * @param pos Initial element index. / 初始元素索引。
         */
        template<class R>
        InjectPosIterator(IterType it, R&&, size_t pos = 0)
            : it(it), data(pos) {}

        /// @brief Pre-increment iterator and tracked index. / 前置递增迭代器与位置索引。
        InjectPosIterator& operator++() requires requires(IterType it) { ++it; } { 
            ++it;
            ++data; 
            return *this;
        }

        /// @brief Pre-decrement iterator and tracked index. / 前置递减迭代器与位置索引。
        InjectPosIterator& operator--() requires requires(IterType it) { --it; } { 
            --it;
            --data; 
            return *this;
        }

        /// @brief Post-increment iterator and tracked index. / 后置递增迭代器与位置索引。
        InjectPosIterator operator++(int) requires requires(IterType it) { ++it; } {
            auto tmp = *this;
            ++(*this);
            return tmp;
        }

        /// @brief Post-decrement iterator and tracked index. / 后置递减迭代器与位置索引。
        InjectPosIterator operator--(int) requires requires(IterType it) { --it; } {
            auto tmp = *this;
            --(*this);
            return tmp;
        }

        /// @brief Advance iterator and tracked index by @p n. / 将迭代器与索引向前偏移 @p n。
        InjectPosIterator& operator+=(difference_type n) requires requires(IterType it, difference_type n) { it += n; } {
            it += n;
            data += n;
            return *this;
        }

        /// @brief Retreat iterator and tracked index by @p n. / 将迭代器与索引向后偏移 @p n。
        InjectPosIterator& operator-=(difference_type n) requires requires(IterType it, difference_type n) { it -= n; } {
            it -= n;
            data -= n;
            return *this;
        }

        /// @brief Return a copy shifted forward by @p n. / 返回向前偏移 @p n 的新迭代器。
        InjectPosIterator operator+(difference_type n) const requires requires(IterType it, difference_type n) { it + n; } {
            auto tmp = *this;
            tmp += n;
            return tmp;
        }

        /// @brief Commutative addition `n + it`. / 满足交换律的加法 `n + it`。
        friend InjectPosIterator operator+(difference_type n, const InjectPosIterator& other) requires requires(IterType it, difference_type n) { it + n; } {
            return other + n;
        }

        /// @brief Return a copy shifted backward by @p n. / 返回向后偏移 @p n 的新迭代器。
        InjectPosIterator operator-(difference_type n) const requires requires(IterType it, difference_type n) { it - n; } {
            auto tmp = *this;
            tmp -= n;
            return tmp;
        }

        /// @brief Distance between two wrapped iterators. / 计算两个包装迭代器之间的距离。
        difference_type operator-(const InjectPosIterator& other) const requires requires(IterType a, IterType b) { a - b; } {
            return it - other.it;
        }

        /// @brief Subscript access forwarding to the underlying iterator. / 转发下标访问到底层迭代器。
        reference operator[](difference_type n) const requires requires(IterType it, difference_type n) { it[n]; } {
            return it[n];
        }
        
        /// @brief Return the current tracked element index. / 获取当前追踪的元素索引。
        size_t get_index() const { 
            return data; 
        } 
        
        /// @brief Dereference the underlying iterator. / 解引用底层迭代器。
        decltype(auto) operator*() const { return *it; }
        
        /// @brief Member-access operator forwarding to the underlying iterator or raw pointer. / 成员访问操作符，转发至底层迭代器或裸指针。
        pointer operator->() const requires requires(IterType it) { it.operator->(); } || std::is_pointer_v<IterType> {
            if constexpr (std::is_pointer_v<IterType>) return it;
            else return it.operator->();
        }

        /// @brief Inequality comparison of underlying iterators. / 比较底层迭代器是否不等。
        bool operator!=(const InjectPosIterator& other) const { return it != other.it; }
        /// @brief Equality comparison of underlying iterators. / 比较底层迭代器是否相等。
        bool operator==(const InjectPosIterator& other) const { return it == other.it; }
        /// @brief Less-than comparison of underlying iterators. / 底层迭代器小于比较。
        bool operator<(const InjectPosIterator& other) const requires requires(IterType a, IterType b) { a < b; } { return it < other.it; }
        /// @brief Greater-than comparison of underlying iterators. / 底层迭代器大于比较。
        bool operator>(const InjectPosIterator& other) const requires requires(IterType a, IterType b) { a > b; } { return it > other.it; }
        /// @brief Less-or-equal comparison of underlying iterators. / 底层迭代器小于等于比较。
        bool operator<=(const InjectPosIterator& other) const requires requires(IterType a, IterType b) { a <= b; } { return it <= other.it; }
        /// @brief Greater-or-equal comparison of underlying iterators. / 底层迭代器大于等于比较。
        bool operator>=(const InjectPosIterator& other) const requires requires(IterType a, IterType b) { a >= b; } { return it >= other.it; }
    };

    /**
     * @brief Zero-overhead specialization of InjectPosIterator when no injection hook is provided (`std::nullptr_t`). / 未提供注入回调（`std::nullptr_t`）时的零开销特化，不维护索引计数器。
     * 
     * @tparam IterType The underlying iterator type. / 底层迭代器类型。
     */
    template<class IterType>
    struct InjectPosIterator<IterType, std::nullptr_t> {
        using iterator_concept  = std::random_access_iterator_tag;
        using iterator_category = typename std::iterator_traits<IterType>::iterator_category;
        using value_type        = typename std::iterator_traits<IterType>::value_type;
        using difference_type   = typename std::iterator_traits<IterType>::difference_type;
        using pointer           = typename std::iterator_traits<IterType>::pointer;
        using reference         = typename std::iterator_traits<IterType>::reference;

        /// @brief Wrapped underlying iterator. / 被包装的底层迭代器。
        IterType it {};

        /// @brief Default-construct an empty pass-through iterator. / 默认构造直通迭代器。
        InjectPosIterator() = default;

        /// @brief Construct from an underlying iterator (ignores hook and position). / 从底层迭代器构造（忽略回调与位置参数）。
        InjectPosIterator(IterType it, std::nullptr_t, size_t = 0)
            : it(it) {}

        /// @brief Pre-increment underlying iterator. / 前置递增底层迭代器。
        InjectPosIterator& operator++() requires requires(IterType it) { ++it; } { 
            ++it;
            return *this;
        }

        /// @brief Pre-decrement underlying iterator. / 前置递减底层迭代器。
        InjectPosIterator& operator--() requires requires(IterType it) { --it; } { 
            --it;
            return *this;
        }

        /// @brief Post-increment underlying iterator. / 后置递增底层迭代器。
        InjectPosIterator operator++(int) requires requires(IterType it) { ++it; } {
            auto tmp = *this;
            ++(*this);
            return tmp;
        }

        /// @brief Post-decrement underlying iterator. / 后置递减底层迭代器。
        InjectPosIterator operator--(int) requires requires(IterType it) { --it; } {
            auto tmp = *this;
            --(*this);
            return tmp;
        }

        /// @brief Advance underlying iterator by @p n. / 将底层迭代器向前偏移 @p n。
        InjectPosIterator& operator+=(difference_type n) requires requires(IterType it, difference_type n) { it += n; } {
            it += n;
            return *this;
        }

        /// @brief Retreat underlying iterator by @p n. / 将底层迭代器向后偏移 @p n。
        InjectPosIterator& operator-=(difference_type n) requires requires(IterType it, difference_type n) { it -= n; } {
            it -= n;
            return *this;
        }

        /// @brief Return a copy shifted forward by @p n. / 返回向前偏移 @p n 的新迭代器。
        InjectPosIterator operator+(difference_type n) const requires requires(IterType it, difference_type n) { it + n; } {
            auto tmp = *this;
            tmp += n;
            return tmp;
        }

        /// @brief Commutative addition `n + it`. / 满足交换律的加法 `n + it`。
        friend InjectPosIterator operator+(difference_type n, const InjectPosIterator& other) requires requires(IterType it, difference_type n) { it + n; } {
            return other + n;
        }

        /// @brief Return a copy shifted backward by @p n. / 返回向后偏移 @p n 的新迭代器。
        InjectPosIterator operator-(difference_type n) const requires requires(IterType it, difference_type n) { it - n; } {
            auto tmp = *this;
            tmp -= n;
            return tmp;
        }

        /// @brief Distance between two wrapped iterators. / 计算两个包装迭代器之间的距离。
        difference_type operator-(const InjectPosIterator& other) const requires requires(IterType a, IterType b) { a - b; } {
            return it - other.it;
        }

        /// @brief Subscript access forwarding to the underlying iterator. / 转发下标访问到底层迭代器。
        reference operator[](difference_type n) const requires requires(IterType it, difference_type n) { it[n]; } {
            return it[n];
        }

        /// @brief Dummy index accessor returning 0 when injection is disabled. / 禁用注入时的占位索引访问器，恒返回 0。
        size_t get_index() const { return 0; }     
        
        /// @brief Dereference the underlying iterator. / 解引用底层迭代器。
        decltype(auto) operator*() const { return *it; }   
        
        /// @brief Member-access operator forwarding to the underlying iterator or raw pointer. / 成员访问操作符，转发至底层迭代器或裸指针。
        pointer operator->() const requires requires(IterType it) { it.operator->(); } || std::is_pointer_v<IterType> {
            if constexpr (std::is_pointer_v<IterType>) return it;
            else return it.operator->();
        }
        
        /// @brief Inequality comparison of underlying iterators. / 比较底层迭代器是否不等。
        bool operator!=(const InjectPosIterator& other) const { return it != other.it; }
        /// @brief Equality comparison of underlying iterators. / 比较底层迭代器是否相等。
        bool operator==(const InjectPosIterator& other) const { return it == other.it; }
        /// @brief Less-than comparison of underlying iterators. / 底层迭代器小于比较。
        bool operator<(const InjectPosIterator& other) const requires requires(IterType a, IterType b) { a < b; } { return it < other.it; }
        /// @brief Greater-than comparison of underlying iterators. / 底层迭代器大于比较。
        bool operator>(const InjectPosIterator& other) const requires requires(IterType a, IterType b) { a > b; } { return it > other.it; }
        /// @brief Less-or-equal comparison of underlying iterators. / 底层迭代器小于等于比较。
        bool operator<=(const InjectPosIterator& other) const requires requires(IterType a, IterType b) { a <= b; } { return it <= other.it; }
        /// @brief Greater-or-equal comparison of underlying iterators. / 底层迭代器大于等于比较。
        bool operator>=(const InjectPosIterator& other) const requires requires(IterType a, IterType b) { a >= b; } { return it >= other.it; }
    };

    /**
     * @par Notes / 备注:
     * Deduction guide to ensure `nullptr` resolves directly to `std::nullptr_t`.
     * / 推导指导，让nullptr就是nullptr_t
     */
    template<class IterType, class R>
    InjectPosIterator(IterType, R&&, size_t = 0) -> InjectPosIterator<IterType, std::decay_t<R>>;

} // namespace alib5::algo::sort

#endif // ALIB5_ALGO_SORT_POS_IT