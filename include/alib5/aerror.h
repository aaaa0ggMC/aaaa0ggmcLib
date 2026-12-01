/**
 * @file aerror.h
 * @brief 错误处理与传递：CodeWithLocation / ErrorRecord / Error / ErrorWrapper (ALib5)
 *
 * @details
 * 从 alib6 `alib6.core:error` 回移：去掉 module/import 语法、`alib6::` → `alib5::`、
 * `Cast<T>` → `std::convertible_to`，宏名前缀 `ALIB6_` → `ALIB5_`。
 * API 形状与行为以 alib6 为准：
 *  - `Error` 是不收缩的错误累积容器（复用已消费的槽位，避免 pmr::string 反复分配）。
 *  - `ErrorWrapper` 是零开销注入点：有宿主 `Error` 就累积，没有宿主时按策略
 *    （异常 / panic / 忽略）处理，无需报警时常量折叠到 0 额外开销。
 *
 * @version 5.5
 * @date 2026-10-26
 * @copyright Copyright(c) 2026 aaaa0ggmc
 */
#ifndef ALIB5_AERROR
#define ALIB5_AERROR

#include <alib5/adebug.h>
#include <alib5/autil.h>

#include <concepts>
#include <cstdint>
#include <format>
#include <memory_resource>
#include <source_location>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

namespace alib5 {

    /// std::format 格式化失败时的兜底文案（对齐 alib6 `ALIB6_STR_FAILED_TO_FORMAT`）。
#ifndef ALIB5_STR_FAILED_TO_FORMAT
#define ALIB5_STR_FAILED_TO_FORMAT "Failed to format target "
#endif

    /// 兼容历史拼写。
#ifndef ALIB5_STR_FAILE_TO_FORMAT
#define ALIB5_STR_FAILE_TO_FORMAT ALIB5_STR_FAILED_TO_FORMAT
#endif

    /// 异常机制总开关（与 adebug.h 的 ALIB5_PANIC_USE_EXCEPTION 保持一致的判据）。
#if defined(ALIB5_USE_EXCEPTIONS) || defined(__cpp_exceptions)
#define ALIB5_FLAG_USE_EXCEPTIONS
#endif

    /**
     * @brief ErrorWrapper 默认行为策略。
     *
     * - 默认：开启异常支持时统一走异常；无异常环境自动降级为 Panic。
     * - 可通过 `ALIB5_ERROR_USE_PANIC` / `ALIB5_ERROR_IGNORE` 强制覆盖。
     */
#if defined(ALIB5_ERROR_USE_PANIC)
    #define ALIB5_FLAG_ERROR_PANIC
#elif defined(ALIB5_ERROR_IGNORE)
    #define ALIB5_FLAG_ERROR_IGNORE
#elif defined(ALIB5_FLAG_USE_EXCEPTIONS)
    #define ALIB5_FLAG_ERROR_EXCEPTION
#else
    #define ALIB5_FLAG_ERROR_PANIC
#endif

    /**
     * @brief 附带源码位置的错误码包装。
     * @par Original Comment (alib6):
     * 附带源码位置的错误码包装
     */
    struct CodeWithLocation {
        /// @brief 错误码 / error code
        int64_t code;
        /// @brief 上报点的源码位置 / source location of the report site
        std::source_location location;

        CodeWithLocation(int64_t c = 0, std::source_location loc = std::source_location::current()) noexcept
            : code(c), location(loc) {}

        /// @brief 把错误码写入任意可追加目标 / write the code into any appendable target
        template<class Target>
        void write_to_log(Target& target) const {
            std::format_to(std::back_inserter(target), "[Code {} at {}:{}]", code, location.file_name(), location.line());
        }
    };

    /**
     * @brief 单条错误记录。
     * @par Original Comment (alib6):
     * 单条错误记录
     */
    struct ErrorRecord {
        using allocator_type = std::pmr::polymorphic_allocator<std::byte>;

        /// @brief 错误信息 / error message
        std::pmr::string message;
        /// @brief 错误代码 / error code
        int64_t code;
        /// @brief 源码位置 / source location
        std::source_location location;

        ErrorRecord(std::pmr::string&& msg, int64_t c,
                    std::source_location loc = std::source_location::current())
            : message(std::move(msg)), code(c), location(loc) {}

        ErrorRecord(std::pmr::string&& msg, int64_t c,
                    std::source_location loc, const allocator_type& alloc)
            : message(std::move(msg), alloc), code(c), location(loc) {}

        ErrorRecord(const std::pmr::string& msg, int64_t c,
                    std::source_location loc, const allocator_type& alloc)
            : message(msg, alloc), code(c), location(loc) {}

        ErrorRecord(const ErrorRecord& other, const allocator_type& alloc)
            : message(other.message, alloc), code(other.code), location(other.location) {}

        ErrorRecord(ErrorRecord&& other, const allocator_type& alloc)
            : message(std::move(other.message), alloc), code(other.code), location(other.location) {}

