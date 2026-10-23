/**
 * @file data_flat.h
 * @brief Flat 扁平化文本数据策略 / Flat (console/log friendly) data policy for ALib5
 *
 * @details
 * English: This file provides the `Flat` policy for the ALib5 data kernel. It flattens an
 * `AData` tree into a single line of `a.b=1,c=2` text, suitable for console and log output.
 * Nested objects are flattened with the path separator (`window.x=1`) and arrays use index
 * paths (`points[0]=1`).
 *
 * Chinese: 本文件提供了 ALib5 数据内核的 `Flat` 扁平化文本策略。
 * 将 AData 树展平为 `a.b=1,c=2` 形式的单行文本，适用于控制台与日志输出。
 * 嵌套对象使用路径分隔符展平（如 `window.x=1`），数组使用下标路径（如 `points[0]=1`）。
 *
 * @warning 该格式为**有损 (lossy)** 格式。解析 (parse) 时无法还原原始值的类型信息:
 * 例如字符串 `"123"` 与整数 `123` 无法区分, 空对象/空数组与 null 也无法区分。
 * 转储端会尽可能对"看起来像标量"的字符串加引号以降低歧义, 但该格式仍仅应用于
 * 展示/调试, 或明确可接受类型推断损失的场景。需要无损往返时请使用 JSON 或 TOML。
 */

#ifndef ALIB5_ADATA_PL_FLAT
#define ALIB5_ADATA_PL_FLAT

#include <alib5/data/kernel.h>
#include <string_view>

namespace alib5::data {

    /**
     * @brief Configuration for the Flat parsing and dumping policy.
     */
    struct ALIB5_API FlatConfig {
        /// 键值分隔符
        std::string_view key_value_sep{"="};
        /// 展平路径分隔符
        std::string_view path_sep{"."};
        /// 条目分隔符
        std::string_view item_sep{","};
        /// 数组下标包围符 (array_bracket 为 true 时生效)
        std::string_view array_open{"["};
        std::string_view array_close{"]"};
        /// 数组下标使用方括号 (a[0]) 而非点号 (a.0)
        bool array_bracket{true};
        /// null 值的显示文本
        std::string_view null_text{"null"};
        /// 对象键是否排序输出 (保证输出可复现)
        bool sort_keys{true};
        /// 字符串是否始终加引号
        bool always_quote_string{false};
        /// 字符串在包含分隔符/空白/易混淆内容时自动加引号
        bool quote_when_needed{true};
        /// 浮点输出精度, <0 表示使用默认转换
        int float_precision{-1};
    };

    /**
     * @brief 扁平化文本数据策略类 (符合 IsDataPolicy 概念)
     *
     * 典型用法:
     * @code
     * struct Window { int x; int y; };
     * auto text = to_adata(window).str<data::Flat>();  // "x=1,y=2"
     * @endcode
     *
     * @warning 该格式为**有损 (lossy)** 格式, 详见类型说明。
     */
    struct ALIB5_API Flat {
        using __dump_fn = void(std::string_view, void*);

        FlatConfig cfg; ///< Configuration setting for the policy.

        /**
         * @brief Default constructor.
         * @param c Initial configuration settings.
         */
        explicit Flat(const FlatConfig& c = FlatConfig()) : cfg(c) {}

        /**
         * @brief 将 Flat 文本解析为 AData 树 (实现位于 modules/alib5/data/flat.cpp)
         * @note 有损解析, 详见类型说明
         * @param data The Flat text format data.
         * @param root The root `AData` node to write parsed values into.
         * @return bool True if parsing succeeded, false if an error occurred.
         */
        bool ALIB5_API parse(std::string_view data, dadata_t& root);

        /**
         * @brief 内部转储流驱动函数 (实现位于 modules/alib5/data/flat.cpp)
         */
        void ALIB5_API __internal_dump(__dump_fn fn, void* p, const dadata_t& root) const;

        /**
         * @brief 将 AData 转储为 Flat 文本并追加至目标容器
         *
         * @tparam T The target string-like type (e.g., std::string, std::pmr::string).
         * @param target The container to which the flattened text will be appended.
         * @param root The source `AData` root node.
         */
        template<class T>
        auto dump(T& target, const dadata_t& root) const {
            auto fn = [](std::string_view sv, void* ag) {
                auto& out = *static_cast<T*>(ag);
                if constexpr (requires { out.append(sv); }) {
                    out.append(sv);
                } else if constexpr (requires { out += sv; }) {
                    out += sv;
                } else if constexpr (requires { out << sv; }) {
                    out << sv;
                } else {
                    std::format_to(std::back_inserter(out), "{}", sv);
                }
            };
            __internal_dump(fn, &target, root);
        }
    };

} // namespace alib5::data

#endif
