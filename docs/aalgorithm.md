# `alib5::algo` — 排序与模式匹配算法库

> **头文件 / Header**: `#include <alib5/aalgorithm.h>`（聚合 `algorithm/sort.h` 与 `algorithm/search.h`）  
> **核心命名空间**: `alib5::algo::sort`、`alib5::algo::search`  
> **测试覆盖 / Tests**: `tests/alib5/test_algo.cpp`

---

## 1. 模块布局与核心概念

`alib5` 算法库采用纯头文件模板实现，接口贴近 STL 迭代器风格，同时提供**交换过程注入追踪（Swap/Move Injection）**与**PMR 可注入 KMP 模式上下文**能力：

- `include/alib5/aalgorithm.h`：统一聚合入口
- `include/alib5/algorithm/sort.h`：聚合 9 种常规随机访问排序算法；定义 `ALIB5_ALGO_ENABLE_ENTERTAIN` 后额外引入 `bozo` 与 `sleep`
- `include/alib5/algorithm/sorts/base.h`：聚合 `bases/pos_iterator.h`（`InjectPosIterator`）与 `bases/wrapper_concepts.h`（`IsCompareFn`, `IsInjectFn`, `IsRandomAccessIterator`, `wrap_compare`, `wrap_inject`, `make_inject_iterator`）
- `include/alib5/algorithm/search.h`：聚合 `searches/base.h`（`search_npos`, `IsGenericIterator`, `IsComparableIterators`）、`searches/plain.h` 与 `searches/kmp.h`

---

## 2. 排序算法 (`alib5::algo::sort`)

### 2.1 通用函数签名与 `InjectPosIterator` 机制

所有比较排序算法统一采用如下签名形式：

```cpp
template<
    /* 算法专属模板参数（如 PartitionMethod / ShellGapType / GapFactor） */,
    IsRandomAccessIterator IterType,
    IsCompareFn<typename std::iterator_traits<IterType>::value_type> CompareFn,
    IsInjectFn InjectFn = std::nullptr_t
>
void sort_fn(
    IterType i_begin,
    IterType i_end,
    CompareFn&& i_compare,
    bool reverse = false,
    InjectFn&& i_inject = nullptr
);
```

- **`reverse`**：为 `true` 时通过 `wrap_compare` 动态反转为 `compare(b, a)` 实现降序排序，无需改写比较器。
- **`i_inject`（零开销特化）**：
  - 当传入 `nullptr`（默认）时，`InjectPosIterator<IterType, std::nullptr_t>` 在编译期特化为无索引计数器的直通包装器，`wrap_inject` 在编译期消除回调调用，**零额外性能损失**。
  - 当传入回调 `(std::size_t prev_idx, std::size_t aft_idx)` 时，适用于排序可视化、交换次数统计或伴随数组同步置换（注意：插入/希尔排序为元素平移语义，传入 `(src_idx, dst_idx)`）。

### 2.2 算法清单与头文件映射

| 算法 | 头文件 (`algorithm/sorts/random_access/`) | 平均复杂度 | 最坏复杂度 | 额外空间 | 特性与可选策略 |
| :--- | :--- | :--- | :--- | :--- | :--- |
| `bubble` | `bubble.h` | $O(N^2)$ | $O(N^2)$ | $O(1)$ | 稳定；单轮无交换提前剪枝退出 |
| `cocktail` | `cocktail.h` | $O(N^2)$ | $O(N^2)$ | $O(1)$ | 稳定；双向交替冒泡 |
| `comb` | `comb.h` | $O(N \log N)$ | $O(N^2)$ | $O(1)$ | 不稳定；模板参数 `float GapFactor = 1.247f`（要求 `> 1`） |
| `gnome` | `gnome.h` | $O(N^2)$ | $O(N^2)$ | $O(1)$ | 稳定；类似插入的单游标冒泡 |
| `insertion` | `insertion.h` | $O(N^2)$ | $O(N^2)$ | $O(1)$ | 稳定；移动赋值优化，近有序数据极快 |
| `odd_even` | `odd_even.h` | $O(N^2)$ | $O(N^2)$ | $O(1)$ | 稳定；奇偶交替扫描 |
| `selection` | `selection.h` | $O(N^2)$ | $O(N^2)$ | $O(1)$ | 不稳定；每轮最多一次交换 |
| `shell<GapType>` | `shell.h` | $O(N^{1.3}) \sim O(N \log N)$ | $O(N^2)$ | $O(1)$ | 不稳定；支持 `ShellGapType::{Div2, Knuth, Hibbard}`（默认 `Div2`） |
| `quick<PartitionMethod>` | `quick.h` | $O(N \log N)$ | $O(N^2)$ | $O(\log N)$ | 迭代栈实现（非递归，预留 256 节点）；策略：`PartitionMedianThree`（默认）、`PartitionHoare`（追踪枢轴位置）、`PartitionLomuto` |
| `bozo` *(娱乐)* | `bozo.h` | $O(N \cdot N!)$ | 无界 | $O(1)$ | 需定义 `ALIB5_ALGO_ENABLE_ENTERTAIN`；模板参数 `SwapsBetweenChecks = 31`（建议奇数） |
| `sleep` *(娱乐)* | `sleep.h` | 依赖调度器 | — | $O(N)$ | 需定义 `ALIB5_ALGO_ENABLE_ENTERTAIN`；不支持 `CompareFn` 与 `inject`，每元素启 `std::jthread`，非正数截断为 0 睡眠 |

