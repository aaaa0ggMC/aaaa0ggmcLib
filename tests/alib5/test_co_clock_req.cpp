#include <gtest/gtest.h>
#include "pmr_tracker.h"
#include <alib5/aclock.h>
#include <alib5/aco.h>
#include <alib5/arequest.h>
#include <atomic>
#include <chrono>
#include <generator>
#include <string>
#include <thread>
#include <vector>

namespace {

    std::generator<int> count_up(int max) {
        for (int i = 1; i <= max; ++i) {
            co_yield i;
        }
    }

    struct ReqContext {
        int sum{0};
        std::vector<std::string> logs;
    };

    struct AddReq {
        int val;
        void handle_request(ReqContext& ctx) const {
            ctx.sum += val;
        }
    };

    struct LogReq {
        std::string msg;
        void handle_request(ReqContext& ctx) const {
            ctx.logs.push_back(msg);
        }
    };

} // namespace

TEST(ClockTest, ClockStartPauseResumeStop) {
    alib5::Clock clk(false);
    EXPECT_EQ(clk.status(), alib5::Clock::Stopped);
    EXPECT_DOUBLE_EQ(clk.get_all(), 0.0);

    clk.start();
    EXPECT_EQ(clk.status(), alib5::Clock::Running);
    std::this_thread::sleep_for(std::chrono::milliseconds(15));
    EXPECT_GT(clk.get_all(), 10.0);

    clk.pause();
    EXPECT_EQ(clk.status(), alib5::Clock::Paused);
    double paused = clk.get_all();
    std::this_thread::sleep_for(std::chrono::milliseconds(15));
    EXPECT_DOUBLE_EQ(clk.get_all(), paused);

    clk.resume();
    EXPECT_EQ(clk.status(), alib5::Clock::Running);
    std::this_thread::sleep_for(std::chrono::milliseconds(15));
    EXPECT_GT(clk.get_all(), paused + 10.0);

    clk.stop();
    EXPECT_EQ(clk.status(), alib5::Clock::Stopped);
    EXPECT_DOUBLE_EQ(clk.get_all(), 0.0);
}

TEST(ClockTest, TriggerTimerAndRateLimiterCopyMove) {
    alib5::Clock clk(true);
    alib5::Trigger trig(clk, 15.0);
    EXPECT_FALSE(trig.test(false));
    std::this_thread::sleep_for(std::chrono::milliseconds(20));
    EXPECT_TRUE(trig.test(true));

    alib5::Timer timer(15.0);
    EXPECT_FALSE(timer.trigger(false));
    std::this_thread::sleep_for(std::chrono::milliseconds(20));
    EXPECT_TRUE(timer.trigger(true));

    alib5::RateLimiter original(200.0);
    alib5::RateLimiter copied(original);
    alib5::RateLimiter moved(std::move(copied));
    alib5::RateLimiter assigned(10.0);
    assigned = moved;

    EXPECT_EQ(copied.trig.m_clock, &copied.clk);
    EXPECT_EQ(moved.trig.m_clock, &moved.clk);
    EXPECT_EQ(assigned.trig.m_clock, &assigned.clk);
    moved.wait();
    assigned.wait();
    SUCCEED();
}

TEST(CoTest, TaskSignalWaitGroupAndCombine) {
    alib5::co::Task task(count_up(3));
    EXPECT_TRUE(task.should_next());
    task.next();
    EXPECT_EQ(*task.current.value(), 1);
    task.next();
    EXPECT_EQ(*task.current.value(), 2);
    task.next();
    EXPECT_EQ(*task.current.value(), 3);
    task.next();
    EXPECT_FALSE(task.should_next());

    alib5::co::Signal sig;
    std::jthread th([&sig] {
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
        sig.fire();
    });
    auto nap_gen = alib5::nap0();
    alib5::co::Task wait_task(std::move(nap_gen));
    alib5::co::wait_until(wait_task, sig);
    EXPECT_TRUE(sig.ready());

    alib5::co::WaitGroup wg;
    {
        auto g1 = wg.make_guard();
        auto g2 = wg.make_guard();
        EXPECT_FALSE(wg.ready());
    }
    EXPECT_TRUE(wg.ready());
    EXPECT_TRUE(wg.reset());

    std::vector<int> out1, out2;
    auto g1 = [&out1]() -> std::generator<int> {
        out1.push_back(1);
        co_yield 0;
        out1.push_back(2);
        co_yield 0;
    };
    auto g2 = [&out2]() -> std::generator<int> {
        out2.push_back(10);
        co_yield 0;
        out2.push_back(20);
        co_yield 0;
    };
    auto combined = alib5::co::combine_tasks(g1(), g2());
    combined.next();
    combined.next();
    EXPECT_EQ(out1.size(), 2u);
    EXPECT_EQ(out2.size(), 2u);
}

TEST(CoTest, RepetitiveWorkWaitCompletesCleanly) {
    std::atomic<int> ticks{0};
    alib5::co::RepetitiveWork rw([&ticks] {
        ticks.fetch_add(1, std::memory_order_relaxed);
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    });
    while (ticks.load(std::memory_order_relaxed) < 2) {
        std::this_thread::yield();
    }
    rw.cancel();
    rw.wait();
    EXPECT_TRUE(rw.until());
}

TEST(RequestTest, BatchStealingAndConcurrentStopPMR) {
    alib5::test::CountingMemoryResource tracker;

    {
        alib5::RequestManager<ReqContext, AddReq, LogReq> mgr(&tracker);
        for (int i = 1; i <= 40; ++i) {
            mgr.push_request<AddReq>(i);
        }
        mgr.push_request<LogReq>("msg-1");
        mgr.push_request<LogReq>("msg-2");
        EXPECT_TRUE(mgr.until());
        EXPECT_GT(tracker.allocated_bytes(), 0u);

        ReqContext ctx;
        mgr.handle_request(ctx, [](alib5::RequestManager<ReqContext, AddReq, LogReq>* m) {
            m->stop();
        });
        EXPECT_EQ(ctx.sum, 820);
        ASSERT_EQ(ctx.logs.size(), 2u);
        EXPECT_EQ(ctx.logs[0], "msg-1");
        EXPECT_EQ(ctx.logs[1], "msg-2");
    }

    EXPECT_FALSE(tracker.has_leak());
    EXPECT_EQ(tracker.live_bytes(), 0u);

    {
        alib5::RequestManager<ReqContext, AddReq, LogReq> mgr(&tracker);
        ReqContext ctx;
        std::jthread consumer([&] {
            mgr.handle_request(ctx);
        });
        for (int i = 1; i <= 10; ++i) {
            mgr.push_request<AddReq>(i);
        }
        mgr.stop();
        consumer.join();
        EXPECT_EQ(ctx.sum, 55);
    }

    EXPECT_FALSE(tracker.has_leak());
    EXPECT_EQ(tracker.live_bytes(), 0u);
}
