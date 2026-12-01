/**
 * @file entity_manager.h
 * @brief Entity manager maintaining entities, component pools and dependency injection. / 实体管理
 * @author aaaa0ggmc
 * @date 2026/12/01
 * @version 5.0
 * @copyright Copyright(c) 2026
 */
#ifndef ALIB_EM_H_INCLUDED
#define ALIB_EM_H_INCLUDED
#include <alib5/ecs/entity.h>
#include <alib5/ecs/component_pool.h>
#include <alib5/ecs/linear_storage.h>
#include <alib5/ecs/cycle_checker.h>
#include <alib5/ecs/component_concepts.h>
#include <alib5/aref.h>
#include <alib5/adebug.h>
#include <memory>
#include <memory_resource>
#include <tuple>

namespace alib5::ecs{
    class EntityWrapper;

    /**
     * @brief Entity manager owning component pools and a linear entity store with slot reuse. / 实体管理器，持有组件池与支持槽位复用的线性实体存储。
     * @start-date 2025/11/27
     * @note PMR & Thread-safety / 内存与线程安全:
     *       All entity storage, component pools, and pool objects themselves are allocated from the
     *       injected `mem` (`std::pmr::memory_resource*`). Not thread-safe; concurrent entity/component
     *       mutations require external synchronization.
     * @par Original Comment:
     * 实体管理器
     */
    struct ALIB5_API EntityManager{
    private:
        friend class EntityWrapper;
        /// @brief 组件池的删除器：同时负责析构与按同一 memory_resource 归还对象内存
        struct PoolDeleter {
            std::pmr::memory_resource* mem { nullptr };
            void (*destroy)(void*, std::pmr::memory_resource*) { nullptr };
            void operator()(void* ptr) const {
                if(ptr && destroy) destroy(ptr, mem);
            }
        };
        /// @brief 类型擦除的组件池指针 / type-erased pool pointer
        using PoolPtr = std::unique_ptr<void, PoolDeleter>;
        /// @brief 组件池 / per-type component pools keyed by type hash
        std::pmr::unordered_map<uint64_t, PoolPtr> component_pool;
        /// @brief 存储实体的线性存储池 / linear storage of entities
        detail::LinearStorage<Entity> entities;
        /// @brief 最大的id,id从1开始 / maximum allocated id, ids start at 1
        id_t id_max;
        /// @brief 创建新的组件池子的时候预留的组件数量 / reservation size for newly created pools
        size_t pool_reserve_size;
        /// @brief 管理器以及所有组件池使用的内存资源 / memory resource for pools and entity storage
        std::pmr::memory_resource* mem_res;

        /**
         * @brief Look up the component pool for type T without bounds checks.
         * @return 组件池，找不到返回nullptr / pool pointer or nullptr if missing
         * @par Original Comment:
         * 获取对应类型的对应组件池
         */
        template<class T> ComponentPool<T>* get_component_pool_unsafe() const {
            auto it = component_pool.find(typeid(T).hash_code());
            if(it == component_pool.end())return nullptr;
            return (ComponentPool<T>*)it->second.get();
        }

        /**
         * @brief Destruct a pool and return its storage to the manager's memory resource.
         * @note 与 alib6 一致：组件池对象本身也由 mem_res 分配，不落全局堆。
         */
        template<class T> inline static void component_pool_destroyer(void* ptr,
            std::pmr::memory_resource* mem){
            auto* pool = static_cast<T*>(ptr);
            pool->~T();
            mem->deallocate(pool, sizeof(T), alignof(T));
        }

        /**
         * @brief Resolve the component pool and slot index for the given entity.
         * @param e 对应的entity / owning entity
         * @param[out] index component的索引 / output slot index
         * @param[out] p 对应组件池的类型，找不到组件池返回nullptr，找不到component则设置索引为size_t::max / output pool pointer
         * @par Original Comment:
         * 获取对应component
         */
        template<class T> void get_component_impl(const Entity & e,size_t& index,ComponentPool<T>* &p) const {
            p = get_component_pool_unsafe<T>();
            if(!p)return;
            auto it = p->mapper.find(e.id);
            if(it == p->mapper.end()){
                index = std::numeric_limits<size_t>::max();
            }else{
                index = it->second;
            }
        }
    public:
        /// @brief 获取对应的安全引用 / alias for a safe reference to a component of type T
        template<class T> using ref_t = alib5::ecs::ref_t<T>;

        /// @brief 管理器使用的内存资源 / memory resource backing this manager
        [[nodiscard]] inline std::pmr::memory_resource* get_allocator() const noexcept {
            return mem_res;
        }