### 2.3 边界安全性修复记录 (`quick.h`)

- 在 `quick()` 入口新增 `if (std::distance(begin, end) <= 1) return;` 提前返回，消除空区间或单元素区间执行 `end - 1` 导致的迭代器越界未定义行为（UB）。
- 在 `PartitionLomuto::partition` 中将子区间判断改写为 `if (i - low > 1)` 与 `if (high - i > 1)`，在 `PartitionHoare::partition` 中增加 `if (h > low) --h; else break;`，彻底消除构造 `begin - 1` 越界迭代器的 UB。

```cpp
#include <alib5/aalgorithm.h>
#include <vector>
#include <functional>

using namespace alib5::algo;

int main() {
    std::vector<int> data = {9, 4, 7, 2, 8, 1, 5};

    // 1. 默认 Median-of-Three 快速排序（升序）
    sort::quick(data.begin(), data.end(), std::less<int>{});

    // 2. 降序 + 交换过程注入钩子
    size_t swap_count = 0;
    sort::insertion(data.begin(), data.end(), std::less<int>{}, true,
        [&swap_count](std::size_t, std::size_t) {
            ++swap_count;
        });
}
```

---

## 3. 模式匹配与搜索算法 (`alib5::algo::search`)

### 3.1 朴素匹配 (`plain_pattern`, `searches/plain.h`)

- 支持任意 `IsGenericIterator`（前向、双向或随机访问迭代器），零堆内存分配。
- 对 `std::sized_sentinel_for` 迭代器自动执行 $O(1)$ 长度剪枝（模式长度 > 主串长度直接返回 `data_end`）。
- 签名：`plain_pattern(data_begin, data_end, pattern_begin, pattern_end)`。

### 3.2 KMP 搜索 (`KmpContext` & `kmp`, `searches/kmp.h`)

- 要求 `IsRandomAccessIterator` 与 `IsComparableIterators<T1, T2>`。
- **`KmpContext<T>`**：在构造时通过 `std::pmr::memory_resource* mem`（默认 `std::pmr::get_default_resource()`）分配并预计算前缀跳转表 `std::pmr::vector<size_t> next`；搜索期间对 `KmpContext` 只读，**可安全在多线程间并发共享**（调用方需保证模式区间 `[pattern_begin, pattern_end)` 生命周期覆盖使用期）。
- **两个重载**：
  1. `kmp(data_begin, data_end, context)` — $O(N)$ 搜索，复用已计算 `next` 表（零重复分配）。
  2. `kmp(data_begin, data_end, pattern_begin, pattern_end)` — 便捷重载，按需构造临时 `KmpContext`。

```cpp
#include <alib5/aalgorithm.h>
#include <string_view>
#include <memory_resource>

using namespace alib5::algo::search;

void search_demo(std::string_view haystack, std::string_view needle) {
    std::pmr::monotonic_buffer_resource pool;
    KmpContext ctx(needle.begin(), needle.end(), &pool);

    auto it = kmp(haystack.begin(), haystack.end(), ctx);
    if (it != haystack.end()) {
        auto offset = static_cast<size_t>(it - haystack.begin());
        (void)offset;
    }
}
```

---

## 4. 实测性能基准 (`bench5` Release `-O3 -DNDEBUG`)

