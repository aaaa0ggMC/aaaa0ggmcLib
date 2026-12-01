/**
 * @file io.cppm
 * @author aaaa0ggmc (lovelinux@yslwd.eu.org)
 * @brief File I/O, recursive directory traversal, and cached FileEntry tree / 文件读写、目录遍历与文件系统树形条目结构 (alib6.core:io)
 * @version 6.0
 * @date 2026-08-26
 * 
 * @copyright Copyright (c) 2026
 * 
 */
module;
#include <alib6/config.h>
#include <cstdio>
#include <filesystem>

export module alib6.core:io;
import std;
import :types;
import :memory;
import :concepts;
import :error;
import :bstd;

namespace pmr = std::pmr;

export namespace alib6::io {

#ifdef _WIN32
    constexpr char path_sep = '\\';
#else
    constexpr char path_sep = '/';
#endif

    /**
     * @brief Write contiguous string or range data to a binary file / 写入连续数据到指定路径文件
     * @tparam T Input type convertible to `std::string_view` or exposing `.data()`/`.size()`/`value_type` / 输入数据类型
     * @param path Destination file path / 目标文件路径
     * @param input Input buffer or string / 待写入数据
     * @param err Error reporting sink / 错误传递包装器
     * @param mem PMR memory resource used if path exceeds stack buffer (512 bytes) / 路径超长时的 PMR 内存资源
     * @return usize Number of elements written, or `std::numeric_limits<usize>::max()` on failure / 成功写入的元素数量，失败返回 `usize::max()`
     */
    template<class T>
        requires (std::convertible_to<const T&, std::string_view> ||
                  requires(const T& v) { v.data(); v.size(); typename T::value_type; })
    usize write_all(
        std::string_view path,
        const T& input,
        ErrorWrapper err = {},
        memory_resource* mem = get_default_resource()
    ) {
        if (path.empty()) {
            err.report("write_all failed: path is empty");
            return std::numeric_limits<usize>::max();
        }

        char stack_path[512];
        pmr::string heap_path(mem);
        const char* c_path = nullptr;
        if (path.size() < sizeof(stack_path)) {
            std::memcpy(stack_path, path.data(), path.size());
            stack_path[path.size()] = '\0';
            c_path = stack_path;
        } else {
            heap_path.assign(path);
            c_path = heap_path.c_str();
        }

        FILE* f = std::fopen(c_path, "wb");
        if (!f) {
            err.report("write_all: failed to open file '{}' for writing", path);
            return std::numeric_limits<usize>::max();
        }

        usize expected = 0;
        usize written = 0;
        if constexpr (std::convertible_to<const T&, std::string_view>) {
            std::string_view sv(input);
            expected = sv.size();
            if (expected > 0) {
                written = std::fwrite(sv.data(), sizeof(char), expected, f);
            }
        } else {
            expected = input.size();
            if (expected > 0) {
                written = std::fwrite(input.data(), sizeof(typename T::value_type), expected, f);
            }
        }

        const bool has_err = (written < expected) || (std::ferror(f) != 0);
        std::fclose(f);
        if (has_err) {
            err.report("write_all: short write or I/O error on '{}'", path);
            return std::numeric_limits<usize>::max();
        }
        return written;
    }

    struct FileEntry;

    /**
     * @brief Probe filesystem metadata for a path and construct a FileEntry / 加载指定路径的 FileEntry 节点信息
     * @param path Target file or directory path / 目标路径
     * @param force_existence Report an error via `err` if path does not exist or cannot be stat'd / 为 true 时路径不存在或不可访问会向 `err` 报错
     * @param mem PMR memory resource for the returned FileEntry / 分配返回 FileEntry 的 PMR 内存资源
     * @param err Error reporting sink / 错误传递包装器
     * @return FileEntry Constructed entry (`.invalid()` is true if missing) / 构建的条目对象
     */
    [[nodiscard]] FileEntry load_entry(
        std::string_view path,
        bool force_existence = true,
        memory_resource* mem = get_default_resource(),
        ErrorWrapper err = {}
    );

