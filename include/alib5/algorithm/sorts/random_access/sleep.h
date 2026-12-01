/**
 * @file sleep.h
 * @author aaaa0ggmc (lovelinux@yslwd.eu.org)
 * @brief Sleep sort (novelty multi-threaded timer-based sort). / 睡眠排序（基于系统线程定时睡眠的趣味排序）。
 * @version 5.0
 * @date 2026-07-15
 * 
 * @copyright Copyright (c) 2026
 * 
 */
#ifndef ALIB5_AALGO_SORT_SLEEP
#define ALIB5_AALGO_SORT_SLEEP
#include <alib5/algorithm/sorts/base.h>
#include <chrono>
#include <thread>
#include <condition_variable>

namespace alib5::algo::sort{
    /**
     * @brief [R] Sleep sort. Spawns one `std::jthread` per element and writes back after sleeping proportional to element value. / 睡眠排序，为每个元素启动一个线程并按数值比例睡眠后写回序列。
     *
     * @tparam TimerBasic `std::chrono::duration` unit (defaults to `std::chrono::milliseconds`). / 计时单位类型（默认 `std::chrono::milliseconds`）。
     * @tparam MultiplyBase Multiplier applied to each element's integral duration count (default 1). / 每个元素睡眠时长乘数因子（默认 1）。
     * @tparam IterType Random-access iterator type whose dereferenced value is convertible to `size_t`. / 随机访问迭代器类型，解引用元素需可转换为 `size_t`。
     * @param begin Start of the range to sort. / 待排序区间起始迭代器。
     * @param end End of the range to sort. / 待排序区间结束迭代器。
     * @param reverse Write back from `end - 1` downward if true (descending). / 若为 true 则从末尾向前写入（逆序）。
     * @note Non-positive values clamp to 0 sleep duration, and scheduler jitter can reorder close values. / 非正数值会截断为 0 时长，且受系统线程调度抖动影响，仅适用于娱乐/演示场景。
     */
    template<class TimerBasic = std::chrono::milliseconds,
             size_t MultiplyBase = 1,
             IsRandomAccessIterator IterType> 
    void sleep(IterType begin, IterType end, bool reverse = false){
        static_assert(requires{ (size_t)(*begin); }, "Data must be able to be casted to double!");
        if (begin == end) return;

        std::mutex mtx;
        bool ready = false;
        std::condition_variable cv;
        std::vector<std::jthread> threads;
        IterType fill = reverse ? end - 1 : begin;

        for (IterType a = begin; a != end; ++a) {
            const auto dur_units = (*a > 0) ? static_cast<size_t>(*a) : size_t{0};
            threads.emplace_back([reverse, &fill, time = dur_units, data = std::move(*a), &ready, &cv, &mtx] {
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
}

#endif