        /**
         * @brief Construct an EntityManager with optional entity and pool reservation sizes.
         * @param entity_reserve_size 实体预留数量 / reservation for the entity storage
         * @param pool_res 池子预留数量 / reservation applied to each new component pool
         * @param mem 内存资源 / memory resource injected into every container
         * @par Original Comment:
         * 构造实体表
         */
        inline EntityManager(size_t entity_reserve_size = 0,size_t pool_res = 0,
            std::pmr::memory_resource * mem = std::pmr::get_default_resource())
        :component_pool(mem)
        ,entities(entity_reserve_size,mem,mem){
            pool_reserve_size = pool_res;
            id_max = 0;
            mem_res = mem;
        }

        /**
         * @brief Determine whether the entity handle is still alive in this manager.
         * @param e 实体 / entity handle
         * @return true表示id有效、槽位被占用且版本号匹配 / true when the handle is live
         * @par Original Comment:
         * 判断实体是否有效（id有效、槽位占用中、版本号匹配）
         * @note alib6 parity: previously only `EntityWrapper::set_entity` performed this check,
         * so raw `Entity` handles had no validity story at all.
         */
        [[nodiscard]] inline bool is_valid(const Entity & e) const noexcept {
            if(e.id == 0 || e.id > entities.size())return false;
            // available_bits 约定：1 = 空闲槽位，0 = 占用（见 LinearStorage::remove 置位、
            // next_free_with_index 复位、for_each 只遍历 0 位）。占用中的槽位才可能是
            // 有效实体；空闲槽位一律判无效，再比对版本号排除过期句柄。
            if(entities.available_bits.get(e.id - 1))return false;
            return entities[e.id - 1].version == e.version;
        }

        /**
         * @brief Resolve the latest live handle for the given entity id.
         * @param eid 实体id / entity id
         * @return 最新句柄，找不到返回null实体 / latest handle or Entity::null()
         */
        [[nodiscard]] inline Entity get_entity_by_id(id_t eid) const noexcept {
            if(eid == 0 || eid > entities.size())return Entity::null();
            if(entities.available_bits.get(eid - 1))return Entity::null();
            return entities[eid - 1];
        }

        /**
         * @brief Create a new entity, reusing a free slot when one is available.
         * @return 实体 / newly created entity
         * @par Original Comment:
         * 创建一个新的实体
         */
        inline Entity create_entity(){
            if(entities.free_elements.empty()){
                // 从这里可以看到entities的id是和LinearStorage的index基本对齐的 index = id - 1
                return entities.next(++id_max);
            }else{
                return entities.next_free();
            }
        }

        /**
         * @brief Destroy an entity and remove it from every component pool.
         * @param e 实体，只看id / entity (only id is consulted)
         * @note alib6 parity: the first thing this does is `if (!is_valid(e)) return;`.
         * A stale handle used to destroy whatever entity now occupies the recycled slot
         * (and `Entity::null()` turned into `remove(SIZE_MAX)`, an out-of-bounds write).
         * @par Original Comment:
         * 销毁实体
         */
        inline void destroy_entity(const Entity & e){
            if(!is_valid(e))return;
            for(auto & ref_comp : component_pool){
                //@Note: its data is not usable!!!
                auto cp = (ref_comp.second.get());
                auto destroyer = ((detail::PoolDestroyerBase*)cp)->destroyer;
                // 孩子们，我可能会崩溃吗，应该不可能吧
                destroyer(cp,e.id);
            }
            entities.remove(e.id - 1);
        }

        /// @brief 获取当前实体池子的大小 / return the number of slots in the entity pool
        inline size_t get_entity_pool_size() const {
            return entities.size();
        }

        /**
         * @brief Return the number of live entities owned by this manager.
         * @par Original Comment:
         * 当前有效存活的实体总数
         */
        [[nodiscard]] inline size_t entity_count() const noexcept {
            return entities.occupied_count();
        }

        /**
         * @brief Drop every entity and clear all component pools.
         * @par Original Comment:
         * 清空所有实体与组件池数据
         */
        inline void clear(){
            for(auto & ref_comp : component_pool){
                auto view = static_cast<detail::PoolViewBase*>(ref_comp.second.get());
                view->clear();
            }
            entities.clear();
            id_max = 0;
        }

