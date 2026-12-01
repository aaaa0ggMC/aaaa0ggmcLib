/**
 * @file toml.cppm
 * @author aaaa0ggmc (lovelinux@yslwd.eu.org)
 * @brief TOML parsing and serialization policy backed by toml++ / TOML 解析与转储策略接口 (alib6.data:toml)
 * @version 6.0
 * @date 2026-08-26
 * 
 * @copyright Copyright (c) 2026
 * 
 */
module;
#include <alib6/config.h>

export module alib6.data:toml;
import std;
import alib6.core;
import :concepts;
import :kernel;

export namespace alib6::data {

    /**
     * @brief TOML 处理配置
     */
    struct TOMLConfig {
        
    };

    /**
     * @brief TOML serialization and parsing policy satisfying IsDataPolicy / TOML 数据策略类 (符合 IsDataPolicy 概念)
     * @note Both `parse()` and `dump()`/`__internal_dump()` are fully implemented via `toml++` (`modules/alib6/data/toml.cpp`). During `dump()`, `TNull` nodes serialize as empty strings `""` since TOML has no null literal / 已完整实现 TOML 的解析 (`parse`) 与转储 (`dump`)，均基于 `toml++`；转储时 `TNull` 节点会输出为空字符串 `""`
     */
    struct TOML {
        using __dump_fn = void(std::string_view, void*);

        TOMLConfig cfg;

        explicit TOML(const TOMLConfig& c = TOMLConfig()) : cfg(c) {}

        /**
         * @brief Parse TOML text into an AData tree (implemented in modules/alib6/data/toml.cpp) / 将 TOML 文本解析为 AData 树
         * @param data UTF-8 TOML source text / 输入 TOML 文本
         * @param node Destination AData tree (reset before parsing) / 目标 AData 树
         * @return true on success, false on toml::parse_error / 成功返回 true，解析异常返回 false
         */
        bool parse(std::string_view data, AData& node);

        /**
         * @brief Streaming dump driver invoked by dump() (implemented in modules/alib6/data/toml.cpp) / 内部转储流驱动函数
         */
        void __internal_dump(__dump_fn fn, void* p, const AData& root) const;

        /**
         * @brief Serialize an AData tree into TOML text and append to target / 将 AData 转储为 TOML 文本并追加至目标容器
         * @tparam T Appendable string/stream/range target / 可追加目标容器类型
         * @param target Output buffer or stream / 输出缓冲或流
         * @param root Source AData tree / 源数据树
         */
        template<class T>
        auto dump(T& target, const AData& root) const {
            auto fn = [](std::string_view sv, void* ag) {
                auto& out = *static_cast<T*>(ag);
                if constexpr (requires { out.append(sv); }) {
                    out.append(sv);
                } else if constexpr (requires { out += sv; }) {
                    out += sv;
                } else {
                    std::format_to(std::back_inserter(out), "{}", sv);
                }
            };
            __internal_dump(fn, &target, root);
        }
    };

} // namespace alib6::data
