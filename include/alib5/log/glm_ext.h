/**
 * @file glm_ext.h
 * @brief GLM 数学类型（vec / qua）的 write_to_log 快速格式化重载（Opt-in）
 * @start-date 2026/10/23
 *
 * @note Opt-in header; include explicitly when calling `alib5::write_to_log(buf, glm_val)` directly. / 按需包含的扩展头文件，直接调用 `alib5::write_to_log(buf, glm_val)` 时显式引入。
 *
 * @details
 * English: Opt-in header providing non-intrusive `write_to_log` overloads for GLM vector and
 * quaternion types. `alib5/log/streamed_context.h` already formats glm types through
 * dedicated `operator<<` overloads, which take precedence for `lg << v`; this header is for
 * calling `alib5::write_to_log(buf, v)` directly (custom forwarding), unless `ALIB_DISABLE_GLM_EXTENSIONS`
 * is defined (in which case both `streamed_context.h` and this header skip GLM support).
 *
 * Chinese: GLM 数学类型（vec / qua）的 `write_to_log` 快速格式化重载（按需包含）。
 * `alib5/log/streamed_context.h` 已通过专用的 `operator<<` 重载支持 glm 类型，
 * 且 `lg << v` 优先走那些重载；本头文件用于直接调用 `alib5::write_to_log(buf, v)`
 * （自有转发逻辑）。若定义了 `ALIB_DISABLE_GLM_EXTENSIONS`，两侧的 GLM 扩展均会关闭。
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

    /**
     * @brief Format a GLM vector as `"vecN(c0, c1, ...)"`. / 将 GLM 向量格式化为 `"vecN(c0, c1, ...)"`。
     * @tparam L Vector dimension (`2`/`3`/`4`). / 向量维度。
     * @tparam T Component scalar type. / 分量标量类型。
     * @tparam Q GLM precision qualifier. / GLM 精度限定符。
     * @param target Destination PMR string buffer (allocates from caller's `target` resource). / 目标 PMR 字符串缓冲。
     * @param v Input GLM vector. / 输入向量。
     */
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

    /**
     * @brief Format a GLM quaternion as `"quat(w=..., x=..., y=..., z=...)"`. / 将 GLM 四元数格式化为 `"quat(w=..., x=..., y=..., z=...)"`。
     * @tparam T Component scalar type. / 分量标量类型。
     * @tparam Q GLM precision qualifier. / GLM 精度限定符。
     * @param target Destination PMR string buffer (allocates from caller's `target` resource). / 目标 PMR 字符串缓冲。
     * @param q Input GLM quaternion. / 输入四元数。
     */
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
