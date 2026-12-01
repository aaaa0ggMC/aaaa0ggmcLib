/**
 * @file autil.cpp
 * @brief Runtime error dispatchers, platform terminal/CPU utilities, and filesystem `io` traversal implementation. / 运行时错误分发、平台终端/CPU 工具与文件系统遍历实现。
 */
#include <alib5/autil.h>
#include <atomic>
#include <cctype>
#include <cstddef>
#include <cstdio>
#include <fstream>
#include <filesystem>
#include <deque>
#include <mutex>
#include <string>
#include <string_view>
#include <system_error>
#ifdef _WIN32
    #include <psapi.h>
#else
    #include <unistd.h>
#endif

using namespace alib5;

#ifdef _WIN32
namespace {
    struct AutoFix {
        AutoFix() ALIB5_NOEXCEPT {
            alib5::sys::enable_virtual_terminal();
        }

        ~AutoFix() {
            // 退出时静默重置颜色，防止污染用户的终端环境
            std::fputs("\033[0m", stdout);
        }
    };

    static AutoFix __autofix_trigger;
}
#endif

namespace {
    std::atomic<RuntimeErrorTriggerFn> g_fast_error_trigger { nullptr };
    std::mutex g_error_triggers_mutex;
    std::vector<RTErrorTriggerFnpp> g_error_triggers;
}

void alib5::invoke_error(detail::ErrorCtx ctx,std::string_view data,Severity sv) ALIB5_NOEXCEPT{
    RuntimeError rt{
        .id = ctx.id,
        .data = data,
        .severity = sv,
        .location = ctx.loc
    };

    if (auto fn = g_fast_error_trigger.load(std::memory_order_acquire)) {
        fn(rt);
    }
    std::vector<RTErrorTriggerFnpp> snapshot;
    {
        std::lock_guard lock(g_error_triggers_mutex);
        if (!g_error_triggers.empty()) {
            snapshot = g_error_triggers;
        }
    }
    for (auto & fn : snapshot) {
        [[likely]] if (fn) fn(rt);
    }
}

void alib5::set_fast_error_callback(RuntimeErrorTriggerFn fn) ALIB5_NOEXCEPT{
    g_fast_error_trigger.store(fn, std::memory_order_release);
}

void alib5::add_error_callback(RTErrorTriggerFnpp heavy_fn) ALIB5_NOEXCEPT{
    std::lock_guard lock(g_error_triggers_mutex);
    g_error_triggers.emplace_back(std::move(heavy_fn));
}

#ifdef _WIN32
void sys::enable_virtual_terminal() ALIB5_NOEXCEPT{
    HANDLE hConsole = GetStdHandle(STD_OUTPUT_HANDLE);
    DWORD consoleMode;
    GetConsoleMode(hConsole, &consoleMode);
    consoleMode |= ENABLE_VIRTUAL_TERMINAL_PROCESSING;
    SetConsoleMode(hConsole, consoleMode);
    ///do nothing in linux/unix or others
}
#endif

std::string_view sys::get_cpu_brand() ALIB5_NOEXCEPT{
    #ifdef _WIN32
    thread_local static CHAR tchData[1024] = {0};
    long lRet;
    HKEY hKey;
    DWORD dwSize;
    lRet = RegOpenKeyExA(HKEY_LOCAL_MACHINE,"Hardware\\Description\\System\\CentralProcessor\\0",0,KEY_QUERY_VALUE,&hKey);

    if(lRet == ERROR_SUCCESS) {
        dwSize = 1024;
        lRet = RegQueryValueExA(hKey,"ProcessorNameString",0,0,(LPBYTE)tchData,&dwSize);

        tchData[dwSize] = '\0';
        RegCloseKey(hKey);
        if(lRet == ERROR_SUCCESS) {
            return tchData;
        } else {
            return "Unknown";
        }
    }
    return "Unknown";
    #else
    thread_local static std::pmr::string line(ALIB5_DEFAULT_MEMORY_RESOURCE);
    std::ifstream proc("/proc/cpuinfo");
    
    if(proc.good()){
        while(std::getline(proc,line)){
            if(line.find("model name") != std::string::npos){
                line = line.substr(line.find(":") + 2);
                break;
            }
        }
        proc.close();
        return line;
    }else return "Unknown";
    #endif
}

