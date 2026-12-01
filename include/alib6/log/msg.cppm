/**
 * @file msg.cppm
 * @author aaaa0ggmc (lovelinux@yslwd.eu.org)
 * @brief Move-only PMR LogMsg carrier with vDSO coarse-clock timing and consumer-thread TLS composition / 日志消息载体结构体 (alib6.log:msg)
 * @version 6.0
 * @date 2026-08-26
 * 
 * @copyright Copyright (c) 2026
 * 
 */
module;
#include <alib6/config.h>
#include <ctime>

export module alib6.log:msg;
import std;
import alib6.core;
import :config;

namespace pmr = std::pmr;

export namespace alib6::log {

    class Logger;

    constexpr unsigned int date_str_resize = 32;
    constexpr unsigned int compose_str_resize = 1024;

    /**
     * @brief 日志消息实体
     * 遵循 alib5 架构：在消费者端按消息循环遍历（而非按 targets 遍历），
     * 配合 static thread_local 缓冲一次性生成 composed 文本供所有 target 共享读取。
     */
    struct LogMsg {
        friend class Logger;

    private:
        /// @brief 标识日志是否通过过滤器 (true = 正常消费, false = 丢弃)
        bool m_nice_one{true};
        /// @brief 标识当前日志是否已经生成了组合字符串以避免重复构建
        bool generated{false};

    public:
        /// @brief 标识所属模块头 (指向 Logger 内置的常量池，生命周期由 Logger 保障绝不悬垂)
        std::string_view header{""};
        /// @brief 日志主体文本 (由 PMR 内存池分配驱动)
        pmr::string body;
        /// @brief 当前消息绑定的格式配置
        LogMsgConfig cfg{};
        /// @brief 日志严重级别
        int level{0};

        /// @brief 生产者线程 ID
        u64 thread_id{0};
        /// @brief 相对启动时刻的耗时 (毫秒)
        double timestamp{0.0};
        /// @brief 用户附加自定义标签列表 (PMR 隔离)
        pmr::vector<LogCustomTag> tags;

        //// 线程局部缓冲 (复用同一线程内的临时构建空间) ////
        static std::string& sdate();
        static std::string& scomposed();

        LogMsg() = default;

        explicit LogMsg(
            const pmr::polymorphic_allocator<char>& str_alloc,
            const pmr::polymorphic_allocator<LogCustomTag>& tag_alloc,
            const LogMsgConfig& c = LogMsgConfig{}
        ) : m_nice_one(true)
          , generated(false)
          , body(str_alloc)
          , cfg(c)
          , tags(tag_alloc) {}

        LogMsg(
            std::string_view head,
            int lvl,
            pmr::string&& b,
            const LogMsgConfig& c,
            pmr::vector<LogCustomTag>* t = nullptr
        ) : m_nice_one(true)
          , generated(false)
          , header(head)
          , body(std::move(b))
          , cfg(c)
          , level(lvl)
          , tags(t && !t->empty() ? std::move(*t) : pmr::vector<LogCustomTag>(body.get_allocator().resource())) {}

        // 禁止隐式深拷贝，强制沿队列全程进行 std::move 零拷贝转移
        LogMsg(const LogMsg&) = delete;
        LogMsg& operator=(const LogMsg&) = delete;

        LogMsg(LogMsg&& other) noexcept
            : m_nice_one(other.m_nice_one)
            , generated(other.generated)
            , header(other.header)
            , body(std::move(other.body))
            , cfg(other.cfg)
            , level(other.level)
            , thread_id(other.thread_id)
            , timestamp(other.timestamp)
            , tags(std::move(other.tags)) {}

        LogMsg& operator=(LogMsg&& other) noexcept {
            if (this != &other) {
                m_nice_one = other.m_nice_one;
                generated = other.generated;
                header = other.header;
                body = std::move(other.body);
                cfg = other.cfg;
                level = other.level;
                thread_id = other.thread_id;
                timestamp = other.timestamp;
                tags = std::move(other.tags);
            }
            return *this;
        }

