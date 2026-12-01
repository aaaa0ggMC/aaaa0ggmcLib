/**
 * @file load_config.h
 * @author aaaa0ggmc (lovelinux@yslwd.eu.org)
 * @brief 配置装载流水线：读取源 -> 解析为 AData -> 生成 Schema -> 校验 -> 反射反序列化
 * @version 5.0
 * @date 2026-10-23
 *
 * @copyright Copyright (c) 2026
 *
 * @details
 * English: Compresses the fixed pipeline
 * "read source -> parse into AData -> generate schema -> compile schema -> validate -> reflect"
 * into a single call.
 *
 * Chinese: 把「读取配置源 -> 解析为 AData -> 生成 Schema -> 编译 Schema -> 校验 -> 反射反序列化」
 * 这条固定流水线压成一次调用。
 *
 * 提供两种口味（同名重载）：
 * 1. 出参 + 结果反馈：`Validator::Result load_config_from_xxx(源, T& in, allocator, ignore_missing)`
 *    调用方拿到完整 Result（recorded_errors / missings），自行决定退回默认值还是中止。
 * 2. 返回 T：`T load_config_from_xxx<Config>(源, allocator, ignore_missing)`
 *    失败时返回默认构造的 T，并经 invoke_error(err_config_error) 上报诊断。
 *    注意：该口味无法从参数推导 T，必须显式写 `alib5::compact::load_config_from_file<MyConfig>(...)`。
 * 2b. 返回 T + ErrorWrapper（alib6 形状，显式四参）：
 *    `T load_config_from_xxx<Config>(源, allocator, ignore_missing, ew)`
 *    失败时返回默认构造的 T，并把 Result 诊断经 ErrorWrapper 上报（无宿主时按 alib5 错误策略处理）。
 *    与 2 并存：不传 ew 的调用保持原有 invoke_error 行为不变。
 *
 * 约定：
 * - 生成的 Schema 编译失败属于 alib5 自身的 BUG（反射/注解问题），直接 panic，不当作配置错误。
 * - 校验会就地往数据树注入 schema 默认值，因此 AData 入参非 const。
 * - 所有分配都走传入的 memory_resource*。
 */

#ifndef ALIB5_COMPACT_LOAD_CONFIG
#define ALIB5_COMPACT_LOAD_CONFIG

#include <alib5/adata.h>
#include <alib5/aio.h>
#include <alib5/adebug.h>
#include <alib5/aerror.h>

namespace alib5::compact_detail {

    /// @brief 构造配置存储：pmr 感知的 T 走 T(allocator)，否则 T{}
    template<class T>
    [[nodiscard]] inline T make_config_storage(std::pmr::memory_resource* allocator) {
        if constexpr (requires { T(allocator); }) {
            return T(allocator);
        } else {
            return T{};
        }
    }

    /// @brief 校验失败时把诊断（经 Result::write_to_log 渲染）上报给 ErrorWrapper（alib6 形状）
    inline void report_failure(
        const Validator::Result& result,
        std::pmr::memory_resource* allocator,
        ErrorWrapper& ew
    ) {
        if (result.success) return;

        std::pmr::string diagnostics(allocator);
        result.write_to_log(diagnostics);
        ew.report(std::move(diagnostics), CodeWithLocation(err_config_error));
    }

    /// @brief 校验失败时把诊断经 invoke_error 上报（alib5 既有通道，保持不变）
    inline void report_failure(
        const Validator::Result& result,
        std::pmr::memory_resource* allocator
    ) {
        if (result.success) return;

        std::pmr::string diagnostics(allocator);
        result.write_to_log(diagnostics);
        invoke_error(err_config_error, "{}", diagnostics);
    }

}

namespace alib5::compact {