void io::TraverseConfig::build() ALIB5_NOEXCEPT{
    std::fill(std::begin(allow), std::end(allow), false);
    for(auto val : keep){
        const int idx = static_cast<int>(val) + 1;
        if (idx >= 0 && idx < 10) allow[idx] = true;
    }
}

io::FileEntry io::load_entry(std::string_view path,bool force_existence,std::pmr::memory_resource* mem) ALIB5_NOEXCEPT {
    io::FileEntry entry(mem);
    std::error_code ec;
    auto s = std::filesystem::status(path, ec);


    entry.path = path;
    if(ec){
        if(force_existence){
            auto value = ec.value();
            auto msg = ec.message();
            invoke_error(err_filesystem_error,"{}|{}",value,msg);
        }

        entry.type = io::FileEntry::not_found;
        if(force_existence){
            return entry;
        }
    }else{
        // 有效
        char ch = entry.path.empty() ? '\0' : entry.path.back();
        if(std::filesystem::is_directory(entry.path) && ch != '\\' && ch != '/'){
            entry.path.push_back(ALIB_PATH_SEP);
        }
        entry.last_write = std::filesystem::last_write_time(path,ec);
        entry.type = static_cast<io::FileEntry::Type>(s.type());
    }    
    return entry;
}

void io::FileEntry::scan_subs() const{
    if(scanned)return;
    scanned = true;
    subs.clear();

    TraverseConfig cfg;
    cfg.depth = 1;
    cfg.keep = {
        regular,directory, 
        symlink,block,
        character,fifo,
        socket,unknown
    };
    auto data = io::traverse_files(path,cfg,subs.get_allocator().resource());
    for(auto& entry : data.targets_absolute){
        std::pmr::string key(data.try_get_relative(entry),subs.get_allocator());
        subs.emplace(
            std::move(key),
            std::move(entry)
        );
    }
}

const io::FileEntry& io::FileEntry::gen_invalid(){
    static const FileEntry entry;
    return entry;
}

const io::FileEntry& io::FileEntry::operator()(std::string_view str) const{
    if(str.empty())return gen_invalid();
    if(scanned)return (*this)[str];
    std::filesystem::path rpath(path);
    rpath /= str;
    std::pmr::string candidate(rpath.lexically_normal().string(), flat_subs.get_allocator().resource());
    if (auto it = flat_subs.find(candidate); it != flat_subs.end()) {
        return it->second;
    }
    FileEntry entry = load_entry(candidate, false, flat_subs.get_allocator().resource());
    if(entry.invalid())return gen_invalid();
    auto key = entry.path;
    auto v = flat_subs.emplace(
        std::move(key),
        std::move(entry)
    );
    return v.first->second;
}

const io::FileEntry& io::FileEntry::operator[](std::string_view data) const{
    if(data.empty() || type != directory)return gen_invalid();
    if(!scanned)scan_subs();
    std::pmr::string key(data,subs.get_allocator());
    // 对于文件夹可能需要额外处理
    auto it = subs.find(key);
    char ch = key.empty() ? '\0' : key.back();
    if(it == subs.end()){
        if(ch != '/' && ch != '\\'){
            key.push_back('/');
            it = subs.find(key);
            if(it == subs.end()){
                key.back() = '\\';
                it = subs.find(key);
                return (it == subs.end())?(gen_invalid()):(it->second);
            }else return it->second;
        }
        return gen_invalid();
    }
    return it->second;
}

