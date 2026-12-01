/**
 * @file targets.h
 * @author aaaa0ggmc (lovelinux@yslwd.eu.org)
 * @brief Built-in log output sinks: console, single file and multi-file rotation. / 内置的输出对象，目前支持控制台输出，文件输出，以及多文件输出
 * @version 0.1
 * @date 2026/12/01
 * 
 * @copyright Copyright(c)2025 aaaa0ggmc
 * 
 * @start-date 2025/11/27 
 */
#ifndef ALOG_PREFAB_TARGETS
#define ALOG_PREFAB_TARGETS
#include <alib5/log/kernel.h>
#include <alib5/adebug.h>
#include <charconv>
#include <functional>
#include <future>
#include <stdio.h>

// 平台特定的无锁/标准写出口选择：
//  - Windows(MSVCRT)：_nolock 变体；
//  - glibc Linux：fwrite_unlocked 等（可用）；
//  - Android(bionic) 与其他 POSIX：*_unlocked 无保证（Android API21 bionic 不声明），
//    改用有保证的标准 fwrite/fflush/putchar（无需改工具链或提高 API level）。
#ifdef _WIN32
    #define __internal_alib_fw _fwrite_nolock
    #define __internal_alib_ff _fflush_nolock
    #define __internal_alib_pc _putchar_nolock
#elif defined(__linux__) && !defined(__ANDROID__)
    #define __internal_alib_fw fwrite_unlocked
    #define __internal_alib_ff fflush_unlocked
    #define __internal_alib_pc putchar_unlocked
#else
    #define __internal_alib_fw fwrite
    #define __internal_alib_ff fflush
    #define __internal_alib_pc putchar
#endif

#define LOG_COLOR3(fore,back,style) alib5::lot::color(alib5::lot::Color::fore,alib5::lot::Color::back,alib5::lot::Style::style)
#define LOG_COLOR2(fore,back) alib5::lot::color(alib5::lot::Color::fore,alib5::lot::Color::back)
#define LOG_COLOR1(fore) alib5::lot::color(alib5::lot::Color::fore)

#ifdef _WIN32
    #include <io.h>
    #include <windows.h>
    #define ISATTY _isatty
    #define FILENO _fileno
#else
    #include <unistd.h>
    #define ISATTY isatty
    #define FILENO fileno
#endif

namespace alib5{
    namespace lot{
        constexpr const char * rotate_file_def_fmt = "log{1}.txt";

        /// @brief 标准与亮色颜色枚举
        enum class Color : uint8_t {
            None = 0,
            Black = 30, Red = 31, Green = 32, Yellow = 33, Blue = 34, Magenta = 35, Cyan = 36, Gray = 36, White = 37,
            LRed = 91, LGreen = 92, LYellow = 93, LBlue = 94, LMagenta = 95, LCyan = 96, LGray = 96, LWhite = 97
        };

        /// @brief 样式位掩码
        enum class Style : uint16_t {
            None = 0,
            Bold      = 1 << 0, Dim       = 1 << 1, Italic    = 1 << 2, Underline = 1 << 3,
            Blink     = 1 << 4, BlinkFast = 1 << 5, Reverse   = 1 << 6, Hidden    = 1 << 7
        };

        /// @brief 构建颜色操纵器，ID 为 0 时表示 RESET
        inline constexpr log_tag color(Color fg, Color bg = Color::None, Style style = Style::None,uint16_t cate_id = 0){
            if(fg == Color::None && bg == Color::None && style == Style::None){
                return log_tag(0,0);
            }
            
            uint8_t fg_val = static_cast<uint8_t>(fg);
            // 背景色在 ANSI 中通常是前景色 + 10 (例如 Red 31 -> BG_Red 41)
            uint8_t bg_val = (bg == Color::None) ? 0 : (static_cast<uint8_t>(bg) + 10);
            
            int64_t id = (static_cast<int64_t>(style) << 16) | (static_cast<int64_t>(bg_val) << 8) | fg_val;
            return log_tag(cate_id,id);
        }

        /// @brief 控制台的配置文件
        struct ALIB5_API ConsoleConfig{
            using ColorSchemaFn = std::string_view(*)(const LogMsg & msg); 
            /// @brief 默认的级别函数
            static std::string_view default_level_color_schema(const LogMsg & msg);
            
            /// @brief 输出对象，默认为stdout
            FILE* output_target {stdout};