    /**
     * @brief Filesystem node abstraction with lazy directory child caching and PMR storage / 文件与目录条目抽象结构（支持惰性子目录缓存与 PMR 分配）
     * @note `operator[]` scans and caches immediate children on first access; `operator()` probes a direct child path lazily in `flat_subs` unless already scanned / `operator[]` 首次访问会扫描并缓存直属子项；`operator()` 未扫描时按需探测并缓存于 `flat_subs`
     */
    struct FileEntry {
        enum class Type : i8 {
            none = 0,      not_found = -1, 
            regular = 1,   directory = 2, 
            symlink = 3,   block = 4,
            character = 5, fifo = 6,
            socket = 7,    unknown = 8
        };

        using allocator_type = pmr::polymorphic_allocator<std::byte>;

        pmr::string path;                                      ///< 文件路径（traverse_files 产出的为绝对路径）
        Type type{Type::not_found};                           ///< 文件类型
        std::filesystem::file_time_type last_write{};         ///< 最后修改时间

    private:
        mutable pmr::unordered_map<pmr::string, FileEntry, TransparentStringHash, TransparentStringEqual> subs;      ///< 子目录/子文件缓存
        mutable pmr::unordered_map<pmr::string, FileEntry, TransparentStringHash, TransparentStringEqual> flat_subs; ///< 扁平查询缓存
        mutable bool scanned{false};

        static const FileEntry& gen_invalid();

    public:
        explicit FileEntry(memory_resource* mem = get_default_resource())
            : path(mem), subs(mem), flat_subs(mem) {}

        FileEntry(const allocator_type& alloc)
            : FileEntry(alloc.resource()) {}

        FileEntry(pmr::string p, Type t, memory_resource* mem = get_default_resource())
            : path(std::move(p), mem), type(t), subs(mem), flat_subs(mem) {}

        FileEntry(const FileEntry& other, memory_resource* mem = get_default_resource())
            : path(other.path, mem), type(other.type), last_write(other.last_write)
            , subs(other.subs, mem), flat_subs(other.flat_subs, mem), scanned(other.scanned) {}

        FileEntry(const FileEntry& other, const allocator_type& alloc)
            : FileEntry(other, alloc.resource()) {}

        FileEntry(FileEntry&& other) noexcept
            : path(std::move(other.path)), type(other.type), last_write(other.last_write)
            , subs(std::move(other.subs)), flat_subs(std::move(other.flat_subs)), scanned(other.scanned) {}

        FileEntry(FileEntry&& other, memory_resource* mem)
            : path(std::move(other.path), mem), type(other.type), last_write(other.last_write)
            , subs(std::move(other.subs), mem), flat_subs(std::move(other.flat_subs), mem), scanned(other.scanned) {}

        FileEntry(FileEntry&& other, const allocator_type& alloc)
            : FileEntry(std::move(other), alloc.resource()) {}

        FileEntry& operator=(const FileEntry& other) {
            if (this != &other) {
                path = other.path;
                type = other.type;
                last_write = other.last_write;
                subs = other.subs;
                flat_subs = other.flat_subs;
                scanned = other.scanned;
            }
            return *this;
        }

        FileEntry& operator=(FileEntry&& other) {
            if (this != &other) {
                path = std::move(other.path);
                type = other.type;
                last_write = other.last_write;
                subs = std::move(other.subs);
                flat_subs = std::move(other.flat_subs);
                scanned = other.scanned;
            }
            return *this;
        }

        [[nodiscard]] bool invalid() const noexcept {
            return (type == Type::not_found) || path.empty();
        }

        [[nodiscard]] bool is_directory() const noexcept {
            return type == Type::directory;
        }

        [[nodiscard]] usize file_size(ErrorWrapper err = {}) const;

        void rescan() const {
            scanned = false;
            scan_subs();
        }

        void scan_subs() const;

        [[nodiscard]] usize elements_size() const {
            scan_subs();
            return subs.size();
        }

        auto begin() const { scan_subs(); return subs.cbegin(); }
        auto end() const { scan_subs(); return subs.cend(); }
        auto begin() { scan_subs(); return subs.begin(); }
        auto end() { scan_subs(); return subs.end(); }

        const FileEntry& operator[](std::string_view str) const;
        const FileEntry& operator()(std::string_view str) const;

