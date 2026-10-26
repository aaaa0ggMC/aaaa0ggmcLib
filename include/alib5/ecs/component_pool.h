/**
 * @file component_pool.h
 * @brief Object pool storing components keyed by entity id. / 组件池，按 entity id 索引组件
 * @author aaaa0ggmc
 * @date 2026/10/26
 * @version 5.0
 * @copyright Copyright(c) 2026
 */
#ifndef AECS_COMPPOOL_INCLUDED
#define AECS_COMPPOOL_INCLUDED
#include <alib5/autil.h>
#include <alib5/ecs/entity.h>
#include <alib5/ecs/linear_storage.h>
#include <alib5/ecs/component_concepts.h>
#include <optional>
#include <unordered_map>

namespace alib5::ecs{
    namespace detail{
        /**
         * @brief Type-erased destroyer base shared by every component pool instance.
         * @note The virtual destructor is load-bearing: it makes this the *primary* base of
         * every `ComponentPool<T>` (Itanium ABI puts the first dynamic base at offset 0), so
         * `destroyer` stays at a stable offset no matter which other bases are mixed in.
         * Without it GCC reorders the polymorphic `PoolViewBase` to offset 0 and the
         * `(PoolDestroyerBase*)cp` cast in `EntityManager::destroy_entity` reads the vptr
         * as a function pointer.
         * @par Original Comment:
         * 每个池子对应的销毁基类
         */
        struct PoolDestroyerBase{
            virtual ~PoolDestroyerBase() = default;

            /**
             * @brief Function pointer invoked with the owning pool pointer and the entity id.
             * @note  这里并不需要进行版本号管理，因为获取entity的时候不依赖版本号
             * @par Original Comment:
             * 销毁函数，第一个为pool的指针，第二个为对应的entity_id
             */
            int (*destroyer)(void*,id_t);
        };

        /**
         * @brief Type-erased view shared by every component pool instance.
         * @details
         * Lets EntityManager interrogate a pool it cannot name statically (alib6
         * `ComponentPoolBase` parity) so that `has_component`, `entity_count` and
         * `clear()` work without knowing the concrete component type.
         */
        struct PoolViewBase : PoolDestroyerBase {
            /// @brief 判定实体是否挂载了该池的组件 / whether the pool holds a component for entity_id
            [[nodiscard]] virtual bool has(id_t entity_id) const noexcept = 0;
            /// @brief 池中有效存活组件数量 / number of live components in the pool
            [[nodiscard]] virtual size_t size() const noexcept = 0;
            /// @brief 清空整个组件池 / drop every component held by the pool
            virtual void clear() = 0;
        };
    }

    /**
     * @brief Component pool combining LinearStorage with an id->slot map and a type-erased destroyer.
     * @tparam T 组件类型 / component type
     * @par Original Comment:
     * 组件池
     */
    template<class T> struct ALIB5_API ComponentPool : public detail::PoolViewBase {
        /// @brief 具体的组件数据 / linear storage backing the components
        detail::LinearStorage<T> data;
        /// @brief 组件与 entity id 之间对应的映射 / mapping from entity id to component slot
        std::pmr::unordered_map<id_t,size_t> mapper;
        /// @brief 池子使用的内存资源 / memory resource backing the pool
        std::pmr::memory_resource* mem_res;

        /**
         * @brief Initialize the component pool with an optional reservation size.
         * @param pool_reserve_size 预留大小 / reservation size for the underlying storage
         * @param mem 池子与映射表使用的内存资源 / memory resource for storage and mapper
         * @par Original Comment:
         * 初始化组件池
         */
        inline ComponentPool(size_t pool_reserve_size = 0,
            std::pmr::memory_resource * mem = std::pmr::get_default_resource())
        :data(pool_reserve_size,mem,mem)
        ,mapper(mem)
        ,mem_res(mem){
            destroyer = nullptr;
        }

        /// @brief 判定实体是否挂载了组件 / whether the pool holds a component for entity_id
        [[nodiscard]] inline bool has(id_t entity_id) const noexcept override {
            return mapper.find(entity_id) != mapper.end();
        }

        /// @brief 池中有效存活组件数量 / number of live components in the pool
        [[nodiscard]] inline size_t size() const noexcept override {
            return data.occupied_count();
        }

        /**
         * @brief Drop every component held by the pool.
         * @note alib6 parity: components declaring cleanup() get the hook invoked before the
         * backing storage is wiped.
         */
        inline void clear() override {
            if constexpr(ComponentTraits<T>::cleanup){
                for(auto & [eid,slot] : mapper){
                    data[slot].cleanup();
                }
            }
            data.clear();
            mapper.clear();
        }

        /**
         * @brief Look up the slot index backing the given entity id.
         * @return 槽位索引，找不到返回nullopt / slot index or nullopt
         */
        [[nodiscard]] inline std::optional<size_t> try_get_slot(id_t entity_id) const noexcept{
            auto it = mapper.find(entity_id);
            if(it == mapper.end())return std::nullopt;
            return it->second;
        }
    };
}

#endif
