/**
 * @file base.h
 * @author aaaa0ggmc (lovelinux@yslwd.eu.org)
 * @brief Foundational iterator concepts and sentinel constants for search algorithms. / 搜索算法基础迭代器概念与哨兵常量定义。
 * @version 5.0
 * @date 2026-07-16
 * 
 * @copyright Copyright (c) 2026
 * 
 */
#ifndef ALIB5_AALGO_SEARCH_BASE
#define ALIB5_AALGO_SEARCH_BASE
#include <iterator>
#include <limits>
#include <concepts>

namespace alib5::algo::search{
    /// @brief Sentinel index returned when a search finds no match. / 未找到匹配项时返回的哨兵索引。
    constexpr size_t search_npos = std::numeric_limits<size_t>::max();

    /**
     * @brief Concept for random access iterators and raw pointers. / 随机访问迭代器或裸指针概念。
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
     * @brief Generic iterator concept supporting forward, bidirectional, and random access patterns. / 支持前向、双向或随机访问的通用迭代器概念。
     * 
     * @tparam T Candidate iterator type. / 待检测迭代器类型。
     * @par Notes / 备注:
     * Supports random access and forward access. / 支持随机访问和forward访问
     */
    template<class T> 
    concept IsGenericIterator = IsBiDirectionalIterator<T> || IsForwardIterator<T> || IsRandomAccessIterator<T>;

    /**
     * @brief Concept requiring elements dereferenced from @p T1 and @p T2 to support inequality comparison (`!=`). / 要求两个迭代器解引用后的元素支持 `!=` 比较的概念。
     * @tparam T1 Data sequence iterator type. / 主序列迭代器类型。
     * @tparam T2 Pattern sequence iterator type. / 模式序列迭代器类型。
     */
    template<class T1,class T2> 
    concept IsComparableIterators = requires(T1 & a,T2 & b){
        { (*a) != (*b) } -> std::convertible_to<bool>;
    };
}

#endif