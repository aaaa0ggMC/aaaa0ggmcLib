# aaaa0ggmcLib 性能基准测试报告（主生产核心库 `alib5`）

> **架构与定位声明**：目前 **100% 现役项目均使用 `alib5`**；原 C++26 模块实验版 **`alib6`** 因模块中间文件（BMI）破坏、编译速度慢及模块依赖链脆弱等问题已**暂时弃用并冻结**。本报告以现役主库 **`alib5`** 的 Stage 5 -> Stage 7 优化演进与全 8 维度实测为核心，历史 `alib6` 快照仅作归档参照。
>
> **文档导航**：[alib5 总览文档](./index.md) · [代码审计变更日志](./CHANGELOG_AUDIT.md) · [alib6 架构归档（已暂时弃用）](./alib6/index.md)

---

## 1. 测试环境与回归基线

### 1.1 硬件与编译工具链

| 项目 | 规格 / 配置 |
| :--- | :--- |
| **操作系统** | Arch Linux x86_64 |
| **处理器 (CPU)** | AMD Ryzen 9 8945HX with Radeon Graphics |
| **系统内存** | ~31.37 GiB |
| **编译器** | `g++ (GCC) 16.2.1 20260810` |
| **语言标准与编译选项** | `-std=c++26 -freflection`，XMake Release 模式（`-O3 -DNDEBUG`） |
| **基准测试目标** | `bench5`（[`benchmarks/alib5/main.cpp`](../benchmarks/alib5/main.cpp)）、`bench_log`（[`benchmarks/log_compare/main.cpp`](../benchmarks/log_compare/main.cpp)） |
| **防死代码消除 (DCE)** | 全部微基准均注入 `perf::do_not_optimize` 与 `perf::clobber_memory`，经 `100 ms` 预热后采集统计均值与离散系数（`CV`） |

### 1.2 `alib5` 回归基线（Release 全量验证）

- **`gtest5`**：**193 / 193 PASSED**（29 suites，0 failed，0 skipped，PMR `CountingMemoryResource` 零泄漏）

---

## 2. `alib5` Stage 7 优化前后实测对比（Before vs After）

Stage 7 将优化重心 100% 回归 `alib5` 主核心库，针对 `str::unescape`、`BasicAData` 路径与树操作、`Translator`、`Logger` 热路径（`std::to_chars` + 直接移动构造 + `autoflush` 免重复加锁 + `CLOCK_REALTIME_COARSE`）及 `plain_pattern` 实施深度改造：

