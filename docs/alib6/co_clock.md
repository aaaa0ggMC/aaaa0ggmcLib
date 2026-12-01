# 协程与时钟调度系统 (`alib6.co` & `alib6.clock`)

> 🧭 [alib6 总览](./index.md) · [仓库文档首页](../index.md) · [全维性能基准](../benchmarks.md)

`alib6.co` 与 `alib6.clock` 是主力生产库 `alib5` 协程与时钟模块（`aco.h` / `aclock.h`）的 **C++26 模块化前瞻移植版（Forecast Port）**，可通过 `import alib6;` 或分别通过 `import alib6.co;` 与 `import alib6.clock;` 引入。二者协同提供基于 C++23 `std::generator<T>` 的确定性协作任务抽象、多线程同步原语以及高精度分段计时器与自适应帧率调度器。

---

## 1. 模块分区与导出符号

### 1.1 `alib6.co`

| 分区 | 核心导出符号（位于 `alib6::co`） | 关键特性 |
| :--- | :--- | :--- |
| `:concepts` | `CanUntil`, `IsTask` | `t.until()` 与协程任务概念约束 |
| `:task` | `Task<T>`, `OnErr<U>` | `std::generator<T>` 单步驱动包装与多任务降级回退适配器 |
| `:sync` | `Signal`, `WaitGroup`, `RepetitiveWork`, `ThreadingWork`, `Race<Vs...>` | 原子信号、RAII 计数等待组、可取消后台线程、异步任务与多路竞态器 |
| `:algo` | `wait_until`, `any`, `combine_tasks` | 任务驱动等待、多路竞态与多任务步进组合器 |

> `alib6.co` 同时将 `Task`、`Signal`、`WaitGroup`、`RepetitiveWork`、`ThreadingWork`、`Race` 重导出至 `alib6` 命名空间。

### 1.2 `alib6.clock`

| 分区 | 核心导出符号（位于 `alib6` 及 `alib6::time`） | 关键特性 |
| :--- | :--- | :--- |
| `:core` | `clock_source`, `Clock`, `Trigger` | `steady_clock` 分段毫秒秒表与周期性间隔触发器 |
| `:limiter` | `RateLimiter`, `Timer` | 拷贝/移动安全的自适应 FPS 帧率控制器与纳秒/毫秒定时器 |
| `:nap` | `nap`, `nap0` | 定时休眠与 `std::this_thread::yield()` 让出生成器 |

---

## 2. 协程任务与调度算法 (`alib6.co`)

### 2.1 `Task<T>` 生命周期与安全约束

`Task<T>` 封装了 C++23 `std::generator<T>`，通过 `should_next()` 与 `next()` 实现确定性单步步进：

- **禁止移动已启动任务**：`Task(Task&& other)` 会检查 `inited` 与 `other.inited`，若任务已启动则触发 `alib6::panic`（因为 `current` 迭代器绑定在协程帧句柄上）。
- **防止悬垂右值捕获**：直接向 `Task(Fn&&, Args&&...)` 传入非无状态（不可退化为函数指针 `+f`）的右值捕获 Lambda 已被显式 `= delete`；捕获型生成器应先调用生成 `std::generator<T>` 后再以 `Task(std::move(gen))` 传入，使捕获状态安全滞留于协程帧内。
- **终止校验**：当 `!should_next()` 时再次调用 `next()` 将触发 `alib6::panic("Generator has terminated!")`。

```cpp
import std;
import alib6;

std::generator<int> fibonacci() {
    int a = 0, b = 1;
    while (true) {
        co_yield a;
        auto next_val = a + b;
        a = b;
        b = next_val;
    }
}

int main() {
    alib6::co::Task task(fibonacci());
    for (int i = 0; i < 6 && task.should_next(); ++i) {
        task.next();
        std::println("Fibonacci: {}", *task.current.value());
    }
    return 0;
}
```

### 2.2 同步原语 (`Signal`, `WaitGroup`, `RepetitiveWork`, `ThreadingWork`, `Race`)

- **`Signal`**：线程安全单次原子通知信号；`fire()` 以 `memory_order_release` 置位，`ready()` / `until()` / `explicit operator bool()` 以 `memory_order_acquire` 读取。
- **`WaitGroup`**：原子计数等待组，通过 `[[nodiscard]] Guard make_guard()` 构造 RAII 守卫（析构自动递减计数），全部完成后 `ready()` / `until()` 返回 `true`；`reset()` 仅在已就绪时复位并返回 `true`。
- **`RepetitiveWork`**：基于 `std::jthread` 与 `std::shared_ptr<std::atomic<bool>>` 的循环后台任务；调用 `cancel()` 请求停止，`wait()` 通过 `done->wait(false)` 阻塞直至线程置位 `done` 并调用 `done->notify_all()` 唤醒所有等待者（`until()` 同步满足 `CanUntil`）。
- **`ThreadingWork`**：封装 `std::async(std::launch::async, f)` 返回的 `std::future<void>`，提供非阻塞轮询 `until()` 与阻塞 `wait()`。
- **`Race<Vs...>`**：按声明顺序轮询多个满足 `CanUntil` 的对象，首个就绪时记录 0 基下标 `winner` 并返回 `true`。

