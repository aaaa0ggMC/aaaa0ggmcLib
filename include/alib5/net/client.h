/**
 * @file client.h
 * @author aaaa0ggmc (lovelinux@yslwd.eu.org)
 * @brief Network client base interface and TCP/UDP client stubs. / 客户端基类及 TCP/UDP 客户端占位定义。
 * @version 5.0
 * @date 2026-06-20
 * 
 * @copyright Copyright (c) 2026
 * 
 */
#ifndef ALIB5_ANET_CLIENT_H
#define ALIB5_ANET_CLIENT_H
#include <alib5/autil.h>

namespace alib5::web{
    
    /**
     * @brief Abstract base interface for network clients. / 网络客户端抽象基类。
     * @note Thread safety and connection lifetime are defined by concrete subclasses. / 线程安全与连接生命周期由具体子类定义。
     */
    class ALIB5_API Client{
    public:
        /// @brief Virtual destructor for safe polymorphic cleanup. / 虚析构函数，用于多态安全析构。
        virtual ~Client() = default;
        /// @brief Send queued or buffered data to the remote endpoint. / 向远端发送数据。
        virtual void send(){}
        /// @brief Receive data from the remote endpoint. / 从远端接收数据。
        virtual void receive(){}
    };

    /**
     * @brief TCP network client placeholder deriving from Client. / 继承自 Client 的 TCP 客户端占位类。
     * @note Currently a stub awaiting full transport implementation. / 当前为占位声明，尚待实现具体传输逻辑。
     */
    class ALIB5_API TCPClient : public Client{


    };

    /**
     * @brief UDP network client placeholder deriving from Client. / 继承自 Client 的 UDP 客户端占位类。
     * @note Currently a stub awaiting full transport implementation. / 当前为占位声明，尚待实现具体传输逻辑。
     */
    class ALIB5_API UDPClient : public Client{

    };
}


#endif