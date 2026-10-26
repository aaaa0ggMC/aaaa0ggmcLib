/**
 * @file test_ecs.cpp
 * @brief alib5 ECS 回移行为回归测试 (ALib5)
 *
 * 覆盖从 alib6 回移时已核实的缺陷：
 *  - 缺陷 2：destroy_entity 缺 is_valid 前置校验（过期句柄销毁复用槽位的新实体 /
 *    Entity::null() 造成 remove(SIZE_MAX) 越界）。
 *  - 缺陷 3：组件访问链路缺 is_valid（add/get_raw/get/has/remove）。
 *  - 缺陷 7：LinearStorage::remove 缺 index >= size() 的 release 安全边界检查。
 *  - 缺陷 11：FreelistLinearStorage::clear() 漏 d_cleanup，且缺 occupied_count()。
 *
 * 同时覆盖回移新增的公开 API：EntityManager::is_valid / entity_count /
 * has_component / get_entity_by_id / clear / view / wrap / create_wrapper，
 * 以及 Entity::is_null/is_valid、EntityWrapper::is_valid/has/get_raw。
 */
#include <gtest/gtest.h>
#include <alib5/aecs.h>
#include <alib5/astorage.h>
#include "pmr_tracker.h"
#include <limits>
#include <sstream>
#include <string>
#include <vector>

namespace {

    struct Health_ {
        int value {0};
    };

    struct Position {
        float x{0.0f};
        float y{0.0f};
    };

    struct Velocity {
        float vx{0.0f};
        float vy{0.0f};
    };

    /// 带 cleanup / bind / slot 注入的组件，用于验证生命周期钩子。
    struct CleanableTag : public alib5::ecs::IBindEntity, public alib5::ecs::ISlotComponent {
        std::string name;
        static inline int cleanup_count{0};

        CleanableTag(std::string n = "") : name(std::move(n)) {}

        void cleanup() {
            ++cleanup_count;
            name.clear();
        }
    };

    /// 依赖注入组件：依赖 Position 与 Velocity。
    struct PhysicsBody {
        using Dependency = alib5::ecs::ComponentStack<Position, Velocity>;

        float mass{1.0f};
        bool bound_deps{false};

        void bind_dep(typename Dependency::deptup_t& deps) {
            bound_deps = true;
            auto& pos_ref = alib5::ecs::get<Position>(deps);
            auto& vel_ref = alib5::ecs::get<Velocity>(deps);
            EXPECT_TRUE(pos_ref.valid());
            EXPECT_TRUE(vel_ref.valid());
        }
    };

    struct Particle {
        float life{100.0f};

        void update(float dt) {
            life -= dt;
        }
    };

    /// d_cleanup 计数器，用于验证 storage clear/remove 钩子（缺陷 11）。
    struct CleanupCounter {
        int id{0};
        static inline int d_cleanup_count{0};

        void d_cleanup() { ++d_cleanup_count; }
    };

} // namespace

using namespace alib5::ecs;

// ==================== 实体句柄基础 ====================

TEST(ECSPort, EntityBasicsAndNullHelpers) {
    Entity e1(1, 0);
    Entity e2(1, 0);
    Entity e3(2, 0);
    Entity null_e = Entity::null();

    EXPECT_EQ(e1.id, e2.id);
    EXPECT_EQ(e1.version, e2.version);
    EXPECT_NE(e1.id, e3.id);

    // alib6 回移的新增 API
    EXPECT_TRUE(e1.is_valid());
    EXPECT_FALSE(e1.is_null());
    EXPECT_FALSE(null_e.is_valid());
    EXPECT_TRUE(null_e.is_null());
    EXPECT_EQ(static_cast<bool>(null_e), false);
    EXPECT_EQ(static_cast<bool>(e1), true);
}

// ==================== 缺陷 2：destroy_entity 的 is_valid 前置校验 ====================

