# `aaaa0ggmcLib` (`alib5`) 开发者与 AI 智能体编码规范与架构指南 (AGENTS.md)

本文档面向所有参与 `aaaa0ggmcLib` 代码库开发、重构、扩展与维护的开发者及 AI 智能体（Agents）。在进行任何代码修改、性能优化或文档更新时，**必须严格遵守以下规范**。

---

## ⚠️ 最高优先级架构状态说明（100% `alib5` / `alib6` 暂时弃用）

1. **当前 100% 生产与业务项目使用的都是 `alib5`**（库目标：`aaaa0ggmcLib` / `aaaa0ggmcLib-static`，源码位于 `include/alib5/**` 与 `modules/alib5/**`）。
2. **`alib6` 目前已暂时弃用 / 冻结（Temporarily Deprecated / Frozen）**：由于 C++20/26 标准库及分区模块的中间文件（BMI / `.gcm`）在跨工具链/并发构建下极易损坏（break）、模块编译速度慢以及模块依赖链脆弱等众所周知的问题，**现阶段不再投入开发或将优化重心放在 `alib6`**。
3. **开发与优化优先级铁律**：
   - 所有缺陷修复、零拷贝/SIMD/并发性能优化、PMR 改造及单元测试补全，**必须 100% 以 `alib5` 为核心目标展开**，不得本末倒置把 `alib5` 当成 `alib6` 的“对照组”。
   - 除非用户明确指令要求触碰 `alib6`，否则禁止修改 `include/alib6/**`、`modules/alib6/**` 或强行维持 `alib6` 同步构建开销；历史 `alib6` 规范仅保留在本文件末尾作归档参考。

---

## 1. `alib5` 目录结构与接口/实现分工

- **公共头文件与模板接口（`include/alib5/`）**：
  - 入口头文件按域划分：`autil.h`, `aerror.h`, `adebug.h`, `aref.h`, `astorage.h`, `aio.h`, `aparser.h`, `arouter.h`, `acommand.h`, `adata.h`, `atranslator.h`, `alogger.h`, `aecs.h`, `atable.h`, `aalgorithm.h`, `aclock.h`, `aco.h`, `arequest.h`, `aperf.h`, `adiscrete_math.h`, `aeval.h`, `anet.h`。
  - 子系统细分头文件位于 `include/alib5/{detail,data,ecs,log,algorithm,compact,eval,net}/`。
  - 所有导出非模板符号需配合 `ALIB5_API`；头文件中避免引入污染全局命名空间的平台宏定义。
- **重型编译单元实现（`modules/alib5/`）**：
  - 存放非模板算法、RapidJSON/`toml++` 编解码器、日志后台消费者线程、系统信息采集及 VFS 文件遍历实现（如 `autil.cpp`, `alogger.cpp`, `atranslator.cpp`, `atable.cpp`, `data/*.cpp` 等）。

---

## 2. 内存管理与 PMR 规范（最高优先级）

1. **默认与可注入多态内存资源**：
   - 涉及动态分配的 `alib5` 容器、数据节点与函数应优先支持注入 `std::pmr::memory_resource* mem = ALIB5_DEFAULT_MEMORY_RESOURCE`（其中 `ALIB5_DEFAULT_MEMORY_RESOURCE` 默认为 `std::pmr::get_default_resource()`）。
   - 子容器、临时遍历缓冲（如 `BasicAData` 树遍历、文件遍历、格式化转换等）应使用宿主分配器 `get_allocator().resource()` 或传入的 `memory_resource*`，避免偷偷退化回全局堆（`std::vector` / `std::deque`）。
2. **`static thread_local` 返回视图兼容性与 PMR 重载**：
   - 历史遗留返回 `std::string_view` 的无池重载（如 `str::escape` / `str::unescape` / `misc::get_time`）仅作向后兼容保留。
   - **所有新增/性能关键路径与并发路径**必须使用接收 `std::pmr::memory_resource*` 并返回 `std::pmr::string` / `std::pmr::vector` 或写入调用方缓冲的重载，杜绝同一表达式嵌套调用覆盖和并发数据竞争。