        /**
         * @brief Create (or reuse) a component pool for type T and return its pointer.
         * @return 组件池的指针，保证不为nullptr / non-null pool pointer
         * @par Original Comment:
         * 添加一个新的组件池
         */
        template<class T> inline ComponentPool<T>* add_component_pool(){
            auto hash_code = typeid(T).hash_code();
            auto it = component_pool.find(hash_code);

            if(it != component_pool.end()){
                return (ComponentPool<T>*)it->second.get();
            }
            void* raw = mem_res->allocate(sizeof(ComponentPool<T>), alignof(ComponentPool<T>));
            auto* pool = ::new (raw) ComponentPool<T>(pool_reserve_size, mem_res);
            auto iter = component_pool.emplace(hash_code,
                PoolPtr(pool, PoolDeleter{mem_res, &EntityManager::component_pool_destroyer<ComponentPool<T>>})
            );
            pool->destroyer = [](void * pobj,id_t entity_id)->int{
                ComponentPool<T> & obj = *(ComponentPool<T>*)(pobj);
                auto it = obj.mapper.find(entity_id);
                if(it == obj.mapper.end())return -1;
                if constexpr(ComponentTraits<T>::cleanup){
                    // 你是有非销毁不可的理由吗？
                    obj.data.data[it->second].cleanup();
                }
                if constexpr(ComponentTraits<T>::bind){
                    obj.data.data[it->second].bind(Entity::null());
                }
                obj.data.remove(it->second);
                obj.mapper.erase(it);
                return 0;
            };
            return pool;
        }

        /**
         * @brief Ensure a component pool exists and return a reference to it.
         * @tparam T 组件类型 / component type
         * @return 组件池的指针，保证不为nullptr / non-null pool reference
         * @par Original Comment:
         * 确保并获取对应类型的组件池
         */
        template<class T> inline ComponentPool<T>& get_or_create_pool(){
            // 实际调用原来的 add_component_pool 或将实现移动到这里
            return *add_component_pool<T>();
        }

        /**
         * @brief Look up the component pool for type T.
         * @return 组件池，找不到返回nullptr / pool pointer or nullptr if missing
         * @par Original Comment:
         * 获取对应类型的对应组件池
         */
        template<class T> inline ComponentPool<T>* get_component_pool(){
            return get_component_pool_unsafe<T>();
        }

        /// @brief 获取持有的entity线性存储 / access the underlying entity storage
        inline auto& get_entities_storage(){
            return entities;
        }

        /**
         * @brief Determine whether the entity carries a component of type T.
         * @param e 实体 / owning entity
         * @return true表示挂载了对应组件 / true when the component is attached
         */
        template<class T> [[nodiscard]] inline bool has_component(const Entity & e) const noexcept {
            if(!is_valid(e))return false;
            auto * p = get_component_pool_unsafe<T>();
            if(!p)return false;
            return p->has(e.id);
        }

        /**
         * @brief Get a raw pointer to the component of type T attached to entity e.
         * @param e 实体 / owning entity
         * @return 指针，nullptr表示没找到 / pointer or nullptr if not found
         * @note alib6 parity: `is_valid` is checked first. Without it a stale handle could
         * read the component now owned by whoever recycled the slot.
         * @par Original Comment:
         * 获取实体原始的组件数据
         */
        template<class T> T* get_component_raw(const Entity & e){
            if(!is_valid(e))return nullptr;
            size_t index;
            ComponentPool<T> * p;
            get_component_impl<T>(e,index,p);
            if(p && index != std::numeric_limits<size_t>::max())return &((*p).data.data[index]);
            else return nullptr;
        }

        /**
         * @brief Get a safe reference to the component of type T attached to entity e.
         * @param e 实体 / owning entity
         * @return nullopt表示没有对应组件，否则返回组件的安全引用 / optional safe reference
         * @par Original Comment:
         * 获取对应实体对应组件的安全引用
         */
        template<class T> std::optional<ref_t<T>> get_component(const Entity & e){
            if(!is_valid(e))return std::nullopt;
            size_t index;
            ComponentPool<T> * p;
            get_component_impl<T>(e,index,p);
            if(p && index != std::numeric_limits<size_t>::max())return ref((p->data),index);
            else return std::nullopt;
        }

