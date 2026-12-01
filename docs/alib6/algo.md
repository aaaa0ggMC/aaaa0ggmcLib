# 经典算法库与复杂度基准报告 (`alib6.algo`)

> 🧭 [alib6 总览](./index.md) · [仓库文档首页](../index.md) · [全维性能基准](../benchmarks.md)

`alib6.algo` 是主力生产库 `alib5` 算法子系统的 **C++26 模块化前瞻移植版（Forecast Port）**，可通过 `import alib6;` 或 `import alib6.algo;` 引入，并在 `alib6::algo`（重导出别名 `alib6::algo`）下提供 **11 种排序算法**、**2 种模式搜索算法**、**位置/交换追踪钩子 (`InjectPosIterator`)** 与 **PMR 隔离的 KMP 预计算上下文 (`KmpContext`)**。

---

## 1. 模块分区与能力概览

| 分区 | 核心导出符号 | 说明 |
| :--- | :--- | :--- |
| `:base` | `InjectPosIterator`, `make_inject_iterator`, `wrap_compare`, `wrap_inject`, `search_npos` | 位置计数迭代器包装、比较器/逆序封装、交换回调包装与迭代器概念 |
| `:base` (Concepts) | `IsCompareFn`, `IsInjectFn`, `IsRandomAccessIterator`, `IsForwardIterator`, `IsBiDirectionalIterator`, `IsGenericIterator`, `IsComparableIterators` | 编译期算法接口约束 |
| `:sort` | `bubble_sort`, `cocktail_sort`, `comb_sort`, `gnome_sort`, `insertion_sort`, `odd_even_sort`, `selection_sort`, `shell_sort`, `quick_sort`, `bozo_sort`, `sleep_sort` | 9 种常规通用排序 + `bozo_sort` / `sleep_sort`；快排支持 `PartitionLomuto` / `PartitionHoare` / `PartitionMedianThree` |
| `:search` | `plain_search`, `KmpContext`, `kmp_search` | 泛型迭代器 / Range 朴素查找与 $O(N+M)$ PMR KMP 查找 |

---

## 2. 排序 API 与交换追踪钩子 (`:sort` & `:base`)

### 2.1 三种标准调用形态

9 种常用排序算法（`bubble_sort`, `cocktail_sort`, `comb_sort`, `gnome_sort`, `insertion_sort`, `odd_even_sort`, `selection_sort`, `shell_sort`, `quick_sort`）均提供统一的三组重载：

```cpp
// 1. 完整迭代器接口（自定义比较器 + 逆序标志 + 交换钩子）
template<
    IsRandomAccessIterator IterType,
    IsCompareFn<typename std::iterator_traits<IterType>::value_type> CompareFn,
    IsInjectFn InjectFn = std::nullptr_t
>
void quick_sort(IterType i_begin, IterType i_end, CompareFn&& i_compare, bool reverse = false, InjectFn&& i_inject = nullptr);

// 2. 默认 std::less 比较器接口
template<IsRandomAccessIterator IterType, IsInjectFn InjectFn = std::nullptr_t>
void quick_sort(IterType i_begin, IterType i_end, bool reverse = false, InjectFn&& i_inject = nullptr);

// 3. Range 容器快捷接口
template<class Range, class Comp = std::less<>, class Inject = std::nullptr_t>
void quick_sort(Range& r, Comp comp = {}, bool reverse = false, Inject inject = nullptr);
```

其中 `quick_sort` 的第一模板参数为分区策略 `PartitionMethod`（默认为 `PartitionMedianThree`），可按需切换：
- `PartitionMedianThree`：头/中/尾三数取中枢轴 + Hoare 分区（默认）。
- `PartitionHoare`：以区间中点为枢轴的经典双指针碰撞分区。
- `PartitionLomuto`：以区间末位为枢轴的单向快慢指针分区。
- 以上策略均采用显式 `std::vector<Node>` 栈迭代实现，避免极端退化下的栈溢出，并在入口及分区边界防护 `size <= 1` 防止构造 `begin - 1` 越界迭代器。

### 2.2 趣味/教学排序 (`:sort.bozo` & `:sort.sleep`)

- `bozo_sort<std::size_t SwapsBetweenChecks = 31>(i_begin, i_end, ...)`：随机成对交换的 Bozo 排序变体（提供带/不带 `CompareFn` 的两个迭代器重载）。
- `sleep_sort<class TimerBasic = std::chrono::milliseconds, std::size_t MultiplyBase = 1>(begin, end, bool reverse = false)`：为每个元素派生 `std::jthread` 休眠 `TimerBasic(static_cast<std::size_t>(*a) * MultiplyBase)` 后依次回写。

