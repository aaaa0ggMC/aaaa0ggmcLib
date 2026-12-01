/**
 * @file kernel.h
 * @brief Logger core: loggers, log factories, streamed contexts, manipulators, tags, rates and message formatting pipeline.
 * 与日志有关的函数库
 * @author aaaa0ggmc
 * @last-date 2025/04/04
 * @date 2026/12/01
 * @version 5.0
 * @copyright Copyright(C)2025
 ********************************
 @par 修改日志:
 <table>
 <tr><th>时间       <th>版本         <th>作者          <th>介绍
 <tr><td>2025-04-04 <td>3.1         <th>aaaa0ggmc    <td>添加doc
 <tr><td>2025-04-04 <td>3.1         <th>aaaa0ggmc    <td>完成doc
 <tr><td>2025-11-10 <td>pre-4.0     <th>aaaa0ggmc    <td>准备4.0阶段
 <tr><td>2025-11-12 <td>alpha-4.0   <th>aaaa0ggmc    <td>4.0阶段核心完工，优化ing...
 <tr><td>2025-11-27 <td>4.0         <th>aaaa0ggmc    <td>进入日常使用&维护阶段
 <tr><td>2026-06-29 <td>5.0         <th>aaaa0ggmc    <td>简单迁移一次
 </table>
 ********************************
 */
/**
 * @todo 实现LogManager对log文件（文件夹）进行管理
 */
#ifndef ALOGGER2_H_INCLUDED
#define ALOGGER2_H_INCLUDED
#include <alib5/autil.h>
#include <alib5/aref.h>
#include <alib5/aclock.h>

#include <alib5/log/streamed_context.h>
#include <alib5/log/base_config.h>
#include <alib5/log/base_msg.h>
#include <alib5/log/base_mod.h>

#include <format>
#include <charconv>
#include <unordered_map>
#include <deque>
#include <thread>
#include <mutex>
#include <memory_resource>
#include <memory>
#include <span>
#include <type_traits>

#ifdef __linux__
#define __internal_alib_localtime localtime_r
#else
#define __internal_alib_localtime localtime_s
#endif

#ifndef ALIB_DEF_CLOCK_SOURCE
#ifndef CLOCK_MONOTONIC_COARSE
#ifndef CLOCK_REALTIME_COARSE
#define ALIB_DEF_CLOCK_SOURCE CLOCK_REALTIME
#else
#define ALIB_DEF_CLOCK_SOURCE CLOCK_REALTIME_COARSE
#endif
#else 
#define ALIB_DEF_CLOCK_SOURCE CLOCK_MONOTONIC_COARSE
#endif 
#endif

namespace alib5{
    /// @brief Consumer构建的时候预留多少msg槽位（运行时可对齐到fetch_max_size的）
    constexpr unsigned int consumer_message_default_count = 128;
    /// @brief 日期字符串预留的空间，一般格式化没问题的
    constexpr unsigned int date_str_resize = 32;
    /// @brief 每个组合字符串预留的空间，1024可满足小内容日志，运行时也可以根据raw数据大小扩展
    constexpr unsigned int compose_str_resize = 1024;
    /// @brief 时钟源，简易能选择的话选择最快的MONOTIC_COARSE
    constexpr int time_clock_source = ALIB_DEF_CLOCK_SOURCE;
    /// @brief 配置池预留大小，目前LogMsg引用配置有一个很小的概率（->0）悬垂，看看能不能处理好
    constexpr int config_pool_reserve_size = 64;

    /// @brief 默认的loglevel标识，纯粹方便使用的
    using LogLevel = enum Severity;

    /// @brief 支持modify
    template<class T,class... Args>
    concept SupportsModifier = requires(T & t,Args&&... args){
        t.modifier(std::forward<Args>(args)...);   
    };

