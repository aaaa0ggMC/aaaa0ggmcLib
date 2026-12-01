/**
 * @file fastfmt.h
 * @author aaaa0ggmc (lovelinux@yslwd.eu.org)
 * @brief 非侵入式高性能日志格式化扩展：常用标准库类型的 write_to_log 重载 (ALib5)
 * @version 5.0
 * @date 2026-10-23
 *
 * @copyright Copyright (c) 2026
 *
 * @details
 * English: Non-intrusive high-performance log formatting extensions for ALib5. Provides
 * zero-abstraction `write_to_log` overloads for common standard library types so the
 * streamed log context can render them without going through `std::format`.
 *
 * Chinese: 非侵入式高性能日志格式化扩展库。提供针对常用标准库类型的零抽象开销
 * `write_to_log` 重载，使流式日志上下文无需走 `std::format` 即可渲染这些类型。
 *
 * @note 本头文件由 `alib5/log/streamed_context.h` 自动包含（与 alib6 的
 *       `alib6.log:stream` 导入 `:fastfmt` 对齐）：重载必须在分发点可见才能生效。
 * @note GLM 数学类型的格式化不在这里，见 `alib5/log/glm_ext.h`（opt-in）。
 */

#ifndef ALIB5_LOG_FASTFMT
#define ALIB5_LOG_FASTFMT

// 注意: 本头文件被 alib5/log/streamed_context.h 包含, 因此不能反向包含 kernel.h
// (会与 streamed_context.h 的包含守卫形成循环), 只依赖标准库
#include <string>
#include <memory_resource>
#include <charconv>
#include <cstddef>
#include <cstdint>
#include <source_location>
#include <thread>
#include <chrono>
#include <filesystem>
#include <system_error>
#include <span>
#include <tuple>
#include <utility>
#include <optional>
#include <variant>
#include <format>
#include <concepts>
#include <type_traits>

namespace alib5 {

    // ==========================================
    // 1. 指针与空指针 (Pointers & Nullptr)
    // ==========================================

    /// @brief Append `"nullptr"` to @p target. / 向目标缓冲写入 `"nullptr"`。
    inline void write_to_log(std::pmr::string& target, std::nullptr_t) {
        target.append("nullptr");
    }

    /**
     * @brief Format a non-char pointer as `"0x<hex>"` (or `"nullptr"` if null). / 将非字符指针格式化为 `"0x<hex>"`（空指针输出 `"nullptr"`）。
     * @tparam T Pointee type (excluding `char` and `char8_t`, which are treated as C-strings). / 指针目标类型（排除字符指针）。
     * @param target Destination PMR string buffer. / 目标 PMR 字符串缓冲。
     * @param ptr Pointer value to format. / 待格式化的指针值。
     */
    template<class T>
        requires (!std::same_as<std::decay_t<T>, char> && !std::same_as<std::decay_t<T>, char8_t>)
    inline void write_to_log(std::pmr::string& target, const T* ptr) {
        if (!ptr) {
            target.append("nullptr");
            return;
        }
        char buf[32];
        buf[0] = '0';
        buf[1] = 'x';
        auto res = std::to_chars(buf + 2, buf + sizeof(buf), reinterpret_cast<std::uintptr_t>(ptr), 16);
        target.append(buf, static_cast<std::size_t>(res.ptr - buf));
    }

    // ==========================================
    // 2. 线程 ID (std::thread::id)
    // ==========================================

    /// @brief Format `std::thread::id` as `"TID:<hex-hash>"`. / 将 `std::thread::id` 格式化为 `"TID:<hex-hash>"`。
    inline void write_to_log(std::pmr::string& target, std::thread::id tid) {
        target.append("TID:");
        char buf[32];
        auto id_val = static_cast<std::uint64_t>(std::hash<std::thread::id>{}(tid));
        auto res = std::to_chars(buf, buf + sizeof(buf), id_val, 16);
        target.append(buf, static_cast<std::size_t>(res.ptr - buf));
    }

    // ==========================================
    // 3. 源码调用点 (std::source_location)
    // ==========================================

    /// @brief Format `std::source_location` as `"<file>:<line> in <function>"`. / 将源码位置格式化为 `"<file>:<line> in <function>"`。
    inline void write_to_log(std::pmr::string& target, const std::source_location& loc) {
        target.append(loc.file_name());
        target.push_back(':');
        char lbuf[16];
        auto lres = std::to_chars(lbuf, lbuf + sizeof(lbuf), loc.line());
        target.append(lbuf, static_cast<std::size_t>(lres.ptr - lbuf));
        target.append(" in ");
        target.append(loc.function_name());
    }

    // ==========================================
    // 4. 时间与时长 (std::chrono::duration & time_point)
    // ==========================================

    /**
     * @brief Format `std::chrono::duration` with compact SI unit suffix (`ns`/`us`/`ms`/`s`/`min`/`h`). / 格式化 `std::chrono::duration` 并附带紧凑单位后缀。
     * @tparam Rep Arithmetic tick representation type. / 计时数值表示类型。
     * @tparam Period Ratio period type. / 周期比例类型。
     * @param target Destination PMR string buffer. / 目标 PMR 字符串缓冲。
     * @param d Duration value. / 时长值。
     */
    template<class Rep, class Period>
    inline void write_to_log(std::pmr::string& target, const std::chrono::duration<Rep, Period>& d) {
        char buf[32];
        auto res = std::to_chars(buf, buf + sizeof(buf), d.count());
        target.append(buf, static_cast<std::size_t>(res.ptr - buf));

        if constexpr (std::same_as<Period, std::nano>) {
            target.append("ns");
        } else if constexpr (std::same_as<Period, std::micro>) {
            target.append("us");
        } else if constexpr (std::same_as<Period, std::milli>) {
            target.append("ms");
        } else if constexpr (std::same_as<Period, std::ratio<1>>) {
            target.append("s");
        } else if constexpr (std::same_as<Period, std::ratio<60>>) {
            target.append("min");
        } else if constexpr (std::same_as<Period, std::ratio<3600>>) {
            target.append("h");
        } else {
            target.append(" [duration]");
        }
    }