TEST(ECSPort, DestroyStaleHandleKeepsRecycledEntityAlive) {
    EntityManager em;
    Entity first = em.create_entity();
    em.add_component<Health_>(first);

    ASSERT_TRUE(em.is_valid(first));
    ASSERT_EQ(em.entity_count(), 1u);

    em.destroy_entity(first);
    EXPECT_FALSE(em.is_valid(first));
    EXPECT_EQ(em.entity_count(), 0u);

    // 槽位复用：新句柄 id 相同、版本号递增
    Entity reused = em.create_entity();
    ASSERT_EQ(reused.id, first.id);
    EXPECT_NE(reused.version, first.version);
    ASSERT_TRUE(em.is_valid(reused));

    em.add_component<Health_>(reused);

    // 关键回归点：用过期句柄销毁，绝不能连带毁掉复用槽位上的新实体。
    em.destroy_entity(first);
    EXPECT_TRUE(em.is_valid(reused));
    EXPECT_EQ(em.entity_count(), 1u);
    EXPECT_NE(em.get_component_raw<Health_>(reused), nullptr);
}

TEST(ECSPort, DestroyNullHandleIsANoOp) {
    EntityManager em;
    Entity live = em.create_entity();
    em.add_component<Health_>(live);

    // Entity::null() 的 id 为 0，历史上会走 remove(SIZE_MAX) 越界。
    em.destroy_entity(Entity::null());

    EXPECT_TRUE(em.is_valid(live));
    EXPECT_EQ(em.entity_count(), 1u);
    EXPECT_NE(em.get_component_raw<Health_>(live), nullptr);

    // 越界 id 同样必须安全早退。
    em.destroy_entity(Entity{live.id + 1000, 0});
    EXPECT_TRUE(em.is_valid(live));
}

// ==================== 缺陷 3：组件访问链路的 is_valid ====================

TEST(ECSPort, ComponentAccessRejectsStaleAndNullHandles) {
    EntityManager em;
    Entity live = em.create_entity();
    em.add_component<Health_>(live);

    Entity stale = live;
    em.destroy_entity(live);
    Entity recycled = em.create_entity();
    em.add_component<Health_>(recycled);

    // 过期句柄：查询一律安全失败，绝不能读到别人的组件。
    EXPECT_FALSE(em.has_component<Health_>(stale));
    EXPECT_EQ(em.get_component_raw<Health_>(stale), nullptr);
    EXPECT_FALSE(em.get_component<Health_>(stale).has_value());
    EXPECT_EQ(em.remove_component<Health_>(stale), EntityManager::DRCantFind);

    // null 句柄：release 下曾能给 id 0 挂上幽灵组件 / 读到幽灵数据。
    Entity null_e = Entity::null();
    EXPECT_FALSE(em.has_component<Health_>(null_e));
    EXPECT_EQ(em.get_component_raw<Health_>(null_e), nullptr);
    EXPECT_FALSE(em.get_component<Health_>(null_e).has_value());
    EXPECT_EQ(em.remove_component<Health_>(null_e), EntityManager::DRCantFind);

    // 复用槽位上的实体必须完好无损。
    EXPECT_TRUE(em.has_component<Health_>(recycled));
    EXPECT_NE(em.get_component_raw<Health_>(recycled), nullptr);
}

TEST(ECSPort, AddComponentOnInvalidHandlePanics) {
    EntityManager em;
    Entity live = em.create_entity();
    Entity stale = live;
    em.destroy_entity(live);
    Entity recycled = em.create_entity();

    // alib6 用 panic_if(!is_valid(e)) 阻止把组件挂到复用槽位的实体上。
    ASSERT_DEATH({
        em.add_component<Health_>(stale);
    }, "invalid or destroyed Entity");

    ASSERT_DEATH({
        em.add_component<Health_>(Entity::null());
    }, "invalid or destroyed Entity");

    // 上面的尝试没有污染任何状态。
    EXPECT_TRUE(em.is_valid(recycled));
    EXPECT_FALSE(em.has_component<Health_>(recycled));
}

