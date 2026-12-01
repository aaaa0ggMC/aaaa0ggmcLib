# 实体组件系统 (`alib6.ecs`)

> **文档导航**：[alib6 总览](./index.md) · [基准测试报告](../benchmarks.md) · [Core](./core.md) · [Data](./data.md) · [Logger](./log.md)

`alib6.ecs` 是基于线性槽位重用存储池（`FreelistLinearStorage`）与实体索引映射（Sparse Set 映射）构建的高性能 ECS 框架。系统全面支持 PMR 内存隔离、防悬垂引用（`ref_t<T>`）、编译期组件拓扑依赖注入与循环依赖检查，以及基于最小组件池驱动的 `View<Components...>` 联合遍历。

---

## 模块分区总览

| 分区 | 接口文件 | 核心导出符号 |
| :--- | :--- | :--- |
| `:entity` | `include/alib6/ecs/entity.cppm` | `id_t`、`Entity`（`entity` / `entity_t`）、`std::hash<Entity>`、`std::formatter<Entity>` |
| `:concepts` | `include/alib6/ecs/concepts.cppm` | `NeedCleanup`/`INeedCleanup`、`NeedReset`/`INeedReset`、`NeedBind`/`IBindEntity`、`NeedSlotId`/`ISlotComponent`、`NeedDependency`/`NeedBindDependency`、`NeedUpdate`、`ComponentTraits<T>` |
| `:pool` | `include/alib6/ecs/pool.cppm` | `ref_t<T>`、`ComponentStack<Ts...>`、`ComponentPoolBase`、`ComponentPool<T>` |
| `:view` | `include/alib6/ecs/view.cppm` | `View<Components...>`、`View::Iterator` |
| `:manager` | `include/alib6/ecs/manager.cppm` | `EntityManager`、`EntityWrapper`、`alib6::ecs::get<T>(tuple)` |

---

## 1. 核心架构设计

### 1.1 代际实体句柄 (`Entity`)

- `Entity` 由 64 位自增标识 `id_t id`（1 起步，`0` 表示 `Entity::null()`）与 32 位版本代数 `u32 version` 组成。
- `EntityManager::destroy_entity(e)` 将实体槽位回收至 `FreelistLinearStorage<Entity>`；下次 `create_entity()` 复用该槽位时触发 `Entity::reset()` 递增 `version`，使旧句柄在 `is_valid(e)` 检查中立即失效，防止悬挂访问。
- 支持 `<=>`、`==`、`std::hash<Entity>`（可作关联容器键）以及 `std::formatter<Entity>` / `write_to_log`。

### 1.2 PMR 隔离的组件池 (`ComponentPool<T>`)

- 每个具体组件池 `ComponentPool<T>` 内部维护：
  - `FreelistLinearStorage<T> data`：连续存储组件实例，支持位图跳过空洞遍历与稳定槽位索引；
  - `pmr::unordered_map<id_t, usize> mapper`：维护 `entity_id -> slot` 映射；
  - `memory_resource* mem_res`：池对象自身亦由 `EntityManager` 通过 `mem_res->allocate(...)` 创建，并经 `PoolDeleter` 调用 `destroy_self(mem)` 归还，实现**全组件池零全局堆泄漏**。
- 返回给业务方的组件引用统一为 `ref_t<T>`（即 `RefWrapper<FreelistLinearStorage<T>>`），底层存储扩容重分配时引用永不悬垂。

### 1.3 编译期依赖栈与生命周期注入 (`ComponentTraits<T>`)

`EntityManager::add_component<T>(e, args...)` 在编译期自动识别并触发组件协议：

| 协议 / 基类 | 触发时机与语义 |
| :--- | :--- |
| `using Dependency = ComponentStack<Deps...>;` + `bind_dep(deps)` | 自动递归创建/复用前置依赖组件，利用 `ComponentStack::check_cycle<T>()` 在编译期 `static_assert` 拦截循环依赖，并将 `std::tuple<ref_t<Deps>...>` 传入 `bind_dep` |
| `IBindEntity` / `bind(Entity)` | 挂载时绑定所属 `Entity`；销毁时重置为 `Entity::null()` |
| `ISlotComponent` / `slot(usize)` | 在新分配及**复用空闲槽位**时同步注入组件在池中的 `slot` 索引 |
| `INeedReset` / `reset(Args...)` | `FreelistLinearStorage` 复用空闲槽位时就地重置对象状态 |
| `INeedCleanup` / `cleanup()` | `remove_component` 或 `destroy_entity` 移除组件前回调清理辅助资源 |
| `update(Args...)` | 配合 `EntityManager::update<T>(args...)` 批量派发单组件逻辑 |

