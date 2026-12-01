# 批量窃取请求队列 (`alib6.request`)

> 🧭 [alib6 总览](./index.md) · [仓库文档首页](../index.md) · [全维性能基准](../benchmarks.md)

`alib6.request` 是主力生产库 `alib5` 请求队列（`arequest.h`）的 **C++26 模块化前瞻移植版（Forecast Port）**，可通过 `import alib6;` 或 `import alib6.request;` 引入（并同时提供命名空间别名 `alib6::req`）。它面向高吞吐多线程场景，提供基于双缓冲批量窃取（Double-Buffered Batch Stealing）、`std::variant` 零虚表派发与全链路 PMR 内存池注入的多生产者 / 多消费者（MPMC）请求调度器。

---

## 1. 核心架构与并发机制

- **双队列解耦与整批 `swap` 窃取**：
  - 生产者队列（`request_list_pending` / `producer_batches`）与消费者队列（`request_list_consumer` / `consumer_batches`）分离锁定，减少读写线程间的直接锁竞争。
  - 生产者每累计 `conf_steal_batch_size`（默认 `32`）条请求记录一次批次边界迭代器；当消费者队列耗尽时，先在双锁保护下整体 `swap` 接管生产队列，再通过 `pmr::list::splice` O(1) 窃取单个批次至本地 `local_queue` 并在锁外执行。
- **边界一致性与零丢唤醒**：
  - 窃取批次时以 `end_pos = std::next(consumer_batches.front())` 精确对齐包含末尾元素的半开区间 `[begin, end_pos)`，一旦 `request_list_consumer` 排空立即置位 `consumer_empty.store(true, std::memory_order_release)`。
  - `producer_empty` 与 `stopped` 均在 `wake_up_mutex` 保护下更新并通知条件变量 `cv`，配合 `stop()` 广播唤醒保证所有待处理请求被完整排空后优雅退出 `handle_request()`。
- **引用安全的上下文传递 (`ContextParam`)**：
  - `handle_request(ContextParam context, ...)` 自动将值语义的 `ContextType` 解析为 `ContextType&`（同时保留指针或引用类型的原样传递），避免传入上下文结构体实例时被按值拷贝。
- **全链路 PMR 内存隔离**：
  - 构造函数接收 `pmr::memory_resource* mem = get_default_resource()`，所有内部 `pmr::list`、`pmr::deque` 以及消费者本地暂存 `local_queue` 均绑定该资源池。

---

## 2. 核心 API 参考 (`alib6.request:manager`)

| 符号 | 声明 / 签名 | 说明 |
| :--- | :--- | :--- |
| `conf_steal_batch_size` | `constexpr std::size_t conf_steal_batch_size = 32;` | 生产者记录批次边界与判断 `notify_one`/`notify_all` 的默认批次大小 |
| `IsRequestType<T, Ctx>` | `requires(T& t, Ctx& tx) { t.handle_request(tx); }` | 请求载荷类型约束概念 |
| `RequestManager` | `template<class ContextType, IsRequestType<ContextType>... RequestTypes>` | 基于 `std::variant<std::monostate, RequestTypes...>` 的请求管理器 |
| `RequestManager(...)` | `explicit RequestManager(pmr::memory_resource* mem = get_default_resource())` | 绑定内部双队列及批次索引双端队列使用的 PMR 资源 |
| `push_request<RequestType>` | `template<class RequestType, class... Args> void push_request(Args&&... args)` | 线程安全就地构造请求并按需唤醒等待中的消费者 |
| `process_batch` | `std::size_t process_batch(ContextType& context)` | 非阻塞窃取并处理至多一个批次，返回实际处理的请求数 |
| `handle_request` | `void handle_request(ContextParam context, WaitFn&& fn = _wait_for_cv)` | 阻塞循环消费请求直至 `stop()` 且全部队列排空 |
| `stop` | `void stop() noexcept` | 在 `wake_up_mutex` 下置位 `stopped = true` 并调用 `cv.notify_all()` |
| `until` | `[[nodiscard]] bool until() const noexcept` | 当生产者队列非空时返回 `true`（可作为等待谓词） |

