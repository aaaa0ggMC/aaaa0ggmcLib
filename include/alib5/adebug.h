/**
 * @file adebug.h
 * @author aaaa0ggmc (lovelinux@yslwd.eu.org)
 * @brief Lightweight assertion/panic helpers with optional stack traces for quick error checks. / 目标是提供简单可用的错误判断，适合我这种一般不调试的人
 * @version 5.0
 * @date 2026/12/01
 * 
 * @copyright Copyright(c)2025 aaaa0ggmc
 * 
 * @start-date 2025/11/09 
 */
#ifndef ALIB5_ADEBUG
#define ALIB5_ADEBUG

#ifndef ALIB5_NO_STACKTRACE
#include <stacktrace>
#endif

#include <source_location>
#include <assert.h>
#include <format>

#ifndef ALIB5_NOEXCEPT
#ifdef ALIB5_PANIC_USE_EXCEPTION
#define ALIB5_NOEXCEPT
#else 
#define ALIB5_NOEXCEPT noexcept
#endif
#endif

#ifndef ADEBUG_INTERNAL_PANIC_FMT
#define ADEBUG_INTERNAL_PANIC_FMT
// 关于索引
// {0}  最终合成的信息
// {1}  panic的文件
// {2}  panic的函数名字
// {3}  panic的行号
// {4}  panic的列号
// {5}  一坨stacktrace
constexpr const char * alib_g3_internal_panic_fmt = 
R"(Message  : {0}
Source   : {1}:{3}:{4}
Function : {2}
Stack    : 
{5}
)";
constexpr const char * alib_g3_internal_panic_if_fmt = "{}\nCondition: {}";
constexpr const char * alib_g3_internal_vpanic_if_fmt = "\nCondition: {}";
#endif

#ifndef ADEBUG_INTERNAL_PANIC_STACKTRACE_FN
#define ADEBUG_INTERNAL_PANIC_STACKTRACE_FN simplify_stacktrace
#endif

#ifndef ADEBUG_INTERNAL_PANIC_FORWARD
#define ADEBUG_INTERNAL_PANIC_FORWARD(X) 
#endif

#ifndef ADEBUG_INTERNAL_PANIC_ABORT
#ifdef ALIB5_PANIC_USE_EXCEPTION
#include <exception>
#include <stdexcept>
#define ADEBUG_INTERNAL_PANIC_ABORT throw std::runtime_error(final_str)
#else
#define ADEBUG_INTERNAL_PANIC_ABORT std::abort() 
#endif
#endif

#ifndef ADEBUG_NO_OUTPUT
#include <iostream>
#endif

namespace alib5{
    namespace detail{
        #ifndef ALIB5_NO_STACKTRACE
        inline std::string simplify_stacktrace(const decltype(std::stacktrace::current()) & st) {
            constexpr int skipc = 2;
            int index = -1;
            std::string ret = "";
            for(auto & entry : st){
                index++;
                if(index < skipc)continue;
                if(entry.source_file().empty() && entry.source_line() == 0)continue;
        #ifdef ALIB_TRACE_SKIP_CPP_NATIVE
        #ifndef ALIB_TRACE_SKIP_PROMPT
            #define ALIB_TRACE_SKIP_PROMPT "c++"
        #endif
                if(entry.source_file().find(ALIB_TRACE_SKIP_PROMPT) != std::string::npos)continue; // skip c++ stacktrace
        #endif
                ret +=  "  ";
                ret += std::to_string(index - skipc) + "# ";
                ret += entry.source_file();
                ret += ":";
                ret += std::to_string(entry.source_line());
                ret += " at ";
                ret += entry.description();
                ret += "\n";
        #ifdef AGE_TRACE_LOOSE
                ret += "\n";
        #endif
            }
            return ret;
        }
        #endif

        inline void internal_panic(std::string_view msg,std::source_location sl){
            #ifndef ALIB5_NO_STACKTRACE
            std::string trace = ADEBUG_INTERNAL_PANIC_STACKTRACE_FN(std::stacktrace::current());
            #else
            std::string_view trace = "<DISABLED>";
            #endif
            std::string final_str = std::format(alib_g3_internal_panic_fmt,msg,sl.file_name(),sl.function_name(),
                sl.line(),sl.column(),trace);
        #ifndef ADEBUG_NO_OUTPUT
            std::cerr << final_str << std::endl;
        #endif
            ADEBUG_INTERNAL_PANIC_FORWARD(final_str);
            ADEBUG_INTERNAL_PANIC_ABORT;
        }
    };


    /**
     * @brief Format a runtime format string with `std::vformat` and abort/throw via `detail::internal_panic`. / 使用 `std::vformat` 格式化动态格式串并触发 panic（中止或抛出异常）。
     * @tparam Args Format argument types. / 格式化参数类型包。
     * @param fmt Runtime format string view. / 运行期格式字符串视图。
     * @param source Call-site source location. / 调用点源码位置。
     * @param args Arguments forwarded to `std::make_format_args`. / 格式化参数列表。
     */
    template<class... Args> inline void VPanicf(std::string_view fmt,
        std::source_location source,Args&&...args){
        std::string message = std::vformat(fmt,std::make_format_args(args...));
        detail::internal_panic(message,source);
    }

