# `alib5::ecs` — 稀疏集实体组件系统 (Sparse-Set ECS)

> **头文件 / Header**: `#include <alib5/aecs.h>`（聚合 `ecs/entity.h` 与 `ecs/entity_manager.h`，包含 `component_pool.h`、`linear_storage.h`、`component_concepts.h`、`cycle_checker.h`）  
> **测试覆盖 / Tests**: `tests/alib5/test_ecs.cpp`, `tests/alib5/test_ecs_wrapper.cpp`

---

## 1. 核心架构与存储设计

`alib5::ecs` 采用结合 **空闲列表线性池 (`LinearStorage<T>`)**、**64 位单调位图 (`MonoticBitSet`)** 与 **实体 ID 稀疏映射表 (`ComponentPool<T>::mapper`)** 的架构：

- **`Entity` (`ecs/entity.h`)**：
  - 轻量值类型（`id_t id` + `uint32_t version`），`id == 0` 表示空句柄（`Entity::null()`）。
  - 槽位复用时通过 `reset()` 自增 `version`，防止悬垂句柄误伤新实体；支持 `is_null()`、`is_valid()`、`explicit operator bool()`、`operator<=>` 与 `operator==`。
- **`LinearStorage<T>` (`ecs/linear_storage.h`)**：
  - 底层以 `std::pmr::vector<T>` 连续存放组件数据，`free_elements` 回收已销毁槽位索引，`MonoticBitSet available_bits` 记录槽位状态（`1` = 空闲，`0` = 占用）。
  - 槽位复用策略：若组件满足 `CanReset<T, Args...>`（拥有匹配的 `reset(...)`），则直接调用 `reset(...)` 原地重置；否则显式析构后 placement-new 构造。
  - 删除（`remove`）与 `for_each` 遍历借助 `std::countr_zero` 跳过全 1 空闲字，以硬件位扫描跳过空洞。
  - 由于连续存储存在扩容重分配风险，所有外部持有的组件句柄统一包装为 `ref_t<T> = RefWrapper<detail::LinearStorage<T>>`（基于池指针 + 槽位索引，容器扩容不悬垂）。
- **`ComponentPool<T>` (`ecs/component_pool.h`)**：
  - 继承自 `PoolViewBase`（主基类为 `PoolDestroyerBase`，确保虚表/销毁函数指针偏移稳定）。
  - 持有 `detail::LinearStorage<T> data` 与 `std::pmr::unordered_map<id_t, size_t> mapper`，提供 `has(id)`、`size()`、`clear()`（支持 `cleanup()` 钩子）与 `try_get_slot(id)`。
- **`EntityManager` (`ecs/entity_manager.h`)**：
  - 所有内部容器（实体存储、组件池哈希表）以及动态创建的每个 `ComponentPool<T>` 对象本身，均从构造注入的 `std::pmr::memory_resource* mem` 分配，不逃逸到全局堆。
  - **线程安全**：`EntityManager` 非线程安全；并发修改实体或组件需由外部同步。只读 `View` 遍历期间不得并发触发结构变更（`add_component` / `remove_component` / `destroy_entity`）。

---

## 2. 编译期组件特征与依赖注入 (`component_concepts.h`)

组件无需继承任何虚基类（零 vtable 开销），只需按需定义对应成员或继承轻量 Mixin 标记，即由 `ComponentTraits<T>` 在编译期静态识别：

| Concept / Mixin | 约定接口 | 触发时机与语义 |
| :--- | :--- | :--- |
| `NeedCleanup` / `INeedCleanup` | `void cleanup()` | `remove_component`、`destroy_entity` 或 `ComponentPool::clear()` 移除组件时立即调用 |
| `NeedReset` / `INeedReset` | `void reset(Args...)` | 复用 `LinearStorage` 空闲槽位时优先调用（替代析构 + placement-new） |
| `NeedDataCleanup` / `INeedDataCleanup` | `void d_cleanup()` | `LinearStorage::remove` / `clear()` 释放槽位数据时触发 |
| `NeedBind` / `IBindEntity` | `void bind(Entity e)` | 挂载组件时绑定所属 `Entity`（左值），移除组件时绑定为 `Entity::null()`（右值） |
| `NeedSlotId` / `ISlotComponent` | `void slot(size_t index)` | 首次构造**及复用空闲槽位**时均会注入组件在 `LinearStorage` 中的槽位索引 |
| `NeedDependency` + `NeedBindDependency` | `using Dependency = ComponentStack<...>;`<br>`void bind_dep(Dependency::deptup_t&)` | 添加组件时自动递归挂载依赖组件（默认构造），并通过 `deptup_t` 注入依赖的 `ref_t<Dep>`；遇到循环依赖在编译期触发 `CycleChecker` `static_assert` |
| `NeedUpdate` | `void update(Args...)` | 供 `EntityManager::update<T>(args...)` 统一批处理调用 |

---

## 3. 核心 API 使用指南

### 3.1 实体管理、安全引用与依赖绑定