    /**
     * @brief Parse and validate an already-parsed `AData` tree into strongly-typed config @p in. / 已解析数据树 -> 强类型配置 `T`。
     * @tparam T Target reflected configuration struct. / 目标反射配置结构体。
     * @param doc Mutable parsed data tree (schema default values are injected in-place during validation). / 已解析的数据树（校验阶段会就地注入 schema 默认值，故非 const）。
     * @param in Output configuration instance populated on validation success. / 校验通过后填充的目标配置实例。
     * @param allocator PMR memory resource used for schema generation, validator, and diagnostics. / 用于 Schema 生成、校验器及诊断输出的 PMR 内存资源。
     * @param ignore_missing Whether to ignore keys missing from the input when absent in @p doc (sparse configs). / 是否忽略 schema 中缺席的键（稀疏配置通常传 `true`；默认与 `Validator::validate` 一致）。
     * @return `Validator::Result` describing validation success or errors/missing keys. / 描述校验结果与诊断信息的 `Validator::Result`。
     * @note Schema generation/compilation failures indicate an alib5 reflection/annotation bug and trigger `panicf_if`; `from_adata` also uses panic-style handling on deserialization errors. / 生成/编译 Schema 失败（alib5 自身 BUG）直接 panic；`from_adata` 反序列化阶段亦采用 panic 式错误处理。
     */
    template<class T>
    Validator::Result load_config_from_adata(
        dadata_t& doc,
        T& in,
        std::pmr::memory_resource* allocator = ALIB5_DEFAULT_MEMORY_RESOURCE,
        bool ignore_missing = false
    ) {
        Validator::Result result(allocator);

        dadata_t schema = generate_schema<T>(allocator);
        Validator validator(allocator);
        auto schema_error = validator.from_adata(schema);
        panicf_if(
            !schema_error.empty(),
            "alib5.compact: schema generated from T failed to compile (alib5 bug): {}",
            schema_error
        );

        if (auto val_result = validator.validate(doc, ignore_missing); !val_result.success) {
            return val_result;
        }

        from_adata(in, doc);
        return result;
    }

    /**
     * @brief Parse, validate, and deserialize in-memory configuration text into @p in. / 内存中的配置文本 -> 强类型配置 `T`。
     * @tparam T Target reflected configuration struct. / 目标配置结构体。
     * @tparam DataParser Data format policy (defaults to `data::JSON`; e.g. `data::TOML`). / 数据解析器（默认 JSON，可显式指定 TOML 等）。
     * @param content Raw configuration text in memory. / 内存中的配置文本。
     * @param in Output configuration instance. / 输出配置实例。
     * @param allocator PMR memory resource for parsing, validation, and diagnostics. / 用于解析、校验与诊断的 PMR 内存资源。
     * @param ignore_missing Whether to ignore missing keys during validation. / 校验时是否忽略缺失键。
     * @return `Validator::Result` indicating parse/validation outcome. / 解析与校验结果。
     */
    template<class T, class DataParser = data::JSON>
    Validator::Result load_config_from_memory(
        std::string_view content,
        T& in,
        std::pmr::memory_resource* allocator = ALIB5_DEFAULT_MEMORY_RESOURCE,
        bool ignore_missing = false
    ) {
        Validator::Result result(allocator);

        dadata_t doc(allocator);
        if (!doc.load_from_memory<DataParser>(content)) {
            result.success = false;
            result.record_error("alib5.compact: failed to parse configuration content");
            return result;
        }
        return load_config_from_adata(doc, in, allocator, ignore_missing);
    }

    /**
     * @brief Load, parse, validate, and deserialize a configuration `io::FileEntry` into @p in. / `FileEntry` -> 强类型配置 `T`。
     * @tparam T Target reflected configuration struct. / 目标配置结构体。
     * @tparam DataParser Data format policy (defaults to `data::JSON`). / 数据解析器（默认 JSON）。
     * @param entry File entry pointing to the configuration file. / 指向配置文件的 `FileEntry`。
     * @param in Output configuration instance. / 输出配置实例。
     * @param allocator PMR memory resource for parsing, validation, and diagnostics. / PMR 内存资源。
     * @param ignore_missing Whether to ignore missing keys during validation. / 校验时是否忽略缺失键。
     * @return `Validator::Result` indicating load/parse/validation outcome. / 装载、解析与校验结果。
     */
    template<class T, class DataParser = data::JSON>
    Validator::Result load_config_from_entry(
        const io::FileEntry& entry,
        T& in,
        std::pmr::memory_resource* allocator = ALIB5_DEFAULT_MEMORY_RESOURCE,
        bool ignore_missing = false
    ) {
        Validator::Result result(allocator);

        if (entry.invalid()) {
            result.success = false;
            result.record_error("alib5.compact: configuration entry is invalid: {}", entry.path);
            return result;
        }

        dadata_t doc(allocator);
        if (!doc.load_from_entry<DataParser>(entry)) {
            result.success = false;
            result.record_error("alib5.compact: failed to parse configuration entry: {}", entry.path);
            return result;
        }
        return load_config_from_adata(doc, in, allocator, ignore_missing);
    }