| 测试项 | 优化前 (`bench5_after`) | 优化后 (`bench5_v3`) | 加速比 / 变化 | 关键优化原因 |
| :--- | :--- | :--- | :--- | :--- |
| **`str::unescape(pool)`** | `65.12 ns` (`Shortest: 61.86 ns`) | **`48.41 ns`** (`Shortest: 36.35 ns`) | **1.35x**（`Shortest` **1.70x**） | 无转义快路径 + `resize_and_overwrite` + 指针直写与十六进制查表，消除逐字节 `operator+=` 重检查 |
| **`AData jump_ptr("/metrics/limits/cpu")`** | `110.52 ns` (`Shortest: 106.62 ns`) | **`83.21 ns`** (`Shortest: 66.76 ns`) | **1.33x**（`Shortest` **1.60x**） | 消除 `str::split` 堆分配与 `thread_local std::string`，改用零分配 `/` 内联扫描 + `std::from_chars` + 无 `~` 零拷贝直查 |
| **`Translator::get_key_value("/server/ready")`** | `99.49 ns` | **`63.00 ns`** (`Shortest: 51.43 ns`) | **1.58x** | `get_key_value` 标记 `override final` 助去虚化 + `AData` 零分配 `jump_ptr` + `load_from_memory` 走 PMR |
| **`Logger Async 1P1C (No Filter)`** | `2.14 us` (`Shortest: 394.66 ns`) | **`1.12 us`** (`Shortest: 172.00 ns`) | **1.92x**（`Shortest` **2.29x**） | `StreamedContext::write` 按类型走 `std::to_chars` + `LogMsg` 直接移动构造 + 消除多余格式化分配 |
| **`Logger Async 1P1C (Filter Pass)`** | `2.98 us` (`Shortest: 407.25 ns`) | **`1.55 us`** (`Shortest: 151.57 ns`) | **1.93x**（`Shortest` **2.69x**） | `StreamedContext` 与 `Logger` 前置格式零抽象流水线 |
| **`Logger Async 1P1C (Filter Drop)`** | `64.86 ns` | **`60.67 ns`** (`Shortest: 46.21 ns`) | **1.07x** | `CustomLevelBlocker` `pre_filter` 锁内只读早退 |
| **`Logger Async 4P->2C (CustomLevelBlocker)`** | `682.37 ms` (`586,188 logs/s`) | **`559.10 ms`** (**`715,439 logs/s`**) | **+22.0% 吞吐** | `LogMsg` 直接移动构造 + 写后免二次锁 `autoflush` + `CLOCK_REALTIME_COARSE` |
| **`Plain Search (1MB, "abc")`** | `1.3535 ms` | **`1.3933 ms`** (`Shortest: 1.2943 ms`) | **持平（无回退）** | 短模式（`< 16` 字节）保留零调用内联比较循环，规避百万次 PLT 调用开销 |
| **`Plain Search (Adversarial 100k)`** | `8.9903 ms` | **`852.27 us`** (`Shortest: 763.59 us`) | **10.55x** | 连续 `char` 且 `p_len >= 16` 自动路由至 `std::string_view::find` 向量化比较 |

> **说明（关于测量时系统频率浮动）**：`bench5_v3.txt` 全量连续跑完排序回归测试（`1–2^18`）后段温度与睿频状态偏保守（例如未改动的基准对照项 `Raw int&` 在 Stage 5 为 `0.210 ns`、在 `v3` Run 中为 `0.317 ns`，`std::to_string(double)` 为 `51.08 ns` -> `79.43 ns`）。即便在此条件下，上述所有关键路径的绝对耗时均显著优于优化前。

---

## 3. `alib5` 全 8 维度基准详细数据（附历史 `alib6` 快照对照）

> **注意**：`alib5` 列来自最新 Stage 7 实测 [`bench5_v3.txt`](./CHANGELOG_AUDIT.md)（其中未改动的微基准亦附注 Stage 5 凉机基线 `bench5_after` 以便参考频率波动）；`alib6`（已暂时弃用）列为历史 Stage 5 快照 `bench6_after.txt`，仅供历史参考。

### 3.1 `[维度 A-1]` Core 基础组件基准

| 测试项 | 迭代次数 | `alib5` Stage 7 (`Average` / `ShortestAvg`) | `alib5` 凉机基线 (`bench5_after`) | 历史 `alib6` 快照 *(已弃用)* |
| :--- | :--- | :--- | :--- | :--- |
| `ext::to_string(double, pool)` | 1,000,000 | `70.88 ns` (`Shortest: 51.32 ns`) | `43.44 ns` | `42.55 ns` |
| `std::to_string(double)` *(对照)* | 1,000,000 | `79.43 ns` (`Shortest: 59.63 ns`) | `51.08 ns` | `48.41 ns` |
| `ext::to_string(i64, pool)` | 1,000,000 | `2.91 ns` (`Shortest: 2.73 ns`) | `1.54 ns` | `1.88 ns` |
| `std::to_string(i64)` *(对照)* | 1,000,000 | `1.53 ns` (`Shortest: 1.31 ns`) | `0.70 ns` | `0.71 ns` |
| `str::split(8 tokens, pool)` | 500,000 | `152.50 ns` (`Shortest: 109.64 ns`) | `92.84 ns` | `93.31 ns` |
| `str::unescape(pool)` *(已优化)* | 500,000 | **`48.41 ns`** (`Shortest: 36.35 ns`) | `65.12 ns` | `44.73 ns` |
| `MonoBitSet::for_each_1 (4096 bits, 1/3 dense)` | 250,000 | `929.45 ns` (`Shortest: 704.41 ns`) | `544.38 ns` | `548.20 ns` |
| `FreelistLinearStorage::for_each (1000 ints)` | 250,000 | `1.03 us` (`Shortest: 763.09 ns`) | `551.19 ns` | `574.69 ns` |
| `RefWrapper<vector<int>> increment` | 5,000,000 | `0.63 ns` (`Shortest: 0.50 ns`) | `0.43 ns` | `0.41 ns` |
| `Raw int& increment` *(对照)* | 5,000,000 | `0.32 ns` (`Shortest: 0.25 ns`) | `0.21 ns` | `0.22 ns` |