        ErrorRecord(const ErrorRecord&) = default;
        ErrorRecord(ErrorRecord&&) = default;
        ErrorRecord& operator=(const ErrorRecord&) = default;
        ErrorRecord& operator=(ErrorRecord&&) = default;

        /// @brief 把错误记录写入任意可追加目标 / write the record into any appendable target
        template<class Target>
        void write_to_log(Target& target) const {
            std::format_to(
                std::back_inserter(target),
                "[Error code={}] {} at {}:{}",
                code, message, location.file_name(), location.line()
            );
        }
    };

    /**
     * @brief 错误累积容器。
     *
     * @note 这个 vector 只增不减：一旦收缩，pmr::string 会跟着释放，造成"浪费"。
     * @par Original Comment (alib6):
     * This vector never shrinks
     * If it shrinks, mstd::string would deallocate, which leads memory "wasted"
     */
    struct Error {
    public:
        using CodeWithLocation = alib5::CodeWithLocation;

        /// @brief 错误记录列表 / recorded errors
        std::pmr::vector<ErrorRecord> messages;
        /// @brief 当前已消费的记录数 / number of records currently visible
        size_t cursor { 0 };

        explicit Error(std::pmr::memory_resource* mem = ALIB5_DEFAULT_MEMORY_RESOURCE)
            : messages(mem) {}

        Error(const Error& other, std::pmr::memory_resource* mem = ALIB5_DEFAULT_MEMORY_RESOURCE)
            : messages(other.messages, mem), cursor(other.cursor) {}

        Error(Error&& other) noexcept = default;
        Error(Error&& other, std::pmr::memory_resource* mem)
            : messages(std::move(other.messages), mem), cursor(other.cursor) {
            other.cursor = 0;
        }

        Error& operator=(const Error&) = default;
        Error& operator=(Error&&) = default;

        /// @brief 获取分配器 / return the backing memory resource
        [[nodiscard]] std::pmr::memory_resource* get_allocator() const noexcept {
            return messages.get_allocator().resource();
        }

        /// @brief 清除目前的错误信息 / drop the currently visible errors
        void clear() noexcept { cursor = 0; }

        /// @brief 增加新的错误信息 / append a new error record
        void report(std::pmr::string&& str, CodeWithLocation cc = CodeWithLocation()) {
            if (messages.size() > cursor) {
                messages[cursor].message = std::move(str);
                messages[cursor].code = cc.code;
                messages[cursor].location = cc.location;
            } else {
                messages.emplace_back(std::move(str), cc.code, cc.location);
            }
            ++cursor;
        }

        /// @brief 增加新的错误信息（字符串视图重载，会拷贝进池） / string_view overload
        template<std::convertible_to<std::string_view> T>
        void report(T value, CodeWithLocation cc = CodeWithLocation()) {
            report(std::pmr::string(std::string_view(value), get_allocator()), cc);
        }

        /// @brief 增加新的错误信息（格式化重载） / formatted overload
        template<class... Args>
        void report(CodeWithLocation cc, const std::format_string<Args...>& fmt, Args&&... args) {
            std::pmr::string str(get_allocator());
            try {
                std::format_to(std::back_inserter(str), fmt, std::forward<Args>(args)...);
            } catch (...) {
                str = ALIB5_STR_FAILED_TO_FORMAT "error report.";
            }
            report(std::move(str), cc);
        }

        /// @brief 便捷重载：整数错误码 + 格式化（AVE 等既有调用约定） / code + format convenience
        /// @note 与 `report(CodeWithLocation, fmt, ...)` 并存：整型实参走本重载（标准转换优先于
        ///       用户定义转换），显式传 `CodeWithLocation` 时仍走上面那个。
        template<class... Args>
        void report(int64_t code, const std::format_string<Args...>& fmt, Args&&... args) {
            report(CodeWithLocation(code), fmt, std::forward<Args>(args)...);
        }

        /// @brief 是否有错误信息 / whether any error is currently visible
        [[nodiscard]] bool has_error() const noexcept { return cursor > 0; }
        /// @brief 显式 bool 转换 / explicit bool conversion
        [[nodiscard]] explicit operator bool() const noexcept { return has_error(); }
        /// @brief 当前可见的错误条数 / number of visible errors
        [[nodiscard]] size_t size() const noexcept { return cursor; }
        /// @brief 已分配的记录容量 / allocated record capacity
        [[nodiscard]] size_t capacity() const noexcept { return messages.capacity(); }

        /// @brief 按下标访问记录 / access a record by index
        [[nodiscard]] const ErrorRecord& operator[](size_t idx) const { return messages[idx]; }
        /// @brief 按下标访问记录 / access a record by index
        [[nodiscard]] ErrorRecord& operator[](size_t idx) { return messages[idx]; }

        /// @brief 迭代当前可见的记录 / iterate the visible records
        auto begin() const noexcept { return messages.begin(); }
        auto end() const noexcept { return messages.begin() + cursor; }
        auto cbegin() const noexcept { return begin(); }
        auto cend() const noexcept { return end(); }
    };