io::TraverseData io::traverse_files(std::string_view file_path,TraverseConfig cfg,std::pmr::memory_resource* mem) ALIB5_NOEXCEPT{
    io::TraverseData ret(mem);
    auto root = std::filesystem::path(file_path);
    if(root.is_relative()){
        root = std::filesystem::current_path() / root;
    }
    root = root.lexically_normal();
    ret.root_absolute = root.string();
    if(ret.root_absolute.empty()){
        invoke_error(err_filesystem_error,"cannot locate root directory!");
        return ret;
    }
    if(ret.root_absolute.back() != '/' && ret.root_absolute.back() != '\\'){
        ret.root_absolute.push_back(ALIB_PATH_SEP);
    }

    // 构建小东西
    cfg.build();

    std::error_code err;
    if(!std::filesystem::is_directory(root,err)){
        invoke_error(err_filesystem_error,"\"{}\" is not a directory!",root.string());
    }else if(err){
        invoke_error(err_filesystem_error,err.message());
        return ret;
    }

    int current_depth = 0;
    std::deque<std::filesystem::path> current_layer;
    std::deque<std::filesystem::path> next_layer;
    current_layer.emplace_back(root);

    while(!current_layer.empty() && (current_depth < cfg.depth || cfg.depth < 0)){
        for(auto & p : current_layer){
            std::filesystem::directory_iterator direc;

            try{
                direc = std::filesystem::directory_iterator(p);
            }catch(std::filesystem::filesystem_error e){
                // do nothing,遇到了permission deny等错误，这个需要报错吗？尝试报错一下吧
                auto code = e.code().value();
                auto what_msg = e.what();
                invoke_error(err_filesystem_error,"{}|{}",code,what_msg);
            }catch(...){
                invoke_error(err_filesystem_error,"{}","Unknown");
            }

            for(auto & sub : direc){
                try{
                    std::error_code sym_ec;
                    auto sym_st = sub.symlink_status(sym_ec);
                    FileEntry entry(mem);
                    if (sym_ec) {
                        invoke_error(err_filesystem_error,"{} with file {}",sym_ec.message(),sub.path().string());
                        continue;
                    }
                    entry.type = static_cast<FileEntry::Type>(sym_st.type());
                    entry.path = sub.path().string();
                    std::error_code lw_ec;
                    entry.last_write = sub.last_write_time(lw_ec);
                    
                    if(entry.path.empty()){
                        continue;
                    }

                    const bool is_dir = (sym_st.type() == std::filesystem::file_type::directory);
                    if(is_dir){
                        if(entry.path.back() != '/' && entry.path.back() != '\\'){
                            entry.path.push_back(ALIB_PATH_SEP);
                        }
                    }

                    bool ignored = false;
                    for(auto & fn : cfg.ignore){
                        if(fn(ret.try_get_relative(entry))){
                            ignored = true;
                            break;
                        }
                    }
                    if(ignored)continue;

                    if(is_dir && (cfg.depth < 0 || current_depth + 1 < cfg.depth)){
                        next_layer.emplace_back(sub.path());
                    }

                    if(cfg.allow[static_cast<int>(entry.type) + 1]){
                        ret.targets_absolute.emplace_back(std::move(entry));
                    }
                }catch(const std::filesystem::filesystem_error& e){
                    auto code = e.code().value();
                    auto what_msg = e.what();
                    invoke_error(err_filesystem_error,"{}|{}",code,what_msg);
                }catch(...){
                    invoke_error(err_filesystem_error,"{}","Unknown");
                }
            }
        }

        ++current_depth;
        current_layer = std::move(next_layer);
        next_layer.clear();
    }

    return ret;
}

/// 返回格式化的当前时间
std::string_view misc::get_time() ALIB5_NOEXCEPT {
    static thread_local std::pmr::string buffer (ALIB5_DEFAULT_MEMORY_RESOURCE);
    // 单一实现位于 alib5::time::get_time（alib6 形状）；此处仅保留旧的
    // string_view 视图语义（下一次调用前有效）。
    buffer = time::get_time();
    return buffer;
}


sys::ProgramMemUsage sys::get_prog_mem_usage() ALIB5_NOEXCEPT {
    ProgramMemUsage usage {0, 0};
#ifdef _WIN32
    PROCESS_MEMORY_COUNTERS pmc;
    // GetCurrentProcess() 返回的是伪句柄，无需打开也无需关闭，开销极低
    if (GetProcessMemoryInfo(GetCurrentProcess(), &pmc, sizeof(pmc))) {
        usage.memory = static_cast<mem_bytes>(pmc.WorkingSetSize);
        usage.virt_memory = static_cast<mem_bytes>(pmc.PagefileUsage);
    }
#else
    // Linux 下只读 /proc/self/status 即可，没必要碰 /proc/self/stat
    // status 里的 VmRSS 和 VmSize 已经非常准备且易于解析
    if (FILE* f = std::fopen("/proc/self/status", "r")) {
        char line[128];
        int found = 0;
        while (std::fgets(line, sizeof(line), f) && found < 2) {
            // 使用 sscanf 直接提取数值，避开繁琐的 stringstream
            if (std::sscanf(line, "VmSize: %ld", &usage.virt_memory) == 1) {
                usage.virt_memory *= 1024; // 转换 KB 到字节
                found++;
            } else if (std::sscanf(line, "VmRSS: %ld", &usage.memory) == 1) {
                usage.memory *= 1024; // 转换 KB 到字节
                found++;
            }
        }
        std::fclose(f);
    }
#endif
    return usage;
}

