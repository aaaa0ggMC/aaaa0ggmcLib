/**
 * @file memory.cppm
 * @author aaaa0ggmc (lovelinux@yslwd.eu.org)
 * @brief Polymorphic memory resource (PMR) aliases and default allocator entry / 多态内存资源 (PMR) 管理与默认分配器入口
 * @version 6.0
 * @date 2026-08-26
 * 
 * @copyright Copyright (c) 2026
 * 
 */
module;
#include <alib6/config.h>

export module alib6.core:memory;
import std;

export namespace alib6{
    /// @brief Alias for std::pmr::memory_resource used across all allocating alib6 APIs / alib6 全库统一的多态内存资源基类别名
    using memory_resource = std::pmr::memory_resource;

    /**
     * @brief Get the process-wide default PMR memory resource / 获取默认 PMR 内存资源指针
     * @return memory_resource* Non-null default memory resource / 默认内存资源指针
     */
    [[nodiscard]] inline memory_resource* get_default_resource() noexcept {
        return std::pmr::get_default_resource();
    }

}
