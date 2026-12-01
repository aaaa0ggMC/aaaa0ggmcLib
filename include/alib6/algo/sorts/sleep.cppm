/**
 * @file sleep.cppm
 * @author aaaa0ggmc (lovelinux@yslwd.eu.org)
 * @brief Thread-scheduled sleep sort for non-negative integer-convertible values / 睡眠排序 (alib6.algo:sort.sleep)
 * @version 6.0
 * @date 2026-08-26
 * 
 * @copyright Copyright (c) 2026
 * 
 */
module;
#include <alib6/config.h>
#include <iterator>
#include <vector>
#include <chrono>
#include <thread>
#include <mutex>
#include <condition_variable>
#include <utility>

export module alib6.algo:sort.sleep;

import :base;

export namespace alib6::algo {

    /**
     * @brief Sort `[begin, end)` by spawning one `std::jthread` per element sleeping proportional to `static_cast<std::size_t>(*it)` / 睡眠排序（为每个元素派生线程休眠其数值对应的时长）
     * @tparam TimerBasic Chrono duration unit for sleep intervals (default `std::chrono::milliseconds`) / 休眠时间单位
     * @tparam MultiplyBase Multiplier applied to element value / 时间倍率系数
     * @tparam IterType Random-access iterator whose value type is convertible to `std::size_t` / 可转换为 `std::size_t` 的随机访问迭代器
     * @note Novelty/educational algorithm; spawns N threads and depends on OS scheduler timing / 趣味演示算法，会创建 N 个线程且依赖操作系统调度精度
     */
    template<
        class TimerBasic = std::chrono::milliseconds,
        std::size_t MultiplyBase = 1,
        IsRandomAccessIterator IterType
    > 
    void sleep_sort(IterType begin, IterType end, bool reverse = false) {
        static_assert(requires { static_cast<std::size_t>(*begin); }, "Data must be convertible to std::size_t!");
        if (begin == end) return;

        std::mutex mtx;
        bool ready = false;
        std::condition_variable cv;
        std::vector<std::jthread> threads;
        IterType fill = reverse ? end - 1 : begin;

        for (IterType a = begin; a != end; ++a) {
            threads.emplace_back([reverse, &fill, time = static_cast<std::size_t>(*a), data = *a, &ready, &cv, &mtx] {
                {
                    std::unique_lock<std::mutex> lock(mtx);
                    cv.wait(lock, [&ready] { return ready; });
                }
                std::this_thread::sleep_for(TimerBasic(time * MultiplyBase));
                {
                    std::lock_guard<std::mutex> lock(mtx);
                    *fill = std::move(data);
                    if (reverse) --fill;
                    else ++fill;
                }
            });
        }
        {
            std::unique_lock<std::mutex> lock(mtx);
            ready = true;
            cv.notify_all();
        }
    }

} // namespace alib6::algo