sys::GlobalMemUsage sys::get_global_mem_usage() ALIB5_NOEXCEPT {
    GlobalMemUsage ret {};

#ifdef _WIN32
    MEMORYSTATUSEX statex;
    statex.dwLength = sizeof(statex);
    if (GlobalMemoryStatusEx(&statex)) {
        ret.physical_total = statex.ullTotalPhys;
        ret.physical_used  = statex.ullTotalPhys - statex.ullAvailPhys;
        ret.virtual_total  = statex.ullTotalVirtual;
        ret.virtual_used   = statex.ullTotalVirtual - statex.ullAvailVirtual;
        ret.page_total     = statex.ullTotalPageFile;
        ret.page_used      = statex.ullTotalPageFile - statex.ullAvailPageFile;
        ret.percent        = statex.dwMemoryLoad;
    }
#else
    // Linux 实现：单次读取 /proc/meminfo
    if (FILE* f = std::fopen("/proc/meminfo", "r")) {
        char line[128];
        long long total = 0, free = 0, avail = -1, buffers = 0, cached = 0, reclaimable = 0, s_total = 0, s_free = 0;
        
        while (std::fgets(line, sizeof(line), f)) {
            if (std::sscanf(line, "MemTotal: %lld", &total) == 1) continue;
            if (std::sscanf(line, "MemFree: %lld", &free) == 1) continue;
            if (std::sscanf(line, "MemAvailable: %lld", &avail) == 1) continue;
            if (std::sscanf(line, "Buffers: %lld", &buffers) == 1) continue;
            if (std::sscanf(line, "Cached: %lld", &cached) == 1) continue;
            if (std::sscanf(line, "SReclaimable: %lld", &reclaimable) == 1) continue;
            if (std::sscanf(line, "SwapTotal: %lld", &s_total) == 1) continue;
            if (std::sscanf(line, "SwapFree: %lld", &s_free) == 1) continue;
        }
        std::fclose(f);

        long long available = (avail >= 0) ? avail : (free + buffers + cached + reclaimable);
        if (available > total) available = total;
        
        ret.physical_total = total * 1024;
        ret.physical_used  = (total - available) * 1024;
        ret.page_total     = s_total * 1024;
        ret.page_used      = (s_total - s_free) * 1024;
        
        // 虚拟内存占位
        ret.virtual_total  = 0;
        ret.virtual_used   = 0;

        if (ret.physical_total > 0) {
            ret.percent = static_cast<unsigned int>((ret.physical_used * 100) / ret.physical_total);
        }
    }
#endif
    return ret;
}

std::string_view str::unescape(std::string_view in) ALIB5_NOEXCEPT {
    static thread_local std::pmr::string buffer {ALIB5_DEFAULT_MEMORY_RESOURCE};
    buffer = str::unescape(in, ALIB5_DEFAULT_MEMORY_RESOURCE);
    return buffer;
}

std::string_view str::escape(std::string_view in,bool ensure_ascii) ALIB5_NOEXCEPT {
    static thread_local std::pmr::string buffer {ALIB5_DEFAULT_MEMORY_RESOURCE};
    buffer = str::escape(in, ensure_ascii, ALIB5_DEFAULT_MEMORY_RESOURCE);
    return buffer;
}

std::string_view str::trim(std::string_view input){
    // 找到首位就行
    const char * blanks = "\f\v\r\t\n ";

    auto head = input.find_first_not_of(blanks);
    auto tail = input.find_last_not_of(blanks);

    if(head == input.npos)return "";
    if(tail == input.npos)tail = input.size();

    return input.substr(head,tail - head + 1);
}

