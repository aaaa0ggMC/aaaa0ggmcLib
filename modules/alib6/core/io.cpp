/**
 * @file io.cpp
 * @author aaaa0ggmc (lovelinux@yslwd.eu.org)
 * @brief Implementation of FileEntry metadata probing, lazy child scanning, and BFS directory traversal / 文件条目加载与目录树形遍历实现 (alib6.core)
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
#include <deque>

module alib6.core;
import std;

namespace pmr = std::pmr;

namespace alib6::io {

    namespace {
        [[nodiscard]] constexpr FileEntry::Type map_fs_type(std::filesystem::file_type ft) noexcept {
            using enum std::filesystem::file_type;
            switch (ft) {
                case none:      return FileEntry::Type::none;
                case not_found: return FileEntry::Type::not_found;
                case regular:   return FileEntry::Type::regular;
                case directory: return FileEntry::Type::directory;
                case symlink:   return FileEntry::Type::symlink;
                case block:     return FileEntry::Type::block;
                case character: return FileEntry::Type::character;
                case fifo:      return FileEntry::Type::fifo;
                case socket:    return FileEntry::Type::socket;
                default:        return FileEntry::Type::unknown;
            }
        }
    } // namespace

    const FileEntry& FileEntry::gen_invalid() {
        static const FileEntry invalid_node;
        return invalid_node;
    }

    usize FileEntry::file_size(ErrorWrapper err) const {
        std::error_code ec;
        auto sz = std::filesystem::file_size(path.c_str(), ec);
        if (ec) {
            err.report("file_size: failed for '{}': {}", path, ec.message());
            return std::numeric_limits<usize>::max();
        }
        return sz;
    }

    void TraverseConfig::build() noexcept {
        std::fill(std::begin(allow), std::end(allow), false);
        for (auto val : keep) {
            int idx = static_cast<int>(val) + 1;
            if (idx >= 0 && idx < 16) {
                allow[idx] = true;
            }
        }
    }

    std::string_view TraverseData::try_get_relative(const FileEntry& entry) const noexcept {
        if (entry.path.size() >= root_absolute.size() &&
            std::string_view(entry.path).starts_with(root_absolute)) {
            return std::string_view(entry.path).substr(root_absolute.size());
        }
        return entry.path;
    }

    TraverseData traverse_files(
        std::string_view file_path,
        TraverseConfig cfg,
        memory_resource* mem,
        ErrorWrapper err
    ) {
        TraverseData ret(mem);
        std::error_code ec;
        auto root = std::filesystem::path(file_path);

        if (root.is_relative()) {
            root = std::filesystem::current_path(ec) / root;
        }
        {
            const auto& native_str = root.native();
            if constexpr (std::is_same_v<std::filesystem::path::value_type, char>) {
                ret.root_absolute.assign(native_str);
            } else {
                auto s = root.string();
                ret.root_absolute.assign(s);
            }
        }

        if (ret.root_absolute.empty()) {
            err.report("traverse_files: cannot locate root directory for '{}'", file_path);
            return ret;
        }

        if (ret.root_absolute.back() != '/' && ret.root_absolute.back() != '\\') {
            ret.root_absolute.push_back(path_sep);
        }

        cfg.build();

        if (!std::filesystem::is_directory(root, ec) || ec) {
            err.report("traverse_files: '{}' is not a valid directory ({})", file_path, ec.message());
            return ret;
        }

        int current_depth = 0;
        pmr::deque<pmr::string> current_layer(mem);
        pmr::deque<pmr::string> next_layer(mem);
        current_layer.emplace_back(ret.root_absolute);

        while (!current_layer.empty() && (current_depth < cfg.depth || cfg.depth < 0)) {
            for (const auto& p : current_layer) {
                std::filesystem::directory_iterator direc(
                    std::filesystem::path(p.c_str()),
                    std::filesystem::directory_options::skip_permission_denied,
                    ec
                );
                if (ec) {
                    err.report("traverse_files: permission denied or error accessing '{}'", p);
                    continue;
                }

                for (const auto& sub : direc) {
                    FileEntry entry(mem);
                    auto sym_st = sub.symlink_status(ec);
                    entry.type = map_fs_type(sym_st.type());
                    {
                        const auto& sub_native = sub.path().native();
                        if constexpr (std::is_same_v<std::filesystem::path::value_type, char>) {
                            entry.path.assign(sub_native);
                        } else {
                            auto s = sub.path().string();
                            entry.path.assign(s);
                        }
                    }
                    entry.last_write = sub.last_write_time(ec);

                    if (entry.path.empty()) continue;

                    const bool is_dir = (entry.type == FileEntry::Type::directory);
                    if (is_dir && entry.path.back() != '/' && entry.path.back() != '\\') {
                        entry.path.push_back(path_sep);
                    }

                    std::string_view rel = ret.try_get_relative(entry);
                    bool ignored = false;
                    for (const auto& fn : cfg.ignore) {
                        if (fn && fn(rel)) {
                            ignored = true;
                            break;
                        }
                    }

                    // 仅对未被 ignore 且非符号链接的真实目录向下递归，避免符号链接环路或扫描被忽略目录
                    if (is_dir && !ignored && (cfg.depth < 0 || current_depth + 1 < cfg.depth)) {
                        next_layer.emplace_back(entry.path);
                    }

                    int type_idx = static_cast<int>(entry.type) + 1;
                    bool keep_entry = !ignored && (type_idx >= 0 && type_idx < 16 && cfg.allow[type_idx]);

                    if (keep_entry) {
                        ret.targets_absolute.emplace_back(std::move(entry));
                    }
                }
            }

            ++current_depth;
            current_layer = std::move(next_layer);
            next_layer.clear();
        }

        return ret;
    }

    FileEntry load_entry(
        std::string_view path,
        bool force_existence,
        memory_resource* mem,
        ErrorWrapper err
    ) {
        FileEntry entry(mem);
        std::error_code ec;
        auto s = std::filesystem::status(path, ec);

        entry.path = pmr::string(path, mem);
        if (ec) {
            if (force_existence) {
                err.report("load_entry: file '{}' does not exist or inaccessible ({})", path, ec.message());
            }
            entry.type = FileEntry::Type::not_found;
            return entry;
        }

        if (s.type() == std::filesystem::file_type::directory) {
            char ch = entry.path.empty() ? '\0' : entry.path.back();
            if (ch != '\\' && ch != '/') {
                entry.path.push_back(path_sep);
            }
        }

        entry.last_write = std::filesystem::last_write_time(path, ec);
        entry.type = map_fs_type(s.type());
        return entry;
    }

    void FileEntry::scan_subs() const {
        if (scanned || type != Type::directory) return;
        scanned = true;
        subs.clear();

        TraverseConfig cfg;
        cfg.depth = 1;
        cfg.keep = {
            Type::regular, Type::directory, 
            Type::symlink, Type::block,
            Type::character, Type::fifo,
            Type::socket, Type::unknown
        };

        auto* mem = subs.get_allocator().resource();
        Error local_err(mem);
        auto data = traverse_files(path, cfg, mem, local_err);
        for (auto& entry : data.targets_absolute) {
            pmr::string key(data.try_get_relative(entry), mem);
            subs.emplace(std::move(key), std::move(entry));
        }
    }

    const FileEntry& FileEntry::operator()(std::string_view str) const {
        if (scanned) return (*this)[str];
        auto* mem = flat_subs.get_allocator().resource();
        pmr::string full(path, mem);
        if (!full.empty() && full.back() != '/' && full.back() != '\\') {
            full.push_back(path_sep);
        }
        full.append(str);

        if (auto it = flat_subs.find(full); it != flat_subs.end()) {
            return it->second;
        }
        Error local_err(mem);
        FileEntry entry = load_entry(full, false, mem, local_err);
        if (entry.invalid()) return gen_invalid();
        auto v = flat_subs.emplace(entry.path, std::move(entry));
        return v.first->second;
    }

    const FileEntry& FileEntry::operator[](std::string_view data) const {
        if (data.empty() || type != Type::directory) return gen_invalid();
        if (!scanned) scan_subs();

        auto it = subs.find(data);
        if (it == subs.end()) {
            char ch = data.back();
            if (ch != '/' && ch != '\\') {
                pmr::string key(data, subs.get_allocator());
                key.push_back('/');
                it = subs.find(key);
                if (it == subs.end()) {
                    key.back() = '\\';
                    it = subs.find(key);
                    return (it == subs.end()) ? gen_invalid() : it->second;
                }
                return it->second;
            }
            return gen_invalid();
        }
        return it->second;
    }

} // namespace alib6::io
