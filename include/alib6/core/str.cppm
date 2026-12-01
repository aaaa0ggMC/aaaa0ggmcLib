/**
 * @file str.cppm
 * @author aaaa0ggmc (lovelinux@yslwd.eu.org)
 * @brief String trimming, splitting, C-style escape/unescape, interning StringPool, and PMR conversions / 字符串处理、转义、字符串池与 PMR 类型转换 (alib6.core:str)
 * @version 6.0
 * @date 2026-08-26
 * 
 * @copyright Copyright (c) 2026
 * 
 */
module;
#include <alib6/config.h>
#include <charconv>

export module alib6.core:str;
import std;
import :types;
import :memory;
import :concepts;
import :error;
import :bstd;

namespace pmr = std::pmr;

export namespace alib6::str {

    /**
     * @brief 去除两端空白字符 (返回原 string_view 切片，零分配)
     */
    [[nodiscard]] constexpr std::string_view trim(std::string_view input) noexcept {
        constexpr std::string_view blanks = "\f\v\r\t\n ";
        auto head = input.find_first_not_of(blanks);
        if (head == std::string_view::npos) return "";
        auto tail = input.find_last_not_of(blanks);
        return input.substr(head, tail - head + 1);
    }

    /**
     * @brief 去除左端空白字符
     */
    [[nodiscard]] constexpr std::string_view trim_left(std::string_view input) noexcept {
        constexpr std::string_view blanks = "\f\v\r\t\n ";
        auto head = input.find_first_not_of(blanks);
        if (head == std::string_view::npos) return "";
        return input.substr(head);
    }

    /**
     * @brief 去除右端空白字符
     */
    [[nodiscard]] constexpr std::string_view trim_right(std::string_view input) noexcept {
        constexpr std::string_view blanks = "\f\v\r\t\n ";
        auto tail = input.find_last_not_of(blanks);
        if (tail == std::string_view::npos) return "";
        return input.substr(0, tail + 1);
    }

    /**
     * @brief Split a string by a multi-character delimiter (zero-copy views) / 按字符串分隔符分割字符串（返回零拷贝视图数组）
     * @param source Input string view / 待分割源串
     * @param sep Delimiter string (if empty, returns `{source}`) / 分隔符（为空时返回原串切片）
     * @param mem PMR memory resource for the returned vector / 结果向量的 PMR 内存资源
     * @return pmr::vector<std::string_view> Slices referencing `source` / 指向 `source` 的切片向量
     * @note Returned `std::string_view` slices borrow `source`; caller must ensure `source` outlives the returned vector / 返回切片借用 `source` 生命周期
     */
    [[nodiscard]] pmr::vector<std::string_view> split(
        std::string_view source,
        std::string_view sep,
        memory_resource* mem = get_default_resource()
    );

    /**
     * @brief Split a string by a single character delimiter / 按单字符分隔符分割字符串
     * @param source Input string view / 待分割源串
     * @param sep Delimiter character / 分隔字符
     * @param mem PMR memory resource for the returned vector / 结果向量的 PMR 内存资源
     * @return pmr::vector<std::string_view> Slices referencing `source` / 指向 `source` 的切片向量
     */
    [[nodiscard]] pmr::vector<std::string_view> split(
        std::string_view source,
        char sep,
        memory_resource* mem = get_default_resource()
    );

    /**
     * @brief Convert ASCII characters in input to uppercase / 将输入字符串转为 ASCII 大写
     * @param input Source string / 源字符串
     * @param mem PMR memory resource for output string / 输出字符串 PMR 内存资源
     */
    [[nodiscard]] pmr::string to_upper(std::string_view input, memory_resource* mem = get_default_resource());

    /**
     * @brief Convert ASCII characters in input to lowercase / 将输入字符串转为 ASCII 小写
     * @param input Source string / 源字符串
     * @param mem PMR memory resource for output string / 输出字符串 PMR 内存资源
     */
    [[nodiscard]] pmr::string to_lower(std::string_view input, memory_resource* mem = get_default_resource());

    /**
     * @brief Unescape C-style escape sequences (`\n`, `\xHH`, `\uXXXX`, `\UXXXXXXXX`, octal) / 解析 C 风格转义序列
     * @param in Escaped input string / 含转义序列的输入串
     * @param mem PMR memory resource for decoded string / 输出字符串 PMR 内存资源
     * @note Returns an owned `pmr::string` (no `thread_local` buffer aliasing) / 返回独立 `pmr::string`，无 `thread_local` 覆盖风险
     */
    [[nodiscard]] pmr::string unescape(std::string_view in, memory_resource* mem = get_default_resource());