    /**
     * @brief Core logging engine managing the message queue, consumer threads, filter pipeline, and output targets. / 日志核心引擎：负责消息队列、消费者线程池、过滤器链与输出目标管理。
     * @note PMR & Thread-safety / 内存与线程安全:
     *       Internally owns thread-safe `std::pmr::synchronized_pool_resource` pools (`msg_buf`, `msg_str_buf`, `tag_buf`)
     *       for zero-contention message bodies and tags. Multiple producer threads may push messages concurrently;
     *       `~Logger()` drains remaining queued messages and joins all consumer `std::jthread`s cleanly before destroying pools.
     */
    struct ALIB5_API Logger{
        using targets_t = std::deque<std::shared_ptr<LogTarget>>;
        using filters_t = std::deque<std::shared_ptr<LogFilter>>;
    public:
        friend class LogFactory;

        /// @brief Logger配置
        LoggerConfig config;       

    private:
        /// @brief 修改mods时上锁
        std::mutex mod_lock;
        /// @brief 输出对象缓存
        targets_t targets;
        /// @brief 输出对象查找池
        std::unordered_map<
            std::string,
            RefWrapper<targets_t>,
            detail::TransparentStringHash,
            detail::TransparentStringEqual
        > search_targets;
        /// @brief 过滤器缓存
        filters_t filters;
        /// @brief 过滤对象查找池
        std::unordered_map<
            std::string,
            RefWrapper<filters_t>,
            detail::TransparentStringHash,
            detail::TransparentStringEqual
        > search_filters;
        /// @brief 原子快速标志：当前是否注册了至少一个过滤器，避免无过滤器的快速路径加 mod_lock
        std::atomic<bool> has_filters { false };

        /// @brief 普通资源池锁，由于处于配置阶段就不这个讲究细分了
        std::mutex monotic_pool_lock;
        /// @brief Header常量池，只增不减，鉴于LogFactory数目很少
        std::pmr::unordered_set<
            std::pmr::string,
            detail::TransparentStringHash,
            detail::TransparentStringEqual
        > header_pool;
        /// @brief 消息池的resource（声明在 msg_alloc 与 messages 之前，保证生命周期更长）
        std::pmr::synchronized_pool_resource msg_buf;
        /// @brief 专门给消息池的内存池
        std::pmr::polymorphic_allocator<LogMsg> msg_alloc;
    public:
        /// @brief 可能涉及多线程同时操作&分配，因此需要sync，无奈之举（声明在 messages/consumers 之前）
        std::pmr::synchronized_pool_resource msg_str_buf;
        /// @brief 字符串数据池
        std::pmr::polymorphic_allocator<char> msg_str_alloc;
        /// @brief Tag池resource（声明在 messages/consumers 之前）
        std::pmr::synchronized_pool_resource tag_buf;
        /// @brief 用于存储tag的池子
        std::pmr::polymorphic_allocator<LogCustomTag> tag_alloc;
    private:
        /// @brief 消息池（声明在 msg_str_buf/tag_buf/msg_buf 之后、consumers 之前）
        std::pmr::deque<LogMsg> messages;
        /// @brief 消息池大小，减小size()调用啥的
        std::atomic<int> message_size { 0 };

        /// @brief 锁，目前还是相信std::mutex的力量
        std::mutex msg_lock;
        /// @brief 换成CV似乎更好？
        std::condition_variable cv;
        /// @brief 当前阻塞在 cv.wait 上的消费者数量（在 msg_lock 下维护），避免无休眠消费者时触发多余 futex_wake
        uint32_t waiting_consumers { 0 };
        /// @brief 背压阈值
        uint64_t back_pressure_threshold { 0 };
        /// @brief 线程能继续运行的原子标志（由 ~Logger 在 msg_lock 下置为 false）
        std::atomic<bool> logger_not_on_destroying { true };
        /// @brief 缓存的开始时间
        timespec start_time {};

        /// @brief 线程池，用来管理consumer（必须声明在最后，保证先于资源/队列/mod销毁）
        std::vector<std::jthread> consumers;