    /**
     * @brief Format a compile-time checked `std::format_string` and abort/throw via `detail::internal_panic`. / 格式化编译期检查的 `std::format_string` 并触发 panic。
     * @tparam Args Format argument types. / 格式化参数类型包。
     * @param fmt Compile-time format string. / 编译期格式串。
     * @param source Call-site source location. / 调用点源码位置。
     * @param args Arguments forwarded to `std::format`. / 格式化参数列表。
     */
    template<class... Args> inline void Panicf(const std::format_string<Args...> & fmt,
        std::source_location source,Args&&...args){
        std::string message = std::format(fmt,std::forward<Args>(args)...);
        detail::internal_panic(message,source);
    }


    /**
     * @brief Format a single value with `"{}"` and trigger panic with captured call-site location. / 将单个参数按 `"{}"` 格式化并附带调用点位置触发 panic。
     * @tparam Arg Formattable argument type. / 可格式化参数类型。
     * @param arg Value or message to report. / 待报告的消息或值。
     * @param source Call-site source location (defaults to `std::source_location::current()`). / 调用点源码位置。
     */
    template<class Arg> inline void Panic(Arg && arg,
        // 为了保证顶层只有两个栈空间从而能简化顶层stack
        std::source_location source = std::source_location::current()){
        std::string message = std::format("{}",std::forward<Arg>(arg));
        detail::internal_panic(message,source);
    }

    /**
     * @brief Compile-time format string bundled with its automatically captured `std::source_location` (alib6 `core:debug` backport). / 带源码位置自动捕获的编译期格式化字符串封装（alib6 `core:debug` 回移）。
     * @details Allows ordinary function calls to capture the caller's file and line without macros. / 允许在普通函数调用中无需宏即可捕获调用点的文件名与行号。
     * @tparam Args Format argument types validated against `fmt`. / 格式参数类型包。
     * @par Original Comment (alib6):
     * 带源码位置捕获的格式化字符串封装（允许在函数调用时无宏捕获 source_location）
     * @note alib5 既有 `panic` / `panicf` / `vpanicf` **宏** 与之同名：函数形态的同名
     * 符号会被宏文本展开破坏，因此这里只回移 PanicFormat 载体本身（供 Error /
     * ErrorWrapper 的格式化上报使用），不新增同名函数。冲突点见回移报告。
     */
    template<class... Args>
    struct PanicFormat {
        /// @brief Compile-time validated format string. / 编译期校验的格式化字符串。
        std::format_string<Args...> fmt;
        /// @brief Automatically captured call-site source location. / 自动捕获的调用点源码位置。
        std::source_location loc;

        /**
         * @brief Consteval constructor capturing @p loc at the call site. / 编译期构造函数，在调用点捕获源码位置 @p loc。
         * @tparam Str String literal / string type convertible to `std::format_string<Args...>`. / 可构造 `std::format_string<Args...>` 的字符串类型。
         * @param str Format string literal. / 格式字符串字面量。
         * @param loc Automatically captured source location. / 自动捕获的源码位置。
         */
        template<class Str>
            requires std::constructible_from<std::format_string<Args...>, const Str&>
        consteval PanicFormat(const Str& str, std::source_location loc = std::source_location::current()) noexcept
            : fmt(str), loc(loc) {}
    };
};

#ifndef ADEBUG_DISABLE_TOOLKIT_MACROS
#define panic(ARG) alib5::Panic(ARG,std::source_location::current())
#define panicf(STR,...) alib5::Panicf(STR,std::source_location::current() __VA_OPT__(,) __VA_ARGS__)
#define vpanicf(STR,...) alib5::VPanicf(STR,std::source_location::current() __VA_OPT__(,) __VA_ARGS__)

#ifndef ADEBUG_DISABLE_PASS_CONDITION_STRING
#define vpanicf_if(COND,STR,...) do {if(COND){std::string vfmt = (STR);vfmt += alib_g3_internal_vpanic_if_fmt;vpanicf(vfmt __VA_OPT__(,) __VA_ARGS__,#COND);}} while(0)
#define panic_if(COND,ARG) do {if(COND){panicf(alib_g3_internal_panic_if_fmt,ARG,#COND);}} while(0)
#define panicf_if(COND,STR,...) do {if(COND){panicf(STR "\nCondition: {}" __VA_OPT__(,) __VA_ARGS__,#COND);}} while(0)
#else
#define vpanicf_if(COND,STR,...) do {if(COND){vpanicf(STR __VA_OPT__(,) __VA_ARGS__);}} while(0)
#define panic_if(COND,ARG) do {if(COND){panic(ARG);}} while(0)
#define panicf_if(COND,STR,...) do {if(COND){panicf(STR __VA_OPT__(,) __VA_ARGS__);}} while(0)
#endif

#ifdef NDEBUG
/// Note that the expression you input must have no side-effects!
#define panic_debug(will_be_removed_in_release_mode_cond,ARG)
#define panicf_debug(will_be_removed_in_release_mode_cond,STR,...)
#define vpanicf_debug(will_be_removed_in_release_mode_cond,STR,...)
#else
/// Note that the expression you input must have no side-effects!
#define panic_debug(will_be_removed_in_release_mode_cond,ARG) panic_if(will_be_removed_in_release_mode_cond,ARG)
#define panicf_debug(will_be_removed_in_release_mode_cond,STR,...) panicf_if(will_be_removed_in_release_mode_cond,STR __VA_OPT__(,) __VA_ARGS__)
#define vpanicf_debug(will_be_removed_in_release_mode_cond,STR,...) vpanicf_if(will_be_removed_in_release_mode_cond,STR __VA_OPT__(,) __VA_ARGS__)
#endif
#endif

#endif