            /// @brief 控制台输出头颜色方案
            ColorSchemaFn head_color_schema {nullptr};
            /// @brief 控制台主体颜色方案
            ColorSchemaFn body_color_schema {nullptr};
            /// @brief 控制台时间颜色方案
            ColorSchemaFn time_color_schema {nullptr};
            /// @brief 控制台日期颜色方案
            ColorSchemaFn date_color_schema {nullptr};
            /// @brief 控制台线程id颜色方案
            ColorSchemaFn thread_id_color_schema {nullptr};
            /// @brief 控制台级别颜色方案，存在默认函数
            ColorSchemaFn level_color_schema {default_level_color_schema};
        }; 

        /**
         * @brief Built-in console output target supporting ANSI color schemas and custom `FILE*` streams. / 控制台输出目标：支持基于 TTY 检测的 ANSI 彩色方案与自定义 `FILE*` 流。
         * @note Thread-safety / 线程安全: Serializes writes and flushes across all `Console` instances using `console_lock`.
         */
        struct ALIB5_API Console : public LogTarget{
            /// @brief 全局锁，防止输出错乱
            static std::mutex console_lock;

            /// @brief 控制台配置
            ConsoleConfig cfg;

            /// @brief 输出对象
            FILE * out {stdout};

            /// 是否支持颜色
            bool support_colors;

            /// @brief 类别id
            short category_id;

            inline Console(short category_id = 0,ConsoleConfig c = ConsoleConfig()):cfg(c){
                this->category_id = category_id;
                if(c.output_target){
                    out = c.output_target;
                }
                support_colors = ISATTY(FILENO(out));
            }
            
            void write(LogMsg & msg) override;

            inline void flush() override{
                {
                    std::lock_guard<std::mutex> lock(console_lock);
                    __internal_alib_ff(out);
                }
            }
        };
        /**
         * @brief Single-file append-only log target. / 单文件追加写入日志目标。
         * @note Thread-safety / 线程安全: All file operations (`open_file`, `write`, `flush`, `close`) are guarded by `file_mutex`.
         */
        struct ALIB5_API File : public LogTarget{
            FILE* file {nullptr};          ///< Underlying C file handle (may be null if open failed or closed). / 底层 C 文件句柄。
            std::string currently_open;    ///< Path passed to the last `open_file()` call. / 当前打开的文件路径。
            bool need_close {true};        ///< Whether destructor/close owns and closes `file`. / 是否由本对象负责关闭文件句柄。
            mutable std::mutex file_mutex; ///< Mutex guarding all file handle access. / 保护文件句柄的互斥锁。

            /**
             * @brief Open (or reopen) the target file for appending.
             * @note alib6 parity: the mode is `"a"`, not `"w"`. `"w"` truncates the file on
             * every open, so a logger that re-opens (or two File targets sharing a path)
             * silently destroys earlier log content.
             * @note 判空：`write`/`flush` 现在对 `file == nullptr` 安全早退，
             * 不再解引用空指针。
             */
            inline void open_file(std::string_view fp){
                std::lock_guard<std::mutex> lock(file_mutex);
                if(file){
                    if(need_close)fclose(file);
                    file = nullptr;
                }
                currently_open = fp;
                file = fopen(currently_open.c_str(),"a");
                panicf_debug(!file,"Cannot open file {}!",fp);
            }

            inline File(std::string_view fpath){
                open_file(fpath);
            }

            inline File(FILE * f){
                file = f;
                need_close = false;
            }

            ~File() override {
                flush();
                close();
            }

            inline void write(LogMsg & msg) override{
                auto p = msg.gen_composed();
                std::lock_guard<std::mutex> lock(file_mutex);
                if(!file)return;
                fwrite(p.data(),sizeof(decltype(p)::value_type),p.size(),file);
            }

            inline void flush() override{
                std::lock_guard<std::mutex> lock(file_mutex);
                if(file)fflush(file);
            }

            inline void close() override{
                std::lock_guard<std::mutex> lock(file_mutex);
                if(need_close && file){
                    fclose(file);
                    file = nullptr;
                }
            }
        };

        struct ALIB5_API RotateFile;  
        /// @brief 轮转文件的配置
        struct ALIB5_API RotateFileConfig{
            using IOFailedCallbackFN = std::function<void(std::string_view,RotateFile &)>;
            /// @brief 文件的格式，一些参数：{0}:当前时间戳 {1}:rotate index，默认"log{1}.txt"
            std::string filepath_fmt;
            /// @brief 轮换时的大小(Bytes)，默认4MB，0表示不检测
            unsigned long int rotate_size;
            /// @brief 轮换时经过的时间（ms），小于等于0表示不检测，默认不检测(-1)
            long int rotate_time;
            /// @brief 当打开文件失败后的通知，默认为空
            IOFailedCallbackFN failed_open_fn;