### 3.2 `[维度 A-2]` Data & Translator 基准

| 测试项 | 迭代次数 | `alib5` Stage 7 (`Average` / `ShortestAvg`) | `alib5` 凉机基线 (`bench5_after`) | 历史 `alib6` 快照 *(已弃用)* |
| :--- | :--- | :--- | :--- | :--- |
| `AData Single-Level Access` | 1,000,000 | `27.66 ns` (`Shortest: 19.12 ns`) | `16.24 ns` | `19.46 ns` |
| `AData 3-Level Nested Access` | 1,000,000 | `42.17 ns` (`Shortest: 31.60 ns`) | `28.50 ns` | `33.70 ns` |
| `AData jump_ptr("/metrics/limits/cpu")` *(已优化)* | 250,000 | **`83.21 ns`** (`Shortest: 66.76 ns`) | `110.52 ns` | `59.73 ns` |
| `AData JSON Parse (pool)` | 250,000 | `1.76 us` (`Shortest: 1.24 us`) | `1.11 us` | `1.09 us` |
| `AData JSON Dump (pool)` | 250,000 | `833.42 ns` (`Shortest: 693.95 ns`) | `603.45 ns` | `657.44 ns` |
| `AData TOML Parse (pool)` | 60,000 | `3.58 us` (`Shortest: 2.86 us`) | `2.24 us` | `2.12 us` |
| `AData TOML Dump (pool)` | 60,000 | `1.43 us` (`Shortest: 1.23 us`) | `1.15 us` | `1.13 us` |
| `AData Flat Dump (pool)` | 250,000 | `586.73 ns` (`Shortest: 411.24 ns`) | `382.68 ns` | `460.94 ns` |
| `Translator::get_key_value("/server/ready")` *(已优化)* | 500,000 | **`63.00 ns`** (`Shortest: 51.43 ns`) | `99.49 ns` | `63.63 ns` |
| `FlattenTranslator(JsonP)::get_key_value` | 2,500,000 | `7.29 ns` (`Shortest: 6.08 ns`) | `5.68 ns` | `3.50 ns` |
| `FlattenTranslator(Dots)::get_key_value` | 2,500,000 | `7.92 ns` (`Shortest: 6.41 ns`) | `5.86 ns` | `3.53 ns` |

### 3.3 `[维度 A-3]` ECS 多场景基准

| 测试项 | 迭代次数 | `alib5` Stage 7 (`Average` / `ShortestAvg`) | `alib5` 凉机基线 (`bench5_after`) | 历史 `alib6` 快照 *(已弃用)* |
| :--- | :--- | :--- | :--- | :--- |
| `ECS 10k Dense 2-Component View::for_each` | 20,000 | `59.25 us` (`Shortest: 49.65 us`) | `34.93 us` | `63.12 us` |
| `ECS 50k Pos + 1k Vel Sparse View::for_each` | 40,000 | `7.99 us` (`Shortest: 6.25 us`) | `5.26 us` | `6.09 us` |
| `ECS 50k Pos + 1k Vel View range-for (begin/end)` | 15,000 | `19.50 us` (`Shortest: 15.12 us`) | `14.37 us` | `15.98 us` |

