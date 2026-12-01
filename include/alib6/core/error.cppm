/**
 * @file error.cppm
 * @author aaaa0ggmc (lovelinux@yslwd.eu.org)
 * @brief Zero-overhead error propagation and diagnostic collector (Error, ErrorWrapper) / 错误处理与零开销错误传递 (alib6.core:error)
 * @version 6.0
 * @date 2026-08-26
 * 
 * @copyright Copyright (c) 2026
 * 
 */
module;
#include <alib6/config.h>

export module alib6.core:error;
import std;
import :memory;
import :types;
import :concepts;
import :debug;

namespace pmr = std::pmr;

export namespace alib6{
    
    /// @brief Error code paired with caller source location / 附带源码位置的错误码包装
    struct CodeWithLocation {
        i64 code;
        std::source_location location;

        CodeWithLocation(i64 c = 0, std::source_location loc = std::source_location::current()) noexcept
            : code(c), location(loc) {}

        template<class Target>
        void write_to_log(Target& target) const {
            std::format_to(std::back_inserter(target), "[Code {} at {}:{}]", code, location.file_name(), location.line());
        }
    };

    /**
     * @brief Single diagnostic error entry stored inside Error (PMR-aware) / 单条错误记录载体（支持 PMR 分配器传播）
     */
    struct ErrorRecord {
        using allocator_type = pmr::polymorphic_allocator<std::byte>;

        /// @brief Diagnostic message / 错误信息
        pmr::string message;
        /// @brief Numeric error code / 错误代码
        i64 code;
        /// @brief Source location where the error was reported / 报错源码位置
        std::source_location location;

        ErrorRecord(pmr::string&& msg, i64 c, std::source_location loc = std::source_location::current())
            : message(std::move(msg))
            , code(c)
            , location(loc) {}

        ErrorRecord(pmr::string&& msg, i64 c, std::source_location loc, const allocator_type& alloc)
            : message(std::move(msg), alloc)
            , code(c)
            , location(loc) {}

        ErrorRecord(const pmr::string& msg, i64 c, std::source_location loc, const allocator_type& alloc)
            : message(msg, alloc)
            , code(c)
            , location(loc) {}

        ErrorRecord(const ErrorRecord& other, const allocator_type& alloc)
            : message(other.message, alloc)
            , code(other.code)
            , location(other.location) {}

        ErrorRecord(ErrorRecord&& other, const allocator_type& alloc)
            : message(std::move(other.message), alloc)
            , code(other.code)
            , location(other.location) {}

        ErrorRecord(const ErrorRecord&) = default;
        ErrorRecord(ErrorRecord&&) = default;
        ErrorRecord& operator=(const ErrorRecord&) = default;
        ErrorRecord& operator=(ErrorRecord&&) = default;

        template<class Target>
        void write_to_log(Target& target) const {
            std::format_to(std::back_inserter(target), "[Error code={}] {} at {}:{}", code, message, location.file_name(), location.line());
        }
    };

    /**
     * @brief Reusable PMR error-record collector / 可复用错误收集容器 (PMR)
     * @note `messages` never shrinks on `clear()`; `cursor` tracks the active count so repeated error reporting reuses existing `pmr::string` buffers without reallocation / `clear()` 仅重置游标 `cursor` 而保留 `messages` 容量，实现零重复分配复用
     */
    struct Error {
    public:
        using CodeWithLocation = alib6::CodeWithLocation;

        // This vector never shrinks
        // If it shrinks, pmr::string elements would deallocate and reallocate repeatedly
        pmr::vector<
            ErrorRecord
        > messages;
        usize cursor { 0 };

        Error(memory_resource* mem = get_default_resource())
            : messages(mem) {}

        Error(const Error& other, memory_resource* mem = get_default_resource())
            : messages(other.messages, mem), cursor(other.cursor) {}

        Error(Error&& other) noexcept = default;
        Error(Error&& other, memory_resource* mem)
            : messages(std::move(other.messages), mem), cursor(other.cursor) {
            other.cursor = 0;
        }

        Error& operator=(const Error& other) = default;
        Error& operator=(Error&& other) = default;

        [[nodiscard]] auto get_allocator() const noexcept { return messages.get_allocator().resource(); }

        /// 清除目前的错误信息
        void clear() noexcept { cursor = 0; }
        
        /// 增加新的错误信息
        void report(pmr::string&& str, CodeWithLocation cc = CodeWithLocation()) {
            if (messages.size() > cursor) {
                messages[cursor].message = std::move(str);
                messages[cursor].code = cc.code;
                messages[cursor].location = cc.location;
            } else {
                messages.emplace_back(
                    std::move(str),
                    cc.code,
                    cc.location
                );
            }
            ++cursor;
        }
        
        template<Cast<std::string_view> T>
        void report(T value, CodeWithLocation cc = CodeWithLocation()) {
            report(
                pmr::string(
                    std::string_view(value),
                    get_allocator()
                ),
                cc
            );
        }