// ==================== 缺陷 7：LinearStorage::remove 越界 ====================

TEST(ECSPort, LinearStorageRemoveRejectsOutOfRangeIndex) {
    using alib5::ecs::detail::LinearStorage;
    LinearStorage<int> storage;

    storage.next(1);
    storage.next(2);
    ASSERT_EQ(storage.size(), 2u);

    // 合法移除必须照常工作。
    storage.remove(0);
    EXPECT_TRUE(storage.is_free(0));
    EXPECT_TRUE(storage.is_occupied(1));
    EXPECT_EQ(storage.occupied_count(), 1u);
    EXPECT_EQ(storage.free_count(), 1u);

    // 越界索引必须 panic（release 下也生效），而不是写坏 bitset / 污染空闲列表。
    ASSERT_DEATH({
        storage.remove(2);
    }, "out of bounds");

    ASSERT_DEATH({
        storage.remove(std::numeric_limits<size_t>::max());
    }, "out of bounds");

    // 状态未被破坏。
    EXPECT_EQ(storage.occupied_count(), 1u);
    EXPECT_EQ(storage.free_count(), 1u);
}

// ==================== 缺陷 11：clear 漏 d_cleanup + occupied_count ====================

TEST(ECSPort, StorageClearInvokesDataCleanupHook) {
    using alib5::storage::FreelistLinearStorage;
    CleanupCounter::d_cleanup_count = 0;

    {
        FreelistLinearStorage<CleanupCounter> storage;
        storage.next(CleanupCounter{1});
        storage.next(CleanupCounter{2});
        storage.next(CleanupCounter{3});

        storage.remove(1);
        EXPECT_EQ(CleanupCounter::d_cleanup_count, 1);
        EXPECT_EQ(storage.occupied_count(), 2u);
        EXPECT_EQ(storage.free_count(), 1u);

        storage.clear();
        // 剩下的槽位 0 与 2 必须在 clear 时收到 d_cleanup。
        EXPECT_EQ(CleanupCounter::d_cleanup_count, 3);
        EXPECT_EQ(storage.occupied_count(), 0u);
        EXPECT_EQ(storage.free_count(), 0u);
        EXPECT_EQ(storage.size(), 0u);
    }
}

TEST(ECSPort, FreelistStorageOccupiedCountAcrossReuse) {
    using alib5::storage::FreelistLinearStorage;
    FreelistLinearStorage<std::string> storage;

    for (int i = 0; i < 4; ++i) storage.next("payload");
    EXPECT_EQ(storage.occupied_count(), 4u);
    EXPECT_EQ(storage.free_count(), 0u);

    storage.remove(1);
    storage.remove(3);
    EXPECT_EQ(storage.occupied_count(), 2u);
    EXPECT_EQ(storage.free_count(), 2u);

    bool is_new = false;
    storage.try_next(is_new, "reused");
    EXPECT_FALSE(is_new);
    EXPECT_EQ(storage.occupied_count(), 3u);
    EXPECT_EQ(storage.free_count(), 1u);

    storage.try_next(is_new, "reused");
    EXPECT_FALSE(is_new);
    EXPECT_EQ(storage.occupied_count(), 4u);

    storage.try_next(is_new, "fresh");
    EXPECT_TRUE(is_new);
    EXPECT_EQ(storage.occupied_count(), 5u);
    EXPECT_EQ(storage.free_count(), 0u);
}

// ==================== 回移的公开 API 行为 ====================

TEST(ECSPort, EntityCountTracksLifecycle) {
    EntityManager em;
    EXPECT_EQ(em.entity_count(), 0u);

    Entity e1 = em.create_entity();
    Entity e2 = em.create_entity();
    EXPECT_EQ(em.entity_count(), 2u);

    em.destroy_entity(e1);
    EXPECT_EQ(em.entity_count(), 1u);

    Entity e3 = em.create_entity();
    EXPECT_EQ(e3.id, e1.id);
    EXPECT_EQ(em.entity_count(), 2u);

    em.clear();
    EXPECT_EQ(em.entity_count(), 0u);
    EXPECT_FALSE(em.is_valid(e2));
    EXPECT_FALSE(em.is_valid(e3));

    Entity after_clear = em.create_entity();
    EXPECT_EQ(after_clear.id, 1u);
    EXPECT_EQ(after_clear.version, 0u);
}