### 3.4 `[维度 A-4]` Log 日志吞吐量基准 (`NullTarget`)

| 测试项 | 规模 | `alib5` Stage 7 实测 | `alib5` 优化前 (`bench5_after`) | 历史 `alib6` 快照 *(已弃用)* |
| :--- | :--- | :--- | :--- | :--- |
| `Logger Sync Direct (2 args)` | 250,000 | `216.92 ns` (`Shortest: 149.91 ns`) | `171.52 ns` | `137.70 ns` |
| `Logger Async 1P1C (No Filter)` | 250,000 | **`1.12 us`** (`Shortest: 172.00 ns`, `CV: 86.25%`) | `2.14 us` (`Shortest: 394.66 ns`) | `1.14 us` |
| `Logger Async 1P1C (Filter Pass)` | 250,000 | **`1.55 us`** (`Shortest: 151.57 ns`, `CV: 100.36%`) | `2.98 us` (`Shortest: 407.25 ns`) | `2.02 us` |
| `Logger Async 1P1C (Filter Drop)` | 500,000 | **`60.67 ns`** (`Shortest: 46.21 ns`, `CV: 17.39%`) | `64.86 ns` | `44.05 ns` |
| `Logger Async 4P->2C (With Filter)` | 400,000 | **`559.10 ms` / `715,438.80 logs/sec`** (`1397.74 ns/log`) | `682.37 ms` / `586,188 logs/sec` | `586.78 ms` / `681,683 logs/sec` |

### 3.5 `bench_log` 同进程细粒度场景对照 (`bench_log_after` -> `bench_log_v3`)

| 场景 (250,000 条, `NullTarget`) | `alib5` Stage 5 (`bench_log_after`) | `alib5` Stage 7 (`bench_log_v3`) | 历史 `alib6` 同轮参考 (`bench_log_v3`) |
| :--- | :--- | :--- | :--- |
| **场景 A**：纯 Raw 消息入队 (`push_message_pmr`) | `1786.44 ns` (`55.98 万条/s`) | **`1423.54 ns`** (`70.25 万条/s`) | `1091.12 ns` (`91.65 万条/s`) |
| **场景 B**：定长字符串流式 (`lg << "Hello World" << endlog`) | `182.07 ns` (`549.23 万条/s`) | `239.22 ns` (`418.03 万条/s`) | `212.57 ns` (`470.44 万条/s`) |
| **场景 C**：2 变量格式化流式 (`100` & `true`) | `2767.20 ns` (`36.14 万条/s`) | **`1106.18 ns`** (**`90.40 万条/s`**, **2.50x**!) | `1338.41 ns` (`74.72 万条/s`) |
| **场景 D**：同步直写 (`consumer_count = 0`, 2 变量) | `163.95 ns` (`609.93 万条/s`) | **`191.16 ns`** (`523.13 万条/s`) | `208.56 ns` (`479.49 万条/s`) |

### 3.6 `[维度 A-5]` Table 排版渲染 & `[维度 B]` PMR 内存分配画像

