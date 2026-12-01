/**
 * @file reflect.h
 * @author aaaa0ggmc (lovelinux@yslwd.eu.org)
 * @brief AData reflection support.
 * 
 * \par Original Comment
 * English: Reflect of adata, works fine with GCC 16.1.1
 * Chinese: Adata的反射，在GCC 16.1.1下工作良好
 * 
 * @version 5.0
 * @date 2026-05-10
 * @copyright Copyright (c) 2026
 */
#ifndef ALIB5_DATA_REFLECT
#define ALIB5_DATA_REFLECT
#include <alib5/data/reflect/kernel.h>
#include <alib5/data/kernel.h>
#include <alib5/autil.h>
#include <limits.h>
#include <meta>

#include <alib5/data/reflect/fill_matching.h>
#include <alib5/data/reflect/from_adata.h>
#include <alib5/data/reflect/to_adata.h>
#include <alib5/data/reflect/gen_schema.h>

namespace alib5 {

    /**
     * @brief Deserializes an AData object into an existing C++ data structure. / 将 AData 节点反序列化填充到已有的 C++ 对象。
     * 
     * @tparam InT Type of the target data structure. / 目标数据结构类型。
     * @tparam Data AData-compatible node type. / AData 节点类型。
     * @param fill_data The data structure to populate. / 待填充的目标对象。
     * @param root The source AData object. / 源 AData 节点。
     * @note Supports enums (case-insensitive fallback), `std::optional`, scalars, maps, sequence containers, `std::array`, and reflected classes with annotations (`rename`, `alias`, `fill_by`, `deseri::skip`). / 支持枚举（带大小写不敏感回退）、optional、标量、映射、序列容器、定长数组与带注解类。
     */
    template<class InT,class Data> 
    void from_adata(InT & fill_data, const Data & root);

    /**
     * @brief Deserializes an AData object and returns a new C++ data structure. / 从 AData 节点反序列化并构造返回新的 C++ 对象。
     * 
     * @tparam InT Type of the target data structure. / 目标数据结构类型。
     * @tparam Data AData-compatible node type. / AData 节点类型。
     * @param root The source AData object. / 源 AData 节点。
     * @return InT The populated data structure. / 填充完成的 C++ 对象。
     */
    template<class InT,class Data> 
    InT from_adata(const Data & root);

    /**
     * @brief Serializes a C++ data structure into an AData object. / 将 C++ 数据结构序列化为 AData 树。
     * 
     * @tparam InT Type of the source data structure. / 源数据结构类型。
     * @param base The source data structure to serialize. / 待序列化的源对象。
     * @param res Memory resource used for the resulting AData tree. / 结果 AData 树使用的 PMR 内存资源。
     * @return AData The resulting AData object. / 序列化生成的 AData 对象。
     * @note PMR: All generated `AData` nodes, objects, arrays, and strings allocate exclusively from @p res. / PMR 隔离：所有生成节点均从 @p res 分配。
     */
    template<class InT> 
    dadata_t to_adata(InT && base, std::pmr::memory_resource * res = ALIB5_DEFAULT_MEMORY_RESOURCE);

    /**
     * @brief Generates an AData schema representation for a specific type. / 为指定 C++ 类型生成可由 `Validator::from_adata` 编译的 AData Schema。
     * 
     * @tparam T Type to generate the schema for. / 目标类型。
     * @param res Memory resource used for the resulting schema tree. / 结果 Schema 树使用的 PMR 内存资源。
     * @return AData The generated schema object. / 生成的 Schema 描述树。
     * @note PMR: All schema nodes allocate from @p res. Supports `schema::optional`, `required`, `range`, `validate`, `validate_args`, `default_value`, `fallback`, `extra`, `skip`, `element_attr`, and `std::array` -> `TUPLE`.
     */
    template<class T>
    dadata_t generate_schema(std::pmr::memory_resource * res = ALIB5_DEFAULT_MEMORY_RESOURCE);

}

// ============================================================================
// Implementation
// ============================================================================

namespace alib5 {

    template<class InT,class Data> 
    inline void from_adata(InT & fill_data, const Data & root) {
        detail::_from_adata(fill_data, root);
    }

    template<class InT,class Data> 
    inline InT from_adata(const Data & root) {
        InT object;
        detail::_from_adata(object, root);
        return object;
    }

    template<class InT> 
    inline dadata_t to_adata(InT && base, std::pmr::memory_resource * res) {
        return detail::_to_adata(std::forward<InT>(base), static_cast<std::nullptr_t*>(nullptr), res);
    }

    template<class T>
    inline dadata_t generate_schema(std::pmr::memory_resource * res) {
        return detail::_generate_schema<T>(res);
    }

}

#endif