TEST(ECSPort, GetEntityByIdResolvesLatestHandle) {
    EntityManager em;
    Entity e = em.create_entity();
    em.destroy_entity(e);

    EXPECT_TRUE(em.get_entity_by_id(0).is_null());
    EXPECT_TRUE(em.get_entity_by_id(e.id).is_null());
    EXPECT_TRUE(em.get_entity_by_id(e.id + 100).is_null());

    Entity reused = em.create_entity();
    Entity latest = em.get_entity_by_id(reused.id);
    EXPECT_EQ(latest.id, reused.id);
    EXPECT_EQ(latest.version, reused.version);
}

TEST(ECSPort, ComponentLifecycleAndCleanupHook) {
    CleanableTag::cleanup_count = 0;
    EntityManager em;
    Entity e = em.create_entity();

    auto pos_ref = em.add_component<Position>(e, 10.0f, 20.0f);
    EXPECT_EQ(pos_ref->x, 10.0f);
    EXPECT_EQ(pos_ref->y, 20.0f);

    auto tag_ref = em.add_component<CleanableTag>(e, "TestEntity");
    EXPECT_EQ(tag_ref->name, "TestEntity");
    EXPECT_EQ(tag_ref->get_bound(), e);
    EXPECT_EQ(tag_ref->get_slot(), 0u);

    EXPECT_TRUE(em.has_component<Position>(e));
    EXPECT_TRUE(em.has_component<CleanableTag>(e));
    EXPECT_FALSE(em.has_component<Velocity>(e));

    auto retrieved = em.get_component<Position>(e);
    ASSERT_TRUE(retrieved.has_value());
    EXPECT_EQ(retrieved->get().x, 10.0f);

    retrieved.value()->x = 99.0f;
    EXPECT_EQ(em.get_component_raw<Position>(e)->x, 99.0f);

    EXPECT_EQ(em.remove_component<CleanableTag>(e), EntityManager::DRSuccess);
    EXPECT_EQ(CleanableTag::cleanup_count, 1);
    EXPECT_FALSE(em.has_component<CleanableTag>(e));

    em.destroy_entity(e);
    EXPECT_FALSE(em.is_valid(e));
}

TEST(ECSPort, ComponentDependencyInjection) {
    EntityManager em;
    Entity e = em.create_entity();

    auto pb_ref = em.add_component<PhysicsBody>(e, 5.5f);
    EXPECT_EQ(pb_ref->mass, 5.5f);
    EXPECT_TRUE(pb_ref->bound_deps);

    EXPECT_TRUE(em.has_component<Position>(e));
    EXPECT_TRUE(em.has_component<Velocity>(e));
    EXPECT_TRUE(em.has_component<PhysicsBody>(e));
}