std::vector<std::string_view> str::split(std::string_view source,std::string_view sep) ALIB5_NOEXCEPT{
    std::vector<std::string_view> vec;
    if (sep.empty()) {
        vec.push_back(source);
        return vec;
    }
    std::string_view finder = source;
    size_t step = sep.size();

    while(true){
        auto result = finder.find(sep);
        if(result == finder.npos){
            vec.push_back(finder);
            break;
        }
        vec.push_back(finder.substr(0,result));
        finder = finder.substr(result + step);
    }

    return vec;
}

std::pair<double,std::string_view> misc::normalize_elapse(double t){
    return time::normalize_elapse(t);
}

std::string_view misc::format_duration(int secs) ALIB5_NOEXCEPT{
    static thread_local std::pmr::string buffer (ALIB5_DEFAULT_MEMORY_RESOURCE);
    // 单一实现位于 alib5::time::format_duration（alib6 形状，修正了 hour/day/year 换算）；
    // 此处仅保留旧的 string_view 视图语义。
    buffer = time::format_duration(static_cast<i64>(secs));
    return buffer;
}

//// ==================== alib6 形状的 PMR 字符串重载 (alib6 core:str 回移) ====================

std::pmr::vector<std::string_view> str::split(
    std::string_view source,
    std::string_view sep,
    std::pmr::memory_resource* mem
) ALIB5_NOEXCEPT {
    std::pmr::vector<std::string_view> vec(mem);
    if(sep.empty()){
        vec.emplace_back(source);
        return vec;
    }

    std::string_view finder = source;
    const size_t step = sep.size();

    while(true){
        auto result = finder.find(sep);
        if(result == finder.npos){
            vec.emplace_back(finder);
            break;
        }
        vec.emplace_back(finder.substr(0,result));
        finder = finder.substr(result + step);
    }
    return vec;
}

std::pmr::string str::to_upper(std::string_view input,std::pmr::memory_resource* mem) ALIB5_NOEXCEPT {
    std::pmr::string ret(mem);
    ret.reserve(input.size());
    for(char ch : input){
        ret.push_back(static_cast<char>(std::toupper(static_cast<unsigned char>(ch))));
    }
    return ret;
}

std::pmr::string str::to_lower(std::string_view input,std::pmr::memory_resource* mem) ALIB5_NOEXCEPT {
    std::pmr::string ret(mem);
    ret.reserve(input.size());
    for(char ch : input){
        ret.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(ch))));
    }
    return ret;
}