            /// @brief 初始化输出对象
            inline RotateFileConfig(
                std::string_view fmt = rotate_file_def_fmt,
                unsigned int ro_size = 4 * 1024 * 1024,
                long int ro_time = -1,
                IOFailedCallbackFN fn = nullptr
            ){
                filepath_fmt = fmt;
                rotate_size = ro_size;
                rotate_time = ro_time;
                failed_open_fn = fn;
            }
        };

        /**
         * @brief Size- and time-based rotating file log target. / 支持按写入字节数与时间间隔轮转的文件日志目标。
         * @note Thread-safety / 线程安全: All file open/rotate/write/flush/close operations are guarded by `file_mutex`.
         */
        struct ALIB5_API RotateFile : public LogTarget{
        private:
            FILE * f {nullptr};
            int rotate_index { 0 };
            bool noneed_update {false};
            uint64_t bytes_written {0};
            std::string current_fp_delayed;
            RotateFileConfig config;
            timespec last_expire {-1,-1};
            mutable std::mutex file_mutex;

            inline void close_unlocked(){
                if(f){
                    fclose(f);
                    bytes_written = 0;
                    f = nullptr;
                }
            }

            inline bool expires(){
                timespec tm;
                clock_gettime(time_clock_source,&tm);
                // 大小超了
                bool opt = config.rotate_size && (bytes_written >= config.rotate_size);
                $defer{
                    if(opt){
                        last_expire = tm;
                    }
                };
                if(opt)return true;
                // 时间超了
                if(last_expire.tv_nsec < 0){
                    // 尚未初始化
                    last_expire = tm;
                    opt = false;
                }else opt = config.rotate_time > 0 && (((tm.tv_sec - last_expire.tv_sec) * 1000 + (tm.tv_nsec - last_expire.tv_nsec) / 1'000'000)
                    >= config.rotate_time);
                if(opt)return true;
                return false;
            }

        public:
            inline std::string_view get_current_filepath(){
                if(noneed_update)return current_fp_delayed;
                noneed_update = true;
                current_fp_delayed.clear();

                time_t curtime = std::time(0);

                std::vformat_to(std::back_inserter(current_fp_delayed),
                config.filepath_fmt,std::make_format_args(curtime,rotate_index));
                return current_fp_delayed;
            }

            inline void flush() override{
                std::lock_guard<std::mutex> lock(file_mutex);
                if(f)fflush(f);
            }

            /**
             * @brief Ensure a file handle is open, rotating first when the size/time budget expired.
             * @note alib6 parity: two fixes over the old implementation.
             *  1. The open mode is "a" (append), not "w" (truncate). With "w" every
             *     rotation threw away the previous file's content.
             *  2. rotate_index is only bumped when the open actually succeeded. The old code
             *     bumped it on the failure path too, so a single failed open permanently
             *     desynchronised the index from the files on disk and skipped one filename.
             */
            inline void try_open(){
                if(f && !expires())return;
                close_unlocked();
                noneed_update = false;
                f = fopen(get_current_filepath().data(),"a");
                // 重置写入量
                panicf_debug(!f,"Cannot open file {}!",get_current_filepath());
                if(!f){
                    // 打开失败：不推进 rotate_index，等下次重试同一个文件名。
                    if(config.failed_open_fn){
                        config.failed_open_fn(get_current_filepath(),*this);
                    }
                }else{
                    ++rotate_index;
                    bytes_written = 0;
                }
            }

            inline void close() override{
                std::lock_guard<std::mutex> lock(file_mutex);
                close_unlocked();
            }

            inline void write(LogMsg & msg) override{
                auto p = msg.gen_composed();
                std::lock_guard<std::mutex> lock(file_mutex);
                try_open();
                if(f){
                    bytes_written += fwrite(p.data(),sizeof(decltype(p)::value_type),p.size(),f);
                }
            }

            inline RotateFile(RotateFileConfig cfg = RotateFileConfig()){
                config = cfg;
                std::lock_guard<std::mutex> lock(file_mutex);
                try_open();
            }

            ~RotateFile() override {
                flush();
                close();
            }

        };
    
