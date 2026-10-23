/**
 * @file glm_ext.h
 * @brief GLM 数学类型（vec / qua）的 write_to_log 快速格式化重载（Opt-in）
 * @start-date 2026/10/23
 *
 * @warning 这是普通头文件而非模块分区，必须文本包含。
 *
 * @details
 * English: Opt-in header providing non-intrusive `write_to_log` overloads for GLM vector and
 * quaternion types. `alib5/log/streamed_context.h` already formats glm types through
 * dedicated `operator<<` overloads, which take precedence for `lg << v`; this header is for
 * calling `alib5::write_to_log(buf, v)` directly (custom forwarding), or for restoring glm
 * formatting when the built-in extensions are compiled out (`ALIB_DISABLE_GLM_EXTENSIONS`).
 *
 * Chinese: GLM 数学类型（vec / qua）的 `write_to_log` 快速格式化重载（按需包含）。
 * `alib5/log/streamed_context.h` 已通过专用的 `operator<<` 重载支持 glm 类型，
 * 且 `lg << v` 优先走那些重载；本头文件用于直接调用 `alib5::write_to_log(buf, v)`
 * （自有转发逻辑），或在以 `ALIB_DISABLE_GLM_EXTENSIONS` 编译掉内置扩展后恢复格式化。
 *
 * @code
 * #include <alib5/log/glm_ext.h>
 * glm::quat q{1, 0, 0, 0};
 * std::pmr::string buf;
 * alib5::write_to_log(buf, q);  // quat(w=1, x=0, y=0, z=0)
 * @endcode
 */
#pragma once
#include <alib5/log/kernel.h>

#ifndef ALIB_DISABLE_GLM_EXTENSIONS
#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>
#include <charconv>
#include <concepts>
#include <format>
#include <iterator>
#include <memory_resource>

namespace alib5 {

    template<glm::length_t L, typename T, glm::qualifier Q>
    inline void write_to_log(std::pmr::string& target, const glm::vec<L, T, Q>& v) {
        target.append("vec");
        target.push_back(static_cast<char>('0' + L));
        target.push_back('(');
        for (glm::length_t i = 0; i < L; ++i) {
            if (i > 0) target.append(", ");
            if constexpr (std::integral<T>) {
                char buf[32];
                auto res = std::to_chars(buf, buf + sizeof(buf), v[i]);
                target.append(buf, static_cast<std::size_t>(res.ptr - buf));
            } else if constexpr (std::floating_point<T>) {
                char buf[64];
                auto res = std::to_chars(buf, buf + sizeof(buf), v[i]);
                target.append(buf, static_cast<std::size_t>(res.ptr - buf));
            } else {
                std::format_to(std::back_inserter(target), "{}", v[i]);
            }
        }
        target.push_back(')');
    }

    template<typename T, glm::qualifier Q>
    inline void write_to_log(std::pmr::string& target, const glm::qua<T, Q>& q) {
        target.append("quat(w=");
        char buf[64];
        auto res = std::to_chars(buf, buf + sizeof(buf), q.w);
        target.append(buf, static_cast<std::size_t>(res.ptr - buf));
        target.append(", x=");
        res = std::to_chars(buf, buf + sizeof(buf), q.x);
        target.append(buf, static_cast<std::size_t>(res.ptr - buf));
        target.append(", y=");
        res = std::to_chars(buf, buf + sizeof(buf), q.y);
        target.append(buf, static_cast<std::size_t>(res.ptr - buf));
        target.append(", z=");
        res = std::to_chars(buf, buf + sizeof(buf), q.z);
        target.append(buf, static_cast<std::size_t>(res.ptr - buf));
        target.push_back(')');
    }

} // namespace alib5

#endif // ALIB_DISABLE_GLM_EXTENSIONS