3. **异步管线零拷贝 move 链条**：
   - 跨线程传递 PMR 容器（如 `LogFactory` / `StreamedContext` -> `Logger::push_message_pmr` -> `LogMsg`）必须严格绑定同一上游 `std::pmr::memory_resource*`（如 `&msg_str_buf` / `&tag_buf`），确保 `std::move` 为 `O(1)` 指针交换而非隐式跨池深拷贝。

---

## 3. Concepts、引用、断言与错误处理规范 (`alib5`)

1. **Concepts 集中与精简**：
   - 通用概念（如 `IsStringLike` / `IsPathLike` / `Cast` 等）集中在 [`include/alib5/autil.h`](file:///home/aaaa0ggmc/Projs/aaaa0ggmcLib/include/alib5/autil.h) 及各子域 `concepts` 头文件中维护。
2. **引用包装器（`include/alib5/aref.h`）**：
   - `RefWrapper` 与 `MultiRefWrapper` 保持操作符透明穿透至底层元素；容器索引步进与层级跳转必须使用显式导航方法（如 `next_element()`、`prev_element()`、`advance(offset)`、`parent()`、`child(idx)`、`with_index(idx)`）。
3. **断言与零开销错误注入（`adebug.h` / `aerror.h`）**：
   - 不可恢复契约违背使用 `panic` / `panic_if` / `panicf_if`（自动捕获 `std::source_location` 与 `std::stacktrace`）。
   - 可恢复失败通过 `ErrorWrapper err = {}` 或 `invoke_error(...)` 上报。

---

## 4. `alib5` 测试规范与 PMR 泄漏防范（强制要求）

- **`gtest5`**（位于 `tests/alib5/`）：`alib5` 唯一的主力 Google Test 单元测试套件。
- 编写或重构任何涉及内存分配的 `alib5` 模块单测时，**必须**使用 [`tests/alib5/pmr_tracker.h`](file:///home/aaaa0ggmc/Projs/aaaa0ggmcLib/tests/alib5/pmr_tracker.h) 提供的 `alib5::test::CountingMemoryResource` 添加 PMR 隔离与零泄漏断言：
  1. 验证分配确实走入注入的 `tracker`，而非偷偷走全局堆；
  2. 对象离开作用域析构后，`EXPECT_FALSE(tracker.has_leak())` 且 `EXPECT_EQ(tracker.live_bytes(), 0)`。

**示例代码模版**：
```cpp
#include <gtest/gtest.h>
#include <alib5/autil.h>
#include "pmr_tracker.h"

TEST(MyAlib5ModuleTest, PMRMemoryIsolationAndLeakCheck) {
    alib5::test::CountingMemoryResource tracker;

    {
        auto obj = alib5::str::unescape("hello\\nworld", &tracker);
        EXPECT_FALSE(obj.empty());
    }

    EXPECT_FALSE(tracker.has_leak());
    EXPECT_EQ(tracker.live_bytes(), 0);
}
```

---

## 5. `alib5` 编译、测试与基准指令速查

```bash
# 1. 构建 alib5 主生产库（动态库 / 静态库）
xmake f -m release -y
xmake b aaaa0ggmcLib
xmake b aaaa0ggmcLib-static

# 2. 构建并运行 alib5 全量 Google Test 单元测试套件
xmake b gtest5 && xmake r gtest5

# 3. 构建并运行 alib5 多维度性能基准测试
xmake b bench5 && xmake r bench5
```

---

## 附录：历史 `alib6` 规范说明（已暂时弃用 / DEPRECATED）

`alib6`（`include/alib6/**`、`modules/alib6/**`、`aaaa0ggmcLib6`、`test6`、`gtest6`）原为 C++26 Named Modules（`export module alib6;`）前瞻移植版。因当前工具链中 C++ 模块 BMI 中间文件易损坏、重编译慢及模块图依赖脆弱等问题已**暂时弃用并冻结**。若后续未来重启模块化实验，所有模块 `.cppm`/`.cpp` 仍须遵守串行构建要求（禁止并发调用多次模块 `xmake b`）。
