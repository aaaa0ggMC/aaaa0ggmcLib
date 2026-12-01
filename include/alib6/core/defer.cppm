/**
 * @file defer.cppm
 * @author aaaa0ggmc (lovelinux@yslwd.eu.org)
 * @brief LIFO deferred execution manager with PMR backing / 延迟执行管理器 (支持 PMR 分配)
 * @version 6.0
 * @date 2026-08-26
 * 
 * @copyright Copyright (c) 2026
 * 
 */
module;
#include <alib6/config.h>

export module alib6.core:defer;
import std;
import :memory;

export namespace alib6 {

    /**
     * @brief Scope-guard deferred execution manager (LIFO order, PMR-backed) / 延迟执行管理器（支持 PMR 内存池分配与逆序生命周期析构）
     * @note Non-copyable and non-movable; exceptions thrown by deferred callbacks during destruction are swallowed when exceptions are enabled / 不可拷贝与移动；析构时按后进先出顺序执行并吞掉异常
     */
    struct DeferManager {
    private:
        std::pmr::deque<std::move_only_function<void()>> defer_mgr;
    public:
        /**
         * @brief Construct a DeferManager backed by the given PMR memory resource / 构造绑定指定 PMR 内存资源的 DeferManager
         * @param mem PMR memory resource for callback queue allocation / PMR 内存资源指针
         */
        explicit DeferManager(memory_resource* mem = get_default_resource())
            : defer_mgr(mem) {}

        DeferManager(const DeferManager&) = delete;
        DeferManager& operator=(const DeferManager&) = delete;
        DeferManager(DeferManager&&) = delete;
        DeferManager& operator=(DeferManager&&) = delete;

        /**
         * @brief Enqueue a callable to run on scope exit (LIFO) / 注册一个延迟执行回调（析构时逆序调用）
         * @param function Move-only callable with signature void() / 仅可移动的无参回调
         */
        void defer(std::move_only_function<void()> function) {
            defer_mgr.emplace_back(std::move(function));
        }

        /// @brief Discard all pending deferred callbacks without executing them / 清空已注册但尚未执行的延迟回调（不触发执行）
        void clear() noexcept {
            defer_mgr.clear();
        }

        /// @brief Execute remaining deferred callbacks in LIFO order / 析构时按 LIFO 逆序执行所有已注册回调
        ~DeferManager() noexcept {
            while (!defer_mgr.empty()) {
                auto fn = std::move(defer_mgr.back());
                defer_mgr.pop_back();
                if (fn) {
#ifdef ALIB6_FLAG_USE_EXCEPTIONS
                    try {
                        fn();
                    } catch (...) {
                        // 忽略析构异常
                    }
#else
                    fn();
#endif
                }
            }
        }
    };

} // namespace alib6
