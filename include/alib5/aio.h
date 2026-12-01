/**
 * @file aio.h
 * @brief Lightweight IO and virtual filesystem support. / 提供简单的 io/vfs 支持
 * @author aaaa0ggmc
 * @date 2026/12/01
 * @version 5.0
 * @copyright Copyright(c) 2026
 */
#ifndef ALIB5_AIO
#define ALIB5_AIO
#include <alib5/autil.h>

namespace alib5::aio{
    /**
     * @brief Owning IO context that holds the global VFS / runtime state. / 持有全局 VFS 与运行时状态的 IO 上下文。
     *
     * @note Thread safety: switching the global context via set_global() during active multi-threaded IO is not safe; configure before spawning workers. / 线程安全：不建议在初始化后多线程运行期切换全局上下文，应在工作线程启动前完成配置。
     * @par Original Comment:
     * 返回旧版本的context,不建议在初始化后运行中切换
     */
    struct ALIB5_API Context{
        /// @brief Construct an isolated IO context. / 构造独立的 IO 上下文。
        Context();
        /// @brief Destroy the IO context and release its internal VFS state. / 销毁 IO 上下文并释放内部 VFS 状态。
        ~Context();
        /// @brief Access the active global IO context. / 获取当前全局激活的 IO 上下文引用。
        /// @return Reference to the active global Context. / 当前全局 Context 的引用。
        static Context& global();
        /**
         * @brief Replaces the active global context and returns the previous one. / 替换当前全局上下文并返回旧上下文引用。
         * @param ctx New Context instance whose lifetime must outlive its active global registration. / 新的 Context 实例，调用方需保证其生命周期长于全局注册期。
         * @return Reference to the previously-installed global Context. / 返回先前安装的全局上下文引用。
         * @note Not recommended to switch at runtime after initialization. / 不建议在初始化后运行中切换。
         */
        static Context& set_global(Context &);
    private:
        struct Impl;
        std::unique_ptr<Impl> impl;
    };

    /**
     * @brief File type tag mirroring io::FileEntry::Type values from autil.h. / 文件类型枚举，与 autil.h 中的 io::FileEntry::Type 一一对应。
     *
     * @par Original Comment:
     * 其实和autil io::FileEntry::Type是一样的
     */
    enum class FileType : int32_t{
        None = 0,       ///< Uninitialized or unspecified type. / 未初始化或未指定类型。
        NotFound = -1,  ///< Target path does not exist. / 路径不存在。
        Regular = 1,    ///< Regular file. / 普通文件。
        Directory = 2,  ///< Directory. / 目录。
        Symlink = 3,    ///< Symbolic link. / 符号链接。
        Block = 4,      ///< Block device. / 块设备。
        Character = 5,  ///< Character device. / 字符设备。
        Fifo = 6,       ///< Named pipe (FIFO). / 命名管道。
        Socket = 7,     ///< UNIX domain socket. / 套接字文件。
        Unknown = 8     ///< Existing entry of unknown kind. / 未知类型的已存在条目。
    };

    /**
     * @brief Lightweight file metadata snapshot returned by value. / 按值返回的轻量级文件元数据快照。
     *
     * @par Original Comment:
     * 我觉得这个结构还算轻量,因此数据返回就是单纯的copy啥的
     */
    struct ALIB5_API File{
        /// @brief Resolved file type tag. / 解析得到的文件类型标记。
        FileType type;
    };

}

#endif
