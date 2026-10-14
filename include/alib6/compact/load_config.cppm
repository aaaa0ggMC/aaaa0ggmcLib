/**
 * @file load_config.cppm
 * @author aaaa0ggmc (lovelinux@yslwd.eu.org)
 * @brief 配置加载，美滋滋
 * @version 6.0
 * @date 2026-10-14
 * 
 * @copyright Copyright (c) 2026
 * 
 * 把「读取配置源 -> 解析为 AData -> 生成 Schema -> 编译 Schema -> 校验 -> 反射反序列化」
 * 这条固定流水线压成一次调用。
 * 
 * 提供两种口味（同名重载）：
 * 1. 出参 + 结果反馈：`Validator::Result load_config_from_xxx(源, T& in, allocator, ignore_missing)`
 *    调用方拿到完整 Result（recorded_errors / missings），自行决定退回默认值还是中止。
 * 2. 返回 T + ErrorWrapper：`T load_config_from_xxx<Config>(源, allocator, ignore_missing, ew = {})`
 *    失败时返回默认构造的 T，并通过 ErrorWrapper 上报诊断。
 *    注意：该口味无法从参数推导 T，必须显式写 `load_config_from_file<MyConfig>(...)`。
 * 
 * 约定：
 * - 生成的 Schema 编译失败属于 alib6 自身的 BUG（反射/注解问题），直接 panic，不当作配置错误。
 * - 校验会就地往数据树注入 schema 默认值，因此 AData 入参非 const。
 * - 所有分配都走传入的 memory_resource*。
 */
module;
#include <alib6/config.h>
#include <alib6/debug.h>

export module alib6.compact:load_config;

import std;
import alib6.core;
import alib6.data;

namespace pmr = std::pmr;

namespace alib6::compact_detail {

    /// @brief 构造配置存储：pmr 感知的 T 走 T(allocator)，否则 T{}
    template<class T>
    [[nodiscard]] inline T make_config_storage(memory_resource* allocator) {
        if constexpr (requires { T(allocator); }) {
            return T(allocator);
        } else {
            return T{};
        }
    }

    /// @brief 校验失败时把诊断（经 Result::write_to_log 渲染）上报给 ErrorWrapper
    inline void report_failure(
        const Validator::Result& result,
        memory_resource* allocator,
        ErrorWrapper& ew
    ) {
        if (result.success) return;

        pmr::string diagnostics(allocator);
        result.write_to_log(diagnostics);
        ew.report(std::move(diagnostics));
    }

}

export namespace alib6 {

    // ==================== 口味 1：出参 + Result ====================

    /**
     * @brief 已解析数据树 -> 强类型配置 T
     * @note 生成/编译 Schema 失败（alib6 自身 BUG）直接 panic
     * @note 校验会就地往 doc 注入 schema 默认值
     * @param ignore_missing 是否忽略 schema 中缺席的键（稀疏配置通常传 true；默认与 Validator::validate 一致）
     */
    template<class T>
    Validator::Result load_config_from_adata(
        AData& doc,
        T& in,
        memory_resource* allocator = get_default_resource(),
        bool ignore_missing = false
    ) {
        Validator::Result result(allocator);

        AData schema = generate_schema<T>(allocator);
        Validator validator(allocator);
        auto schema_error = validator.from_adata(schema);
        panicf_if(
            !schema_error.empty(),
            "alib6.compact: schema generated from T failed to compile (alib6 bug): {}",
            schema_error
        );

        if (auto val_result = validator.validate(doc, ignore_missing); !val_result.success) {
            return val_result;
        }

        if (!from_adata(in, doc)) {
            result.success = false;
            result.record_error("alib6.compact: failed to deserialize config tree into T");
        }
        return result;
    }

    /**
     * @brief 内存中的配置文本 -> 强类型配置 T
     * @tparam T 目标配置结构体
     * @tparam DataParser 数据解析器（默认 JSON，可显式指定 TOML 等）
     */
    template<class T, class DataParser = JSON>
    Validator::Result load_config_from_memory(
        std::string_view content,
        T& in,
        memory_resource* allocator = get_default_resource(),
        bool ignore_missing = false
    ) {
        Validator::Result result(allocator);

        AData doc(allocator);
        if (!doc.load_from_memory<DataParser>(content)) {
            result.success = false;
            result.record_error("alib6.compact: failed to parse configuration content");
            return result;
        }
        return load_config_from_adata(doc, in, allocator, ignore_missing);
    }