TEST(ECSPort, MultiComponentViewQuery) {
    EntityManager em;

    Entity e1 = em.create_entity();
    em.add_component<Position>(e1, 1.0f, 2.0f);
    em.add_component<Velocity>(e1, 10.0f, 20.0f);

    Entity e2 = em.create_entity();
    em.add_component<Position>(e2, 5.0f, 6.0f);

    Entity e3 = em.create_entity();
    em.add_component<Position>(e3, 100.0f, 200.0f);
    em.add_component<Velocity>(e3, 10.0f, 10.0f);

    auto view = em.view<Position, Velocity>();
    EXPECT_EQ(view.count(), 2u);
    EXPECT_FALSE(view.empty());

    int count = 0;
    view.for_each([&](Entity ent, Position& p, Velocity& v) {
        ++count;
        p.x += v.vx;
        p.y += v.vy;
    });
    EXPECT_EQ(count, 2);

    EXPECT_EQ(em.get_component_raw<Position>(e1)->x, 11.0f);
    EXPECT_EQ(em.get_component_raw<Position>(e1)->y, 22.0f);
    EXPECT_EQ(em.get_component_raw<Position>(e3)->x, 110.0f);
    EXPECT_EQ(em.get_component_raw<Position>(e3)->y, 210.0f);
    EXPECT_EQ(em.get_component_raw<Position>(e2)->x, 5.0f);

    // 只带组件的签名也必须可用。
    int count2 = 0;
    em.view<Position, Velocity>().for_each([&](Position& p, Velocity& v) {
        ++count2;
        (void)p;
        (void)v;
    });
    EXPECT_EQ(count2, 2);

    // 空视图 / 单池视图不能崩溃。
    EXPECT_FALSE(em.view<Velocity>().empty());
    EXPECT_TRUE((em.view<Position, Velocity, Particle>().empty()));
}

TEST(ECSPort, MultiComponentViewRangeForIteration) {
    // alib6 parity: View 支持结构化绑定的范围 for（回移 Iterator）。
    EntityManager em;

    Entity e1 = em.create_entity();
    em.add_component<Position>(e1, 1.0f, 2.0f);
    em.add_component<Velocity>(e1, 10.0f, 20.0f);

    Entity e2 = em.create_entity();
    em.add_component<Position>(e2, 5.0f, 6.0f);

    Entity e3 = em.create_entity();
    em.add_component<Position>(e3, 100.0f, 200.0f);
    em.add_component<Velocity>(e3, 10.0f, 10.0f);

    // 复用的 view 必须能看到新建实体
    auto view = em.view<Position, Velocity>();
    std::size_t visited = 0;
    for (auto&& [entity, p, v] : view) {
        (void)entity;
        (void)p;
        (void)v;
        ++visited;
    }
    EXPECT_EQ(visited, 2u);

    // 结构化绑定拿到的就是组件引用：写入必须落到组件池
    for (auto&& [entity, p, v] : em.view<Position, Velocity>()) {
        p.x += v.vx;
        p.y += v.vy;
    }
    EXPECT_EQ(em.get_component_raw<Position>(e1)->x, 11.0f);
    EXPECT_EQ(em.get_component_raw<Position>(e3)->y, 210.0f);
    // 只有 Position 的实体不能被遍历到
    EXPECT_EQ(em.get_component_raw<Position>(e2)->x, 5.0f);

    // 销毁后视图必须立刻看不到
    em.destroy_entity(e1);
    visited = 0;
    for (auto&& [entity, p, v] : view) {
        (void)entity;
        (void)p;
        (void)v;
        ++visited;
    }
    EXPECT_EQ(visited, 1u);

    // begin() == end() 表示空视图
    auto empty_view = em.view<Position, Velocity, Particle>();
    EXPECT_EQ(empty_view.begin(), empty_view.end());
    EXPECT_EQ(std::distance(empty_view.begin(), empty_view.end()), 0);
}

TEST(ECSPort, EntityWrapperHandleAPI) {
    EntityManager em;

    auto wrap = em.create_wrapper();
    EXPECT_TRUE(wrap.is_valid());
    EXPECT_FALSE(wrap.is_null());

    wrap.add<Position>(1.0f, 1.0f);
    wrap.add<Health_>(Health_{1});
    EXPECT_TRUE(wrap.has<Position>());
    EXPECT_FALSE(wrap.has<Velocity>());

    Health_* raw_pos = wrap.get_raw<Health_>();
    ASSERT_NE(raw_pos, nullptr);
    EXPECT_EQ(raw_pos->value, 1);

    auto ref_pos = wrap.get<Position>();
    ASSERT_TRUE(ref_pos.has_value());
    ref_pos->get().y = 5.0f;
    EXPECT_EQ(wrap.get_raw<Position>()->y, 5.0f);

    // EntityManager::wrap 复用句柄
    Entity handle = wrap.get_entity();
    auto wrapped = em.wrap(handle);
    EXPECT_TRUE(wrapped.is_valid());
    EXPECT_EQ(wrapped.get_entity().id, handle.id);

    wrap.destroy();
    EXPECT_FALSE(wrap.is_valid());
    EXPECT_TRUE(wrap.is_null());

    // 过期 wrapper 的组件访问必须安全失败。
    EXPECT_FALSE(wrapped.has<Position>());
    EXPECT_EQ(wrapped.get_raw<Position>(), nullptr);
    EXPECT_FALSE(wrapped.get<Position>().has_value());
}