        /// 类似Console处理的String
        template<IsStringLike T>
        struct ConsoleBuffer : LogTarget {
            /// 局部锁，防止输出错乱
            std::mutex buffer_lock;
            /// @brief 控制台配置
            ConsoleConfig cfg;
            /// @brief 类别id
            short category_id;
            /// @brief 数据
            std::promise<T> * data;

            inline ConsoleBuffer(std::promise<T> & d,short category_id = 0,ConsoleConfig c = ConsoleConfig())
            :cfg(c){
                this->category_id = category_id;
                data = &d;
            }

            inline void set(std::promise<T> & d){
                std::lock_guard<std::mutex> lk(buffer_lock);
                data = &d;
            }

            inline void detach(){
                std::lock_guard<std::mutex> lk(buffer_lock);
                data = nullptr;
            }
            
            void write(LogMsg & msg) override;

            inline void flush() override {
                /// 由于每次write都会自动flush,因此似乎也没太必要
            }
        };

        /// 类似Console处理的String
        template<IsStringLike T>
        struct SyncConsoleBuffer : LogTarget {
            /// 局部锁，防止输出错乱
            std::mutex buffer_lock;
            /// @brief 控制台配置
            ConsoleConfig cfg;
            /// @brief 类别id
            short category_id;
            /// @brief 数据
            T data;
            /// 版本号
            uint64_t version_code;
            /// 条件变量
            std::condition_variable cv;

            inline SyncConsoleBuffer(T&& d = T(),short category_id = 0,ConsoleConfig c = ConsoleConfig())
            :cfg(c)
            ,data(std::forward<T>(d)){
                this->category_id = category_id;
                version_code = 0;
            }
            
            bool updated(uint64_t old_version){
                return version_code != old_version;
            }

            uint64_t version(){
                return version_code;
            }

            void write(LogMsg & msg) override;

            void wait_update(uint64_t old_version) {
                std::unique_lock<std::mutex> lk(buffer_lock);
                cv.wait(lk, [this, old_version] { 
                    return version_code != old_version; // 防止虚假唤醒
                });
            }

            inline void flush() override {
                /// 由于每次write都会自动flush,因此似乎也没太必要
            }
        };
    }
}

//// inline实现 ////
namespace alib5::lot{
    inline std::string_view ConsoleConfig::default_level_color_schema(const LogMsg & msg){
        switch(msg.level){
        case 0: // Trace采用白色
            return "\e[37m";
        case 1: // Debug采用紫色
            return "\e[35m";
        case 2: // Info采用黄色
            return "\e[33m";
        case 3: // Warn采用蓝色
            return "\e[34m";
        case 4: // Error采用红色
            return "\e[31m";
        case 5: // Fatal白底红字
            return "\e[31;47m";
        default:
            return "";
        }
    }