    // ==========================================
    // 5. 文件路径 (std::filesystem::path)
    // ==========================================

    /// @brief Append `std::filesystem::path::string()` to @p target. / 向目标缓冲追加文件路径字符串。
    inline void write_to_log(std::pmr::string& target, const std::filesystem::path& p) {
        target.append(p.string());
    }

    // ==========================================
    // 6. 错误码 (std::error_code & error_condition)
    // ==========================================

    /// @brief Format `std::error_code` as `"<category>:<value> (<message>)"`. / 将 `std::error_code` 格式化为 `"<category>:<value> (<message>)"`。
    inline void write_to_log(std::pmr::string& target, const std::error_code& ec) {
        target.append(ec.category().name());
        target.push_back(':');
        char buf[16];
        auto res = std::to_chars(buf, buf + sizeof(buf), ec.value());
        target.append(buf, static_cast<std::size_t>(res.ptr - buf));
        target.append(" (");
        target.append(ec.message());
        target.push_back(')');
    }

    /// @brief Format `std::error_condition` as `"<category>:<value> (<message>)"`. / 将 `std::error_condition` 格式化为 `"<category>:<value> (<message>)"`。
    inline void write_to_log(std::pmr::string& target, const std::error_condition& ec) {
        target.append(ec.category().name());
        target.push_back(':');
        char buf[16];
        auto res = std::to_chars(buf, buf + sizeof(buf), ec.value());
        target.append(buf, static_cast<std::size_t>(res.ptr - buf));
        target.append(" (");
        target.append(ec.message());
        target.push_back(')');
    }

    // ==========================================
    // 7. 字节类型 (std::byte)
    // ==========================================

    /// @brief Format `std::byte` as zero-padded two-digit hex (`"0xNN"`). / 将 `std::byte` 格式化为两位十六进制字节串 `"0xNN"`。
    inline void write_to_log(std::pmr::string& target, std::byte b) {
        target.append("0x");
        char buf[8];
        auto res = std::to_chars(buf, buf + sizeof(buf), std::to_integer<unsigned int>(b), 16);
        if (res.ptr - buf == 1) {
            target.push_back('0');
        }
        target.append(buf, static_cast<std::size_t>(res.ptr - buf));
    }

    // ==========================================
    // 8. 结构化容器 (pair, tuple, optional, variant)
    // ==========================================

    /// @brief Append `"monostate"` to @p target. / 向目标缓冲写入 `"monostate"`。
    inline void write_to_log(std::pmr::string& target, std::monostate) {
        target.append("monostate");
    }

    namespace detail {
        /// @brief Recursively format a nested value using fastfmt overloads, scalar fast-paths, or `std::format_to`. / 递归格式化嵌套成员值。
        template<class V>
        inline void write_fastfmt_value(std::pmr::string& target, const V& val) {
            using DV = std::decay_t<V>;
            if constexpr (std::same_as<DV, std::monostate>) {
                target.append("monostate");
            } else if constexpr (requires(std::pmr::string& s, const DV& v) { write_to_log(s, v); }) {
                write_to_log(target, val);
            } else if constexpr (std::same_as<DV, bool>) {
                target.append(val ? "true" : "false");
            } else if constexpr (std::convertible_to<DV, std::string_view>) {
                target.append(std::string_view(val));
            } else if constexpr (std::integral<DV>) {
                char buf[32];
                auto res = std::to_chars(buf, buf + sizeof(buf), val);
                target.append(buf, static_cast<std::size_t>(res.ptr - buf));
            } else {
                std::format_to(std::back_inserter(target), "{}", val);
            }
        }
    }

    /// @brief Format `std::pair` as `"(first, second)"`. / 将 `std::pair` 格式化为 `"(first, second)"`。
    template<class T1, class T2>
    inline void write_to_log(std::pmr::string& target, const std::pair<T1, T2>& p) {
        target.push_back('(');
        detail::write_fastfmt_value(target, p.first);
        target.append(", ");
        detail::write_fastfmt_value(target, p.second);
        target.push_back(')');
    }

    /// @brief Format `std::optional` as its contained value or `"nullopt"`. / 格式化 `std::optional`（有值输出内容，空值输出 `"nullopt"`）。
    template<class T>
    inline void write_to_log(std::pmr::string& target, const std::optional<T>& opt) {
        if (opt.has_value()) {
            detail::write_fastfmt_value(target, *opt);
        } else {
            target.append("nullopt");
        }
    }

    /// @brief Format the active alternative of `std::variant` via `std::visit`. / 通过 `std::visit` 格式化 `std::variant` 当前激活成员。
    template<class... Ts>
    inline void write_to_log(std::pmr::string& target, const std::variant<Ts...>& var) {
        std::visit([&target](const auto& val) {
            detail::write_fastfmt_value(target, val);
        }, var);
    }

} // namespace alib5

#endif