TEST(ECSPort, UniformUpdateDispatch) {
    EntityManager em;

    Entity e1 = em.create_entity();
    Entity e2 = em.create_entity();

    em.add_component<Particle>(e1, 100.0f);
    em.add_component<Particle>(e2, 50.0f);

    em.update<Particle>(10.0f);

    EXPECT_EQ(em.get_component_raw<Particle>(e1)->life, 90.0f);
    EXPECT_EQ(em.get_component_raw<Particle>(e2)->life, 40.0f);
}

TEST(ECSPort, ComponentTraitsIntrospection) {
    EXPECT_TRUE(ComponentTraits<CleanableTag>::cleanup);
    EXPECT_TRUE(ComponentTraits<CleanableTag>::bind);
    EXPECT_TRUE(ComponentTraits<CleanableTag>::slot_id);
    EXPECT_TRUE(ComponentTraits<PhysicsBody>::dependency);
    EXPECT_TRUE(ComponentTraits<PhysicsBody>::bind_dependency);

    std::string log_buf;
    ComponentTraits<CleanableTag>::write_to_log(log_buf);
    EXPECT_FALSE(log_buf.empty());
    EXPECT_TRUE(log_buf.find("Cleanup") != std::string::npos);

    std::stringstream ss;
    ComponentTraits<PhysicsBody>::template check<std::stringstream&, const char*>(ss, "\n");
    EXPECT_TRUE(ss.str().find("Dependency") != std::string::npos);
}

// ==================== PMR 内存池隔离与泄漏检测 Section ====================

TEST(ECSPort, PMRMemoryIsolationAndLeakCheck) {
    alib5::test::CountingMemoryResource tracker;

    {
        EntityManager em(32, 32, &tracker);
        EXPECT_GT(tracker.allocated_bytes(), 0);

        for (int i = 0; i < 50; ++i) {
            Entity e = em.create_entity();
            em.add_component<Position>(e, static_cast<float>(i), static_cast<float>(i * 2));
            em.add_component<CleanableTag>(e, "PMR Test Long String Component Content...");
            if (i % 2 == 0) {
                em.add_component<Velocity>(e, 1.0f, 1.0f);
            }
        }

        EXPECT_EQ(em.entity_count(), 50u);

        // 销毁一部分实体（只销毁 id 1..20 这一批，全部使用有效句柄）
        for (int i = 1; i <= 20; ++i) {
            Entity e(i, 0);
            em.destroy_entity(e);
        }
        EXPECT_EQ(em.entity_count(), 30u);

        // 复用创建新实体
        for (int i = 0; i < 10; ++i) {
            Entity e = em.create_entity();
            em.add_component<Position>(e, 999.0f, 999.0f);
        }

        // 触发 View 遍历
        em.view<Position, Velocity>().for_each([](Entity ent, Position& p, Velocity& v) {
            p.x += v.vx;
        });

        em.clear();
        EXPECT_EQ(em.entity_count(), 0u);
    }

    // 作用域析构后，EntityManager、内部组件池与映射表占用的全部内存必须 100% 归还
    EXPECT_FALSE(tracker.has_leak());
    EXPECT_EQ(tracker.live_bytes(), 0);
}