```cpp
#include <alib5/aecs.h>
using namespace alib5::ecs;

struct Attributes {
    float mass{1.0f};
};

struct Acceleration {
    using Dependency = ComponentStack<Attributes>;
    ref_t<Attributes> attr;
    float x{0}, y{0};

    void bind_dep(Dependency::deptup_t& tup) {
        auto [m_attr] = tup;
        attr = m_attr;
    }

    void add_force(float fx, float fy) {
        x = fx / attr->mass;
        y = fy / attr->mass;
    }
};

struct Velocity {
    using Dependency = ComponentStack<Acceleration>;
    ref_t<Acceleration> accel;
    float x{0}, y{0};

    void bind_dep(Dependency::deptup_t& tup) {
        auto [m_accel] = tup;
        accel = m_accel;
    }
};

int main() {
    EntityManager em(1024, 1024); // 可选实体与池预留容量，第 3 参支持注入 PMR memory_resource*

    EntityWrapper a = em.create_wrapper();
    EntityWrapper b = em.create_wrapper();

    // 批量添加组件：返回 tuple<ref_t<Cs>...>，可结构化绑定或用 ecs::get<T>() 提取
    auto [va, attra, acca] = a.adds<Velocity, Attributes, Acceleration>();
    ref_t<Acceleration> accb = b.add<Acceleration>(); // 自动递归挂载 Attributes 依赖

    attra->mass = 2.0f;
    (*b.get<Attributes>())->mass = 1.0f;

    acca->add_force(10.0f, 10.0f);
    accb->add_force(10.0f, 10.0f);

    // 注意：EntityWrapper 析构不会销毁实体；需要销毁时显式调用 destroy()
    b.destroy(); // 清理所有挂载组件并递增版本号回收槽位
}
```

### 3.2 `EntityManager` 关键操作与安全保证

- **有效性校验**：`em.is_valid(e)` 检查 `id` 范围、位图占用状态以及 `version` 版本号匹配；`destroy_entity`、`remove_component`、`get_component`、`get_component_raw`、`has_component` 均对过期/空句柄安全免疫（`add_component` 对无效句柄主动 `panic_if`）。
- **单池快速更新**：
  - `em.update<T>([](T& comp) { ... })`：通过 `LinearStorage::for_each` 直接位图扫描所有存活组件。
  - `em.update<T>(args...)`：转发参数调用组件自身的 `comp.update(args...)`。
- **移除与清空**：`remove_component<T>(e)` 返回 `EntityManager::DestroyResult`（`DRSuccess` / `DRNoPool` / `DRCantFind`）；`em.clear()` 会按 traits 触发每个组件的 `cleanup()` 后清空所有池与实体表。

### 3.3 多组件联合查询视图 (`View<Components...>`)

`em.view<A, B, ...>()` 构建零分配联合查询视图：
- **最小主池策略**：无论是 `for_each` 还是 `begin()/end()`，均自动选取存活组件数最少的池作为遍历主驱动，对其余组件池执行单次哈希查找 + 短路退出，使迭代开销与最稀疏组件成正比。
- **`for_each` 支持 3 种回调签名**：
  1. `func(Entity, Components&...)`
  2. `func(Components&...)`
  3. `func(Entity, ref_t<Components>...)`（即 `RefWrapper`）
- **Range-for 迭代器**：`View::Iterator` 在 `advance_to_valid()` 中一次性缓存 `cached_entity` 与 `cached_slots[]`，使 `operator*()` 零哈希开销解引用出 `std::tuple<Entity, Components&...>`：

```cpp
struct Position { float x, y; };
struct Health   { int hp; };

// 1. 回调遍历（主池 0 次哈希，其余池至多 1 次）
em.view<Position, Velocity>().for_each([](Entity e, Position& pos, Velocity& vel) {
    pos.x += vel.x;
    pos.y += vel.y;
});

// 2. C++ 结构化绑定 range-for
for (auto [e, pos, hp] : em.view<Position, Health>()) {
    if (hp.hp <= 0) { /* ... */ }
}

// 3. 统计与判空
auto v = em.view<Position, Velocity>();
size_t n = v.count();
bool is_empty = v.empty();
```

---

## 4. 实测性能指标 (`bench5` Release `-O3 -DNDEBUG`)

| 场景 | 运行轮次 | 平均耗时 (`bench5_after.txt`) | 最短平均 | CV |
| :--- | :--- | :--- | :--- | :--- |
| `ECS 10k Dense 2-Component View::for_each` | 20,000 | **34.93 μs**（~3.49 ns/实体） | 33.26 μs | 4.66% |
| `ECS 50k Pos + 1k Vel Sparse View::for_each` | 40,000 | **5.26 μs**（最小池裁剪至 1k 驱动） | 4.53 μs | 4.58% |
| `ECS 50k Pos + 1k Vel View range-for (begin/end)` | 15,000 | **14.37 μs** | 14.28 μs | 0.34% |
