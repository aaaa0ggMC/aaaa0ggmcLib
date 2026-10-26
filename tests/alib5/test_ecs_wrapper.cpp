/**
 * @file test_ecs_wrapper.cpp
 * @brief EntityWrapper 句柄绑定与代际校验测试 (ALib5)
 *
 * 固定 available_bits 极性约定（1 = 空闲槽位），防止再次出现
 * 「把占用中的实体判为无效、把已释放槽位放行」的反转判断。
 */
#include <gtest/gtest.h>
#include <alib5/aecs.h>

namespace {
    struct Health {
        int value {0};
    };
}

TEST(EcsWrapper, WrapsLiveEntityAndRejectsNullOrOutOfRange) {
    using namespace alib5::ecs;
    EntityManager em;
    Entity live = em.create_entity();
    em.add_component<Health>(live, Health{5});

    // 两参构造：包装已存在的存活实体必须成功（本轮修复的回归点）。
    EntityWrapper wrapped(em, live);
    EXPECT_FALSE(wrapped.is_null());
    EXPECT_EQ(wrapped.get_entity().id, live.id);
    EXPECT_EQ(wrapped.get_entity().version, live.version);
    ASSERT_TRUE(wrapped.get<Health>().has_value());
    EXPECT_EQ((*wrapped.get<Health>())->value, 5);

    EntityWrapper from_null(em, Entity::null());
    EXPECT_TRUE(from_null.is_null());

    EntityWrapper out_of_range(em, Entity{live.id + 1000, 0});
    EXPECT_TRUE(out_of_range.is_null());
}

TEST(EcsWrapper, DestroyedSlotAndStaleGenerationAreRejected) {
    using namespace alib5::ecs;
    EntityManager em;
    Entity first = em.create_entity();
    em.add_component<Health>(first, Health{1});

    EntityWrapper live(em, first);
    ASSERT_FALSE(live.is_null());

    em.destroy_entity(first);
    // 已释放槽位：旧句柄必须无效。
    EntityWrapper freed(em, first);
    EXPECT_TRUE(freed.is_null());

    Entity reused = em.create_entity();
    EXPECT_EQ(reused.id, first.id);
    EXPECT_NE(reused.version, first.version);
    EXPECT_TRUE(EntityWrapper(em, first).is_null());   // 过期版本
    EntityWrapper current(em, reused);
    EXPECT_FALSE(current.is_null());
    EXPECT_EQ(current.get_entity().version, reused.version);
}

TEST(EcsWrapper, DefaultConstructedWrapperCreatesUsableEntity) {
    using namespace alib5::ecs;
    EntityManager em;
    EntityWrapper own(em);
    ASSERT_FALSE(own.is_null());
    own.add<Health>(Health{7});
    ASSERT_TRUE(own.get<Health>().has_value());
    EXPECT_EQ((*own.get<Health>())->value, 7);
    const Entity handle = own.get_entity();
    own.destroy();
    EXPECT_TRUE(own.is_null());
    EXPECT_TRUE(EntityWrapper(em, handle).is_null());
}