std::pmr::string str::unescape(std::string_view in,std::pmr::memory_resource* mem) ALIB5_NOEXCEPT {
    size_t first_slash = in.find('\\');
    if(first_slash == std::string_view::npos){
        return std::pmr::string(in, mem);
    }

    std::pmr::string buffer(mem);
    buffer.resize_and_overwrite(in.size(), [in, first_slash](char* out, size_t) noexcept -> size_t {
        char* dst = out;
        const size_t n = in.size();
        const char* src = in.data();
        auto hex_val = [](unsigned char c) noexcept -> int {
            if(c >= '0' && c <= '9') return c - '0';
            if(c >= 'a' && c <= 'f') return c - 'a' + 10;
            if(c >= 'A' && c <= 'F') return c - 'A' + 10;
            return -1;
        };

        if(first_slash > 0){
            std::memcpy(dst, src, first_slash);
            dst += first_slash;
        }

        size_t i = first_slash;
        while(i < n){
            char ch = src[i];
            if(ch != '\\'){
                *dst++ = ch;
                ++i;
                continue;
            }
            if(i + 1 >= n){
                *dst++ = '\\';
                ++i;
                break;
            }
            ++i;
            switch(src[i]){
                case 'a':  *dst++ = '\a'; break;
                case 'b':  *dst++ = '\b'; break;
                case 'f':  *dst++ = '\f'; break;
                case 'n':  *dst++ = '\n'; break;
                case 'r':  *dst++ = '\r'; break;
                case 't':  *dst++ = '\t'; break;
                case 'v':  *dst++ = '\v'; break;
                case 'e':  *dst++ = '\x1b'; break;
                case '\\': *dst++ = '\\'; break;
                case '\'': *dst++ = '\''; break;
                case '\"': *dst++ = '\"'; break;
                case 'x': {
                    int h1 = (i + 1 < n) ? hex_val(static_cast<unsigned char>(src[i + 1])) : -1;
                    if(h1 >= 0){
                        ++i;
                        int val = h1;
                        int h2 = (i + 1 < n) ? hex_val(static_cast<unsigned char>(src[i + 1])) : -1;
                        if(h2 >= 0){
                            ++i;
                            val = val * 16 + h2;
                        }
                        *dst++ = static_cast<char>(val);
                    }else{
                        *dst++ = 'x';
                    }
                    break;
                }
                case 'u':
                case 'U': {
                    int len = (src[i] == 'U') ? 8 : 4;
                    if(i + len < n){
                        uint32_t val = 0;
                        bool valid = true;
                        for(int k = 1; k <= len; ++k){
                            int h = hex_val(static_cast<unsigned char>(src[i + k]));
                            if(h >= 0){
                                val = val * 16 + static_cast<uint32_t>(h);
                            }else{
                                valid = false;
                                break;
                            }
                        }
                        if(valid && val <= 0x10FFFF && !(val >= 0xD800 && val <= 0xDFFF)){
                            i += len;
                            if(val <= 0x7F){
                                *dst++ = static_cast<char>(val);
                            }else if(val <= 0x7FF){
                                *dst++ = static_cast<char>(0xC0 | ((val >> 6) & 0x1F));
                                *dst++ = static_cast<char>(0x80 | (val & 0x3F));
                            }else if(val <= 0xFFFF){
                                *dst++ = static_cast<char>(0xE0 | ((val >> 12) & 0x0F));
                                *dst++ = static_cast<char>(0x80 | ((val >> 6) & 0x3F));
                                *dst++ = static_cast<char>(0x80 | (val & 0x3F));
                            }else{
                                *dst++ = static_cast<char>(0xF0 | ((val >> 18) & 0x07));
                                *dst++ = static_cast<char>(0x80 | ((val >> 12) & 0x3F));
                                *dst++ = static_cast<char>(0x80 | ((val >> 6) & 0x3F));
                                *dst++ = static_cast<char>(0x80 | (val & 0x3F));
                            }
                            break;
                        }
                    }
                    *dst++ = src[i];
                    break;
                }
                default: {
                    if(src[i] >= '0' && src[i] <= '7'){
                        int val = 0;
                        for(int k = 0; k < 3 && i < n && (src[i] >= '0' && src[i] <= '7'); ++k){
                            val = val * 8 + (src[i++] - '0');
                        }
                        --i;
                        *dst++ = static_cast<char>(val);
                    }else{
                        *dst++ = src[i];
                    }
                }
            }
            ++i;
        }
        return static_cast<size_t>(dst - out);
    });
    return buffer;
}