        /**
         * @brief Attach a new component of type T to entity e, handling dependency injection and cycle detection.
         * @tparam T 添加的类型 / component type to add
         * @tparam Tuo 目前的组件链条 / current dependency chain
         * @param e 对应的实体 / owning entity
         * @param ...args 组件T的构造函数，遗憾的是依赖的类型只能使用空参数的构造函数 / constructor arguments for T
         * @return 对应的安全引用，语义上保证非空 / non-null safe reference
         * @note alib6 parity: `panic_if(!is_valid(e), ...)`. Attaching to a stale or null handle
         * used to silently plant a component on whatever entity id happened to match.
         * @par Original Comment:
         * 添加一个新的组件，支持依赖也进行添加，会识别循环依赖
         */
        template<class T,class Tuo = ComponentStack<> ,class... Args> EntityManager::ref_t<T> add_component(const Entity & e,Args&&... args){
            panic_if(!is_valid(e),"EntityManager::add_component called on invalid or destroyed Entity!");
            ComponentPool<T> * p = add_component_pool<T>();
            auto it = p->mapper.find(e.id);
            if(it != p->mapper.end())return ref(p->data,it->second);

            auto create = [&](auto&& deps){
                bool flag;
                size_t index;
                T & comp = p->data.try_next_with_index(flag,index,std::forward<Args>(args)...);
                if constexpr(ComponentTraits<T>::bind){
                    comp.bind(e);
                }
                /// 为了让clangd不报错，我只能这么写了。。。
                if constexpr(ComponentTraits<T>::dependency){
                    if constexpr(ComponentTraits<T>::bind_dependency){
                        comp.bind_dep(deps);
                    }
                }
                if constexpr(ComponentTraits<T>::slot_id){
                    (void)flag;
                    comp.slot(index);
                }
                p->mapper.emplace(e.id,index);
                return ref(p->data,index);
            };

            // 创建新的component
            // 依赖
            // 就算没有依赖也不得不创建一个tuple，虽然数据都是简易类型，还是有点亏
            if constexpr(ComponentTraits<T>::dependency){
                using Tuo_Next = typename Tuo::template add_t<T>;
                // 检测循环依赖
                static_assert(!Tuo_Next::template check_cycle<T>(),"Cycle dependency!");

                typename T::Dependency::deptup_t deps;
                deps = []<class... TArgs>(EntityManager & em,const Entity & e,ComponentStack<TArgs...>){
                    return std::make_tuple(
                        (em.add_component<TArgs,Tuo_Next>(e))
                    ...);
                }(*this,e,typename T::Dependency{});

                return create(deps);
            }else{
                // 具体创建
                return create(std::ignore);
            }
        }

        /**
         * @brief Result codes returned by remove_component.
         * @par Original Comment:
         * 移除组件的返回值
         */
        enum DestroyResult{
            DRSuccess  = 0, ///< 成功删除组件 / component removed successfully
            DRNoPool   = 1, ///< 没有对应的组件池 / no pool for this component type
            DRCantFind = 2  ///< 组件池找不到对应entity的mapper / entity not present in the pool
        };

        /**
         * @brief Remove the component of type T attached to entity e.
         * @tparam T 组件的类型 / component type
         * @param e 实体 / owning entity
         * @return 移除组件的结果 / result code
         * @note alib6 parity: `if (!is_valid(e)) return DRCantFind;`
         * @par Original Comment:
         * 移除对应的component
         */
        template<class T> DestroyResult remove_component(const Entity & e){
            if(!is_valid(e))return DRCantFind;
            ComponentPool<T> * p = get_component_pool_unsafe<T>();
            if(!p)return DRNoPool;
            if(p->destroyer((void*)p,e.id) == -1){
                return DRCantFind;
            }

            return DRSuccess;
        }

        /**
         * @brief Iterate over occupied components of type T invoking f for each.
         * @tparam T 组件池类型 / component type
         * @param f 函数类型 / functor invoked with each component reference
         * @par Original Comment:
         * 更新所有的非空闲的组件
         */
        template<class T,detail::FuncForEachable<T> F> inline void update(F && f){
            ComponentPool<T> * pool = get_component_pool<T>();
            if(pool){
                pool->data.for_each(std::forward<F>(f));
            }
        }


        /**
         * @brief Dispatch update(Args...) to every occupied component of type T.
         * @tparam T 组件池类型，组件内需要有update函数 / component type exposing an update member
         * @param Args update 参数 / arguments forwarded to each component's update
         * @par Original Comment:
         * 更新所有的非空闲的组件
         */
        template<class T,class... Args> inline void update(Args&&... args){
            static_assert(ComponentTraits<T>::template update<Args...>,"There is not update function in the component.");
            ComponentPool<T> * pool = get_component_pool_unsafe<T>();
            if(!pool)return;

            auto args_tuple = std::make_tuple(std::forward<Args>(args)...);

            pool->data.available_bits.for_each_skip_1_bits(
                [pool,args_tuple = std::move(args_tuple)](size_t index) mutable{
                    std::apply(
                        [&](auto&&... func_args){
                            pool->data.data[index].update(std::forward<decltype(func_args)>(func_args)...);
                        },
                        args_tuple
                    );
                },pool->data.data.size()
            );
        }

        // ==================== 多组件复合查询视图 ====================