### 4.1 排序算法扩展曲线与复杂度拟合 (`bench5_after.txt`, 维度 A-6)

在 `AMD Ryzen 9 8945HX` + `GCC 16.2.1 (-O3 -DNDEBUG)` 下对随机 `int` 序列实测（3 组数据集 × 3 次重复）：

| 算法 | 最大测试规模 $N$ | 最大规模平均耗时 | 最高 $R^2$ 拟合模型 | $R^2$ | 估算模型 |
| :--- | :--- | :--- | :--- | :--- | :--- |
| `bubble` | $2^{12}$ (4,096) | 7.9815 ms | $O(N^2)$ | `0.999992` | $O(N^2)$ |
| `cocktail` | $2^{12}$ (4,096) | 3.2697 ms | $O(N^2)$ | `0.999885` | $O(N^2)$ |
| `gnome` | $2^{12}$ (4,096) | 24.1459 ms | $O(N^2)$ | `0.999961` | $O(N^2)$ |
| `insertion` | $2^{12}$ (4,096) | 0.9526 ms | $O(N^2)$ | `0.999416` | $O(N^2)$ |
| `odd_even` | $2^{12}$ (4,096) | 5.8235 ms | $O(N^2)$ | `0.999751` | $O(N^2)$ |
| `selection` | $2^{12}$ (4,096) | 3.4503 ms | $O(N^2)$ | `0.999999` | $O(N^2)$ |
| `comb` | $2^{18}$ (262,144) | 15.7560 ms | $O(N \log N)$ | `0.999977` | $O(N \log N)$ |
| `shell<Div2>` | $2^{18}$ (262,144) | 60.9417 ms | $O(N \log N)$ | `0.984878` | $O(N \log N)$ |
| `quick<PartitionLomuto>` | $2^{18}$ (262,144) | **11.4413 ms** | $O(N \log N)$ | `0.999975` | $O(N \log N)$ |
| `quick<PartitionHoare>` | $2^{18}$ (262,144) | 12.6572 ms | $O(N \log N)$ | `0.999822` | $O(N \log N)$ |
| `quick<PartitionMedianThree>` | $2^{18}$ (262,144) | 12.8797 ms | $O(N \log N)$ | `0.999941` | $O(N \log N)$ |
| `std::sort` *(基线参考)* | $2^{18}$ (262,144) | 10.0174 ms | $O(N \log N)$ | `0.999991` | $O(N \log N)$ |

> **历史大规模渐近回归数据摘要**（见 `docs/perf/perf_summary.txt`，GCC 16.1.1 早期测试至 $N = 2^{24}$ / 16,777,216）：
> `std::sort` (41,589.1 ms) ≈ `quick<Lomuto>` (48,343.7 ms) ≈ `quick<Hoare>` (50,321.7 ms) ≈ `quick<MedianThree>` (52,025.5 ms) > `comb` (34,846.4 ms) > `shell<Knuth>` @ $2^{20}$ (3,935.27 ms) > `shell<Hibbard>` @ $2^{20}$ (6,415.27 ms) > `shell<Div2>` @ $2^{20}$ (19,555.1 ms)。

### 4.2 模式匹配基准 (维度 A-6: Stage 5 → Stage 7)

| 基准项 | 测试轮次 | 优化前 (`bench5_after`) | Stage 7 (`bench5_v3`, `ShortestAvg` / `CV`) |
| :--- | :--- | :--- | :--- |
| `KMP Search with Precomputed KmpContext (1MB)` | 4,000 | **1.0649 ms** | `1.3828 ms` (`1.2301 ms` / 6.97%) |
| `KMP Search On-the-Fly (1MB)` | 4,000 | **1.0686 ms** | `1.5286 ms` (`1.3486 ms` / 9.74%) |
| `Plain Search (1MB, "abc")` | 4,000 | `1.3535 ms` | **`1.3933 ms`** (`1.2943 ms` / 4.13%，短模式走零调用内联循环) |
| `KMP Search with KmpContext (Adversarial 100k)` | 10,000 | **134.14 μs** | **`180.77 μs`** (`167.27 μs` / 7.54%) |
| `Plain Search (Adversarial 100k, p_len=201)` | 10,000 | `8.9903 ms` | **`852.27 μs`** (`763.59 μs` / 6.52%，长连续 `char` 模式提速 **10.55x**) |