### 2.3 使用示例：排序策略与 `InjectPosIterator` 交换追踪

当 `i_inject` 为 `nullptr`（默认）时，`InjectPosIterator<IterType, std::nullptr_t>` 退化为零额外成员的轻量包装；传入回调 `void(std::size_t prev, std::size_t aft)` 时，可在每次交换/移动元素时实时观测下标变更：

```cpp
import std;
import alib6;

int main() {
    std::vector<int> data = {5, 2, 8, 1, 9, 3};

    // 1. 使用三数取中快速排序升序排列
    alib6::algo::quick_sort<alib6::algo::PartitionMedianThree>(data.begin(), data.end());

    // 2. 使用 Range 接口降序排列并追踪交换下标
    std::size_t swaps = 0;
    alib6::algo::bubble_sort(data, std::less<>{}, true, [&](std::size_t i, std::size_t j) {
        ++swaps;
        std::println("swap idx {} <-> {}", i, j);
    });

    std::println("total swaps: {}", swaps);
    return 0;
}
```

---

## 3. 字符串/序列模式匹配 (`:search.kmp` & `:search.plain`)

### 3.1 `KmpContext` 与 PMR 内存隔离

`KmpContext<IsRandomAccessIterator T>` 将模式串失配表 `next` 存储在 `pmr::vector<std::size_t>` 中，支持注入自定义 `memory_resource*`：

```cpp
template<IsRandomAccessIterator T>
struct KmpContext {
    pmr::vector<std::size_t> next;
    T pattern_begin{};
    T pattern_end{};

    explicit KmpContext(memory_resource* mem = get_default_resource());
    KmpContext(T begin, T end, memory_resource* mem = get_default_resource());
    template<std::ranges::random_access_range R>
    explicit KmpContext(const R& range, memory_resource* mem = get_default_resource());
};
```

- `kmp_search(data_begin, data_end, context)` / `kmp_search(data_begin, data_end, pat_begin, pat_end)`：返回首个匹配起始迭代器，未找到返回 `data_end`。
- `kmp_search(data_range, context)` / `kmp_search(data_range, pattern_range)`：返回 `std::size_t` 匹配下标，未找到返回 `std::string_view::npos`。
- `plain_search`：提供泛型迭代器重载（约束 `IsGenericIterator`）与 Range 重载；对可转换为 `std::string_view` 的文本自动走 `std::string_view::find`（glibc SIMD 加速路径）。

```cpp
import std;
import alib6;

int main() {
    std::array<std::byte, 4096> stack_buf{};
    std::pmr::monotonic_buffer_resource pool(stack_buf.data(), stack_buf.size());

    std::string_view text = "ABC ABCDAB ABCDABCDABDE";
    std::string_view pattern = "ABCDABD";

    // 1. 预计算 KmpContext（失配表分配于 stack_buf PMR 池，无全局堆分配）
    alib6::algo::KmpContext<std::string_view::const_iterator> ctx(
        pattern.begin(), pattern.end(), &pool
    );
    std::size_t pos_kmp = alib6::algo::kmp_search(text, ctx); // 15

    // 2. 朴素查找（可转 string_view 时走 std::string_view::find）
    std::size_t pos_plain = alib6::algo::plain_search(text, pattern); // 15

    std::println("KMP={}, Plain={}", pos_kmp, pos_plain);
    return 0;
}
```

---

## 4. GCC 16.2.1 实测基准与复杂度回归拟合

测试环境：Arch Linux x86_64 · AMD Ryzen 9 8945HX · `g++ (GCC) 16.2.1 20260810` (`-std=c++26 -freflection`, XMake Release `-O3 -DNDEBUG`)。所有基准均注入 `alib6::perf::do_not_optimize` / `clobber_memory` 防止死代码消除（DCE）。

### 4.1 排序算法复杂度回归总览（3 组随机数据集 × 3 次重复）