        template<CanExtendString T> 
        usize read(T& output, usize read_count = 0, ErrorWrapper err = {}) const {
            if (read_count == 0) {
                read_count = file_size(err);
                if (read_count == std::numeric_limits<usize>::max()) return read_count;
            }

            FILE* f = std::fopen(path.c_str(), "rb");
            if (!f) {
                err.report("read: failed to open file '{}'", path);
                return std::numeric_limits<usize>::max();
            }

            usize old_size = output.size();
            output.resize(old_size + read_count);
            usize actual_read = std::fread(output.data() + old_size, sizeof(char), read_count, f);
            const bool has_err = std::ferror(f) != 0;
            std::fclose(f);
            output.resize(old_size + actual_read);
            if (has_err) {
                err.report("read: I/O error reading '{}'", path);
                return std::numeric_limits<usize>::max();
            }
            return actual_read;
        }

        [[nodiscard]] pmr::string read(
            usize read_count = 0,
            memory_resource* mem = get_default_resource(),
            ErrorWrapper err = {}
        ) const {
            pmr::string str(mem);
            read(str, read_count, err);
            return str;
        }

        template<class T>
        usize write_all(const T& input, ErrorWrapper err = {}) const {
            return alib6::io::write_all(path, input, err, path.get_allocator().resource());
        }

        template<class Target>
        void write_to_log(Target& target) const {
            std::format_to(std::back_inserter(target), "FileEntry(path=\"{}\", type={})", path, static_cast<int>(type));
        }
    };

    /**
     * @brief 读取整个文件到目标缓冲
     */
    template<CanExtendString T>
    inline usize read_all(std::string_view path, T& output, ErrorWrapper err = {}) {
        memory_resource* mem = get_default_resource();
        if constexpr (requires { output.get_allocator().resource(); }) {
            if (auto* r = output.get_allocator().resource()) mem = r;
        }
        FileEntry entry = load_entry(path, true, mem, err);
        if (entry.invalid()) return std::numeric_limits<usize>::max();
        return entry.read(output, 0, err);
    }

    /**
     * @brief 简易读取文件内容返回 PMR string
     */
    inline pmr::string read_all(
        std::string_view path,
        usize read_count = 0,
        memory_resource* mem = get_default_resource(),
        ErrorWrapper err = {}
    ) {
        FileEntry entry = load_entry(path, true, mem, err);
        if (entry.invalid()) return pmr::string(mem);
        return entry.read(read_count, mem, err);
    }

    /**
     * @brief 目录遍历结果集 (PMR)
     */
    struct TraverseData {
        pmr::string root_absolute;
        pmr::vector<FileEntry> targets_absolute;

        explicit TraverseData(memory_resource* mem = get_default_resource())
            : root_absolute(mem), targets_absolute(mem) {}

        [[nodiscard]] std::string_view try_get_relative(const FileEntry& entry) const noexcept;

        auto begin() noexcept { return targets_absolute.begin(); }
        auto end() noexcept { return targets_absolute.end(); }
        auto begin() const noexcept { return targets_absolute.cbegin(); }
        auto end() const noexcept { return targets_absolute.cend(); }

        template<class Target>
        void write_to_log(Target& target) const {
            std::format_to(
                std::back_inserter(target),
                "TraverseData(root=\"{}\", count={})",
                root_absolute, targets_absolute.size()
            );
        }
    };

    /**
     * @brief 目录遍历配置项
     */
    struct TraverseConfig {
        int depth{-1};                                                   ///< 递归深度，-1 表示无限深度
        std::vector<std::function<bool(std::string_view)>> ignore;      ///< 相对路径过滤闭包规则
        std::vector<FileEntry::Type> keep{FileEntry::Type::regular};     ///< 保留的文件类型
        bool allow[16]{false};

        void build() noexcept;
    };

    /**
     * @brief Traverse directory contents breadth-first with depth, type, and ignore filters / 遍历指定目录下的所有文件并返回结构化数据
     * @param file_path Root directory path (relative paths are resolved against current_path) / 根目录路径
     * @param cfg Traversal filter and depth configuration / 遍历配置（深度、忽略谓词、保留类型）
     * @param mem PMR memory resource for all returned entries and paths / 所有返回条目与路径的 PMR 内存资源
     * @param err Error reporting sink / 错误传递包装器
     * @return TraverseData Traversal result containing `root_absolute` and matching `FileEntry` items / 包含绝对根路径与匹配条目的遍历结果
     */
    [[nodiscard]] TraverseData traverse_files(
        std::string_view file_path,
        TraverseConfig cfg = {},
        memory_resource* mem = get_default_resource(),
        ErrorWrapper err = {}
    );

} // namespace alib6::io
