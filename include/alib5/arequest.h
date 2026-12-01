/**
 * @file arequest.h
 * @brief Producer/consumer request queue with batch stealing and a CV-driven wait policy. / 生产者/消费者请求队列，支持批量窃取与条件变量等待。
 * @author aaaa0ggmc
 * @date 2026/12/01
 * @version 5.0
 * @copyright Copyright(c) 2026
 */
#ifndef ALIB5_AREQUEST_H
#define ALIB5_AREQUEST_H
#include <condition_variable>
#include <mutex>
#include <alib5/autil.h>
#include <atomic>
#include <list>

namespace alib5{
    /// @brief Number of pending requests that trigger one batch boundary in the producer queue. 一批的大小
    constexpr size_t conf_steal_batch_size = 32;

    /// @brief Concept requiring @p T expose `handle_request(Ctx)` for use as a request type in RequestManager. / 约束可作为 RequestManager 请求类型的概念：需提供 `handle_request(Ctx)` 方法。
    /// @tparam T Candidate request type. / 候选请求类型。
    /// @tparam Ctx Context type passed to `handle_request`. / 传递给 `handle_request` 的上下文类型。
    template<class T,class Ctx>
    concept IsRequestType = requires(T & t,Ctx & tx){
        t.handle_request(tx);
    };

    /**
     * @brief Multi-producer/multi-consumer request manager with batched stealing between two queues. / 多生产者/多消费者请求管理器，支持双队列批量窃取与条件变量等待策略。
     *
     * Producers push into a pending list; consumers steal whole batches into a consumer list under a
     * multi-mutex lock, then dispatch each request via `std::visit`. Waiting is delegated to a caller-supplied
     * wait function so callers can integrate their own event loop.
     *
     * @tparam ContextType Context passed to each request's `handle_request`. / 传递给各请求 `handle_request` 的上下文类型。
     * @tparam RequestTypes Variadic set of request types held in the variant queue. / 变体队列中持有的请求类型包。
     * @note PMR & thread safety: all internal queues and batch index deques allocate from @p mem passed to the constructor (`local_queue` in `handle_request()` also inherits `request_list_consumer.get_allocator()`). Safe for concurrent producers (`push_request`) and consumers (`handle_request`); call `stop()` (also invoked by `~RequestManager()`) before joining worker threads. / PMR 与线程安全：内部队列与批次边界双端队列均使用构造函数传入的 `mem` 分配；支持多生产者与多消费者并发调用；工作线程退出前应调用 `stop()`（析构函数亦会自动调用）。
     */
    template<class ContextType,IsRequestType<ContextType>... RequestTypes>
    struct ALIB5_API RequestManager{
        /// @brief Variant list holding either `std::monostate` or any registered request type. / 持有 `std::monostate` 或已注册请求类型的 PMR 链表。
        using queue_t = std::pmr::list<
            std::variant<std::monostate,RequestTypes...>
        >;
        /// @brief Deque of batch end iterators marking steal boundaries. / 记录窃取批次边界迭代器的双端队列。
        using batch_pos_t = std::pmr::deque<
            typename queue_t::iterator
        >;
        /// @brief Mutex guarding consumer-side queue access. / 保护消费者队列访问的互斥锁。
        std::mutex consumer_mutex;
        /// @brief Mutex paired with @ref cv for wake-up synchronization. / 与 @ref cv 配对用于唤醒同步的互斥锁。
        std::mutex wake_up_mutex;
        /// @brief Consumer-side queue after batch stealing. / 批量窃取后的消费者队列。
        queue_t request_list_consumer;
        /// @brief Batch boundaries on the consumer side. / 消费者侧批次边界列表。
        batch_pos_t consumer_batches;
        /// @brief Atomic flag: true when the consumer queue is empty. / 消费者队列是否为空的原子标志。
        std::atomic<bool> consumer_empty { true };
        /// @brief Mutex guarding producer-side queue access. / 保护生产者队列写入的互斥锁。
        std::mutex producer_mutex;
        /// @brief Batch boundaries on the producer side. / 生产者侧批次边界列表。
        batch_pos_t producer_batches;
        /// @brief Producer-side queue receiving `push_request()` inserts. / 接收 `push_request()` 插入的生产者待处理队列。
        queue_t request_list_pending;
        /// @brief Atomic flag: true when the producer queue is empty. / 生产者队列是否为空的原子标志。
        std::atomic<bool> producer_empty { true };
        /// @brief Condition variable woken by `push_request()` when data becomes available or on `stop()`. / 当有新请求入队或调用 `stop()` 时唤醒消费者的条件变量。
        std::condition_variable cv;
        /// @brief Atomic stop flag allowing clean worker termination. / 请求消费者安全退出的原子停止标志。
        std::atomic<bool> stop_requested { false };