    /**
     * @brief Load, parse, validate, and deserialize a configuration file at @p path into @p in. / 配置文件路径 -> 强类型配置 `T`。
     * @tparam T Target reflected configuration struct. / 目标配置结构体。
     * @tparam DataParser Data format policy (defaults to `data::JSON`). / 数据解析器（默认 JSON）。
     * @param path Path to the configuration file. / 配置文件路径。
     * @param in Output configuration instance. / 输出配置实例。
     * @param allocator PMR memory resource for IO, parsing, validation, and diagnostics. / PMR 内存资源。
     * @param ignore_missing Whether to ignore missing keys during validation. / 校验时是否忽略缺失键。
     * @return `Validator::Result` indicating outcome. / 装载与校验结果。
     * @note Missing files are non-fatal: `result.success = false`, allowing callers to fall back to defaults. / 文件不存在不算致命错误：`result.success = false`，调用方可退回默认配置。
     */
    template<class T, class DataParser = data::JSON>
    Validator::Result load_config_from_file(
        std::string_view path,
        T& in,
        std::pmr::memory_resource* allocator = ALIB5_DEFAULT_MEMORY_RESOURCE,
        bool ignore_missing = false
    ) {
        auto entry = io::load_entry(path, false, allocator);
        if (entry.invalid()) {
            Validator::Result result(allocator);
            result.success = false;
            result.record_error("alib5.compact: configuration file not found: {}", path);
            return result;
        }
        return load_config_from_entry<T, DataParser>(entry, in, allocator, ignore_missing);
    }

    /**
     * @brief Deserialize an `AData` tree into a returned `T`, reporting failures through `ErrorWrapper` (alib6 shape). / 已解析数据树 -> 强类型配置 `T`（失败时返回默认值并经 `ErrorWrapper` 上报，alib6 形状）。
     * @tparam T Target reflected configuration struct (must be explicitly specified; PMR-aware `T(allocator)` is used if constructible). / 目标配置结构体（若支持 `T(allocator)` 则注入内存资源）。
     * @param doc Mutable parsed data tree. / 已解析的数据树。
     * @param allocator PMR memory resource. / PMR 内存资源。
     * @param ignore_missing Whether to ignore missing keys during validation. / 是否忽略缺失键。
     * @param ew ErrorWrapper receiving formatted diagnostics on failure. / 失败时接收格式化诊断信息的 ErrorWrapper。
     * @return Populated configuration `T` (or default-constructed on failure). / 填充后的配置对象（失败时返回默认值）。
     * @note Coexists with the 3-argument overload; passing `ErrorWrapper` selects the alib6 error path. / 与三参旧重载并存：显式传入 `ErrorWrapper` 时走 alib6 的错误路径。
     */
    template<class T>
    [[nodiscard]] T load_config_from_adata(
        dadata_t& doc,
        std::pmr::memory_resource* allocator,
        bool ignore_missing,
        ErrorWrapper ew
    ) {
        T cfg = compact_detail::make_config_storage<T>(allocator);
        auto result = load_config_from_adata(doc, cfg, allocator, ignore_missing);
        compact_detail::report_failure(result, allocator, ew);
        return cfg;
    }

    /**
     * @brief Deserialize an `AData` tree into a returned `T`, reporting failures via `invoke_error`. / 已解析数据树 -> 强类型配置 `T`（失败时返回默认值并经 `invoke_error` 上报）。
     * @tparam T Target reflected configuration struct (must be explicitly specified). / 目标配置结构体。
     * @param doc Mutable parsed data tree. / 已解析的数据树。
     * @param allocator PMR memory resource. / PMR 内存资源。
     * @param ignore_missing Whether to ignore missing keys during validation. / 是否忽略缺失键。
     * @return Populated configuration `T` (or default-constructed on failure). / 填充后的配置对象（失败时返回默认值）。
     */
    template<class T>
    [[nodiscard]] T load_config_from_adata(
        dadata_t& doc,
        std::pmr::memory_resource* allocator = ALIB5_DEFAULT_MEMORY_RESOURCE,
        bool ignore_missing = false
    ) {
        T cfg = compact_detail::make_config_storage<T>(allocator);
        auto result = load_config_from_adata(doc, cfg, allocator, ignore_missing);
        compact_detail::report_failure(result, allocator);
        return cfg;
    }