        /**
         * @brief Read monotonic coarse clock in nanoseconds / 返回单调粗粒度时钟纳秒数
         * @return u64 Monotonic timestamp in nanoseconds / 单调时钟纳秒数
         * @note On Linux, reads `CLOCK_MONOTONIC_COARSE` via vDSO (zero syscall overhead, kernel tick granularity ~1-4ms); falls back to `std::chrono::steady_clock::now()` on other platforms / Linux 下走 vDSO 读取 `CLOCK_MONOTONIC_COARSE`（零系统调用开销，内核 tick 粒度）；其他平台回退至 `steady_clock`
         */
        [[nodiscard]] static inline u64 now_coarse_ns() noexcept {
            #ifdef __linux__
            std::timespec ts{};
            ::clock_gettime(CLOCK_MONOTONIC_COARSE, &ts);
            return static_cast<u64>(ts.tv_sec) * 1'000'000'000ULL + static_cast<u64>(ts.tv_nsec);
            #else
            return static_cast<u64>(std::chrono::duration_cast<std::chrono::nanoseconds>(
                std::chrono::steady_clock::now().time_since_epoch()
            ).count());
            #endif
        }

        /**
         * @brief Populate relative coarse timestamp (`now_coarse_ns()`) and cached TLS thread ID on producer side / 生产者阶段填充粗粒度耗时与线程 ID (零系统调用快速路径)
         * @param start_ns Logger startup timestamp from `now_coarse_ns()` / Logger 启动时刻的粗粒度纳秒时间戳
         */
        void build_on_producer(u64 start_ns) noexcept {
            if (cfg.disable_extra_information) return;

            if (cfg.gen_thread_id) {
                thread_local static const u64 cached_tid = static_cast<u64>(std::hash<std::thread::id>{}(std::this_thread::get_id()));
                thread_id = cached_tid;
            }

            if (cfg.gen_time) {
                u64 now_ns = now_coarse_ns();
                timestamp = static_cast<double>(now_ns >= start_ns ? (now_ns - start_ns) : 0) / 1'000'000.0;
            }
        }

        /**
         * @brief Populate relative timestamp using `steady_clock::time_point` on producer side / 生产者阶段填充耗时与线程 ID (兼容 steady_clock::time_point)
         * @param start_tp Reference steady_clock time point / 基准 steady_clock 时间点
         */
        void build_on_producer(std::chrono::steady_clock::time_point start_tp) noexcept {
            if (cfg.disable_extra_information) return;

            if (cfg.gen_thread_id) {
                thread_local static const u64 cached_tid = static_cast<u64>(std::hash<std::thread::id>{}(std::this_thread::get_id()));
                thread_id = cached_tid;
            }

            if (cfg.gen_time) {
                auto now = std::chrono::steady_clock::now();
                auto us = std::chrono::duration_cast<std::chrono::microseconds>(now - start_tp).count();
                timestamp = static_cast<double>(us) / 1000.0;
            }
        }

        /**
         * @brief Format wall-clock date string on consumer thread into TLS `sdate()` buffer (cached per second using `CLOCK_REALTIME_COARSE` on Linux) / 消费者阶段构建日期字符串（按秒缓存，Linux 使用 `CLOCK_REALTIME_COARSE`）
         */
        void build_on_consumer();

        /**
         * @brief Compose formatted log line lazily into TLS `scomposed()` buffer / 生成组合文本 (懒加载模式，同一消息首个 target 触发构建后直接复用)
         * @return std::string_view View over composed line (when `cfg.disable_extra_information` is true, appends `'\n'` to `body` and returns `body`) / 组合后的日志行视图
         */
        std::string_view gen_composed();

        /**
         * @brief 清除生成标记 (供重置/复用)
         */
        void clear_gen_flag() noexcept {
            generated = false;
        }

        [[nodiscard]] bool is_valid() const noexcept {
            return m_nice_one;
        }

        void set_valid(bool val) noexcept {
            m_nice_one = val;
        }

        template<class Target>
        void write_to_log(Target& target) const {
            std::format_to(std::back_inserter(target), "LogMsg(level={}, body=\"{}\")", level, body);
        }
    };

} // namespace alib6::log
