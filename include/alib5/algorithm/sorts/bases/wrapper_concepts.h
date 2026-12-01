/**
 * @file wrapper_concepts.h
 * @author aaaa0ggmc (lovelinux@yslwd.eu.org)
 * @brief Wrappers and concepts for sorting algorithms / 包装器以及concept
 * @version 5.0
 * @date 2026-05-08
 * 
 * @copyright Copyright (c) 2026
 * 
 */
#ifndef ALIB5_ALGO_SORT_WP_CNT
#define ALIB5_ALGO_SORT_WP_CNT

#include <alib5/algorithm/sorts/bases/pos_iterator.h> 
#include <concepts>
#include <functional>
#include <type_traits>

namespace alib5::algo::sort {

    /**
     * @brief Default strict-weak-order comparator alias using `std::less<T>`. / 默认比较器别名（`std::less<T>`）。
     * @tparam T Comparable element type. / 可比较元素类型。
     */
    template<class T> 
    using default_compare = std::less<T>;
    
    /**
     * @brief Wrap a binary comparator functor into `(a, b, reverse)` supporting dynamic order reversal. / 将二元比较器包装为支持 `reverse` 动态反转的 `(a, b, reverse)` 形式。
     * @tparam Fn Comparator functor type. / 比较器可调用类型。
     * @param fn Underlying comparator invoked as `fn(a, b)` (or `fn(b, a)` when `reverse == true`). / 底层比较器。
     * @return Wrapped callable `(const Tp& a, const Tp& b, bool reverse)`. / 返回包装后的可调用对象。
     */
    template<class Fn> 
    auto wrap_compare(Fn&& fn) {
        return [f = std::forward<decltype(fn)>(fn)]<class Tp>(const Tp& a, const Tp& b, bool reverse) {
            return reverse ? f(b, a) : f(a, b);
        };
    }
    
    /**
     * @brief Wrap a swap/move injection hook, eliding invocation at compile time when @p Fn is `std::nullptr_t`. / 包装交换/移动注入回调，当 @p Fn 为 `std::nullptr_t` 时在编译期消除调用开销。
     * @tparam Fn Hook callable type or `std::nullptr_t`. / 注入回调类型或 `std::nullptr_t`。
     * @param fn Injection callback receiving `(prev_index, aft_index)`. / 接收 `(prev_index, aft_index)` 的注入回调。
     * @return Wrapped callable `(std::size_t prev, std::size_t aft)`. / 返回包装后的可调用对象。
     */
    template<class Fn> 
    auto wrap_inject(Fn&& fn) {
        return [f = std::forward<decltype(fn)>(fn)](std::size_t prev, std::size_t aft) {
            if constexpr (!std::is_same_v<std::decay_t<decltype(f)>, std::nullptr_t>) {
                f(prev, aft);
            }
        };
    }

    /**
     * @brief Concept restricting standard binary comparison functors for element type @p T. / 约束作用于元素类型 @p T 的标准二元比较器概念。
     * @tparam Fn Comparator functor type. / 比较器类型。
     * @tparam T Element value type. / 元素值类型。
     */
    template<class Fn, class T> 
    concept IsCompareFn = requires(Fn&& fn, const T& a, const T& b, bool& m) {
        { fn(a, b) } -> std::convertible_to<bool>;
    };

    /**
     * @brief Concept restricting swap/move notification hooks taking two `std::size_t` indices (or `std::nullptr_t`). / 约束接收两个 `std::size_t` 索引的注入回调概念（或 `std::nullptr_t`）。
     * @tparam Fn Hook type. / 注入回调类型。
     */
    template<class Fn> 
    concept IsInjectFn = requires(Fn&& fn, std::size_t swap_prev, std::size_t swap_aft) {
        fn(swap_prev, swap_aft);
    } || std::is_same_v<std::decay_t<Fn>, std::nullptr_t>;
    
    /// @brief Type trait detecting whether @p T is an InjectPosIterator specialization. / 检测 @p T 是否为 InjectPosIterator 特化的类型萃取。
    template<class T> struct is_inject_pos_iterator : std::false_type {};
    /// @brief True specialization for InjectPosIterator<I, F>. / InjectPosIterator<I, F> 的 true 特化。
    template<class I, class F> struct is_inject_pos_iterator<InjectPosIterator<I, F>> : std::true_type {};
    
    /// @brief Variable template helper for is_inject_pos_iterator (decaying cv-ref). / is_inject_pos_iterator 的变量模板快捷方式（去除 cv-ref）。
    template<class T> 
    constexpr bool is_inject_pos_iterator_v = is_inject_pos_iterator<std::decay_t<T>>::value;

    /**
     * @brief Wrap @p it in InjectPosIterator if it is not already wrapped. / 若 @p it 尚未包装为 InjectPosIterator，则构造并返回包装器；否则原样返回。
     * @tparam IterType Iterator type. / 迭代器类型。
     * @tparam Fn Injection hook type. / 注入回调类型。
     * @param it Underlying iterator. / 底层迭代器。
     * @param fn Injection hook (or `nullptr`). / 注入回调（或 `nullptr`）。
     * @param pos Starting logical index (defaults to 0). / 起始逻辑索引（默认为 0）。
     * @return Either `it` itself or a newly constructed `InjectPosIterator`. / 返回 `it` 本身或新建的 `InjectPosIterator`。
     */
    template<class IterType, class Fn>
    auto make_inject_iterator(IterType it, Fn&& fn, size_t pos = 0) {
        if constexpr (is_inject_pos_iterator_v<IterType>) {
            return it;
        } else {
            return InjectPosIterator<IterType, std::decay_t<Fn>>(it, std::forward<Fn>(fn), pos);
        }
    }

    /**
     * @brief Concept for random access iterators and raw pointers. / 随机访问迭代器与裸指针概念。
     * @tparam T Candidate iterator type. / 待检测迭代器类型。
     */
    template<class T> 
    concept IsRandomAccessIterator = std::random_access_iterator<T> || std::is_pointer_v<T>;

    /**
     * @brief Concept for forward iterators. / 前向迭代器概念。
     * @tparam T Candidate iterator type. / 待检测迭代器类型。
     */
    template<class T> 
    concept IsForwardIterator = std::forward_iterator<T>;
    
    /**
     * @brief Concept for bidirectional iterators. / 双向迭代器概念。
     * @tparam T Candidate iterator type. / 待检测迭代器类型。
     */
    template<class T> 
    concept IsBiDirectionalIterator = std::bidirectional_iterator<T>;

    /**
     * @brief Generic iterator concept supporting forward, bidirectional, and random access patterns. / 支持前向、双向与随机访问的通用迭代器概念。
     * 
     * @tparam T Candidate iterator type. / 待检测迭代器类型。
     * @par Notes / 备注:
     * Supports random access and forward access. / 支持随机访问和forward访问
     */
    template<class T> 
    concept IsGenericIterator = IsBiDirectionalIterator<T> || IsForwardIterator<T> || IsRandomAccessIterator<T>;

} // namespace alib5::algo::sort

#endif // ALIB5_ALGO_SORT_WP_CNT