        /**
         * @brief Construct a RequestManager whose internal lists and batch deques allocate from @p mem. / 使用 PMR 内存资源 @p mem 构造 RequestManager。
         * @param mem PMR memory resource (defaults to `ALIB5_DEFAULT_MEMORY_RESOURCE`). / PMR 内存资源。
         */
        explicit RequestManager(std::pmr::memory_resource* mem = ALIB5_DEFAULT_MEMORY_RESOURCE)
            : request_list_consumer(mem)
            , consumer_batches(mem)
            , producer_batches(mem)
            , request_list_pending(mem) {}

        /// @brief Signal `stop()` on destruction to unblock waiting consumers. / 析构时自动调用 `stop()` 唤醒等待中的消费者。
        ~RequestManager() {
            stop();
        }

        /// @brief Set @ref stop_requested and notify all waiting consumers via @ref cv. / 设置 @ref stop_requested 并通过 @ref cv 唤醒所有等待消费者。
        void stop() noexcept {
            {
                std::lock_guard<std::mutex> lock(wake_up_mutex);
                stop_requested.store(true, std::memory_order_release);
            }
            cv.notify_all();
        }

        /**
         * @brief Default wait policy: block on @ref cv until `until()` returns true. / 默认等待策略：在 @ref cv 上阻塞直至 `until()` 返回 true。
         * @param mgr Pointer to the owning RequestManager. / 所属 RequestManager 指针。
         */
        static void _wait_for_cv(RequestManager * mgr){
            std::unique_lock<std::mutex> cv_lock(mgr->wake_up_mutex);
            mgr->cv.wait(cv_lock,[&mgr]{ return mgr->until(); });
        }

        /**
         * @brief Wait predicate returning true when producer data is ready or stop was requested. / 等待退出谓词：生产者队列非空或收到停止信号时返回 true。
         * @return True if a waiting consumer may wake up. / 允许唤醒时返回 true。
         */
        bool until(){
            return !producer_empty.load(std::memory_order_acquire) || stop_requested.load(std::memory_order_acquire);
        }

        /// @brief Parameter-passing type deduced for @p ContextType (by value for pointers/references, otherwise lvalue reference). / 根据 @p ContextType 推导的上下文参数类型（指针/引用按原样，其余按左值引用传递）。
        using ContextParam = std::conditional_t<
            std::is_pointer_v<ContextType> || std::is_reference_v<ContextType>,
            ContextType,
            ContextType&
        >;