        /// @brief 初始化consumer线程
        void setup_consumer_threads();
        /// @brief Consumer的运行函数
        void consumer_func();

        /// @brief  获取消息链条，不需要clear target
        /// @return 填充了多少项，用于遍历target
        /// @note   注意target的size不会改变，因此遍历必须依赖返回值
        size_t fetch_messages(std::vector<LogMsg> & target);

        /// @brief LogFactory通过这个注册一个header，其自身不持有防止悬垂
        std::string_view register_header(std::string_view val);

        /// @brief 安全地移除一个module
        /// @tparam T         Module类型：LogTarget / LogFilter
        /// @param key        Module存储的key值
        /// @param st         Module对应的索引表
        /// @param container  Module对应的存储容器
        /// @return 操作是否成功
        template<CanAccessItem T> bool safe_remove_mod(
            std::string_view key,
            std::unordered_map<
                std::string,
                RefWrapper<T>,
                detail::TransparentStringHash,
                detail::TransparentStringEqual
            > & st,
            T & container
        );

    public:
        /// @brief 内部处理，会直接调用std::move高效交换数据
        bool push_message_pmr(int level,std::string_view head,std::pmr::string & body,const LogMsgConfig & cfg,std::pmr::vector<LogCustomTag> * tags = NULL);
        /// @brief 初始化内存池，配置......
        Logger(const LoggerConfig & cfg = LoggerConfig());

        /// @brief 刷新所有target
        void flush_targets();
        /// @brief 强制当前线程处理所有在队列的消息，并flush_targets
        void flush();

        /// @brief 将信息写入targets
        /// @param autoflush  是否自动在某位刷新targets,如果span比较小就不建议
        /// @note  注意，为了速度，msg可能会被写入！
        void write_messages(std::span<LogMsg> msg,bool autoflush = true);
        /// @brief  加入一条消息，必须必须保证header不悬垂！！！
        /// @note   这里的话感觉不可避免地涉及一次数据copy
        /// @return 操作是否成功
        bool push_message(int level,std::string_view header,std::string_view body,LogMsgConfig & cfg);
        /// @brief  添加一个新的mod
        /// @tparam T       继承自LogTarget/LogFilter的类
        /// @param name     该module的名字
        /// @param ...args  对应T构造函数需要的参数
        /// @return 已创建对象的shared_ptr
        template<class T,class... Args> std::shared_ptr<T> 
            append_mod(std::string_view name,Args&&... args);
        /// @brief 移除对应的module
        /// @tparam T LogTarget/LogFilter
        /// @param name 移除的组件的名字
        /// @return 是否移除成功
        template<class T = LogTarget> bool
            remove_mod(std::string_view name);
        /// @brief 清除所有过滤器
        void clear_filter();
        /// @brief 清除所有输出对象
        void clear_target();
        /// @brief 清空所有module，包含targets和filter
        void clear_mod();
        /// @brief 获取模块，请不要缓存内容！
        template<IsLogMod T> inline T* get_mod_raw(std::string_view name){
            std::lock_guard<std::mutex> lock(mod_lock);
            if constexpr(IsLogTarget<T>){
                auto i = search_targets.find(name);
                if(i == search_targets.end())return nullptr;
                return {dynamic_cast<T*>(i->second.get().get())};
            }else{
                auto i = search_filters.find(name);
                if(i == search_filters.end())return nullptr;
                return {dynamic_cast<T*>(i->second.get().get())};
            }
        }
        /// @brief 安全获取内容，但是使用比较繁琐，需要先使用has_data确认，然后ret.get()->XX使用
        template<IsLogMod T> auto get_mod_handle(std::string_view name){
            std::lock_guard<std::mutex> lock(mod_lock);
            if constexpr(IsLogTarget<T>){
                auto i = search_targets.find(name);
                if(i == search_targets.end())return ref(targets,UINT32_MAX);
                return i->second;
            }else{
                auto i = search_filters.find(name);
                if(i == search_filters.end())return ref(filters,UINT32_MAX);
                return i->second;
            }
        }