        /**
         * @brief Build a multi-component joint query view (alib6 `EntityManager::view` parity). / 构建多组件联合查询视图。
         * @tparam ...Components 组件类型列表 / component types to query
         * @return View<Components...> 联合查询视图对象 / joint query view bound to this manager
         */
        template<class... Components> [[nodiscard]] auto view();

        /**
         * @brief Wrap an existing entity handle into a convenience wrapper. / 将已有实体句柄包装为便捷操作器。
         * @param e 实体 / entity handle
         * @return EntityWrapper 实体包装器 / convenience handle wrapper
         */
        [[nodiscard]] EntityWrapper wrap(const Entity & e);

        /**
         * @brief Create a new entity and return it wrapped in an `EntityWrapper`. / 创建新实体并返回其便捷包装器。
         * @return EntityWrapper 绑定新实体的包装器 / wrapper owning the newly created entity handle
         */
        [[nodiscard]] EntityWrapper create_wrapper();
    };

    /**
     * @brief Convenience handle wrapper around an EntityManager-owned entity providing component accessors. / 面向 EntityManager 实体的便捷句柄包装器。
     * @note Does NOT destroy the entity on destruction; call `destroy()` explicitly when entity lifetime should end. / 析构不会自动销毁实体，如需销毁请显式调用 `destroy()`。
     * @note PMR & Thread-safety / 内存与线程安全: Holds a non-owning reference to `EntityManager`; shares the manager's PMR allocator and thread-safety requirements.
     * @par Original Comment:
     * 实体的wrapper
     */
    struct ALIB5_API EntityWrapper{
    private:
        /// @brief 实体管理 / owning EntityManager
        EntityManager & em;
        /// @brief 实体 / wrapped entity
        Entity e;
    public:
        /// @brief 获取实体 / return the wrapped entity
        Entity get_entity(){
            return e;
        }

        /**
         * @brief Construct a wrapper that creates a fresh entity in the given manager.
         * @param manager 对应的manager / owning EntityManager
         * @par Original Comment:
         * 实体的wrapper
         */
        EntityWrapper(EntityManager & manager):em(manager){
            e = manager.create_entity();
        }

        /**
         * @brief Wrap an existing entity, validating it via set_entity.
         * @param et 实体引用 / entity to wrap
         * @par Original Comment:
         * 从已经存在的实体进行包装吗，其实会更新版本号码
         */
        EntityWrapper(EntityManager & manager,const Entity & et):em(manager){
            set_entity(et);
        }

        /// @brief 检查当前的实体是否为空 / return true when the wrapped entity is null
        bool is_null(){
            return e.id == 0;
        }

        /// @brief 检查当前实体是否依然有效 / whether the wrapped entity is still alive
        [[nodiscard]] bool is_valid() const {
            return em.is_valid(e);
        }

        /// @brief 隐式bool转换 / explicit bool conversion reflecting is_valid()
        [[nodiscard]] explicit operator bool() const {
            return is_valid();
        }

        /// @brief 隐式转换为Entity / implicit conversion to the wrapped entity
        [[nodiscard]] operator Entity() const {
            return e;
        }

        /**
         * @brief Determine whether the wrapped entity carries a component of type T.
         * @tparam T 类型 / component type
         */
        template<class T> [[nodiscard]] bool has() const {
            return em.has_component<T>(e);
        }

        /**
         * @brief Get a raw pointer to the component of type T attached to the wrapped entity.
         * @tparam T 类型 / component type
         * @return 指针，找不到返回nullptr / pointer or nullptr
         */
        template<class T> [[nodiscard]] T* get_raw() const {
            return em.get_component_raw<T>(e);
        }

        /**
         * @brief Get a safe reference to the component of type T attached to the wrapped entity.
         * @return nullopt表示找不到组件 / optional safe reference
         * @par Original Comment:
         * 获取对应的组件
         */
        template<class T> std::optional<EntityManager::ref_t<T>> get(){
            return em.get_component<T>(e);
        }

        /**
         * @brief Attach a new component of type T to the wrapped entity.
         * @return 组件的安全引用 / safe reference to the new component
         * @par Original Comment:
         * 添加一个新的组件
         */
        template<class T,class... Args> EntityManager::ref_t<T> add(Args&&... args){
            panic_debug(!is_valid(),"EntityWrapper::add on invalid entity!");
            return em.add_component<T>(e,std::forward<Args>(args)...);
        }