    /**
     * @brief FileEntry -> 强类型配置 T
     */
    template<class T, class DataParser = JSON>
    Validator::Result load_config_from_entry(
        const io::FileEntry& entry,
        T& in,
        memory_resource* allocator = get_default_resource(),
        bool ignore_missing = false
    ) {
        Validator::Result result(allocator);

        if (entry.invalid()) {
            result.success = false;
            result.record_error("alib6.compact: configuration entry is invalid: {}", entry.path);
            return result;
        }

        AData doc(allocator);
        if (!doc.load_from_entry<DataParser>(entry)) {
            result.success = false;
            result.record_error("alib6.compact: failed to parse configuration entry: {}", entry.path);
            return result;
        }
        return load_config_from_adata(doc, in, allocator, ignore_missing);
    }

    /**
     * @brief 配置文件路径 -> 强类型配置 T
     * @note 文件不存在不算致命错误：result.success = false，调用方可退回默认配置
     */
    template<class T, class DataParser = JSON>
    Validator::Result load_config_from_file(
        std::string_view path,
        T& in,
        memory_resource* allocator = get_default_resource(),
        bool ignore_missing = false
    ) {
        auto entry = io::load_entry(path, false, allocator);
        if (entry.invalid()) {
            Validator::Result result(allocator);
            result.success = false;
            result.record_error("alib6.compact: configuration file not found: {}", path);
            return result;
        }
        return load_config_from_entry<T, DataParser>(entry, in, allocator, ignore_missing);
    }

    // ==================== 口味 2：返回 T + ErrorWrapper ====================

    /**
     * @brief 已解析数据树 -> 强类型配置 T（失败时返回默认值并上报）
     */
    template<class T>
    [[nodiscard]] T load_config_from_adata(
        AData& doc,
        memory_resource* allocator = get_default_resource(),
        bool ignore_missing = false,
        ErrorWrapper ew = {}
    ) {
        T cfg = compact_detail::make_config_storage<T>(allocator);
        auto result = load_config_from_adata(doc, cfg, allocator, ignore_missing);
        compact_detail::report_failure(result, allocator, ew);
        return cfg;
    }

    /**
     * @brief 内存中的配置文本 -> 强类型配置 T（失败时返回默认值并上报）
     * @note 必须显式指定 T，例如 `alib6::load_config_from_memory<MyConfig>(text)`
     */
    template<class T, class DataParser = JSON>
    [[nodiscard]] T load_config_from_memory(
        std::string_view content,
        memory_resource* allocator = get_default_resource(),
        bool ignore_missing = false,
        ErrorWrapper ew = {}
    ) {
        T cfg = compact_detail::make_config_storage<T>(allocator);
        auto result = load_config_from_memory<T, DataParser>(content, cfg, allocator, ignore_missing);
        compact_detail::report_failure(result, allocator, ew);
        return cfg;
    }

    /**
     * @brief FileEntry -> 强类型配置 T（失败时返回默认值并上报）
     */
    template<class T, class DataParser = JSON>
    [[nodiscard]] T load_config_from_entry(
        const io::FileEntry& entry,
        memory_resource* allocator = get_default_resource(),
        bool ignore_missing = false,
        ErrorWrapper ew = {}
    ) {
        T cfg = compact_detail::make_config_storage<T>(allocator);
        auto result = load_config_from_entry<T, DataParser>(entry, cfg, allocator, ignore_missing);
        compact_detail::report_failure(result, allocator, ew);
        return cfg;
    }

    /**
     * @brief 配置文件路径 -> 强类型配置 T（失败时返回默认值并上报）
     * @note 必须显式指定 T，例如 `alib6::load_config_from_file<MyConfig>("config.json")`
     */
    template<class T, class DataParser = JSON>
    [[nodiscard]] T load_config_from_file(
        std::string_view path,
        memory_resource* allocator = get_default_resource(),
        bool ignore_missing = false,
        ErrorWrapper ew = {}
    ) {
        T cfg = compact_detail::make_config_storage<T>(allocator);
        auto result = load_config_from_file<T, DataParser>(path, cfg, allocator, ignore_missing);
        compact_detail::report_failure(result, allocator, ew);
        return cfg;
    }

}