| 算法 | 最大测试规模 | 最大规模耗时 | 拟合最优模型 | $R^2$ 判定系数 | Power-law $N^a$ |
| :--- | :--- | :--- | :--- | :--- | :--- |
| `bubble_sort` | $2^{12}$ ($N=4,096$) | `7.9295 ms` | $O(N^2)$ | `0.999996` | `1.1931` |
| `cocktail_sort` | $2^{12}$ ($N=4,096$) | `3.2621 ms` | $O(N^2)$ | `0.999901` | `1.0472` |
| `gnome_sort` | $2^{12}$ ($N=4,096$) | `24.2749 ms` | $O(N^2)$ | `0.999975` | `1.4036` |
| `insertion_sort` | $2^{12}$ ($N=4,096$) | `0.9099 ms` | $O(N^2)$ | `0.999965` | `0.8370` |
| `odd_even_sort` | $2^{12}$ ($N=4,096$) | `5.6467 ms` | $O(N^2)$ | `0.999666` | `1.1530` |
| `selection_sort` | $2^{12}$ ($N=4,096$) | `3.4410 ms` | $O(N^2)$ | `0.999997` | `1.0580` |
| `comb_sort` | $2^{18}$ ($N=262,144$) | `15.7216 ms` | $O(N \log N)$ | `0.999678` | `0.8874` |
| `shell_sort` | $2^{18}$ ($N=262,144$) | `49.2428 ms` | $O(N \log N)$ | `0.987667` | `0.9786` |
| `quick_sort<PartitionLomuto>` | $2^{18}$ ($N=262,144$) | `10.9964 ms` | $O(N \log N)$ | `0.999988` | `0.8364` |
| `quick_sort<PartitionHoare>` | $2^{18}$ ($N=262,144$) | `12.2337 ms` | $O(N \log N)$ | `0.999961` | `0.8562` |
| `quick_sort<PartitionMedianThree>` | $2^{18}$ ($N=262,144$) | `12.6474 ms` | $O(N \log N)$ | `0.999967` | `0.8585` |
| `std::sort`（对照基准） | $2^{18}$ ($N=262,144$) | `10.2236 ms` | $O(N \log N)$ | `0.999982` | `0.8350` |

<details>
<summary>展开查看大规模排序 ($2^{14} \sim 2^{18}$) 逐档耗时明细 (ms)</summary>

| 规模 | `comb_sort` | `shell_sort` | `quick<Lomuto>` | `quick<Hoare>` | `quick<MedianThree>` | `std::sort` |
| :--- | :--- | :--- | :--- | :--- | :--- | :--- |
| $2^{14}$ ($N=16,384$) | `0.7256` | `1.2347` | `0.5336` | `0.6247` | `0.6441` | `0.5050` |
| $2^{15}$ ($N=32,768$) | `1.6207` | `2.9864` | `1.1546` | `1.3195` | `1.3700` | `1.0590` |
| $2^{16}$ ($N=65,536$) | `3.5079` | `7.5397` | `2.4209` | `2.7804` | `2.8649` | `2.2814` |
| $2^{17}$ ($N=131,072$) | `7.1029` | `18.1767` | `5.1594` | `5.8098` | `5.9884` | `4.7866` |
| $2^{18}$ ($N=262,144$) | `15.7216` | `49.2428` | `10.9964` | `12.2337` | `12.6474` | `10.2236` |

</details>

### 4.2 字符串搜索基准：KMP vs Plain Search（防 DCE 真实测速）

1. **1 MB 随机近似文本**（`'a' * 1MB` 在下标 `800000` 匹配 `"abc"`，4,000 次）：
   - `KMP Search with Precomputed KmpContext (1MB)`：**`1.077724 ms`**（CV `1.0391%`，`alib5` 对照 `1.064930 ms`）
   - `KMP Search On-the-Fly (1MB)`：**`1.067256 ms`**（CV `1.2943%`，`alib5` 对照 `1.068585 ms`）
   - `Plain Search (1MB)`：**`3.190014 ms`**（CV `0.9133%`，`alib5` 对照 `1.353524 ms`）
2. **对抗性最坏失配数据（Adversarial 100k）**（`100,000` 个 `'a'` 中匹配 `200` 个 `'a' + 'b'`，10,000 次）：
   - `KMP Search with KmpContext (Adversarial 100k)`：**`133.154236 us`**（CV `0.9562%`，`alib5` 对照 `133.660749 us`）
   - `Plain Search (Adversarial 100k)`：**`573.935220 us`**（CV `3.0087%`，`alib5` 对照 `8.990329 ms`）

> 结论：无论在常规 1 MB 扫描还是对抗性高失配输入下，带有 `KmpContext` 的 `alib6::algo::kmp_search` 均保持严格线性 $O(N)$ 耗时（100k 对抗场景比 `plain_search` 快 **4.31x**），且在 `KmpContext` 注入 PMR 资源池时可做到 100% 内存回收无泄漏（见 `tests/alib6/test_algo.cpp::PMRMemoryIsolationAndLeakCheck`）。

---

## 5. 复现基准与单测

```bash
# 运行 alib6.algo 单元测试（含边界数组与 PMR 泄漏校验）
xmake b gtest6 && xmake r gtest6 --gtest_filter="AlgoTest.*"

# 运行算法性能与复杂度回归基准
xmake f -m release && xmake b bench6 && xmake r bench6 --section algo
```
源码：[`benchmarks/alib6/main.cpp`](../../benchmarks/alib6/main.cpp)
