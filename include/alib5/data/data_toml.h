/**
 * @file data_toml.h
 * @author aaaa0ggmc (lovelinux@yslwd.eu.org)
 * @brief TOML Data Policy for ALib5 / ALib5 的 TOML 数据策略
 * @version 5.0
 * @date 2026-10-26
 * 
 * @copyright Copyright (c) 2026
 * 
 * @details
 * English: This file provides both TOML parsing and TOML dumping (serialization) strategies for
 * the ALib5 data kernel (`modules/alib5/data/toml.cpp`). Note that TOML requires the root node
 * to be an `Object` when dumping, and `TNull` entries are skipped because TOML has no null type.
 * 
 * Chinese: 本文件为 ALib5 数据内核提供了 TOML 解析与转储（序列化）策略（实现位于
 * `modules/alib5/data/toml.cpp`）。注意：转储时根节点必须为 `Object`（否则上报 `err_format_error`），
 * 且由于 TOML 规范不支持 null，遇到 `TNull` 字段将被跳过。
 * 
 * @par Historical Note:
 * Earlier versions of this header noted that TOML dump was not yet supported; TOML dump is now
 * implemented via `toml++` in `modules/alib5/data/toml.cpp`.
 */

#ifndef ALIB5_ADATA_PL_TOML
#define ALIB5_ADATA_PL_TOML

#include <alib5/data/kernel.h>

namespace alib5::data {

    /**
     * @brief Configuration for TOML parsing and dumping. / TOML 解析与转储配置。
     */
    struct ALIB5_API TOMLConfig {
        
    };

    /**
     * @brief TOML policy class implementing `IsDataPolicy` for `AData`. / 实现 `IsDataPolicy` 概念的 TOML 数据策略类。
     */
    struct ALIB5_API TOML {
        using __dump_fn = void(std::string_view, void*);

        TOMLConfig cfg; ///< Configuration settings for the policy. / 策略配置项。
        
        /**
         * @brief Default constructor. / 默认构造函数。
         * @param c Initial configuration settings. / 初始配置。
         */
        TOML(const TOMLConfig& c = TOMLConfig()) : cfg(c) {}
        
        /**
         * @brief Parses TOML string data into an `AData` hierarchy. / 将 TOML 文本解析为 `AData` 树。
         * 
         * @param data The TOML string format data. / TOML 格式文本。
         * @param node The root `AData` node to write parsed values into. / 接收解析结果的根节点。
         * @return bool True if parsing succeeded, false if a `toml::parse_error` occurred. / 解析成功返回 true，失败返回 false。
         */
        bool ALIB5_API parse(std::string_view data, dadata_t& node);
        
        /**
         * @brief Internal method handling the core TOML dump rendering logic. / 处理 TOML 序列化输出的核心内部函数。
         * @param fn Callback receiving serialized chunks. / 接收输出切片的回调。
         * @param p User context pointer passed to @p fn. / 透传给回调的上下文指针。
         * @param root Source `AData` root node (must be an Object). / 源根节点（必须为 Object）。
         */
        void ALIB5_API __internal_dump(__dump_fn fn, void* p, const dadata_t& root) const;

        /**
         * @brief Dumps an `AData` object hierarchy to a target string container as TOML. / 将 `AData` 对象树转储为 TOML 文本并追加至目标容器。
         * 
         * @tparam T The target string-like type (e.g., std::string, std::pmr::string). / 目标字符串类型。
         * @param target The container to which the serialized TOML text will be appended. / 接收序列化文本的目标容器。
         * @param root The source `AData` root node (must be an Object for valid TOML documents; emits `err_format_error` otherwise). / 源根节点（必须为 Object，否则报错）。
         * @note `TNull` entries are omitted during serialization because TOML has no null type. / 序列化时 `TNull` 条目会被忽略。
         */
        template<IsStringLike T> 
        auto dump(T&& target, const dadata_t& root) const;
    };

} // namespace alib5::data

// ----------------------------------------------------------------------------------------------------
// Inline Implementations
// ----------------------------------------------------------------------------------------------------

namespace alib5::data {

    template<IsStringLike T> 
    inline auto TOML::dump(T&& target, const dadata_t& root) const {
        auto fn = [](std::string_view sv, void* ag) {
            using type = std::decay_t<T>;
            type& out = *static_cast<type*>(ag);
            
            if constexpr (requires { out.append(sv); }) {
                out.append(sv);
            } else {
                out += sv; 
            }
        };
        return __internal_dump(fn, &target, root);
    }

} // namespace alib5::data

#endif