        /// @brief 终止线程，清理资源
        ~Logger();
    };

    /**
     * @brief Lightweight logger handle / factory binding a header string, default log level, pre-filter predicate, and `LogMsgConfig`. / 轻量日志工厂：绑定模块头、默认日志级别、前置剪枝谓词与消息格式配置。
     * @note PMR & Thread-safety / 内存与线程安全:
     *       Interns `cfg.header` into `Logger::header_pool` on construction so `std::string_view` headers never dangle.
     *       Safe to share across threads for concurrent `log()` / `operator()` / `operator<<` calls once constructed,
     *       provided `cfg` itself is not mutated concurrently.
     */
    struct ALIB5_API LogFactory{
        /// @brief 绑定的Logger对象
        Logger& logger;
        /// @brief LogFactory配置
        LogFactoryConfig cfg;

        /// @brief 初始化context信息的获取
        auto& get_msg_str_alloc(){
            return logger.msg_str_alloc;
        }
        auto& get_tag_alloc(){
            return logger.tag_alloc;
        }
        auto& get_msg_config(){
            return cfg.msg;
        }

        /// @brief 初始化logger
        /// @param binded     绑定到的日志核心
        /// @param cfg        对应配置
        LogFactory(
            Logger & binded,
            const LogFactoryConfig& = LogFactoryConfig() 
        );

        /// @brief 初始化logger，简单版本
        /// @param binded               绑定到的日志核心
        /// @param header               消息头，不依赖传入因此不会悬垂,默认""
        /// @param def_level            默认日志级别，用于<<，默认0
        /// @param level_should_keep    快速过滤选项，默认为空
        /// @param cfg                  消息配置
        inline LogFactory(
            Logger & binded,
            std::string_view header,
            int def_level = 0,
            LogFactoryConfig::LevelKeepFn level_should_keep = nullptr,
            const LogMsgConfig& msg = LogMsgConfig()
        ):logger(binded){
            cfg = LogFactoryConfig(header,def_level,level_should_keep,msg);
            cfg.header = binded.register_header(cfg.header);
        }

        /// @brief 信息转发到Logger
        inline bool log(int level,std::string_view message){
            if(cfg.level_should_keep && !cfg.level_should_keep(level))return false;
            return logger.push_message(level,cfg.header,message,cfg.msg);
        }
        /// @brief 信息转发到Logger，适配LogLevel
        inline bool log(LogLevel level,std::string_view message){
            return log(static_cast<int>(level),message);
        }
        /// @brief 支持多参数的转发
        template<class... Args> inline bool log(int level,std::string_view fmt,Args&&... args){
            if(cfg.level_should_keep && !cfg.level_should_keep(level))return false;
            
            std::pmr::string str (logger.msg_str_alloc);
            std::vformat_to(std::back_inserter(str),fmt,std::make_format_args(args...));
            return logger.push_message_pmr(level,cfg.header,str,cfg.msg);
        }
        /// @brief 支持多参数的转发，静态版本
        template<class... Args> inline bool log_fast(int level,const std::format_string<Args...>& fmt,Args&&... args){
            if(cfg.level_should_keep && !cfg.level_should_keep(level))return false;
            
            std::pmr::string str (logger.msg_str_alloc);
            std::vformat_to(std::back_inserter(str),fmt.get(),std::make_format_args(args...));
            return logger.push_message_pmr(level,cfg.header,str,cfg.msg);
        }
        /// @brief 支持多参数的转发，适配LogLevel
        template<class... Args> inline bool log(LogLevel level,std::string_view fmt,Args&&... args){
            return log(static_cast<int>(level),fmt,std::forward<Args>(args)...);
        }
        /// @brief 提供已经装载到对应内存的数据，这个时候直接move就行
        /// @note  pmr_data会失效！
        inline bool log_pmr(int level,std::pmr::string & pmr_data,const LogMsgConfig & mcfg,std::pmr::vector<LogCustomTag> & tags){
            if(cfg.level_should_keep && !cfg.level_should_keep(level))return false;
            
            return logger.push_message_pmr(level,cfg.header,pmr_data,mcfg,&tags);
        }

