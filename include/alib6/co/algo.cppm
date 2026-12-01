/**
 * @file algo.cppm
 * @author aaaa0ggmc (lovelinux@yslwd.eu.org)
 * @brief Cooperative coroutine scheduling combinators (`wait_until`, `any`, `combine_tasks`) / 协程调度算法 (alib6.co:algo)
 * @version 6.0
 * @date 2026-08-26
 * 
 * @copyright Copyright (c) 2026
 * 
 */
module;
#include <alib6/config.h>
#include <generator>
#include <tuple>
#include <utility>
#include <cstddef>

export module alib6.co:algo;

import alib6.core;
import :concepts;
import :task;
import :sync;

export namespace alib6::co {

    /**
     * @brief Step coroutine task `t` repeatedly until `ut.until()` becomes true / 驱动任务 `t` 步进直至条件 `ut.until()` 满足
     * @tparam T Generator yield type / 任务产出类型
     * @tparam Until Predicate type satisfying `CanUntil` / 满足 `CanUntil` 的等待条件类型
     * @param t Task to advance / 待步进任务
     * @param ut Termination predicate / 终止条件对象
     * @note Panics via `alib6::panic("Task expired!")` if `t` terminates before `ut.until()` becomes true / 若任务先于条件结束则触发 panic
     */
    template<class T, CanUntil Until>
    void wait_until(Task<T>& t, Until& ut) {
        while (!ut.until()) {
            if (!t.should_next()) alib6::panic("Task expired!");
            t.next();
        }
    }

    /**
     * @brief Step `task` until any `CanUntil` predicate fires and return the winning 0-based index / 竞态等待多个条件之一满足并返回胜出下标
     * @tparam T Generator yield type / 任务产出类型
     * @tparam Ts Predicate types satisfying `CanUntil` / 竞态条件类型包
     * @param task Background task stepped between predicate polls / 轮询间隙驱动执行的任务
     * @param ts Predicate objects polled in declaration order / 竞态条件对象包
     * @return std::size_t 0-based index of the first satisfied condition / 首个满足条件的 0 基下标
     */
    template<class T, CanUntil... Ts>
    std::size_t any(Task<T>& task, Ts&&... ts) {
        Race race(std::forward<Ts>(ts)...);
        while (true) {
            if (race.until()) break;
            if (task.should_next()) {
                task.next();
            } else {
                alib6::panic("Task expired!");
            }
        }
        return race.winner;
    }

    template<IsTask... Ts>
    auto combine_tasks(Ts&&... itasks) {
        auto nice_forward = []<class T>(T&& t) -> auto {
            return Task(std::forward<T>(t));
        };

        auto combined_gen = [](auto tup) -> std::generator<int> {
            bool failed = true;
            while (true) {
                failed = true;
                std::apply([&failed](auto&... sub_tasks) {
                    auto execute = [&failed](auto& st) {
                        if (st.should_next()) {
                            st.next();
                            failed = false;
                        }
                    };
                    (execute(sub_tasks), ...);
                }, tup);

                if (failed) alib6::panic("All tasks expired!");
                co_yield 0;
            }
        }(std::make_tuple(nice_forward(std::forward<Ts>(itasks))...));

        return Task(std::move(combined_gen));
    }

    template<IsTask L, IsTask... Ts>
    auto combine_tasks(OnErr<L> fallback, Ts&&... itasks) {
        auto nice_forward = []<class T>(T&& t) -> auto {
            return Task(std::forward<T>(t));
        };

        auto combined_gen = [](auto fb_task, auto tup) -> std::generator<int> {
            bool failed = true;
            while (true) {
                failed = true;
                std::apply([&failed](auto&... sub_tasks) {
                    auto execute = [&failed](auto& st) {
                        if (st.should_next()) {
                            st.next();
                            failed = false;
                        }
                    };
                    (execute(sub_tasks), ...);
                }, tup);

                if (failed) fb_task.next();
                co_yield 0;
            }
        }(std::move(fallback.task), std::make_tuple(nice_forward(std::forward<Ts>(itasks))...));

        return Task(std::move(combined_gen));
    }

} // namespace alib6::co