        /**
         * @brief Attach multiple components at once. / 批量为实体挂载多个组件。
         * @tparam ...Cs 组件类型 / component types
         * @return 组件安全引用的tuple，无法通过std::get<基础类型>获取，可以通过 `alib5::ecs::get<基础类型>` 获取 / tuple of safe references (extract via `alib5::ecs::get<T>`)
         * @par Original Comment:
         * 添加若干组件
         */
        template<class... Cs> std::tuple<EntityManager::ref_t<Cs>...> adds(){
            panic_debug(!is_valid(),"EntityWrapper::adds on invalid entity!");
            return std::make_tuple(
                em.add_component<Cs>(e)...
            );
        }

        /**
         * @brief Remove the component of type T from the wrapped entity.
         * @tparam T 类型 / component type
         * @par Original Comment:
         * 移除组件，由于复杂度原因不支持反向依赖删除组件
         */
        template<class T> void remove(){
            panic_debug(!is_valid(),"EntityWrapper::remove on invalid entity!");
            em.remove_component<T>(e);
        }

        /**
         * @brief Rebind the wrapper to the given entity after validation.
         * @param et 实体 / entity to bind
         * @par Original Comment:
         * 设置entity，会检测entity是否有效（null&valid&version check)
         */
        void set_entity(const Entity & et){
            e = em.is_valid(et) ? et : Entity::null();
        }

        /// @brief 删除实体 / destroy the wrapped entity
        void destroy(){
            if(!is_valid())return;
            em.destroy_entity(e);
            e = Entity::null();
        }
    };

    /**
     * @brief Multi-component joint query view (alib6 `ecs::View` parity). / 多组件联合查询视图。
     *
     * @details
     * Picks the smallest matching component pool as the lead and filters every
     * candidate by the remaining pools, so iteration cost tracks the rarest component.
     * 选取存活数量最小的组件池作为主遍历驱动，再用其余组件池过滤，时间复杂度与最稀疏组件成正比。
     *
     * @tparam ...Components 待查询的组件类型列表 / component types to query
     * @note Thread-safety / 线程安全: Read-only traversal assumes no concurrent structural mutations (`add_component`, `remove_component`, `destroy_entity`) on the underlying `EntityManager`.
     */
    template<class... Components>
    struct View {
        EntityManager* em{nullptr}; ///< Non-owning pointer to the queried manager. / 所查询的 EntityManager 非拥有指针。

        /// @brief Construct a view bound to @p manager. / 构造绑定到 @p manager 的查询视图。
        constexpr explicit View(EntityManager& manager) noexcept : em(&manager) {}

        /**
         * @brief Forward iterator yielding `std::tuple<Entity, Components&...>`. / 前向迭代器，解引用产出 `std::tuple<Entity, Components&...>`。
         * @details Supports range-for structured bindings: `for (auto [e, compA, compB] : em.view<A, B>())`.
         */
        struct Iterator {
            using iterator_category = std::forward_iterator_tag;
            using difference_type = std::ptrdiff_t;
            using value_type = std::tuple<Entity, Components&...>;

            EntityManager* em{nullptr};
            std::tuple<ComponentPool<Components>*...> pools{};
            std::pmr::unordered_map<id_t, size_t>::const_iterator current_it{};
            std::pmr::unordered_map<id_t, size_t>::const_iterator end_it{};
            Entity cached_entity{};
            size_t cached_slots[sizeof...(Components) ? sizeof...(Components) : 1]{};

            Iterator() = default;

            Iterator(
                EntityManager* m,
                const std::tuple<ComponentPool<Components>*...>& p,
                std::pmr::unordered_map<id_t, size_t>::const_iterator cur,
                std::pmr::unordered_map<id_t, size_t>::const_iterator end
            ) : em(m), pools(p), current_it(cur), end_it(end) {
                advance_to_valid();
            }

            void advance_to_valid();

            [[nodiscard]] decltype(auto) operator*() const;

            Iterator& operator++() {
                if (current_it != end_it) {
                    ++current_it;
                    advance_to_valid();
                }
                return *this;
            }

            Iterator operator++(int) {
                Iterator tmp = *this;
                ++(*this);
                return tmp;
            }

            bool operator==(const Iterator& other) const noexcept {
                return current_it == other.current_it;
            }

            bool operator!=(const Iterator& other) const noexcept {
                return current_it != other.current_it;
            }
        };