        /// @brief 提供流式输出，这里采用默认的level
        inline StreamedContext<LogFactory> operator()(){
            bool valid = !cfg.level_should_keep || cfg.level_should_keep(cfg.def_level);
            return StreamedContext<LogFactory>(cfg.def_level,*this,valid);
        }
        /// @brief 提供流式输出
        inline StreamedContext<LogFactory> operator()(int spec_level){
            bool valid = !cfg.level_should_keep || cfg.level_should_keep(spec_level);
            return StreamedContext<LogFactory>(spec_level,*this,valid);
        }
        /// @brief 提供流式输出，适配LogLevel
        inline StreamedContext<LogFactory> operator()(LogLevel spec_level){
            bool valid = !cfg.level_should_keep || cfg.level_should_keep(static_cast<int>(spec_level));
            return StreamedContext<LogFactory>(static_cast<int>(spec_level),*this,valid);
        }
        /// @brief 提供流式输出，采用默认的level,这里构造了亡值链，通过RVO减少一次copy
        template<class T> inline StreamedContext<LogFactory> operator<<(T && t){
            bool valid = !cfg.level_should_keep || cfg.level_should_keep(cfg.def_level);
            return StreamedContext<LogFactory>(cfg.def_level,*this,valid) << std::forward<T>(t);
        } 

        /// @brief 用于compact
        template<class... Ts,SupportsModifier<Ts...> Modifier>
        auto operator()(Modifier & modifier,Ts&&... args){
            return *this << modifier.modifier(std::forward<Ts>(args)...); 
        }

        template<class... Ts,SupportsModifier<Ts...> Modifier>
        auto operator()(int spec_level,Modifier & modifier,Ts&&... args){
            return (*this)(spec_level) << modifier.modifier(std::forward<Ts>(args)...); 
        }

        template<class... Ts,SupportsModifier<Ts...> Modifier>
        auto operator()(LogLevel spec_level,Modifier & modifier,Ts&&... args){
            return (*this)(spec_level) << modifier.modifier(std::forward<Ts>(args)...); 
        }
    };
};

//// inline实现 ////
namespace alib5{
    inline LogMsgConfig::LogMsgConfig(){
        gen_thread_id = false;
        gen_time = true;
        gen_date = true;
        out_header = true;
        out_level = true;
        disable_extra_information = false;
        level_cast = default_level_cast;
        // 默认换行
        separator = "\n";
    }

    inline std::string_view LogMsgConfig::default_level_cast(int level_in){
        return get_severity_str((Severity)level_in);
    }

    inline LogMsg::LogMsg(const std::pmr::polymorphic_allocator<char> &__a,const std::pmr::polymorphic_allocator<LogCustomTag> & __tg,const LogMsgConfig & c)
    :body(__a)
    ,cfg(c)
    ,tags(__tg){
        m_nice_one = true;
        generated = false;
    }

    inline void LogMsg::build_on_producer(const timespec & start){
        if(cfg.disable_extra_information)return;
        if(cfg.gen_thread_id){
            thread_id =
            static_cast<uint64_t>(
                std::hash<std::thread::id>{}(std::this_thread::get_id())
            );
        }
        if(cfg.gen_time){
            timespec spec;
            clock_gettime(time_clock_source,&spec);
            timestamp = (spec.tv_sec - start.tv_sec)*1000 + (spec.tv_nsec - start.tv_nsec)/1'000'000.0;
        }
    }