### 2.3 调度组合器 (`wait_until`, `any`, `combine_tasks`)

```cpp
import std;
import alib6;

int main() {
    alib6::co::Signal sig1;
    alib6::co::Signal sig2;
    alib6::co::WaitGroup wg;

    std::jthread worker([guard = wg.make_guard(), &sig2] {
        alib6::Timer(10.0).wait();
        sig2.fire();
    });

    // 1. 结合 nap0() 在轮询间隙让出 CPU 并在多条件间竞态等待
    alib6::co::Task idle(alib6::nap0());
    std::size_t winner = alib6::co::any(idle, sig1, sig2); // 返回 1 (sig2)

    // 2. 等待 wg 归零（wait_until 若任务先耗尽会触发 panic）
    alib6::co::wait_until(idle, wg);

    // 3. 组合多个任务交替步进；可选 OnErr 在主任务全部耗尽时触发回退任务
    auto t1 = alib6::nap(1.0);
    auto t2 = alib6::nap0();
    auto combined = alib6::co::combine_tasks(std::move(t1), std::move(t2));
    combined.next();
    return static_cast<int>(winner != 1);
}
```

> `combine_tasks(itasks...)` 在所有子任务均结束时会触发 `alib6::panic("All tasks expired!")`；若首参传入 `alib6::co::OnErr(fallback_task)`，则在所有子任务结束后转而步进 `fallback_task.next()`。

---

## 3. 高精度时钟与自适应帧率调度 (`alib6.clock`)

### 3.1 `Clock` 与 `Trigger`

- **`Clock`**：底层基于 `std::chrono::steady_clock`，状态机包含 `Clock::Status::{Running, Paused, Stopped}`。
  - `start()`, `pause()`, `resume()`, `stop()`, `reset()` 管理分段累计计时。
  - `now()` 返回 `std::pair<double, double>`（分别为累计总毫秒 `all_ms` 与自上次 `clear_offset()` / `start()` 以来的增量 `offset_ms`）；也可分别通过 `get_all()` 与 `get_offset()` 读取。
- **`Trigger`**：绑定外部 `Clock&` 与周期 `double ms` 的触发器（满足 `CanUntil`）：
  - `test(bool reset_if_succeeds = true)`：若 `duration < 0` 恒返回 `true`；若经过时间 `>= duration`，按 `m_recorded_time += duration` 推进相位（无累积漂移）并返回 `true`。
  - `set_clock(Clock&)`：用于宿主移动或重新绑定内部指针 `m_clock`。

### 3.2 `RateLimiter` 帧率控制器（拷贝/移动安全）与 `Timer`

`RateLimiter` 内部持有 `Clock clk`、`Trigger trig` 与目标帧率 `double desire_fps{60.0}`：

- **拷贝与移动安全性**：因为 `trig.m_clock` 指向 `this->clk`，`RateLimiter` 自定义了拷贝/移动构造函数与拷贝/移动赋值运算符，在成员拷贝/移动后显式调用 `trig.set_clock(clk)` 重绑定，彻底杜绝指向源对象的悬垂指针 UAF（由单测 `ClockTest.RateLimiterCopyAndMoveRebindsTriggerClock` 验证）。
- **零/负帧率保护**：当 `desire_fps <= 0` 时，`wait()` 立即返回不阻塞。
- **碎片时间利用**：
  - `wait()`：当剩余时间 `remaining > 1.0 ms` 时按 `remaining * 500 us` 自适应休眠，临近帧边界自旋对准。
  - `wait(Fn&& fn)`：等待期间持续回调 `fn(remaining)` 或 `fn()`。
  - `wait(co::Task<T>& task)`：等待下一帧的间隙持续推进协程任务 `task.next()`；若 `task` 提前终止则自动回落至 `wait()`。

```cpp
import std;
import alib6;

int main() {
    alib6::RateLimiter fps_limiter(60.0); // 锁定 60 FPS (每帧 ~16.67ms)
    alib6::Clock frame_clock;

    auto bg_work = alib6::nap(1.0);
    alib6::co::Task bg_task(std::move(bg_work));

    for (int frame = 0; frame < 5; ++frame) {
        frame_clock.clear_offset();
        // ... 执行主循环逻辑 ...
        fps_limiter.wait(bg_task); // 利用帧间剩余时间步进协程任务
        std::println("Frame {} dt = {:.3f} ms", frame, frame_clock.get_offset());
    }
    return 0;
}
```

- **`Timer`**：独立高精度定时器，支持 `std::chrono::nanoseconds` 或 `double milliseconds` 构造与 `set()`、`get()`、`trigger(bool resetIfTriggered = true)`、`until()`、`wait()`、`wait(Fn&&)` 与 `wait(co::Task<T>&)`。