        /**
         * @brief High-performance traversal supporting `func(Entity, Components&...)`, `func(Components&...)`, and `func(Entity, RefWrapper<...>)`. / 高性能遍历回调支持以上三种签名。
         * @tparam F Callback functor type. / 回调函数类型。
         * @param func Callback invoked for each matching entity. / 对每个匹配实体调用的回调。
         */
        template<class F>
        void for_each(F&& func) const {
            if(!em)return;

            std::tuple<ComponentPool<Components>*...> pools = {
                em->template get_component_pool<Components>()...
            };

            bool all_exist = ((std::get<ComponentPool<Components>*>(pools) != nullptr) && ...);
            if(!all_exist)return;

            bool any_empty = ((std::get<ComponentPool<Components>*>(pools)->size() == 0) || ...);
            if(any_empty)return;

            detail::PoolViewBase* min_pool = nullptr;
            size_t min_size = std::numeric_limits<size_t>::max();

            auto find_min = [&]<class C>(ComponentPool<C>* p) {
                if(p && p->size() < min_size) {
                    min_size = p->size();
                    min_pool = static_cast<detail::PoolViewBase*>(p);
                }
            };
            (find_min(std::get<ComponentPool<Components>*>(pools)), ...);

            if(!min_pool || min_size == 0)return;

            auto iterate_with_pool = [&]<class LeadC>(ComponentPool<LeadC>* lead_pool) {
                auto invoke_cb = [&]<size_t... Is>(
                    const Entity& ent,
                    std::index_sequence<Is...>,
                    const size_t (&slots)[sizeof...(Components) ? sizeof...(Components) : 1]
                ) {
                    if constexpr (requires { func(ent, std::get<Is>(pools)->data[slots[Is]]...); }) {
                        func(ent, std::get<Is>(pools)->data[slots[Is]]...);
                    } else if constexpr (requires { func(std::get<Is>(pools)->data[slots[Is]]...); }) {
                        func(std::get<Is>(pools)->data[slots[Is]]...);
                    } else if constexpr (requires { func(ent, ref(std::get<Is>(pools)->data, slots[Is])...); }) {
                        func(ent, ref(std::get<Is>(pools)->data, slots[Is])...);
                    }
                };

                for(const auto& [entity_id, lead_slot] : lead_pool->mapper) {
                    size_t slots[sizeof...(Components) ? sizeof...(Components) : 1]{};
                    bool matches = [&]<size_t... Is>(std::index_sequence<Is...>) {
                        auto lookup_one = [&]<size_t I, class C>(ComponentPool<C>* pool) -> bool {
                            if constexpr (std::is_same_v<C, LeadC>) {
                                slots[I] = lead_slot;
                                return true;
                            } else {
                                auto it = pool->mapper.find(entity_id);
                                if(it == pool->mapper.end())return false;
                                slots[I] = it->second;
                                return true;
                            }
                        };
                        return (lookup_one.template operator()<Is>(std::get<Is>(pools)) && ...);
                    }(std::index_sequence_for<Components...>{});
                    if(!matches)continue;

                    Entity ent = em->get_entity_by_id(entity_id);
                    if(ent.is_null())continue;

                    invoke_cb(ent, std::index_sequence_for<Components...>{}, slots);
                }
            };

            bool executed = false;
            auto try_lead = [&]<class C>(ComponentPool<C>* p) {
                if(!executed && static_cast<detail::PoolViewBase*>(p) == min_pool) {
                    iterate_with_pool.template operator()<C>(p);
                    executed = true;
                }
            };
            (try_lead(std::get<ComponentPool<Components>*>(pools)), ...);
        }

        /// @brief Number of entities matching the query.
        [[nodiscard]] size_t count() const {
            size_t total = 0;
            for_each([&](const auto&...) { ++total; });
            return total;
        }

        /// @brief Whether the query matches nothing.
        [[nodiscard]] bool empty() const { return count() == 0; }

        /// @brief 范围 for 起点 / range-for begin (alib6 parity)
        [[nodiscard]] Iterator begin() const;

        /// @brief 范围 for 终点 / range-for end (alib6 parity)
        [[nodiscard]] Iterator end() const;

    private:
        static auto select_min_pool_range(
            const std::tuple<ComponentPool<Components>*...>& pools,
            bool is_begin
        ) {
            using it_t = std::pmr::unordered_map<id_t, size_t>::const_iterator;
            detail::PoolViewBase* min_pool = nullptr;
            size_t min_size = std::numeric_limits<size_t>::max();
            it_t cur{};
            it_t last{};

            auto check_pool = [&]<class C>(ComponentPool<C>* p) {
                if(p && p->size() < min_size) {
                    min_size = p->size();
                    min_pool = static_cast<detail::PoolViewBase*>(p);
                }
            };
            (check_pool(std::get<ComponentPool<Components>*>(pools)), ...);

            bool picked = false;
            auto extract = [&]<class C>(ComponentPool<C>* p) {
                if(!picked && p && static_cast<detail::PoolViewBase*>(p) == min_pool) {
                    cur = is_begin ? p->mapper.begin() : p->mapper.end();
                    last = p->mapper.end();
                    picked = true;
                }
            };
            (extract(std::get<ComponentPool<Components>*>(pools)), ...);
            return std::pair{cur, last};
        }
    };