    inline void LogMsg::build_on_consumer(){
        if(cfg.disable_extra_information)return;
        [[maybe_unused]] thread_local static bool inited = [&]{
            sdate().resize(date_str_resize);
            return false;
        }();
        if(cfg.gen_date){
            static thread_local time_t old_time = 0;
            #ifdef __linux__
            timespec ts{};
            clock_gettime(CLOCK_REALTIME_COARSE, &ts);
            time_t rawtime = ts.tv_sec;
            #else
            time_t rawtime;
            std::time(&rawtime);
            #endif
            if(rawtime != old_time){
                struct tm ptminfo;
                #ifdef __linux
                __internal_alib_localtime(&rawtime,&ptminfo);
                #else
                __internal_alib_localtime(&ptminfo,&rawtime);
                #endif
                sdate().clear();
                sdate().resize(date_str_resize);
                sdate().resize(snprintf(sdate().data(),date_str_resize,"%02d-%02d-%02d %02d:%02d:%02d",
                    ptminfo.tm_year + 1900, ptminfo.tm_mon + 1, ptminfo.tm_mday,
                    ptminfo.tm_hour, ptminfo.tm_min, ptminfo.tm_sec));
               old_time = rawtime;
            }
        }
    }

    inline std::string_view LogMsg::gen_composed(){
        if(cfg.disable_extra_information){body.push_back('\n');return body;}
        [[maybe_unused]] static thread_local bool inited = [&]{
            scomposed().clear();
            scomposed().reserve(compose_str_resize);
            return false;
        }();
        // 只要保证按照LogMsg的顺序递归而不是lot，那么这个就是valid的
        if(generated)return scomposed();

        auto& out = scomposed();
        out.clear();
        if(out.capacity() < compose_str_resize) out.reserve(compose_str_resize);

        if(cfg.gen_date){
            out.push_back('[');
            out.append(sdate());
            out.push_back(']');
        }
        if(cfg.out_level && cfg.level_cast){
            out.push_back('[');
            out.append(cfg.level_cast(level));
            out.push_back(']');
        }
        if(cfg.out_header && !header.empty()){
            out.push_back('[');
            out.append(header);
            out.push_back(']');
        }
        if(cfg.gen_time){
            out.push_back('[');
            char buf[32];
            auto res = std::to_chars(buf, buf + sizeof(buf), timestamp, std::chars_format::fixed, 2);
            out.append(buf, static_cast<size_t>(res.ptr - buf));
            out.append("ms]");
        }
        if(cfg.gen_thread_id){
            out.append("[TID");
            char buf[32];
            auto res = std::to_chars(buf, buf + sizeof(buf), thread_id);
            out.append(buf, static_cast<size_t>(res.ptr - buf));
            out.push_back(']');
        }
        out.push_back(':');
        out.append(body);
        out.append(cfg.separator);
        generated = true;

        return out;
    }

    inline void LogMsg::move_msg(LogMsg&& msg){
        header = msg.header;
        generated = msg.generated;
        m_nice_one = msg.m_nice_one;
        thread_id = msg.thread_id;
        body = std::move(msg.body);
        timestamp = msg.timestamp;
        cfg = msg.cfg;
        level = msg.level;
        tags = std::move(msg.tags);
    }

    inline LoggerConfig::LoggerConfig(){
        // 默认就是单consumer的形式
        consumer_count = 1;
        fetch_message_count_max = consumer_message_default_count;
        back_pressure_multiply = 4; 
        enable_back_pressure = false;
        maximum_message_count = 100'000;
    }

    template<CanAccessItem T> inline bool Logger::safe_remove_mod(
        std::string_view key,
        std::unordered_map<
            std::string,
            RefWrapper<T>,
            detail::TransparentStringHash,
            detail::TransparentStringEqual
        > & st,
        T & container
    ){
        auto it = st.find(key);
        if(it == st.end()){
            return false;
        }
        // 旧的target不需要手动关闭，因为析构函数自动关闭了
        // 不懂为什么要先erase it，但是Gemini大王发话了还特别固执
        size_t cached_index = it->second.index;
        st.erase(it);
        // 后面的index都要减少一个
        for(auto& [k,v] : st){
            if(v.index > cached_index) v.index--;
        }
        container.erase(container.begin() + cached_index);
        return true;
    }