    /**
     * @brief Parse and validate in-memory configuration text into a returned `T`, reporting failures via `invoke_error`. / 内存中的配置文本 -> 强类型配置 `T`（失败时返回默认值并上报）。
     * @tparam T Target reflected configuration struct (must be specified explicitly, e.g. `load_config_from_memory<MyConfig>(text)`). / 目标配置结构体（必须显式指定 `T`）。
     * @tparam DataParser Data format policy (defaults to `data::JSON`). / 数据解析器（默认 JSON）。
     * @param content Configuration text in memory. / 内存中的配置文本。
     * @param allocator PMR memory resource. / PMR 内存资源。
     * @param ignore_missing Whether to ignore missing keys during validation. / 是否忽略缺失键。
     * @return Populated configuration `T` (or default-constructed on failure). / 填充后的配置对象（失败时返回默认值）。
     */
    template<class T, class DataParser = data::JSON>
    [[nodiscard]] T load_config_from_memory(
        std::string_view content,
        std::pmr::memory_resource* allocator = ALIB5_DEFAULT_MEMORY_RESOURCE,
        bool ignore_missing = false
    ) {
        T cfg = compact_detail::make_config_storage<T>(allocator);
        auto result = load_config_from_memory<T, DataParser>(content, cfg, allocator, ignore_missing);
        compact_detail::report_failure(result, allocator);
        return cfg;
    }

    /**
     * @brief Parse and validate in-memory configuration text into a returned `T`, reporting failures via `ErrorWrapper` (alib6 shape). / 内存中的配置文本 -> 强类型配置 `T`（失败时返回默认值并经 `ErrorWrapper` 上报，alib6 形状）。
     * @tparam T Target reflected configuration struct. / 目标配置结构体。
     * @tparam DataParser Data format policy (defaults to `data::JSON`). / 数据解析器（默认 JSON）。
     * @param content Configuration text in memory. / 内存中的配置文本。
     * @param allocator PMR memory resource. / PMR 内存资源。
     * @param ignore_missing Whether to ignore missing keys during validation. / 是否忽略缺失键。
     * @param ew ErrorWrapper receiving formatted diagnostics on failure. / 接收诊断信息的 ErrorWrapper。
     * @return Populated configuration `T` (or default-constructed on failure). / 填充后的配置对象（失败时返回默认值）。
     */
    template<class T, class DataParser = data::JSON>
    [[nodiscard]] T load_config_from_memory(
        std::string_view content,
        std::pmr::memory_resource* allocator,
        bool ignore_missing,
        ErrorWrapper ew
    ) {
        T cfg = compact_detail::make_config_storage<T>(allocator);
        auto result = load_config_from_memory<T, DataParser>(content, cfg, allocator, ignore_missing);
        compact_detail::report_failure(result, allocator, ew);
        return cfg;
    }

    /**
     * @brief Load and validate a configuration `FileEntry` into a returned `T`, reporting failures via `invoke_error`. / `FileEntry` -> 强类型配置 `T`（失败时返回默认值并上报）。
     * @tparam T Target reflected configuration struct. / 目标配置结构体。
     * @tparam DataParser Data format policy (defaults to `data::JSON`). / 数据解析器（默认 JSON）。
     * @param entry File entry pointing to the configuration file. / 配置文件条目。
     * @param allocator PMR memory resource. / PMR 内存资源。
     * @param ignore_missing Whether to ignore missing keys during validation. / 是否忽略缺失键。
     * @return Populated configuration `T` (or default-constructed on failure). / 填充后的配置对象（失败时返回默认值）。
     */
    template<class T, class DataParser = data::JSON>
    [[nodiscard]] T load_config_from_entry(
        const io::FileEntry& entry,
        std::pmr::memory_resource* allocator = ALIB5_DEFAULT_MEMORY_RESOURCE,
        bool ignore_missing = false
    ) {
        T cfg = compact_detail::make_config_storage<T>(allocator);
        auto result = load_config_from_entry<T, DataParser>(entry, cfg, allocator, ignore_missing);
        compact_detail::report_failure(result, allocator);
        return cfg;
    }