    template<class... Components>
    auto EntityManager::view() {
        return View<Components...>(*this);
    }

    //// View::Iterator 具体实现（alib6 manager.cppm 回移） ////
    template<class... Components>
    void View<Components...>::Iterator::advance_to_valid() {
        while (current_it != end_it) {
            id_t eid = current_it->first;
            bool matches = [&]<size_t... Is>(std::index_sequence<Is...>) {
                auto lookup_one = [&]<size_t I, class C>(ComponentPool<C>* pool) -> bool {
                    if(!pool)return false;
                    auto it = pool->mapper.find(eid);
                    if(it == pool->mapper.end())return false;
                    cached_slots[I] = it->second;
                    return true;
                };
                return (lookup_one.template operator()<Is>(std::get<Is>(pools)) && ...);
            }(std::index_sequence_for<Components...>{});

            if (matches && em) {
                cached_entity = em->get_entity_by_id(eid);
                if (!cached_entity.is_null()) {
                    break;
                }
            }
            ++current_it;
        }
    }

    template<class... Components>
    decltype(auto) View<Components...>::Iterator::operator*() const {
        return [&]<size_t... Is>(std::index_sequence<Is...>) {
            return std::tuple<Entity, Components&...>(
                cached_entity,
                std::get<Is>(pools)->data[cached_slots[Is]]...
            );
        }(std::index_sequence_for<Components...>{});
    }

    template<class... Components>
    typename View<Components...>::Iterator View<Components...>::begin() const {
        if (!em || sizeof...(Components) == 0) return end();
        std::tuple<ComponentPool<Components>*...> pools = {
            em->template get_component_pool<Components>()...
        };
        bool all_exist = ((std::get<ComponentPool<Components>*>(pools) != nullptr) && ...);
        if (!all_exist) return end();
        bool any_empty = ((std::get<ComponentPool<Components>*>(pools)->size() == 0) || ...);
        if (any_empty) return end();

        auto [cur, last] = select_min_pool_range(pools, true);
        return Iterator(em, pools, cur, last);
    }

    template<class... Components>
    typename View<Components...>::Iterator View<Components...>::end() const {
        if (!em || sizeof...(Components) == 0) return Iterator();
        std::tuple<ComponentPool<Components>*...> pools = {
            em->template get_component_pool<Components>()...
        };
        bool all_exist = ((std::get<ComponentPool<Components>*>(pools) != nullptr) && ...);
        if (!all_exist) return Iterator();
        bool any_empty = ((std::get<ComponentPool<Components>*>(pools)->size() == 0) || ...);
        if (any_empty) return Iterator();

        auto [cur, last] = select_min_pool_range(pools, false);
        return Iterator(em, pools, cur, last);
    }

    inline EntityWrapper EntityManager::wrap(const Entity& e) {
        return EntityWrapper(*this, e);
    }

    inline EntityWrapper EntityManager::create_wrapper() {
        return EntityWrapper(*this);
    }

    /**
     * @brief Extract a safe reference of type T from an rvalue tuple returned by adds().
     * @tparam T 类型 / target component type
     * @tparam ...Ts 返回的tuple中的类型表，为RefWrapper<X>... / tuple element types
     * @param t 对应的右值tuple / rvalue tuple
     * @return 对应的安全引用 / extracted safe reference
     * @par Original Comment:
     * 获取adds返回的tuple对应位置的引用
     */
    template<class T,class... Ts> inline EntityManager::ref_t<T>
        get(std::tuple<EntityManager::ref_t<Ts>...> && t){
            return std::move(std::get<EntityManager::ref_t<T>>(t));
    }

    /**
     * @brief Extract a safe reference of type T from an lvalue tuple returned by adds().
     * @tparam T 类型 / target component type
     * @tparam ...Ts 返回的tuple中的类型表，为RefWrapper<X>... / tuple element types
     * @param t 对应的左值tuple / lvalue tuple
     * @return 对应的安全引用 / extracted safe reference
     * @par Original Comment:
     * 获取adds返回的tuple对应位置的引用
     */
    template<class T,class... Ts> inline EntityManager::ref_t<T>&
        get(std::tuple<EntityManager::ref_t<Ts>...> & t){
            return std::get<EntityManager::ref_t<T>>(t);
    }

    /// @brief 简易包装 / convenience alias for EntityManager::ref_t
    template<class T> using ref_t = EntityManager::ref_t<T>;
}

#endif