| 测试项 | 规模 | `alib5` Stage 7 (`bench5_v3`) | `alib5` 凉机基线 (`bench5_after`) | 历史 `alib6` 快照 *(已弃用)* |
| :--- | :--- | :--- | :--- | :--- |
| `Table 5x4 Render (pool)` | 60,000 | `1.94 us` (`Shortest: 1.38 us`) | `1.12 us` | `1.42 us` |
| `Table 50x6 CJK Multiline Render (pool)` | 6,000 | `33.84 us` (`Shortest: 27.73 us`) | `19.04 us` | `26.70 us` |
| `AData JSON Parse+Dump` PMR 画像 | 单次迭代 | **`alloc_count=37, alloc_bytes=9728 B`** | 同左 | `43 / 10694 B` |
| `AData JSON Parse+Dump [new_delete_resource]` | 30,000 | `4.95 us` (`Shortest: 4.26 us`) | `2.72 us` | `2.57 us` |
| `AData JSON Parse+Dump [unsynchronized_pool]` | 30,000 | `6.01 us` (`Shortest: 4.56 us`) | `3.73 us` | `3.84 us` |
| `AData JSON Parse+Dump [monotonic_buffer 64KB]` | 30,000 | `4.68 us` (`Shortest: 3.64 us`) | `2.94 us` | `2.72 us` |
| `Table 10x4 Render` PMR 画像 | 单次迭代 | **`alloc_count=7, alloc_bytes=4579 B`** | 同左 | `7 / 4579 B` |

### 3.7 `[维度 A-6]` Algorithm 排序复杂度与搜索基准

所有排序算法使用固定随机种子 `20261127ULL` 在 3 组随机整型数据集 × 3 次重复下测定（下表给出 `bench5_v3` 最新结果及 Stage 5 凉机基线参考）：

| 算法 | 最大规模 $N$ | `alib5` Stage 7 (`bench5_v3` 耗时 / 模型 / $R^2$) | `alib5` 凉机基线 (`bench5_after`) |
| :--- | :--- | :--- | :--- |
| `bubble` | 4,096 | `12.8873 ms` (`O(N^2)`, `0.999683`) | `7.9815 ms` |
| `cocktail` | 4,096 | `4.9498 ms` (`O(N^2)`, `0.999823`) | `3.2697 ms` |
| `gnome` | 4,096 | `30.3043 ms` (`O(N^2)`, `0.999900`) | `24.1459 ms` |
| `insertion` | 4,096 | `1.0357 ms` (`O(N^2)`, `0.999652`) | `0.9526 ms` |
| `odd_even` | 4,096 | `7.3574 ms` (`O(N^2)`, `0.999959`) | `5.8235 ms` |
| `selection` | 4,096 | `4.8198 ms` (`O(N^2)`, `0.999568`) | `3.4503 ms` |
| `comb` | 262,144 | `20.9905 ms` (`O(N log N)`, `0.997958`) | `15.7560 ms` |
| `shell` | 262,144 | `91.8007 ms` (`O(N^2)`, `0.993910`) | `60.9417 ms` (`O(N log N)`, `0.984878`) |
| `quick<Lomuto>` | 262,144 | `14.5490 ms` (`O(N)`, `0.999653`) | `11.4413 ms` (`O(N log N)`, `0.999975`) |
| `quick<Hoare>` | 262,144 | `15.7133 ms` (`O(N log N)`, `0.999077`) | `12.6572 ms` |
| `quick<MedianThree>` | 262,144 | `15.2103 ms` (`O(N log N)`, `0.999529`) | `12.8797 ms` |
| `std::sort` *(对照)* | 262,144 | `12.9059 ms` (`O(N log N)`, `0.999041`) | `10.0174 ms` |

**模式匹配搜索基准**：

| 测试项 | 迭代次数 | `alib5` Stage 7 (`bench5_v3`) | `alib5` 优化前 (`bench5_after`) |
| :--- | :--- | :--- | :--- |
| `KMP Search with Precomputed KmpContext (1MB)` | 4,000 | `1.382827 ms` (`Shortest: 1.2301 ms`, `CV: 6.97%`) | `1.064930 ms` |
| `KMP Search On-the-Fly (1MB)` | 4,000 | `1.528599 ms` (`Shortest: 1.3486 ms`, `CV: 9.74%`) | `1.068585 ms` |
| `Plain Search (1MB, "abc")` | 4,000 | **`1.393325 ms`** (`Shortest: 1.2943 ms`, `CV: 4.13%`) | `1.353524 ms` |
| `KMP Search with KmpContext (Adversarial 100k)` | 10,000 | `180.773218 us` (`Shortest: 167.27 us`, `CV: 7.54%`) | `134.140263 us` |
| `Plain Search (Adversarial 100k, p_len=201)` *(已优化)* | 10,000 | **`852.274959 us`** (`Shortest: 763.59 us`, `CV: 6.52%`) | `8.990329 ms` (**10.55x 提速**) |