std::pmr::string str::escape(std::string_view in,bool ensure_ascii,std::pmr::memory_resource* mem) ALIB5_NOEXCEPT {
    std::pmr::string buffer(mem);
    buffer.reserve(in.size() + 16);

    static const char* hex = "0123456789abcdef";

    for (size_t i = 0; i < in.size(); ++i){
        unsigned char c = in[i];
        switch(c){
            case '\"': buffer += "\\\""; break;
            case '\\': buffer += "\\\\"; break;
            case '\a': buffer += "\\a";  break;
            case '\b': buffer += "\\b";  break;
            case '\f': buffer += "\\f";  break;
            case '\n': buffer += "\\n";  break;
            case '\r': buffer += "\\r";  break;
            case '\t': buffer += "\\t";  break;
            case '\v': buffer += "\\v";  break;
            case '\x1b': buffer += "\\e"; break;
            default: {
                if(c < 32 || c == 127){ // 控制字符使用 \xHH
                    buffer += "\\x";
                    buffer += hex[(c >> 4) & 0xF];
                    buffer += hex[c & 0xF];
                }else if(ensure_ascii && c >= 0x80){ // 处理 UTF-8 并转为 \u 或 \U（校验续字节与合法码点）
                    uint32_t cp = 0;
                    size_t len = 0;
                    auto is_cont = [&](size_t idx) -> bool {
                        return (static_cast<unsigned char>(in[idx]) & 0xC0) == 0x80;
                    };
                    if((c & 0xE0) == 0xC0 && c >= 0xC2 && i + 1 < in.size() && is_cont(i + 1)){
                        cp = ((c & 0x1F) << 6) | (static_cast<unsigned char>(in[i + 1]) & 0x3F);
                        ++i;
                        len = 4; // \uXXXX
                    }else if((c & 0xF0) == 0xE0 && i + 2 < in.size() && is_cont(i + 1) && is_cont(i + 2)){
                        cp = ((c & 0x0F) << 12) | ((static_cast<unsigned char>(in[i+1]) & 0x3F) << 6) | (static_cast<unsigned char>(in[i+2]) & 0x3F);
                        if (cp >= 0x800 && !(cp >= 0xD800 && cp <= 0xDFFF)) {
                            i += 2;
                            len = 4;
                        }
                    }else if((c & 0xF8) == 0xF0 && i + 3 < in.size() && is_cont(i + 1) && is_cont(i + 2) && is_cont(i + 3)){
                        cp = ((c & 0x07) << 18) | ((static_cast<unsigned char>(in[i+1]) & 0x3F) << 12) | ((static_cast<unsigned char>(in[i+2]) & 0x3F) << 6) | (static_cast<unsigned char>(in[i+3]) & 0x3F);
                        if (cp >= 0x10000 && cp <= 0x10FFFF) {
                            i += 3;
                            len = 8; // \UXXXXXXXX
                        }
                    }

                    if(len == 4){
                        buffer += "\\u";
                        for(int k = 12; k >= 0; k -= 4) buffer += hex[(cp >> k) & 0xF];
                    }else if(len == 8){
                        buffer += "\\U";
                        for(int k = 28; k >= 0; k -= 4) buffer += hex[(cp >> k) & 0xF];
                    }else{
                        // 非法 UTF-8 序列，退回到 \x 处理
                        buffer += "\\x";
                        buffer += hex[(c >> 4) & 0xF];
                        buffer += hex[c & 0xF];
                    }
                }else{
                    buffer += c;
                }
                break;
            }
        }
    }
    return buffer;
}

//// ==================== alib6 形状的系统信息重载 (alib6 core:sys 回移) ====================

std::pmr::string sys::get_cpu_brand(std::pmr::memory_resource* mem) ALIB5_NOEXCEPT {
#ifdef _WIN32
    HKEY hKey;
    if(RegOpenKeyExA(HKEY_LOCAL_MACHINE,"Hardware\\Description\\System\\CentralProcessor\\0",0,KEY_QUERY_VALUE,&hKey) == ERROR_SUCCESS){
        char tchData[1024] = {0};
        DWORD dwSize = sizeof(tchData);
        if(RegQueryValueExA(hKey,"ProcessorNameString",0,nullptr,reinterpret_cast<LPBYTE>(tchData),&dwSize) == ERROR_SUCCESS){
            RegCloseKey(hKey);
            return std::pmr::string(tchData,mem);
        }
        RegCloseKey(hKey);
    }
    return std::pmr::string("Unknown",mem);
#else
    if(FILE* f = std::fopen("/proc/cpuinfo","r")){
        char line[256];
        std::pmr::string brand("Unknown",mem);
        while(std::fgets(line,sizeof(line),f)){
            std::string_view sv(line);
            if(sv.starts_with("model name")){
                auto pos = sv.find(':');
                if(pos != std::string_view::npos){
                    sv = sv.substr(pos + 1);
                    while(!sv.empty() && (sv.front() == ' ' || sv.front() == '\t')) sv.remove_prefix(1);
                    while(!sv.empty() && (sv.back() == '\n' || sv.back() == '\r' || sv.back() == ' ')) sv.remove_suffix(1);
                    brand = std::pmr::string(sv,mem);
                    break;
                }
            }
        }
        std::fclose(f);
        return brand;
    }
    return std::pmr::string("Unknown",mem);
#endif
}

//// ==================== alib6 形状的文件读取重载 (alib6 core:io 回移) ====================

std::pmr::string io::read_all(std::string_view path,usize read_count,std::pmr::memory_resource* mem) ALIB5_NOEXCEPT {
    io::FileEntry entry = io::load_entry(path,true,mem);
    if(entry.invalid())return std::pmr::string(mem);
    return entry.read(read_count,mem);
}