    /**
     * @brief Load and validate a configuration `FileEntry` into a returned `T`, reporting failures via `ErrorWrapper` (alib6 shape). / `FileEntry` -> 强类型配置 `T`（失败时返回默认值并经 `ErrorWrapper` 上报，alib6 形状）。
     * @tparam T Target reflected configuration struct. / 目标配置结构体。
     * @tparam DataParser Data format policy (defaults to `data::JSON`). / 数据解析器（默认 JSON）。
     * @param entry File entry pointing to the configuration file. / 配置文件条目。
     * @param allocator PMR memory resource. / PMR 内存资源。
     * @param ignore_missing Whether to ignore missing keys during validation. / 是否忽略缺失键。
     * @param ew ErrorWrapper receiving formatted diagnostics on failure. / 接收诊断信息的 ErrorWrapper。
     * @return Populated configuration `T` (or default-constructed on failure). / 填充后的配置对象（失败时返回默认值）。
     */
    template<class T, class DataParser = data::JSON>
    [[nodiscard]] T load_config_from_entry(
        const io::FileEntry& entry,
        std::pmr::memory_resource* allocator,
        bool ignore_missing,
        ErrorWrapper ew
    ) {
        T cfg = compact_detail::make_config_storage<T>(allocator);
        auto result = load_config_from_entry<T, DataParser>(entry, cfg, allocator, ignore_missing);
        compact_detail::report_failure(result, allocator, ew);
        return cfg;
    }

    /**
     * @brief Load and validate a configuration file at @p path into a returned `T`, reporting failures via `invoke_error`. / 配置文件路径 -> 强类型配置 `T`（失败时返回默认值并上报）。
     * @tparam T Target reflected configuration struct (must be explicitly specified, e.g. `load_config_from_file<MyConfig>("config.json")`). / 目标配置结构体（必须显式指定 `T`）。
     * @tparam DataParser Data format policy (defaults to `data::JSON`). / 数据解析器（默认 JSON）。
     * @param path Path to the configuration file. / 配置文件路径。
     * @param allocator PMR memory resource. / PMR 内存资源。
     * @param ignore_missing Whether to ignore missing keys during validation. / 是否忽略缺失键。
     * @return Populated configuration `T` (or default-constructed on failure). / 填充后的配置对象（失败时返回默认值）。
     */
    template<class T, class DataParser = data::JSON>
    [[nodiscard]] T load_config_from_file(
        std::string_view path,
        std::pmr::memory_resource* allocator = ALIB5_DEFAULT_MEMORY_RESOURCE,
        bool ignore_missing = false
    ) {
        T cfg = compact_detail::make_config_storage<T>(allocator);
        auto result = load_config_from_file<T, DataParser>(path, cfg, allocator, ignore_missing);
        compact_detail::report_failure(result, allocator);
        return cfg;
    }

    /**
     * @brief Load and validate a configuration file at @p path into a returned `T`, reporting failures via `ErrorWrapper` (alib6 shape). / 配置文件路径 -> 强类型配置 `T`（失败时返回默认值并经 `ErrorWrapper` 上报，alib6 形状）。
     * @tparam T Target reflected configuration struct. / 目标配置结构体。
     * @tparam DataParser Data format policy (defaults to `data::JSON`). / 数据解析器（默认 JSON）。
     * @param path Path to the configuration file. / 配置文件路径。
     * @param allocator PMR memory resource. / PMR 内存资源。
     * @param ignore_missing Whether to ignore missing keys during validation. / 是否忽略缺失键。
     * @param ew ErrorWrapper receiving formatted diagnostics on failure. / 接收诊断信息的 ErrorWrapper。
     * @return Populated configuration `T` (or default-constructed on failure). / 填充后的配置对象（失败时返回默认值）。
     */
    template<class T, class DataParser = data::JSON>
    [[nodiscard]] T load_config_from_file(
        std::string_view path,
        std::pmr::memory_resource* allocator,
        bool ignore_missing,
        ErrorWrapper ew
    ) {
        T cfg = compact_detail::make_config_storage<T>(allocator);
        auto result = load_config_from_file<T, DataParser>(path, cfg, allocator, ignore_missing);
        compact_detail::report_failure(result, allocator, ew);
        return cfg;
    }

}

#endif
