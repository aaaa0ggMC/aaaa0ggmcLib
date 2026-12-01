/**
 * @file string_format.h
 * @brief Thread-local string formatter reusing the full alogger pipeline. / 使用完整日志管线进行格式化的字符串格式化器
 * @author aaaa0ggmc
 * @date 2026/12/01
 * @version 5.0
 * @copyright Copyright(c) 2026
 */
#ifndef ALIB5_COMPACT_STRING_FORMAT_H
#define ALIB5_COMPACT_STRING_FORMAT_H
#include <alib5/alogger.h>

namespace alib5::compact {

    namespace detail{
        /**
         * @brief Internal LogTarget capturing formatted log message bodies into a PMR string. / 内部日志目标，将格式化后的日志正文捕获到 PMR 字符串中。
         */
        struct StringTarget : LogTarget {
            /// @brief Captured formatted output buffer. / 捕获到的格式化输出缓冲。
            std::pmr::string data;

            /**
             * @brief Construct a StringTarget backed by memory resource @p __a. / 使用内存资源 @p __a 构造 StringTarget。
             * @param __a PMR memory resource for @ref data. / 用于 @ref data 的 PMR 内存资源。
             */
            StringTarget(std::pmr::memory_resource * __a)
            :data(__a){}

            /**
             * @brief Move the incoming log message body into @ref data. / 将传入的日志消息正文移入 @ref data。
             * @param msg Formatted log message emitted by the logger pipeline. / 日志管线产出的格式化消息。
             */
            void write(LogMsg & msg) override {
                data = std::move(msg.body);
            }
        };
    }

    /**
     * @brief Thread-local string formatter reusing the full `alogger` streaming/formatting pipeline. / 复用完整 `alogger` 流式格式化管线的线程局部字符串格式化器。
     * @note Thread safety & PMR: each thread gets an independent `thread_local Impl` using synchronous mode (`consumer_count = 0`) and `logger.msg_buf` internally; the returned `std::pmr::string` is allocated from caller-supplied @p mem. / 线程安全与 PMR：每线程拥有独立的 `thread_local Impl`（同步模式，内部复用 `logger.msg_buf`）；返回的 `std::pmr::string` 从调用方传入的 @p mem 分配。
     */
    struct StringFormatter{
        /// @brief Per-thread logger/factory/target bundle driving formatting. / 每线程持有的 Logger、LogFactory 与 StringTarget 组合。
        struct Impl{
            /// @brief Synchronous internal Logger (`consumer_count = 0`). / 内部同步 Logger。
            Logger logger;
            /// @brief LogFactory with extra timestamp/level prefixes disabled. / 禁用额外元信息的 LogFactory。
            LogFactory lg;
            /// @brief Target receiving formatted body strings. / 接收格式化正文的内部 Target。
            std::shared_ptr<detail::StringTarget> target;

            /// @brief Build a synchronous LoggerConfig (`consumer_count = 0`). / 构造同步模式的 LoggerConfig。
            static LoggerConfig make_logger_cfg(){
                LoggerConfig cfg;
                cfg.consumer_count = 0;
                return cfg;
            }

            /// @brief Build a LogFactoryConfig with `disable_extra_information = true`. / 构造关闭额外元信息的 LogFactoryConfig。
            static LogFactoryConfig make_lg_cfg(){
                LogFactoryConfig lgcfg;
                lgcfg.msg.disable_extra_information = true;
                return lgcfg;
            }

            /// @brief Construct the per-thread logger pipeline and attach `_fmt_internal` target. / 构造每线程日志管线并挂载 `_fmt_internal` 目标。
            Impl()
            :logger(make_logger_cfg())
            ,lg(logger,make_lg_cfg()){
                target = logger.append_mod<detail::StringTarget>(
                    "_fmt_internal",
                    &logger.msg_buf
                );
            }
        };

        /// @brief Thread-local pipeline instance reused across calls on the same thread. / 同线程复用的线程局部格式化管线实例。
        inline static thread_local Impl impl;

        /**
         * @brief Invoke @p fn with a streamed logging context and return the formatted string (trailing `'\\n'` stripped). / 向 @p fn 提供流式日志上下文并返回格式化结果（自动剥离末尾 `'\\n'`）。
         * @tparam Fn Callable accepting `decltype(impl.lg())` (e.g. `[](auto& ctx){ ctx << ...; }`). / 接收流式日志上下文的可调用对象类型。
         * @param fn Callback streaming content into the temporary context. / 向临时上下文写入内容的可调用对象。
         * @param mem PMR memory resource for the returned `std::pmr::string` (defaults to `ALIB5_DEFAULT_MEMORY_RESOURCE`). / 返回值使用的 PMR 内存资源。
         * @return Formatted string allocated on @p mem. / 在 @p mem 上分配的格式化字符串。
         */
        template<class Fn>
        std::pmr::string operator()(Fn && fn, std::pmr::memory_resource* mem = ALIB5_DEFAULT_MEMORY_RESOURCE) {
            impl.target->data.clear();
            {
                auto ctx = impl.lg();
                std::forward<Fn>(fn)(ctx);
            }
            auto & data = impl.target->data;
            if (!data.empty() && data.back() == '\n')
                data.pop_back();
            return std::pmr::string(data, mem);
        }
    };

    /// @brief Thread-local convenience instance of StringFormatter. / StringFormatter 的线程局部便捷实例。
    inline static thread_local StringFormatter string_fmt;

}

#endif