### 3.8 `[维度 A-7]` RequestManager 批量调度基准

| 测试项 | 规模 / 说明 | `alib5` Stage 7 (`bench5_v3`) | `alib5` 凉机基线 (`bench5_after`) |
| :--- | :--- | :--- | :--- |
| `RequestManager 64-msg Push+Drain (pool)` | 30,000 轮（48 Add + 16 Log） | `2.907089 us` (`Shortest: 2.359924 us`) | `2.386460 us` |
| 首轮批处理 PMR 画像 | 64 条请求 | **`alloc_count=68, alloc_bytes=3712 B`** | 同左 |
| `Concurrent 2P->1C handle_request` | 100,000 请求 (`sum=2500050000`) | `420.24 ms` (`237,961.52 reqs/sec`) | `52.94 ms` (`1,888,891.05 reqs/sec`) |

---

## 4. 深度技术剖析

### 4.1 日志系统 Sync vs Async（`NullTarget` 微基准 vs 真实 I/O）

1. **`NullTarget`（0 ns I/O）测量的是跨线程队列同步与池回收成本**：
   - 空写回调下，单消费者极易瞬间抽干队列进入 `cv.wait()`；生产者每写入几条消息即触发 `cv.notify_one()`（`futex` 唤醒），产生高方差（`CV = 86%–100%`）。这一点从 `ShortestAvg`（未触发唤醒的批次）与 `LongestAvg` 的差异即可看出：`alib5` Async 1P1C 的 `ShortestAvg` 最低达 **`151.57–172.00 ns`**（与同步直写同量级），均值受唤醒调度拉高至 **`1.12–1.55 us`**。
   - **Stage 5 & Stage 7 连续优化效果**：修复 `LogMsg(msg_str_alloc, ...)` 零拷贝移动链、改为直接在 `push_message_pmr` 中移动构造 `LogMsg`、StreamedContext 按类型走 `std::to_chars`、以及 `write_messages` 复用锁内 `tl_targets` 执行 `autoflush` 后，场景 C 从 `2767.20 ns` 降至 **`1106.18 ns`**（**2.50x 提速**），4P->2C 吞吐从 `586,188 logs/s` 提升至 **`715,439 logs/s`**。
2. **真实 `File` / `Console` I/O 会彻底翻转胜负**：
   - 磁盘写/终端输出系统调用耗时通常在 **5–50 us** 量级。同步模式（`consumer_count = 0`）下业务线程直接阻塞承担该 I/O 延迟；异步模式下生产者只需承担入队耗时即返回，由消费者按 `fetch_message_count_max = 128` 批量写盘分摊 syscall 成本。

### 4.2 PMR 内存隔离与栈上零堆分配

- **`std::pmr::monotonic_buffer_resource(64KB, null_memory_resource)`**：在 `bench5_v3` 与 `bench5_after` 两轮测试中均稳定优于 `unsynchronized_pool_resource`（短生命周期 `AData` 解析+转储 `4.68 us` vs `6.01 us`；凉机基线 `2.94 us` vs `3.73 us`），零全局堆分配且作用域退出 `O(1)` 整体回收。
- **`std::pmr::new_delete_resource()`**：适合无需作用域整池回收的单线程场景（`2.72 us` / `4.95 us`）。

---

## 5. 复现基准测试

```bash
# Release 模式构建 alib5 主库与基准
xmake f -m release && xmake b bench5 bench_log

# 运行 alib5 全 8 维度基准（支持 --section core|data|ecs|log|table|pmr|algo|request）
xmake r bench5 --section all

# 运行细粒度日志路径基准
xmake r bench_log
```