---

## 2. 快速上手示例

```cpp
import std;
import alib6;

using namespace alib6::ecs;

struct Position {
    float x{0.0f};
    float y{0.0f};
};

struct Velocity {
    float vx{0.0f};
    float vy{0.0f};
};

struct PhysicsBody : public IBindEntity, public ISlotComponent {
    using Dependency = ComponentStack<Position, Velocity>;

    float mass{1.0f};
    ref_t<Position> pos{};
    ref_t<Velocity> vel{};

    void bind_dep(Dependency::deptup_t& deps) {
        pos = alib6::ecs::get<Position>(deps);
        vel = alib6::ecs::get<Velocity>(deps);
    }
};

int main() {
    std::pmr::unsynchronized_pool_resource pool;
    EntityManager em(1024, 1024, &pool);

    // 1. 直接通过 EntityManager 创建并挂载带依赖链的组件
    Entity player = em.create_entity();
    auto body = em.add_component<PhysicsBody>(player); // 自动创建 Position 与 Velocity 并注入依赖
    body->mass = 2.0f;
    body->vel->vx = 1.5f;
    body->vel->vy = 2.0f;

    // 2. 使用面向对象句柄 EntityWrapper
    EntityWrapper enemy = em.create_wrapper();
    auto [epos, evel] = enemy.adds<Position, Velocity>();
    epos->x = 100.0f;
    evel->vx = -0.5f;

    // 3. View::for_each 联合遍历（支持 (Entity, Components&...) / (Components&...) / (Entity, ref_t...)）
    auto view = em.view<Position, Velocity>();
    view.for_each([](Entity e, Position& p, Velocity& v) {
        p.x += v.vx;
        p.y += v.vy;
        std::println("Entity({}, v={}) -> ({}, {})", e.id, e.version, p.x, p.y);
    });

    // 4. range-for 结构化绑定迭代
    for (auto [e, p, v] : view) {
        p.x += v.vx;
    }

    // 5. 安全查询与销毁回收
    enemy.destroy();
    if (!em.get_component<Position>(enemy.get_entity()).has_value()) {
        std::println("Enemy destroyed cleanly.");
    }
}
```

---

## 3. 最小池驱动与迭代器优化原理 (`View<Components...>`)

在非对称稀疏场景（例如 `50,000` 个实体拥有 `Position`，但仅有 `1,000` 个实体同时拥有 `Velocity`）中，`View<Components...>` 通过以下机制避免无效扫描与冗余哈希：

1. **最小池自动选主（Minimum Pool Driving）**：无论是 `View::for_each()` 还是 `View::begin()`/`end()` 构造迭代器，均统一遍历全部参与池并选取 `size()` 最小的池作为驱动主池（Lead Pool）。
2. **`for_each` 零/单次查表**：主池直接复用迭代得到的 `lead_slot`（0 次哈希查找），对剩余 $K-1$ 个组件池仅执行单次 `pool->mapper.find(entity_id)`，任意缺失立即短路跳过。
3. **Range-for 迭代器缓存**：`View::Iterator::advance_to_valid()` 在定位到满足所有组件的实体时，将 `cached_entity` 与各池槽位数组 `cached_slots[]` 缓存在迭代器内部，使解引用 `operator*()` 零哈希开销直取 `pool->data[cached_slots[I]]`。

---

## 4. 性能基准实测 (`g++ 16.2.1` Release)

数据采自 [`bench_before.txt`](../benchmarks.md#21-alib6-核心路径演进bench_before---bench6_after) 与 [`bench6_after.txt`](../benchmarks.md#33-维度-a-3-ecs-多场景基准)：

| 基准场景 | 优化前 (`bench_before`) | 优化后 (`bench6_after`) | 加速比 | CV |
| :--- | :--- | :--- | :--- | :--- |
| **ECS 10k Dense 2-Component `View::for_each`** (20,000 轮) | `193.071901 us` | **`63.124466 us`** | **3.06x** | `1.6103%` |
| **ECS 50k Pos + 1k Vel Sparse `View::for_each`** (40,000 轮) | `18.752106 us` | **`6.085634 us`** | **3.08x** | `0.5714%` |
| **ECS 50k Pos + 1k Vel `View` range-for (`begin/end`)** (15,000 轮) | `236.623587 us` | **`15.981317 us`** | **14.81x** | `2.9337%` |

- **PMR 隔离验证**：在 `gtest6` 中，通过 `CountingMemoryResource` 验证 `EntityManager`、动态创建的 `ComponentPool<T>`、`EntityWrapper` 与 `View` 均严格从注入内存资源分配，销毁作用域后 `has_leak() == false` 且 `live_bytes() == 0`。
