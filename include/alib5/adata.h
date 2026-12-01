/**
 * @file adata.h
 * @brief Aggregator header exposing AData containers, schemas/validators, serialization policies, and optional reflection. / 数据模块聚合头，提供 AData 结构、校验器、序列化策略与可选反射支持。
 * @author aaaa0ggmc
 * @date 2026/12/01
 * @version 5.0
 * @copyright Copyright(c) 2026
 */
// 核心
#include <alib5/data/kernel.h>
// 验证器
#include <alib5/data/validator.h>
// 一些预制的policy
#include <alib5/data/data_json.h>
#include <alib5/data/data_toml.h>
#include <alib5/data/data_flat.h>
// 反射支持
#ifdef ALIB5_ENABLE_REFLECTION
#include <alib5/data/reflect.h>
// #include <alib5/data/reflect_v2.h>
#endif