    /**
     * @brief Escape control characters and optionally non-ASCII UTF-8 bytes (`\uXXXX`/`\UXXXXXXXX`) / 转义控制字符及可选非 ASCII 字符
     * @param in Raw input string / 原始输入串
     * @param ensure_ascii Escape non-ASCII UTF-8 code points when true / 为 true 时将非 ASCII 码点转义为 `\uXXXX` 或 `\UXXXXXXXX`
     * @param mem PMR memory resource for escaped string / 输出字符串 PMR 内存资源
     * @note Uses C-style escapes (`\a`, `\v`, `\e`, `\xNN`); JSON serialization uses RFC 8259 escaping instead / 采用 C 风格转义，区别于 JSON 的 RFC 8259 转义
     */
    [[nodiscard]] pmr::string escape(std::string_view in, bool ensure_ascii = false, memory_resource* mem = get_default_resource());

    /**
     * @brief PMR-backed transparent string interning pool / 基于 PMR 的透明哈希字符串常量池
     * @tparam StringType Stored owning string type (default `pmr::string`) / 内部存储字符串类型
     * @note Returned `std::string_view` remains valid until the pool is destroyed or cleared (node-based unordered_set pointer stability) / 返回视图在池生命周期内有效（基于 unordered_set 节点地址稳定性）
     */
    template<Cast<std::string_view> StringType = pmr::string>
    struct StringPool {
        pmr::unordered_set<
            StringType,
            TransparentStringHash,
            TransparentStringEqual
        > pool;

        explicit StringPool(memory_resource* mem = get_default_resource())
            : pool(mem) {}

        [[nodiscard]] std::string_view get(std::string_view input) {
            auto it = pool.find(input);
            if (it != pool.end()) {
                return *it;
            }
            if constexpr (std::uses_allocator_v<StringType, pmr::polymorphic_allocator<char>>) {
                return *pool.emplace(StringType(input, pool.get_allocator())).first;
            } else {
                return *pool.emplace(StringType(input)).first;
            }
        }
    };

} // namespace alib6::str

export namespace alib6::ext {

    /**
     * @brief 将数据安全转换为 PMR 字符串
     */
    template<class T>
    [[nodiscard]] inline pmr::string to_string(const T& v, memory_resource* mem = get_default_resource()) {
        using DecayT = std::decay_t<T>;
        if constexpr (Cast<T, std::string_view>) {
            return pmr::string(std::string_view(v), mem);
        } else if constexpr (std::same_as<DecayT, bool>) {
            return pmr::string(v ? "true" : "false", mem);
        } else if constexpr (std::same_as<DecayT, char>) {
            return pmr::string(1, v, mem);
        } else if constexpr (std::integral<DecayT>) {
            char cbuf[64];
            auto res = std::to_chars(cbuf, cbuf + sizeof(cbuf), v);
            if (res.ec != std::errc{}) return pmr::string(mem);
            return pmr::string(cbuf, static_cast<usize>(res.ptr - cbuf), mem);
        } else if constexpr (std::floating_point<DecayT>) {
            char cbuf[64];
            auto res = std::to_chars(cbuf, cbuf + sizeof(cbuf), v);
            if (res.ec != std::errc{}) return pmr::string(mem);
            return pmr::string(cbuf, static_cast<usize>(res.ptr - cbuf), mem);
        } else {
            pmr::string str(mem);
#ifdef ALIB6_FLAG_USE_EXCEPTIONS
            try {
                std::format_to(std::back_inserter(str), "{}", v);
            } catch (...) {
                str = ALIB6_STR_FAILED_TO_FORMAT;
            }
#else
            std::format_to(std::back_inserter(str), "{}", v);
#endif
            return str;
        }
    }

    /**
     * @brief 将字符串转换为基础算术类型或布尔值 (支持 ErrorWrapper 报警)
     */
    template<class T>
    inline auto to_T(
        std::string_view v,
        std::from_chars_result* iresult = nullptr,
        ErrorWrapper err = {}
    ) {
        if constexpr (std::is_same_v<T, bool>) {
            if (v == "true" || v == "1" || v == "TRUE" || v == "True") {
                if (iresult) *iresult = {v.data() + v.size(), std::errc{}};
                return true;
            }
            if (v == "false" || v == "0" || v == "FALSE" || v == "False") {
                if (iresult) *iresult = {v.data() + v.size(), std::errc{}};
                return false;
            }
            if (iresult) {
                *iresult = {v.data(), std::errc::invalid_argument};
            } else {
                err.report("Invalid boolean literal: '{}'", v);
            }
            return false;
        } else if constexpr (std::is_arithmetic_v<T>) {
            T val = T();
            auto result = std::from_chars(v.data(), v.data() + v.size(), val);
            if (iresult) {
                *iresult = result;
            } else if (result.ec != std::errc() || result.ptr != v.data() + v.size()) {
                err.report("Failed to parse number from '{}'", v);
            }
            return val;
        } else if constexpr (Cast<std::string_view, T>) {
            return T(v);
        } else {
            static_assert(std::is_arithmetic_v<T>, "Unsupported type for to_T conversion");
        }
    }

} // namespace alib6::ext