    inline static void color_out(std::string & s_buffer,short category_id,ConsoleConfig& cfg,LogMsg & msg){
        auto append_ansi_payload = [](std::string& buf, uint64_t payload){
            if(payload == 0){
                buf.append("\e[0m");
                return;
            }

            buf.append("\e[");
            bool first = true;

            // 处理 Style 位掩码 (Bits 16-31)
            uint16_t style = (payload >> 16) & 0xFFFF;
            for(int i = 0; i < 8; ++i){
                if(style & (1 << i)){
                    if(!first) buf.push_back(';');
                    buf.push_back((char)('1' + i));
                    first = false;
                }
            }

            // 处理背景色 (Bits 8-15)
            uint8_t bg = (payload >> 8) & 0xFF;
            if(bg){
                if(!first)buf.push_back(';');
                char bg_buf[4];
                auto res = std::to_chars(bg_buf, bg_buf + sizeof(bg_buf), bg);
                buf.append(bg_buf, static_cast<size_t>(res.ptr - bg_buf));
                first = false;
            }

            // 处理前景色 (Bits 0-7)
            uint8_t fg = payload & 0xFF;
            if(fg){
                if(!first) buf.push_back(';');
                char fg_buf[4];
                auto res = std::to_chars(fg_buf, fg_buf + sizeof(fg_buf), fg);
                buf.append(fg_buf, static_cast<size_t>(res.ptr - fg_buf));
            }
            buf.push_back('m');
        };

        if (!msg.cfg.disable_extra_information) {
            if (msg.cfg.gen_date) {
                s_buffer.append("[");
                if (cfg.date_color_schema) s_buffer.append(cfg.date_color_schema(msg));
                s_buffer.append(msg.sdate());
                if (cfg.date_color_schema) s_buffer.append("\e[0m");
                s_buffer.append("]");
            }

            if (msg.cfg.out_level && msg.cfg.level_cast) {
                s_buffer.append("[");
                if (cfg.level_color_schema) s_buffer.append(cfg.level_color_schema(msg));
                s_buffer.append(msg.cfg.level_cast(msg.level));
                if (cfg.level_color_schema) s_buffer.append("\e[0m");
                s_buffer.append("]");
            }

            if (msg.cfg.out_header && !msg.header.empty()) {
                s_buffer.append("[");
                if (cfg.head_color_schema) s_buffer.append(cfg.head_color_schema(msg));
                s_buffer.append(msg.header);
                if (cfg.head_color_schema) s_buffer.append("\e[0m");
                s_buffer.append("]");
            }

            if (msg.cfg.gen_time) {
                s_buffer.append("[");
                if (cfg.time_color_schema) s_buffer.append(cfg.time_color_schema(msg));
                char t_buf[32];
                auto res = std::to_chars(t_buf, t_buf + sizeof(t_buf), msg.timestamp, std::chars_format::fixed, 2);
                s_buffer.append(t_buf, static_cast<size_t>(res.ptr - t_buf));
                s_buffer.append("ms");
                if (cfg.time_color_schema) s_buffer.append("\e[0m");
                s_buffer.append("]");
            }

            if (msg.cfg.gen_thread_id) {
                s_buffer.append("[");
                if (cfg.thread_id_color_schema) s_buffer.append(cfg.thread_id_color_schema(msg));
                s_buffer.append("TID");
                char tid_buf[32];
                auto res = std::to_chars(tid_buf, tid_buf + sizeof(tid_buf), msg.thread_id);
                s_buffer.append(tid_buf, static_cast<size_t>(res.ptr - tid_buf));
                if (cfg.thread_id_color_schema) s_buffer.append("\e[0m");
                s_buffer.append("]");
            }
            s_buffer.append(":");
        }
        size_t last_pos = 0;
        std::string_view body_view = msg.body;

        if (cfg.body_color_schema) s_buffer.append(cfg.body_color_schema(msg));
        for(uint32_t i = 0; i < msg.tags.size(); ++i){
            auto& tag = msg.tags[i];
            if (tag.category == category_id) {
                uint64_t current_pos = tag.get();
                if(current_pos > last_pos && current_pos <= body_view.size()) {
                    s_buffer.append(body_view.substr(last_pos, current_pos - last_pos));
                }

                append_ansi_payload(s_buffer, tag.payload);
                last_pos = current_pos;
            }
        }

        if(last_pos < body_view.size()){
            s_buffer.append(body_view.substr(last_pos));
        }
        // 后面需要自己换行来着哦哦
        s_buffer.append("\e[0m");
        s_buffer.append(msg.cfg.separator);
    }

    inline void Console::write(LogMsg & msg){
        if(support_colors){
            static thread_local std::string s_buffer;
            s_buffer.clear();
            if(s_buffer.capacity() < 1024) s_buffer.reserve(1024);
            
            color_out(s_buffer, category_id, cfg, msg);
            
            {
                std::lock_guard<std::mutex> lock(console_lock);
                __internal_alib_fw(s_buffer.data(), 1, s_buffer.size(), out);
            }
        }else{
            /// 虽然后续存在缓存,但是第一次还是要耗时间的
            auto data = msg.gen_composed();
            {
                std::lock_guard<std::mutex> lock(console_lock);
                __internal_alib_fw(data.data(), 1, data.size(), out);
            }
        }
    }

    template<IsStringLike T> inline void ConsoleBuffer<T>::write(LogMsg & msg){
        if(!data)return;
        static thread_local std::string s_buffer;
        s_buffer.clear();
        if(s_buffer.capacity() < 1024) s_buffer.reserve(1024);      
        color_out(s_buffer, category_id, cfg, msg);
        
        {
            std::lock_guard<std::mutex> lk(buffer_lock);
            if(data){
                data->set_value(s_buffer);
                data = nullptr;
            }
        }
    }

    template<IsStringLike T> inline void SyncConsoleBuffer<T>::write(LogMsg & msg){
        static thread_local std::string s_buffer;
        s_buffer.clear();
        if(s_buffer.capacity() < 1024) s_buffer.reserve(1024);      
        color_out(s_buffer, category_id, cfg, msg);
        
        {
            std::lock_guard<std::mutex> lk(buffer_lock);
            data.assign(s_buffer.begin(),s_buffer.end());
            ++version_code;
            cv.notify_all();
        }
    }
}
#endif