/**
 * @file concepts.cppm
 * @author aaaa0ggmc (lovelinux@yslwd.eu.org)
 * @brief Common core C++20/C++26 concepts centralized for alib6 / 核心通用概念集中定义
 * @version 6.0
 * @date 2026-08-26
 * 
 * @copyright Copyright (c) 2026
 * 
 */
module;
#include <alib6/config.h>

export module alib6.core:concepts;
import std;

export namespace alib6 {

    /**
     * @brief Concept checking implicit convertibility from T to V / 类型可隐式转换概念
     * @tparam T Source type / 源类型
     * @tparam V Target type / 目标类型
     */
    template<class T, class V> 
    concept Cast = std::convertible_to<T, V>;

    /**
     * @brief Concept for contiguous, resizable byte/char buffer containers / 支持动态扩容且可写入字节的连续字符串容器概念
     * @tparam T Container type supporting data(), resize(), size(), value_type, and contiguous_range / 目标容器类型
     */
    template<class T> 
    concept CanExtendString = requires(T& t) {
        { t.data() } -> std::convertible_to<char*>;
        t.resize(static_cast<std::size_t>(1));
        { t.size() } -> std::convertible_to<std::size_t>;
        typename T::value_type;
    } && std::ranges::contiguous_range<T>;

}
