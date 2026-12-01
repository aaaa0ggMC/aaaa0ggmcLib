/**
 * @file config.h
 * @author aaaa0ggmc (lovelinux@yslwd.eu.org)
 * @brief Base configuration and feature-detection macros for alib6 / 基础配置、异常处理策略与第三方扩展宏探测
 * @version 6.0
 * @date 2026-08-26
 * 
 * @copyright Copyright (c) 2026
 * 
 */
#pragma once
#include <version>

/// @brief Default fallback message when std::format fails / 格式化失败时的默认回退提示文本
#ifndef ALIB6_STR_FAILED_TO_FORMAT
#define ALIB6_STR_FAILED_TO_FORMAT "Failed to format target "
#endif

/// @brief Legacy typo compatibility alias for ALIB6_STR_FAILED_TO_FORMAT / 历史拼写兼容别名
#ifndef ALIB6_STR_FAILE_TO_FORMAT
#define ALIB6_STR_FAILE_TO_FORMAT ALIB6_STR_FAILED_TO_FORMAT
#endif

/// @brief Global exception-support switch (define ALIB6_NO_EXCEPTIONS to disable) / 异常机制支持全局开关（定义 ALIB6_NO_EXCEPTIONS 可显式禁用）
#if !defined(ALIB6_NO_EXCEPTIONS) && (defined(ALIB6_USE_EXCEPTIONS) || defined(__cpp_exceptions))
#define ALIB6_FLAG_USE_EXCEPTIONS
#endif

/**
 * @brief ErrorWrapper default dispatch policy / ErrorWrapper 默认错误分发策略
 * - Default: uses exceptions when enabled; degrades to panic otherwise / 开启异常时默认抛异常，无异常环境自动降级为 Panic
 * - Override: define ALIB6_ERROR_USE_PANIC or ALIB6_ERROR_IGNORE to force behavior / 可通过 ALIB6_ERROR_USE_PANIC 或 ALIB6_ERROR_IGNORE 显式覆盖
 */
#if defined(ALIB6_ERROR_USE_PANIC)
#define ALIB6_FLAG_ERROR_PANIC
#elif defined(ALIB6_ERROR_IGNORE)
#define ALIB6_FLAG_ERROR_IGNORE
#elif defined(ALIB6_FLAG_USE_EXCEPTIONS)
#define ALIB6_FLAG_ERROR_EXCEPTION
#else
#define ALIB6_FLAG_ERROR_PANIC
#endif

/// @brief Disable compile-time strict fixed-width type assertions (enabled by default) / 禁用严格定长类型位宽静态断言（默认开启）
#ifdef ALIB6_NO_STRICT_TYPE_CHECK
#define ALIB6_FLAG_NO_STRICT_TYPE_CHECK
#endif

/// @brief Disable std::stacktrace capture in panic diagnostics / 禁用 Panic 诊断中的 Stacktrace 调用栈回溯
#ifdef ALIB6_NO_STACKTRACE
#define ALIB6_FLAG_NO_STACKTRACE
#endif

/// @brief Suppress stderr output on panic / 禁用 Panic 时的 stderr 调试输出
#ifdef ALIB6_NO_DEBUG_OUTPUT
#define ALIB6_FLAG_NO_DEBUG_OUTPUT
#endif

/// @brief Path substring used to filter C++ standard library frames from stacktraces / 堆栈回溯中过滤 C++ 标准库内部帧的路径关键字
#ifndef ALIB6_TRACE_SKIP_PROMPT
#define ALIB6_TRACE_SKIP_PROMPT "include/c++"
#endif

/// @brief Opt-in GLM math library integration detection / GLM 数学库扩展探测开关
#ifndef ALIB6_DISABLE_GLM_EXTENSIONS
#if defined(GLM_ENABLE_EXPERIMENTAL) || defined(GLM_VERSION) || __has_include(<glm/glm.hpp>)
#define ALIB6_FLAG_ENABLE_GLM
#define ALIB6_HAS_GLM 1
#endif
#endif

/// @brief RapidJSON extension availability detection / RapidJSON 扩展可用性探测
#ifndef ALIB6_DISABLE_RAPIDJSON_EXTENSIONS
#if defined(RAPIDJSON_HAS_STDSTRING) || defined(RAPIDJSON_VERSION_STRING) || __has_include(<rapidjson/document.h>)
#define ALIB6_FLAG_ENABLE_RAPIDJSON
#define ALIB6_HAS_RAPIDJSON 1
#endif
#endif

/// @brief toml++ extension availability detection / TOML++ 扩展可用性探测
#ifndef ALIB6_DISABLE_TOMLPLUSPLUS_EXTENSIONS
#if defined(TOML_ENABLE_UNRELEASED_FEATURES) || defined(TOML_VERSION_MAJOR) || __has_include(<toml++/toml.hpp>)
#define ALIB6_FLAG_ENABLE_TOMLPLUSPLUS
#define ALIB6_HAS_TOMLPLUSPLUS 1
#endif
#endif
