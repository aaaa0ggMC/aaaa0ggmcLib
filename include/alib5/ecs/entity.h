/**
 * @file entity.h
 * @brief Minimal entity value type carrying an id and a version counter. / 基础的实体
 * @author aaaa0ggmc
 * @date 2026/10/26
 * @version 5.0
 * @copyright Copyright(c) 2026
 */
#ifndef AECS_ENTITY_INCLUDED
#define AECS_ENTITY_INCLUDED
#include <alib5/autil.h>

namespace alib5::ecs{
    /**
     * @brief Type used to identify an entity within a manager.
     * @par Original Comment:
     * 实体id的类型
     */
    using id_t = uint64_t;

    /**
     * @brief Entity value composed of an id and a version counter.
     * @par Original Comment:
     * 实体类
     */
    struct ALIB5_API Entity{
        /// @brief 实体的 id / entity id
        id_t id;
        /// @brief 实体的版本 / entity version
        uint32_t version;

        /**
         * @brief Default-construct an empty entity with id and version set to zero.
         * @par Original Comment:
         * 默认的实体构造
         */
        Entity(){
            id = version = 0;
        }

        /**
         * @brief Construct an entity with the given id and optional version.
         * @param i_id 实体 id / entity id
         * @param i_version 实体版本 / entity version
         * @par Original Comment:
         * 包含id以及版本的构造
         */
        Entity(id_t i_id,uint32_t i_version = 0){
            id = i_id;
            version = i_version;
        }

        /**
         * @brief Three-way comparison over (id, version).
         * @note alib6 parity: `constexpr auto operator<=>(const Entity&) const = default;`
         */
        constexpr auto operator<=>(const Entity&) const noexcept = default;
        /// @brief Equality comparison over (id, version). / 相等比较
        constexpr bool operator==(const Entity&) const noexcept = default;

        /**
         * @brief Reuse the entity slot by bumping the version counter.
         * @par Original Comment:
         * 复用实体，这个会增加版本号
         */
        void reset(){
            version++;
        }

        /**
         * @brief Whether the entity handle is the empty/null handle (id == 0).
         * @return true表示为空实体 / true when the handle is null
         * @note alib6 parity: `Entity::is_null()`
         */
        [[nodiscard]] inline bool is_null() const noexcept {
            return id == 0;
        }

        /**
         * @brief Whether the entity handle is non-null (id != 0).
         * @return true表示非空实体 / true when the handle is non-null
         * @note alib6 parity: `Entity::is_valid()`. This is a pure handle check; liveness
         * inside a manager is decided by `EntityManager::is_valid`.
         */
        [[nodiscard]] inline bool is_valid() const noexcept {
            return id != 0;
        }

        /**
         * @brief Explicit boolean conversion mirroring is_valid().
         * @note alib6 parity: `explicit operator bool()`.
         */
        [[nodiscard]] inline explicit operator bool() const noexcept {
            return id != 0;
        }

        /**
         * @brief Semantically explicit factory for an empty/null entity.
         * @return 空实体 / null entity
         * @par Original Comment:
         * 语义区分创建一个空的实体
         */
        static inline Entity null(){
            return Entity();
        }
    };

    //// 一些alias ////
    using entity = alib5::ecs::Entity;
    using entity_t = alib5::ecs::Entity;
}

#endif