        template<class... Args> void report(
            CodeWithLocation cc,
            const std::format_string<Args...>& fmt, 
            Args&&... args
        ) {
            pmr::string str(get_allocator());

#ifdef ALIB6_FLAG_USE_EXCEPTIONS
            try {
                std::format_to(std::back_inserter(str), fmt, std::forward<Args>(args)...);
            } catch (...) {
                str = ALIB6_STR_FAILED_TO_FORMAT "error report.";
            }
#else
            std::format_to(std::back_inserter(str), fmt, std::forward<Args>(args)...);
#endif

            report(std::move(str), cc);
        }

        template<class... Args> void report(
            PanicFormat<std::type_identity_t<Args>...> fmt, 
            Args&&... args
        ) {
            report(CodeWithLocation(0, fmt.loc), fmt.fmt, std::forward<Args>(args)...);
        }

        /// 是否有错误信息
        [[nodiscard]] bool has_error() const noexcept { return cursor > 0; }
        [[nodiscard]] explicit operator bool() const noexcept { return has_error(); }
        [[nodiscard]] usize size() const noexcept { return cursor; }
        [[nodiscard]] usize capacity() const noexcept { return messages.capacity(); }

        [[nodiscard]] const ErrorRecord& operator[](usize idx) const { return messages[idx]; }
        [[nodiscard]] ErrorRecord& operator[](usize idx) { return messages[idx]; }

        // Iterate
        auto begin() const noexcept { return messages.begin(); }
        auto end() const noexcept { return messages.begin() + cursor; }
        auto cbegin() const noexcept { return begin(); }
        auto cend() const noexcept { return end(); }
    };


    /**
     * @brief Lightweight non-owning error sink / 轻量级非拥有型错误分发包装器
     *
     * When constructed from an `Error&`, `report(...)` appends records to that collector
     * using its PMR allocator. When default-constructed (`err == nullptr`), `report(...)`
     * dispatches according to `ALIB6_FLAG_ERROR_*` (throws `std::runtime_error`, calls
     * `vpanicf`, or compiles away as a no-op when `ALIB6_ERROR_IGNORE` is active).
     *
     * @note Construction from rvalue or const `Error` is deleted to prevent dangling sinks / 禁止从右值或 const Error 构造以防悬垂
     */
    struct ErrorWrapper {
    private:
        Error* err;

        constexpr static bool need_invoke_error() noexcept {
#if defined(ALIB6_FLAG_ERROR_EXCEPTION) || defined(ALIB6_FLAG_ERROR_PANIC)
            return true;
#else
            return false;
#endif
        }

        inline void invoke_error(std::string_view str, CodeWithLocation cc) {
#if defined(ALIB6_FLAG_ERROR_EXCEPTION)
            throw std::runtime_error(std::format(
                "{} [Code {} at {}:{}]",
                str, cc.code, cc.location.file_name(), cc.location.line()
            ));
#elif defined(ALIB6_FLAG_ERROR_PANIC)
            vpanicf(
                "{}\nCode: {}", cc.location,
                str, cc.code
            );
#else
            static_cast<void>(str);
            static_cast<void>(cc);
#endif
        }

        template<class T>
        void report_impl(T&& str, CodeWithLocation cc = CodeWithLocation()) {
            if (err) {
                err->report(std::forward<T>(str), cc);
            } else {
                invoke_error(str, cc);
            }
        }

    public:
        ErrorWrapper() noexcept : err{ nullptr } {}
        ErrorWrapper(Error& ctx) noexcept : err{ &ctx } {}
        ErrorWrapper(Error&& ctx) = delete;
        ErrorWrapper(const Error& ctx) = delete;

        /// 支持右值 pmr::string 零拷贝移动
        inline void report(pmr::string&& str, CodeWithLocation cc = CodeWithLocation()) {
            report_impl(std::move(str), cc);
        }
        
        template<Cast<std::string_view> T>
        void report(T value, CodeWithLocation cc = CodeWithLocation()) {
            report_impl(std::string_view(value), cc);
        }

        template<class... Args> void report(
            CodeWithLocation cc,
            const std::format_string<Args...>& fmt, 
            Args&&... args
        ) {
            if (err || need_invoke_error()) {
                pmr::string str(err ? err->get_allocator() : get_default_resource());

#ifdef ALIB6_FLAG_USE_EXCEPTIONS
                try {
                    std::format_to(std::back_inserter(str), fmt, std::forward<Args>(args)...);
                } catch (...) {
                    str = ALIB6_STR_FAILED_TO_FORMAT "error report.";
                }
#else
                std::format_to(std::back_inserter(str), fmt, std::forward<Args>(args)...);
#endif

                report_impl(std::move(str), cc);
            }
        }

        [[nodiscard]] explicit operator bool() const noexcept {
            return err || need_invoke_error();
        }

        template<class... Args> void report(
            PanicFormat<std::type_identity_t<Args>...> fmt, 
            Args&&... args
        ) {
            report(CodeWithLocation(0, fmt.loc), fmt.fmt, std::forward<Args>(args)...);
        }

    };

}
