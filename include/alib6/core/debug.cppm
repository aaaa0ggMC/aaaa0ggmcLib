/**
 * @file debug.cppm
 * @author aaaa0ggmc (lovelinux@yslwd.eu.org)
 * @brief Debugging, source-location-capturing PanicFormat, and panic primitives / 调试、轻量断言与无宏源码位置捕获 Panic 支持
 * @version 6.0
 * @date 2026-08-26
 * 
 * @copyright Copyright (c) 2026
 * 
 */
module;
#include <alib6/config.h>
#include <cstdio>
#include <version>

export module alib6.core:debug;
import std;
import :types;

namespace alib6::detail {

#if defined(__cpp_lib_stacktrace) && !defined(ALIB6_FLAG_NO_STACKTRACE)
    /**
     * @brief 简化并格式化调用栈（消除冗余堆分配与 C++ 内部符号）
     */
    inline std::string simplify_stacktrace(const std::stacktrace& st) {
        std::string ret;
        usize printed_index = 0;

        for (const auto& entry : st) {
            if (entry.source_file().empty() && entry.source_line() == 0) {
                continue;
            }

            if (entry.source_file().find(ALIB6_TRACE_SKIP_PROMPT) != std::string_view::npos) {
                continue;
            }

            std::format_to(
                std::back_inserter(ret),
                "  {}# {}:{} at {}\n",
                printed_index,
                entry.source_file(),
                entry.source_line(),
                entry.description()
            );
            ++printed_index;
        }
        return ret;
    }
#endif

    /**
     * @brief 底层 panic 终止逻辑
     */
    [[noreturn]] inline void internal_panic(
        std::string_view msg,
        const std::source_location& sl = std::source_location::current()
    ) {
#if defined(__cpp_lib_stacktrace) && !defined(ALIB6_FLAG_NO_STACKTRACE)
        std::string trace = simplify_stacktrace(std::stacktrace::current(2));
#else
        std::string_view trace = "<Stacktrace Disabled>";
#endif

        constexpr std::string_view panic_fmt = 
R"(Message  : {}
Source   : {}:{}:{}
Function : {}
Stack    : 
{}
)";

        std::string final_str = std::format(
            panic_fmt,
            msg,
            sl.file_name(),
            sl.line(),
            sl.column(),
            sl.function_name(),
            trace
        );

#ifndef ALIB6_FLAG_NO_DEBUG_OUTPUT
        // 使用 std::print 保证单次原子输出，避免多线程输出交织撕裂且不附加多余空行
        std::print(stderr, "{}", final_str);
#endif

#if defined(ALIB6_FLAG_USE_EXCEPTIONS)
        throw std::runtime_error(final_str);
#else
        std::abort();
#endif
    }

} // namespace alib6::detail

export namespace alib6 {

    /**
     * @brief Compile-time format string wrapper that captures caller std::source_location / 带源码位置捕获的格式化字符串封装（无需宏即可捕获调用点）
     * @tparam Args Format argument types / 格式化参数类型包
     */
    template<class... Args>
    struct PanicFormat {
        std::format_string<Args...> fmt;
        std::source_location loc;

        template<class Str>
            requires std::constructible_from<std::format_string<Args...>, const Str&>
        consteval PanicFormat(const Str& str, std::source_location loc = std::source_location::current()) noexcept
            : fmt(str), loc(loc) {}
    };

    /**
     * @brief Trigger panic with a plain message / 触发 Panic（纯文本消息）
     * @param msg Diagnostic message / 诊断信息
     * @param loc Caller source location (captured automatically) / 调用点源码位置
     */
    [[noreturn]] inline void panic(
        std::string_view msg,
        std::source_location loc = std::source_location::current()
    ) {
        detail::internal_panic(msg, loc);
    }

    /**
     * @brief Trigger formatted panic using std::format / 触发格式化 Panic（自动捕获调用点源码位置）
     * @tparam Args Format argument types / 格式化参数类型包
     * @param fmt Compile-time checked format string with captured source_location / 编译期格式串与位置封装
     * @param args Format arguments / 格式化参数
     * @note Throws std::runtime_error when ALIB6_FLAG_USE_EXCEPTIONS is active, otherwise calls std::abort() / 开启异常时抛出 std::runtime_error，否则调用 std::abort()
     */
    template<class... Args>
    [[noreturn]] void panicf(
        PanicFormat<std::type_identity_t<Args>...> fmt,
        Args&&... args
    ) {
        std::string message = std::format(fmt.fmt, std::forward<Args>(args)...);
        detail::internal_panic(message, fmt.loc);
    }

    /**
     * @brief Trigger panic with a runtime format string (vformat style) / 动态运行时格式串 Panic（类似 vformat）
     * @tparam Args Format argument types / 格式化参数类型包
     * @param fmt Runtime format string / 运行时格式串
     * @param loc Source location to report / 报告的源码位置
     * @param args Format arguments / 格式化参数
     */
    template<class... Args>
    [[noreturn]] void vpanicf(
        std::string_view fmt,
        std::source_location loc,
        Args&&... args
    ) {
        std::string message = std::vformat(fmt, std::make_format_args(args...));
        detail::internal_panic(message, loc);
    }

} // namespace alib6