    /**
     * @brief 轻量错误上报包装（零开销注入）。
     *
     * @note 右值与 const 左值 `Error` 一律禁止：错误接收方必须是可写的左值，
     * 否则上报内容会立刻丢失。
     * @par Original Comment (alib6):
     * 轻量错误上报包装：有宿主 Error 则累积，否则 panic（对齐 ALIB6_ERROR_USE_PANIC）。
     */
    struct ErrorWrapper {
    private:
        Error* err;

    public:
        ErrorWrapper() : err { nullptr } {}
        ErrorWrapper(Error& ctx) : err { &ctx } {}
        ErrorWrapper(Error&& ctx) = delete("Rvalue is not allowed!");
        ErrorWrapper(const Error& ctx) = delete("Const lvalue is not allowed!");

        /// @brief 当前策略是否需要主动抛出错误 / whether the policy actively raises errors
        constexpr static bool __need_invoke_error() noexcept {
#if defined(ALIB5_FLAG_ERROR_EXCEPTION)
            return true;
#elif defined(ALIB5_FLAG_ERROR_PANIC)
            return true;
#else
            return false;
#endif
        }

        /// @brief 无宿主时按策略抛出错误 / raise the error when there is no host Error
        inline void __invoke_error(std::string_view str, CodeWithLocation cc) {
#if defined(ALIB5_FLAG_ERROR_EXCEPTION)
            throw std::runtime_error(std::format("{} [Code {} at {}:{}]", str, cc.code, cc.location.file_name(), cc.location.line()));
#elif defined(ALIB5_FLAG_ERROR_PANIC)
            alib5::VPanicf("{}\nCode: {}", cc.location, str, cc.code);
#else
            // 啥也不干
            (void)str;
            (void)cc;
#endif
        }

        /// @brief 增加新的错误信息 / append a new error record
        template<class T>
        void __report(T&& str, CodeWithLocation cc = CodeWithLocation()) {
            if (err) {
                err->report(std::forward<T>(str), cc);
            } else {
                __invoke_error(str, cc);
            }
        }

        /// @brief 支持右值 pmr::string 零拷贝移动 / rvalue pmr::string overload
        inline void report(std::pmr::string&& str, CodeWithLocation cc = CodeWithLocation()) {
            __report(std::move(str), cc);
        }

        /// @brief 字符串视图重载 / string_view overload
        template<std::convertible_to<std::string_view> T>
        void report(T value, CodeWithLocation cc = CodeWithLocation()) {
            __report(std::string_view(value), cc);
        }

        /// @brief 格式化重载 / formatted overload
        template<class... Args>
        void report(CodeWithLocation cc, const std::format_string<Args...>& fmt, Args&&... args) {
            if (err || __need_invoke_error()) {
                std::pmr::string str(err ? err->get_allocator() : ALIB5_DEFAULT_MEMORY_RESOURCE);
                try {
                    std::format_to(std::back_inserter(str), fmt, std::forward<Args>(args)...);
                } catch (...) {
                    str = ALIB5_STR_FAILED_TO_FORMAT "error report.";
                }
                __report(std::move(str), cc);
            }
        }

        /// @brief 便捷重载：整数错误码 + 格式化（AVE 等既有调用约定） / code + format convenience
        /// @note 整型实参因标准转换优先于 `CodeWithLocation` 的用户定义转换而选中本重载。
        template<class... Args>
        void report(int64_t code, const std::format_string<Args...>& fmt, Args&&... args) {
            report(CodeWithLocation(code), fmt, std::forward<Args>(args)...);
        }

        /// @brief 当前包装是否“可上报” / whether reporting is active
        operator bool() noexcept {
            return err || __need_invoke_error();
        }
    };

    //// alib6 形状的 ext::to_T 重载（声明见 autil.h）：解析诊断经 ErrorWrapper 上报。
    namespace ext {
        template<class T>
        auto to_T(std::string_view v, ErrorWrapper err) {
            if constexpr(std::is_same_v<T, bool>) {
                if(v == "true" || v == "1" || v == "TRUE" || v == "True") return true;
                if(v == "false" || v == "0" || v == "FALSE" || v == "False") return false;
                err.report(CodeWithLocation(), "Invalid boolean literal: '{}'", v);
                return false;
            } else if constexpr(std::is_arithmetic_v<T>) {
                T val = T();
                auto result = std::from_chars(v.data(), v.data() + v.size(), val);
                if(result.ec != std::errc() || result.ptr != v.data() + v.size()) {
                    const auto ec = (result.ec != std::errc()) ? result.ec : std::errc::invalid_argument;
                    err.report(CodeWithLocation(), "Failed to parse number from '{}': {}",
                               v, std::make_error_code(ec).message());
                }
                return val;
            } else if constexpr(Cast<std::string_view, T>) {
                return T(v);
            } else {
                static_assert(std::is_arithmetic_v<T>, "Unsupported type for to_T conversion");
            }
        }
    }

} // namespace alib5

#endif // ALIB5_AERROR