        /**
         * @brief Consumer loop: wait, steal a batch, and dispatch each request via `std::visit` until `stop()` with empty queues. / 消费者循环：等待、批量窃取并通过 `std::visit` 分发请求，直至收到 `stop()` 且队列为空。
         *
         * @tparam WaitFn Callable taking `RequestManager*` to wait when no pending work is available. / 等待策略可调用类型，签名为 `void(RequestManager*)`。
         * @param context Context forwarded to each request's `handle_request`. / 转发给各请求 `handle_request` 的上下文。
         * @param fn Wait strategy; defaults to `_wait_for_cv`. / 等待策略函数，默认为 `_wait_for_cv`。
         */
        template<class WaitFn = decltype(_wait_for_cv)>
        requires requires(WaitFn && fn,RequestManager * rq){
            fn(rq);
        }
        void handle_request(ContextParam context,WaitFn && fn = _wait_for_cv){

            queue_t local_queue(request_list_consumer.get_allocator());
            while(true){
                // step1: 如果consumer空了尝试读取batch,如果batch还是空的,那么进行等待
                if(consumer_empty.load(std::memory_order_acquire)){
                    // 等待producer empty为false
                    if(producer_empty.load(std::memory_order_acquire)){
                        if (stop_requested.load(std::memory_order_acquire)) break;
                        fn(this);
                    }
                    // 迅速偷取
                    {
                        std::scoped_lock locks(producer_mutex,consumer_mutex,wake_up_mutex);
                        if(consumer_empty.load(std::memory_order_acquire)){
                            if(!request_list_pending.empty()){
                                request_list_consumer.swap(request_list_pending);
                                consumer_batches.swap(producer_batches);
                                consumer_empty.store(false, std::memory_order_release);
                            }
                            producer_empty.store(true, std::memory_order_release);
                        }
                    }
                    if(consumer_empty.load(std::memory_order_acquire) && stop_requested.load(std::memory_order_acquire)){
                        break;
                    }
                }
                // step2: 从消费者队列进行偷取
                {
                    std::lock_guard<std::mutex> lock(consumer_mutex);
                    if(!request_list_consumer.empty()){
                        typename queue_t::iterator end_pos = request_list_consumer.end();
                        if(!consumer_batches.empty()){
                            end_pos = std::next(consumer_batches.front());
                            consumer_batches.pop_front();
                        }
                        local_queue.splice(
                            local_queue.end(),
                            request_list_consumer,
                            request_list_consumer.begin(),
                            end_pos
                        );
                        if(request_list_consumer.empty()){
                            consumer_empty.store(true, std::memory_order_release);
                        }
                    }else{
                        consumer_empty.store(true,std::memory_order_release);
                        continue;
                    }
                }
                // 最后就是执行任务列表,此时任务都偷取过来了,因此whatever
                while(!local_queue.empty()){
                    auto & value = local_queue.front();
                    std::visit([&context](auto & v){
                        using T = std::decay_t<decltype(v)>;
                        if constexpr(IsRequestType<T,ContextType>){
                            v.handle_request(context);
                        }
                    },value);
                    local_queue.pop_front();
                }
            }
        }

        /**
         * @brief Producer: emplace a request into the pending queue, mark batch boundaries, and wake consumers. / 生产者：原位构造请求入队、记录批次边界并唤醒消费者。
         *
         * @tparam RequestType Concrete request type to construct in the variant queue. / 待构造的具体请求类型。
         * @tparam Args Argument types forwarded to `RequestType` constructor. / 转发给 `RequestType` 构造函数的参数类型包。
         * @param args Constructor arguments for the request. / 请求构造参数。
         */
        template<class RequestType,class... Args>
        void push_request(Args&&... args){
            size_t sz = 0;
            {
                std::lock_guard<std::mutex> lock(producer_mutex);
                request_list_pending.emplace_back().template emplace<RequestType>(
                    std::forward<Args>(args)...
                );
                // 到这里就至少为1了
                sz = request_list_pending.size();
                if(sz % conf_steal_batch_size == 0){
                    producer_batches.emplace_back(std::prev(request_list_pending.end()));
                }
            }
            {
                std::lock_guard<std::mutex> lock(wake_up_mutex);
                producer_empty.store(false, std::memory_order_release);
            }
            if(sz <= conf_steal_batch_size)cv.notify_one();
            else cv.notify_all();
        }
    };
};

#endif