    inline void Logger::flush_targets(){
        static thread_local std::vector<std::shared_ptr<LogTarget>> tl_targets;
        tl_targets.clear();
        {
            std::lock_guard<std::mutex> lock(mod_lock);
            tl_targets.assign(targets.begin(), targets.end());
        }
        for(auto& target : tl_targets){
            if(!target->enabled)continue;
            target->flush();
        }
        tl_targets.clear();
    }

    inline bool Logger::push_message(int level,std::string_view header,std::string_view body,LogMsgConfig & cfg){
        std::pmr::string str(msg_str_alloc);
        str.assign(body);
        return push_message_pmr(level,header,str,cfg);
    }

    inline void Logger::clear_filter(){
        std::lock_guard<std::mutex> lock(mod_lock);
        search_filters.clear();
        filters.clear();
        has_filters.store(false, std::memory_order_release);
    }

    inline void Logger::clear_target(){
        std::lock_guard<std::mutex> lock(mod_lock);
        search_targets.clear();
        targets.clear();
    }

    /// @brief 清空所有module，包含targets和filter
    inline void Logger::clear_mod(){
        std::lock_guard<std::mutex> lock(mod_lock);
        search_targets.clear();
        targets.clear();
        search_filters.clear();
        filters.clear();
        has_filters.store(false, std::memory_order_release);
    }

    template<class T,class... Args> inline std::shared_ptr<T> Logger::append_mod(std::string_view name,Args&&... args){
        static_assert(std::is_base_of_v<LogTarget,T> || std::is_base_of_v<LogFilter,T>,
            "T must be the derived class of LogTarget or LogFilter!");
        auto ptr = std::make_shared<T>(std::forward<Args>(args)...);
        
        // 这里我就全局锁算了，又不是常用操作
        std::lock_guard<std::mutex> lock(mod_lock);
        if constexpr(std::is_base_of_v<LogTarget,T>){
            auto it = search_targets.find(name);
            if(it == search_targets.end()){
                targets.push_back(ptr);
                search_targets.emplace(name,ref(targets,targets.size() - 1));
            }else{
                it->second = ptr;
            }
        }else{
            auto it = search_filters.find(name);
            if(it == search_filters.end()){
                filters.push_back(ptr);
                search_filters.emplace(name,ref(filters,filters.size() - 1));
            }else{
                it->second = ptr;
            }
            has_filters.store(!filters.empty(), std::memory_order_release);
        }
        return ptr;
    }

    template<class T> inline bool Logger::remove_mod(std::string_view name){
        static_assert(std::is_base_of_v<LogTarget,T> || std::is_base_of_v<LogFilter,T>,
            "T must be the derived class of LogTarget or LogFilter!");

        std::lock_guard<std::mutex> lock(mod_lock);
        if constexpr(std::is_base_of_v<LogTarget,T>){
            return safe_remove_mod(name,search_targets,targets);
        }else{
            bool ok = safe_remove_mod(name,search_filters,filters);
            has_filters.store(!filters.empty(), std::memory_order_release);
            return ok;
        }
    }

    inline LogFactory::LogFactory(
        Logger & binded,
        const LogFactoryConfig & icfg
    ):logger(binded){
        cfg = icfg;
        if(cfg.header.compare("")){
            cfg.header = binded.register_header(cfg.header);
        }
    }

    inline LogFactoryConfig::LogFactoryConfig(
        std::string_view iheader,
        int idef_level,
        LogFactoryConfig::LevelKeepFn ilevel_should_keep,
        const LogMsgConfig& msg_cfg
    ){
        header = iheader;
        def_level = idef_level;
        level_should_keep = ilevel_should_keep;
        msg = msg_cfg;
    }
}

#endif