---

## 3. 代码示例

### 3.1 单次批处理与 PMR 内存隔离

```cpp
import std;
import alib6;

struct AppContext {
    int sum{0};
    std::vector<std::string> logs;
};

struct AddReq {
    int value;
    void handle_request(AppContext& ctx) const {
        ctx.sum += value;
    }
};

struct LogReq {
    std::string_view tag;
    void handle_request(AppContext& ctx) const {
        ctx.logs.emplace_back(tag);
    }
};

int main() {
    std::pmr::unsynchronized_pool_resource pool;
    alib6::RequestManager<AppContext, AddReq, LogReq> mgr(&pool);
    AppContext ctx;

    mgr.push_request<AddReq>(10);
    mgr.push_request<AddReq>(32);
    mgr.push_request<LogReq>("init");

    std::size_t count = mgr.process_batch(ctx);
    std::println("processed={}, sum={}, logs={}", count, ctx.sum, ctx.logs.size());
    return 0;
}
```

### 3.2 多生产者并发投递与 `stop()` 优雅退出

```cpp
import std;
import alib6;

struct CounterCtx {
    std::size_t sum{0};
};

struct IncReq {
    std::size_t delta;
    void handle_request(CounterCtx& ctx) const {
        ctx.sum += delta;
    }
};

int main() {
    std::pmr::synchronized_pool_resource pool;
    alib6::RequestManager<CounterCtx, IncReq> mgr(&pool);
    CounterCtx ctx;

    std::jthread consumer([&] {
        mgr.handle_request(ctx); // 按 ContextType& 传入 ctx
    });

    {
        std::vector<std::jthread> producers;
        for (int t = 0; t < 2; ++t) {
            producers.emplace_back([&] {
                for (std::size_t i = 1; i <= 50000; ++i) {
                    mgr.push_request<IncReq>(i);
                }
            });
        }
    } // 生产者全部 join 完毕

    mgr.stop();      // 通知消费者排空剩余队列并安全退出
    consumer.join(); // ctx.sum == 2500050000
    std::println("final sum = {}", ctx.sum);
    return 0;
}
```

> 单测 `RequestTest.MultiTypeBatchStealingAndProcessing` 与 `RequestTest.ConcurrentConsumerStopsCleanly`（`tests/alib6/test_request.cpp`）验证了上述两条路径在 `CountingMemoryResource` 追踪下 `live_bytes() == 0` 且零泄漏。

---

## 4. GCC 16.2.1 性能基准与 PMR 画像

测试环境：Arch Linux x86_64 · AMD Ryzen 9 8945HX · `g++ (GCC) 16.2.1 20260810` (`-std=c++26 -freflection`, XMake Release `-O3 -DNDEBUG`)。完整数据见 `benchmarks/alib6/main.cpp` 与 [`bench6_after.txt`](../benchmarks.md)。

| 基准场景 | 测试配置 | `alib6` 实测结果 | `alib5` 对照结果 |
| :--- | :--- | :--- | :--- |
| **64 条请求批处理吞吐** (`Push+process_batch`) | 30,000 次（48 `BenchAdd` + 16 `BenchLog`，`unsynchronized_pool_resource`） | **`1.582887 us`**（CV `0.8916%`） | `2.386460 us`（CV `6.7111%`） |
| **并发 `2P -> 1C handle_request` + `stop()`** | 100,000 条请求（`sum=2500050000`） | **`172.76 ms`** / **`578,833.56 reqs/sec`**（`1727.61 ns/req`） | `52.94 ms` / `1,888,891.05 reqs/sec`（`529.41 ns/req`） |

- **PMR 分配画像**（64 条请求首发批处理，来自 `benchmarks/alib6/main.cpp`）：
  - `alloc_count = 68`
  - `alloc_bytes = 3712 B`
  - （与 `alib5` 同项画像 `alloc_count=68, alloc_bytes=3712 B` 一致。）
