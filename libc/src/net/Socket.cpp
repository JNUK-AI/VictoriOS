#include "../ipc/IpcClient.hpp"
#include "victorios/net/NetStack.hpp"

#include <errno.h>
#include <fcntl.h>
#include <net/if.h>
#include <netinet/in.h>
#include <poll.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <sys/un.h>
#include <unistd.h>

namespace {

/// @brief Byte-swap a 16-bit unsigned integer.
/// @param v Input 16-bit value.
/// @return Byte-swapped 16-bit value.
constexpr uint16_t bswap16(uint16_t v) noexcept
{
    return static_cast<uint16_t>((v >> 8U) | (v << 8U));
}

/// @brief Byte-swap a 32-bit unsigned integer.
/// @param v Input 32-bit value.
/// @return Byte-swapped 32-bit value.
constexpr uint32_t bswap32(uint32_t v) noexcept
{
    return ((v & 0xFF000000U) >> 24U) | ((v & 0x00FF0000U) >> 8U) | ((v & 0x0000FF00U) << 8U)
        | ((v & 0x000000FFU) << 24U);
}

/// @brief Serialise a `POSIX` `sockaddr` into `victorios::net::NetEndpointAddr`.
/// @param addr Input `sockaddr` pointer.
/// @param len Byte size of `addr`.
/// @param out Destination wire endpoint address.
/// @return True when serialisation succeeded, or false on invalid length.
bool sockaddrToWire(const struct sockaddr* addr, socklen_t len, victorios::net::NetEndpointAddr& out) noexcept
{
    out = victorios::net::NetEndpointAddr { };
    if (addr == nullptr || len < sizeof(sa_family_t))
        return false;
    out.family = addr->sa_family;
    if (addr->sa_family == AF_INET) {
        if (len < sizeof(struct sockaddr_in))
            return false;
        const auto* sin = static_cast<const struct sockaddr_in*>(static_cast<const void*>(addr));
        out.port        = bswap16(sin->sin_port);
        out.ipv4        = bswap32(sin->sin_addr.s_addr);
        return true;
    }
    if (addr->sa_family == AF_UNIX) {
        const auto* sun      = static_cast<const struct sockaddr_un*>(static_cast<const void*>(addr));
        const size_t pathMax = len - sizeof(sa_family_t);
        const size_t cap     = pathMax < 107U ? pathMax : 107U;
        size_t n             = 0U;
        while (n < cap && sun->sun_path[n] != '\0') {
            out.unixPath[n] = sun->sun_path[n];
            ++n;
        }
        out.unixPath[n] = '\0';
        out.pathLen     = static_cast<uint32_t>(n);
        return true;
    }
    return true;
}

/// @brief Deserialize a `victorios::net::NetEndpointAddr` into caller `sockaddr` buffer.
/// @param wire Source wire endpoint address.
/// @param addr Destination `sockaddr` buffer.
/// @param len Input/output byte length of `addr`.
void wireToSockaddr(const victorios::net::NetEndpointAddr& wire, struct sockaddr* addr, socklen_t* len) noexcept
{
    if (addr == nullptr || len == nullptr)
        return;
    if (wire.family == AF_UNIX) {
        struct sockaddr_un sun { };
        sun.sun_family        = AF_UNIX;
        const size_t pathCopy = wire.pathLen < 107U ? wire.pathLen : 107U;
        for (size_t i = 0U; i < pathCopy; ++i)
            sun.sun_path[i] = wire.unixPath[i];
        sun.sun_path[pathCopy] = '\0';
        const socklen_t fullLen
            = static_cast<socklen_t>(wire.pathLen > 0U ? (sizeof(sa_family_t) + pathCopy + 1U) : sizeof(sa_family_t));
        const size_t copy = *len < fullLen ? *len : fullLen;
        memcpy(addr, &sun, copy);
        *len = fullLen;
        return;
    }
    struct sockaddr_in sin { };
    sin.sin_family      = AF_INET;
    sin.sin_port        = bswap16(wire.port);
    sin.sin_addr.s_addr = bswap32(wire.ipv4);
    const size_t copy   = *len < sizeof(sin) ? *len : sizeof(sin);
    memcpy(addr, &sin, copy);
    *len = static_cast<socklen_t>(sizeof(sin));
}

/// @brief Check whether file descriptor `fd` has `O_NONBLOCK` enabled.
/// @param fd Open descriptor number.
/// @return True when `O_NONBLOCK` is set.
bool isFdNonBlock(int fd) noexcept
{
    victorios::libc::detail::IpcLockGuard lock;
    victorios::ipc::IpcMessage rep { };
    const int64_t rc = victorios::libc::detail::ipcClient().posixCall(
        victorios::ipc::PosixOp::Fcntl, static_cast<uint64_t>(fd), 3ULL, 0ULL, rep);
    return rc >= 0LL && (rc & O_NONBLOCK) != 0LL;
}

/// @brief Raise `SIGPIPE` against calling thread when socket write hits broken pipe.
void sendSigPipeToSelf() noexcept
{
    auto& transport = victorios::libc::detail::syscallTransport();
    const int64_t tid
        = transport.syscall3(static_cast<uint64_t>(victorios::abi::SyscallNumber::GetTid), 0ULL, 0ULL, 0ULL);
    (void)transport.syscall3(static_cast<uint64_t>(victorios::abi::SyscallNumber::KillTid),
        static_cast<uint64_t>(tid > 0LL ? tid : 1LL), 13ULL, 0ULL);
}

} // namespace

extern "C" {

/// @brief Allocate a socket descriptor for `domain`, `type`, and `protocol`.
/// @param domain Address family (`AF_*`).
/// @param type Socket type and optional flags (`SOCK_*`).
/// @param protocol Protocol number (`0` for default).
/// @return Non-negative socket descriptor, or `-1`.
int socket(int domain, int type, int protocol)
{
    victorios::libc::detail::IpcLockGuard lock;
    victorios::ipc::IpcMessage rep { };
    const int64_t rc = victorios::libc::detail::ipcClient().posixCall(victorios::ipc::PosixOp::Socket,
        static_cast<uint64_t>(domain), static_cast<uint64_t>(type), static_cast<uint64_t>(protocol), rep);
    if (rc < 0LL) {
        errno = victorios::libc::toErrno(rc);
        return -1;
    }
    return static_cast<int>(rc);
}

/// @brief Bind socket `sockfd` to local address `addr`.
/// @param sockfd Open socket descriptor.
/// @param addr Local endpoint address.
/// @param addrlen Byte length of `addr`.
/// @return Zero on success, or `-1`.
int bind(int sockfd, const struct sockaddr* addr, socklen_t addrlen)
{
    victorios::net::NetEndpointAddr wire { };
    if (!sockaddrToWire(addr, addrlen, wire)) {
        errno = EINVAL;
        return -1;
    }
    victorios::libc::detail::IpcLockGuard lock;
    memcpy(victorios::libc::detail::syscallTransport().sharedBuffer()->path, &wire, sizeof(wire));
    victorios::ipc::IpcMessage rep { };
    const int64_t rc = victorios::libc::detail::ipcClient().posixCall(
        victorios::ipc::PosixOp::Bind, static_cast<uint64_t>(sockfd), 0ULL, 0ULL, rep);
    if (rc < 0LL) {
        errno = victorios::libc::toErrno(rc);
        return -1;
    }
    return 0;
}

/// @brief Mark bound stream socket `sockfd` as passive listener.
/// @param sockfd Bound stream socket descriptor.
/// @param backlog Pending connection queue hint.
/// @return Zero on success, or `-1`.
int listen(int sockfd, int backlog)
{
    (void)backlog;
    victorios::libc::detail::IpcLockGuard lock;
    victorios::ipc::IpcMessage rep { };
    const int64_t rc = victorios::libc::detail::ipcClient().posixCall(
        victorios::ipc::PosixOp::Listen, static_cast<uint64_t>(sockfd), 0ULL, 0ULL, rep);
    if (rc < 0LL) {
        errno = victorios::libc::toErrno(rc);
        return -1;
    }
    return 0;
}

/// @brief Accept an incoming connection with socket flags.
/// @param sockfd Listening socket descriptor.
/// @param addr Optional peer address output buffer.
/// @param addrlen Optional input/output byte size of `addr`.
/// @param flags Accept flags (`SOCK_NONBLOCK`, `SOCK_CLOEXEC`).
/// @return Connected socket descriptor, or `-1`.
int accept4(int sockfd, struct sockaddr* addr, socklen_t* addrlen, int flags)
{
    if (addr != nullptr && addrlen == nullptr) {
        errno = EINVAL;
        return -1;
    }
    const bool nonBlock = isFdNonBlock(sockfd);
    auto& transport     = victorios::libc::detail::syscallTransport();
    for (;;) {
        int64_t rc = 0LL;
        victorios::net::NetEndpointAddr peerWire { };
        {
            victorios::libc::detail::IpcLockGuard lock;
            victorios::ipc::IpcMessage rep { };
            rc = victorios::libc::detail::ipcClient().posixCall(victorios::ipc::PosixOp::Accept,
                static_cast<uint64_t>(sockfd), static_cast<uint64_t>(flags), 0ULL, rep);
            if (rc >= 0LL)
                memcpy(&peerWire, transport.sharedBuffer()->path, sizeof(peerWire));
        }
        if (rc >= 0LL) {
            if (addr != nullptr && addrlen != nullptr)
                wireToSockaddr(peerWire, addr, addrlen);
            return static_cast<int>(rc);
        }
        if (rc == victorios::abi::kErrAgain && !nonBlock) {
            int waiter        = 0;
            const int64_t wRc = transport.syscall3(static_cast<uint64_t>(victorios::abi::SyscallNumber::FutexWait),
                __builtin_bit_cast(uint64_t, &waiter), 0ULL, 1ULL);
            if (wRc == victorios::abi::kErrIntr) {
                errno = EINTR;
                return -1;
            }
            continue;
        }
        errno = victorios::libc::toErrno(rc);
        return -1;
    }
}

/// @brief Accept an incoming connection on listening socket `sockfd`.
/// @param sockfd Listening socket descriptor.
/// @param addr Optional peer address output buffer.
/// @param addrlen Optional input/output byte size of `addr`.
/// @return Connected socket descriptor, or `-1`.
int accept(int sockfd, struct sockaddr* addr, socklen_t* addrlen)
{
    return accept4(sockfd, addr, addrlen, 0);
}

/// @brief Connect socket `sockfd` to peer `addr`.
/// @param sockfd Open socket descriptor.
/// @param addr Target peer address.
/// @param addrlen Byte length of `addr`.
/// @return Zero on success, or `-1`.
int connect(int sockfd, const struct sockaddr* addr, socklen_t addrlen)
{
    victorios::net::NetEndpointAddr wire { };
    if (!sockaddrToWire(addr, addrlen, wire)) {
        errno = EINVAL;
        return -1;
    }
    int64_t rc = 0LL;
    {
        victorios::libc::detail::IpcLockGuard lock;
        memcpy(victorios::libc::detail::syscallTransport().sharedBuffer()->path, &wire, sizeof(wire));
        victorios::ipc::IpcMessage rep { };
        rc = victorios::libc::detail::ipcClient().posixCall(
            victorios::ipc::PosixOp::Connect, static_cast<uint64_t>(sockfd), 0ULL, 0ULL, rep);
    }
    if (rc == 0LL)
        return 0;
    if (rc != victorios::abi::kErrInProgress) {
        errno = victorios::libc::toErrno(rc);
        return -1;
    }
    if (isFdNonBlock(sockfd)) {
        errno = EINPROGRESS;
        return -1;
    }
    for (;;) {
        struct pollfd pfd { sockfd, POLLOUT | POLLERR, 0 };
        if (poll(&pfd, 1U, 20) < 0)
            return -1;
        if ((pfd.revents & (POLLOUT | POLLERR | POLLHUP)) != 0) {
            int soErr     = 0;
            socklen_t len = sizeof(soErr);
            if (getsockopt(sockfd, SOL_SOCKET, SO_ERROR, &soErr, &len) != 0)
                return -1;
            if (soErr != 0) {
                errno = soErr;
                return -1;
            }
            return 0;
        }
    }
}

/// @brief Yield briefly or block for one tick while waiting for socket readiness.
/// @param yieldSpins Spin counter updated across retries.
/// @return True to retry, or false when interrupted (`errno = EINTR`).
static bool waitSocketBackoff(uint32_t& yieldSpins) noexcept
{
    auto& transport = victorios::libc::detail::syscallTransport();
    if (yieldSpins < 16U) {
        ++yieldSpins;
        (void)transport.syscall3(static_cast<uint64_t>(victorios::abi::SyscallNumber::Yield), 0ULL, 0ULL, 0ULL);
        return true;
    }
    int waiter        = 0;
    const int64_t wRc = transport.syscall3(static_cast<uint64_t>(victorios::abi::SyscallNumber::FutexWait),
        __builtin_bit_cast(uint64_t, &waiter), 0ULL, 1ULL);
    if (wRc == victorios::abi::kErrIntr) {
        errno = EINTR;
        return false;
    }
    return true;
}

/// @brief Execute one `SockSend` IPC call under `IpcLockGuard`.
/// @param sockfd Open socket descriptor.
/// @param src Source payload pointer.
/// @param chunk Byte length for this chunk.
/// @param dstWire Optional destination endpoint wire address, or `nullptr`.
/// @param fdNonBlock Input/output non-blocking flag.
/// @return Bytes sent, or negative kernel errno.
static int64_t sockSendOnce(int sockfd, const uint8_t* src, size_t chunk,
    const victorios::net::NetEndpointAddr* dstWire, bool& fdNonBlock) noexcept
{
    victorios::libc::detail::IpcLockGuard lock;
    auto* shared = victorios::libc::detail::syscallTransport().sharedBuffer();
    if (dstWire != nullptr)
        memcpy(shared->path, dstWire, sizeof(*dstWire));
    if (chunk > 0U)
        __builtin_memcpy(shared->data, src, chunk);
    victorios::ipc::IpcMessage rep { };
    const int64_t rc = victorios::libc::detail::ipcClient().posixCall(victorios::ipc::PosixOp::SockSend,
        static_cast<uint64_t>(sockfd), static_cast<uint64_t>(chunk), dstWire != nullptr ? 1ULL : 0ULL, rep);
    fdNonBlock       = fdNonBlock || (rep.regs[1] != 0ULL);
    return rc;
}

/// @brief Receive metadata returned alongside a `SockRecv` IPC reply.
struct SockRecvMeta {
    /// @brief True when the socket is non-blocking.
    bool fdNonBlock { false };
    /// @brief Configured `SO_RCVTIMEO` timeout in milliseconds.
    uint64_t rcvTimeoutMs { 0ULL };
    /// @brief Sender wire endpoint address.
    victorios::net::NetEndpointAddr srcWire { };
};

/// @brief Execute one `SockRecv` IPC call under `IpcLockGuard`.
/// @param sockfd Open socket descriptor.
/// @param buf Destination buffer.
/// @param chunk Maximum byte length to read.
/// @param peekFlag Non-zero for `MSG_PEEK`.
/// @param meta Output metadata populated from the reply.
/// @return Bytes received, or negative kernel errno.
static int64_t sockRecvOnce(int sockfd, void* buf, size_t chunk, uint64_t peekFlag, SockRecvMeta& meta) noexcept
{
    victorios::libc::detail::IpcLockGuard lock;
    auto* shared = victorios::libc::detail::syscallTransport().sharedBuffer();
    victorios::ipc::IpcMessage rep { };
    const int64_t rc = victorios::libc::detail::ipcClient().posixCall(
        victorios::ipc::PosixOp::SockRecv, static_cast<uint64_t>(sockfd), static_cast<uint64_t>(chunk), peekFlag, rep);
    meta.fdNonBlock   = meta.fdNonBlock || (rep.regs[1] != 0ULL);
    meta.rcvTimeoutMs = rep.regs[2];
    if (rc < 0LL)
        return rc;
    const size_t n = static_cast<size_t>(rc) < chunk ? static_cast<size_t>(rc) : chunk;
    if (n > 0U)
        __builtin_memcpy(buf, shared->data, n);
    memcpy(&meta.srcWire, shared->path, sizeof(meta.srcWire));
    return static_cast<int64_t>(n);
}

/// @brief Check whether a socket receive timeout has expired.
/// @param rcvTimeoutMs Timeout duration in milliseconds from the server.
/// @param timeoutInit True after capturing the start tick.
/// @param startTicks Initial tick counter value.
/// @param rcvTimeoutTicks Computed timeout in ticks.
/// @return True when the timeout has elapsed.
static bool checkSockRecvTimeout(
    uint64_t rcvTimeoutMs, bool& timeoutInit, uint64_t& startTicks, uint64_t& rcvTimeoutTicks) noexcept
{
    auto& transport = victorios::libc::detail::syscallTransport();
    if (!timeoutInit) {
        timeoutInit = true;
        if (rcvTimeoutMs > 0ULL) {
            rcvTimeoutTicks = (rcvTimeoutMs + 9ULL) / 10ULL;
            const int64_t sRaw
                = transport.syscall3(static_cast<uint64_t>(victorios::abi::SyscallNumber::GetTicks), 0ULL, 0ULL, 0ULL);
            startTicks = sRaw > 0LL ? static_cast<uint64_t>(sRaw) : 0ULL;
        }
    }
    if (rcvTimeoutTicks == 0ULL)
        return false;
    const int64_t nRaw
        = transport.syscall3(static_cast<uint64_t>(victorios::abi::SyscallNumber::GetTicks), 0ULL, 0ULL, 0ULL);
    const uint64_t nowTicks = nRaw > 0LL ? static_cast<uint64_t>(nRaw) : 0ULL;
    return nowTicks >= startTicks + rcvTimeoutTicks;
}

/// @brief Check whether a socket option identifier is a `struct timeval` timeout option.
/// @param level Socket option level.
/// @param optname Socket option identifier.
/// @return True when the option uses `struct timeval`.
static bool isTimeoSockOpt(int level, int optname) noexcept
{
    if (level != SOL_SOCKET)
        return false;
    return optname == SO_RCVTIMEO || optname == SO_RCVTIMEO_OLD || optname == SO_SNDTIMEO || optname == SO_SNDTIMEO_OLD;
}
/// @brief Handle a failed `SockSend` IPC result, raising `SIGPIPE` when needed.
/// @param rc Negative kernel errno from `SockSend`.
/// @param flags Caller `MSG_*` flags.
/// @return Always `-1`.
static ssize_t finishSockSendError(int64_t rc, int flags) noexcept
{
    if (rc == victorios::abi::kErrPipe && (flags & MSG_NOSIGNAL) == 0)
        sendSigPipeToSelf();
    errno = victorios::libc::toErrno(rc);
    return -1L;
}

/// @brief Transmit bytes on socket `sockfd` to optional `dstWire`.
/// @param sockfd Open socket descriptor.
/// @param src Source payload bytes.
/// @param len Byte length to send.
/// @param flags Send flags (`MSG_*`).
/// @param dstWire Optional destination endpoint wire address, or `nullptr`.
/// @return Bytes sent, or `-1`.
static ssize_t sendtoLoop(
    int sockfd, const uint8_t* src, size_t len, int flags, const victorios::net::NetEndpointAddr* dstWire) noexcept
{
    const bool callerNonBlock = (flags & MSG_DONTWAIT) != 0;
    uint32_t yieldSpins       = 0U;
    size_t total              = 0U;
    for (;;) {
        const size_t rem   = len - total;
        const size_t chunk = rem < victorios::ipc::kIpcDataMax ? rem : victorios::ipc::kIpcDataMax;
        bool fdNonBlock    = callerNonBlock;
        const int64_t rc   = sockSendOnce(sockfd, src + total, chunk, dstWire, fdNonBlock);
        if (rc >= 0LL) {
            total += static_cast<size_t>(rc);
            if (total >= len || static_cast<size_t>(rc) < chunk || dstWire != nullptr || len == 0U)
                return static_cast<ssize_t>(total);
            continue;
        }
        if (total > 0U)
            return static_cast<ssize_t>(total);
        if (rc == victorios::abi::kErrAgain && !fdNonBlock) {
            if (!waitSocketBackoff(yieldSpins))
                return -1L;
            continue;
        }
        return finishSockSendError(rc, flags);
    }
}
// clean-allow: CC-002
/// @brief Transmit bytes on socket `sockfd` to optional `dest_addr`.
/// @param sockfd Open socket descriptor.
/// @param buf Source payload buffer.
/// @param len Byte length to send.
/// @param flags Send flags (`MSG_*`).
/// @param dest_addr Optional destination address.
/// @param addrlen Byte length of `dest_addr`.
/// @return Bytes sent, or `-1`.
ssize_t sendto(int sockfd, const void* buf, size_t len, int flags, const struct sockaddr* dest_addr, socklen_t addrlen)
{
    if (buf == nullptr && len > 0U) {
        errno = EINVAL;
        return -1L;
    }
    victorios::net::NetEndpointAddr dstWire { };
    const bool hasAddr = (dest_addr != nullptr && addrlen > 0U);
    if (hasAddr && !sockaddrToWire(dest_addr, addrlen, dstWire)) {
        errno = EINVAL;
        return -1L;
    }
    return sendtoLoop(sockfd, static_cast<const uint8_t*>(buf), len, flags, hasAddr ? &dstWire : nullptr);
}

/// @brief Transmit bytes on connected socket `sockfd`.
/// @param sockfd Open socket descriptor.
/// @param buf Source payload buffer.
/// @param len Byte length to send.
/// @param flags Send flags (`MSG_*`).
/// @return Bytes sent, or `-1`.
ssize_t send(int sockfd, const void* buf, size_t len, int flags)
{
    return sendto(sockfd, buf, len, flags, nullptr, 0U);
}

/// @brief Retry loop for `recvfrom` with optional timeout and peer output.
/// @param sockfd Open socket descriptor.
/// @param buf Destination buffer.
/// @param chunk Maximum byte capacity.
/// @param flags Receive flags (`MSG_*`).
/// @param outWire Output sender wire address.
/// @return Bytes received, `0` on `EOF`, or `-1`.
static ssize_t recvfromLoop(
    int sockfd, void* buf, size_t chunk, int flags, victorios::net::NetEndpointAddr& outWire) noexcept
{
    const bool callerNonBlock = (flags & MSG_DONTWAIT) != 0;
    const uint64_t peekFlag   = (flags & MSG_PEEK) != 0 ? 1ULL : 0ULL;
    uint64_t rcvTimeoutTicks  = 0ULL;
    uint64_t startTicks       = 0ULL;
    bool timeoutInit          = false;
    uint32_t yieldSpins       = 0U;
    for (;;) {
        SockRecvMeta meta { };
        meta.fdNonBlock  = callerNonBlock;
        const int64_t rc = sockRecvOnce(sockfd, buf, chunk, peekFlag, meta);
        if (rc >= 0LL) {
            outWire = meta.srcWire;
            return static_cast<ssize_t>(rc);
        }
        if (rc == victorios::abi::kErrAgain && !meta.fdNonBlock) {
            if (checkSockRecvTimeout(meta.rcvTimeoutMs, timeoutInit, startTicks, rcvTimeoutTicks)) {
                errno = EAGAIN;
                return -1L;
            }
            if (!waitSocketBackoff(yieldSpins))
                return -1L;
            continue;
        }
        errno = victorios::libc::toErrno(rc);
        return -1L;
    }
}
// clean-allow: CC-002
/// @brief Receive bytes from socket `sockfd` with optional sender address.
/// @param sockfd Open socket descriptor.
/// @param buf Destination buffer.
/// @param len Maximum byte capacity of `buf`.
/// @param flags Receive flags (`MSG_*`).
/// @param src_addr Optional sender address output buffer.
/// @param addrlen Optional input/output byte size of `src_addr`.
/// @return Bytes received, `0` on `EOF`, or `-1`.
ssize_t recvfrom(int sockfd, void* buf, size_t len, int flags, struct sockaddr* src_addr, socklen_t* addrlen)
{
    if (buf == nullptr && len > 0U) {
        errno = EINVAL;
        return -1L;
    }
    const size_t chunk = len < victorios::ipc::kIpcDataMax ? len : victorios::ipc::kIpcDataMax;
    victorios::net::NetEndpointAddr srcWire { };
    const ssize_t rc = recvfromLoop(sockfd, buf, chunk, flags, srcWire);
    if (rc >= 0L && src_addr != nullptr && addrlen != nullptr && srcWire.family != 0U)
        wireToSockaddr(srcWire, src_addr, addrlen);
    return rc;
}

/// @brief Receive bytes from connected socket `sockfd`.
/// @param sockfd Open socket descriptor.
/// @param buf Destination buffer.
/// @param len Maximum byte capacity of `buf`.
/// @param flags Receive flags (`MSG_*`).
/// @return Bytes received, `0` on `EOF`, or `-1`.
ssize_t recv(int sockfd, void* buf, size_t len, int flags)
{
    return recvfrom(sockfd, buf, len, flags, nullptr, nullptr);
}

/// @brief Transmit scatter-gather message `msg` on socket `sockfd`.
/// @param sockfd Open socket descriptor.
/// @param msg Message header.
/// @param flags Send flags (`MSG_*`).
/// @return Bytes sent, or `-1`.
ssize_t sendmsg(int sockfd, const struct msghdr* msg, int flags)
{
    if (msg == nullptr) {
        errno = EINVAL;
        return -1L;
    }
    ssize_t total = 0;
    for (int i = 0; i < msg->msg_iovlen; ++i) {
        if (msg->msg_iov[i].iov_len == 0U)
            continue;
        const ssize_t chunk = sendto(sockfd, msg->msg_iov[i].iov_base, msg->msg_iov[i].iov_len, flags,
            static_cast<const struct sockaddr*>(msg->msg_name), msg->msg_namelen);
        if (chunk < 0)
            return total > 0 ? total : -1L;
        total += chunk;
    }
    return total;
}

/// @brief Receive scatter-gather message `msg` from socket `sockfd`.
/// @param sockfd Open socket descriptor.
/// @param msg Message header.
/// @param flags Receive flags (`MSG_*`).
/// @return Bytes received, `0` on `EOF`, or `-1`.
ssize_t recvmsg(int sockfd, struct msghdr* msg, int flags)
{
    if (msg == nullptr) {
        errno = EINVAL;
        return -1L;
    }
    msg->msg_flags = 0;
    ssize_t total  = 0;
    for (int i = 0; i < msg->msg_iovlen; ++i) {
        if (msg->msg_iov[i].iov_len == 0U)
            continue;
        const ssize_t chunk = recvfrom(sockfd, msg->msg_iov[i].iov_base, msg->msg_iov[i].iov_len, flags,
            static_cast<struct sockaddr*>(msg->msg_name), &msg->msg_namelen);
        if (chunk < 0)
            return total > 0 ? total : -1L;
        total += chunk;
        if (static_cast<size_t>(chunk) < msg->msg_iov[i].iov_len)
            break;
    }
    return total;
}

/// @brief Shut down receive, transmit, or both halves of `sockfd`.
/// @param sockfd Open socket descriptor.
/// @param how Shutdown mode (`SHUT_RD`, `SHUT_WR`, `SHUT_RDWR`).
/// @return Zero on success, or `-1`.
int shutdown(int sockfd, int how)
{
    victorios::libc::detail::IpcLockGuard lock;
    victorios::ipc::IpcMessage rep { };
    const int64_t rc = victorios::libc::detail::ipcClient().posixCall(
        victorios::ipc::PosixOp::SockShutdown, static_cast<uint64_t>(sockfd), static_cast<uint64_t>(how), 0ULL, rep);
    if (rc < 0LL) {
        errno = victorios::libc::toErrno(rc);
        return -1;
    }
    return 0;
}

/// @brief Query local bound address of socket `sockfd`.
/// @param sockfd Open socket descriptor.
/// @param addr Destination address buffer.
/// @param addrlen Input/output byte size of `addr`.
/// @return Zero on success, or `-1`.
int getsockname(int sockfd, struct sockaddr* addr, socklen_t* addrlen)
{
    if (addr == nullptr || addrlen == nullptr) {
        errno = EINVAL;
        return -1;
    }
    victorios::libc::detail::IpcLockGuard lock;
    victorios::ipc::IpcMessage rep { };
    const int64_t rc = victorios::libc::detail::ipcClient().posixCall(
        victorios::ipc::PosixOp::SockName, static_cast<uint64_t>(sockfd), 0ULL, 0ULL, rep);
    if (rc < 0LL) {
        errno = victorios::libc::toErrno(rc);
        return -1;
    }
    victorios::net::NetEndpointAddr wire { };
    memcpy(&wire, victorios::libc::detail::syscallTransport().sharedBuffer()->path, sizeof(wire));
    wireToSockaddr(wire, addr, addrlen);
    return 0;
}

/// @brief Query connected peer address of socket `sockfd`.
/// @param sockfd Open connected socket descriptor.
/// @param addr Destination address buffer.
/// @param addrlen Input/output byte size of `addr`.
/// @return Zero on success, or `-1`.
int getpeername(int sockfd, struct sockaddr* addr, socklen_t* addrlen)
{
    if (addr == nullptr || addrlen == nullptr) {
        errno = EINVAL;
        return -1;
    }
    victorios::libc::detail::IpcLockGuard lock;
    victorios::ipc::IpcMessage rep { };
    const int64_t rc = victorios::libc::detail::ipcClient().posixCall(
        victorios::ipc::PosixOp::PeerName, static_cast<uint64_t>(sockfd), 0ULL, 0ULL, rep);
    if (rc < 0LL) {
        errno = victorios::libc::toErrno(rc);
        return -1;
    }
    victorios::net::NetEndpointAddr wire { };
    memcpy(&wire, victorios::libc::detail::syscallTransport().sharedBuffer()->path, sizeof(wire));
    wireToSockaddr(wire, addr, addrlen);
    return 0;
}

/// @brief Query socket option `optname` at `level` on `sockfd`.
/// @param sockfd Open socket descriptor.
/// @param level Option level (`SOL_SOCKET`).
/// @param optname Option identifier (`SO_*`).
/// @param optval Destination value buffer.
/// @param optlen Input/output byte size of `optval`.
/// @return Zero on success, or `-1`.
int getsockopt(int sockfd, int level, int optname, void* optval, socklen_t* optlen)
{
    if (optval == nullptr || optlen == nullptr) {
        errno = EINVAL;
        return -1;
    }
    const bool isTimeo = isTimeoSockOpt(level, optname);
    if ((isTimeo && *optlen < sizeof(struct timeval)) || (!isTimeo && *optlen < sizeof(int))) {
        errno = EINVAL;
        return -1;
    }
    victorios::libc::detail::IpcLockGuard lock;
    victorios::ipc::IpcMessage rep { };
    const int64_t rc = victorios::libc::detail::ipcClient().posixCall(victorios::ipc::PosixOp::GetSockOpt,
        static_cast<uint64_t>(sockfd), static_cast<uint64_t>(static_cast<int64_t>(level)),
        static_cast<uint64_t>(static_cast<int64_t>(optname)), rep);
    if (rc < 0LL) {
        errno = victorios::libc::toErrno(rc);
        return -1;
    }
    const int val = static_cast<int>(static_cast<int64_t>(rep.regs[1]));
    if (isTimeo) {
        struct timeval tv { };
        tv.tv_sec  = static_cast<time_t>(val / 1000);
        tv.tv_usec = static_cast<suseconds_t>((val % 1000) * 1000);
        memcpy(optval, &tv, sizeof(tv));
        *optlen = sizeof(tv);
    } else {
        *static_cast<int*>(optval) = val;
        *optlen                    = sizeof(int);
    }
    return 0;
}

/// @brief Update socket option `optname` at `level` on `sockfd`.
/// @param sockfd Open socket descriptor.
/// @param level Option level (`SOL_SOCKET`).
/// @param optname Option identifier (`SO_*`).
/// @param optval Source option value buffer.
/// @param optlen Byte size of `optval`.
/// @return Zero on success, or `-1`.
int setsockopt(int sockfd, int level, int optname, const void* optval, socklen_t optlen)
{
    if (optval == nullptr) {
        errno = EINVAL;
        return -1;
    }
    const bool isTimeo = isTimeoSockOpt(level, optname);
    int val            = 0;
    if (isTimeo) {
        if (optlen < sizeof(struct timeval)) {
            errno = EINVAL;
            return -1;
        }
        struct timeval tv { };
        memcpy(&tv, optval, sizeof(tv));
        if (tv.tv_sec < 0 || tv.tv_usec < 0) {
            errno = EINVAL;
            return -1;
        }
        const int64_t ms = static_cast<int64_t>(tv.tv_sec) * 1000LL + static_cast<int64_t>(tv.tv_usec) / 1000LL;
        val              = ms > 0x7FFFFFFFLL ? 0x7FFFFFFF : static_cast<int>(ms);
    } else {
        if (optlen < sizeof(int)) {
            errno = EINVAL;
            return -1;
        }
        val = *static_cast<const int*>(optval);
    }
    victorios::libc::detail::IpcLockGuard lock;
    memcpy(victorios::libc::detail::syscallTransport().sharedBuffer()->data, &val, sizeof(val));
    victorios::ipc::IpcMessage rep { };
    const int64_t rc = victorios::libc::detail::ipcClient().posixCall(victorios::ipc::PosixOp::SetSockOpt,
        static_cast<uint64_t>(sockfd), static_cast<uint64_t>(static_cast<int64_t>(level)),
        static_cast<uint64_t>(static_cast<int64_t>(optname)), rep);
    if (rc < 0LL) {
        errno = victorios::libc::toErrno(rc);
        return -1;
    }
    return 0;
}

/// @brief Create a connected bidirectional local socket pair.
/// @param domain Address family (`AF_UNIX`).
/// @param type Socket type and optional flags (`SOCK_*`).
/// @param protocol Protocol number (`0`).
/// @param sv Output array receiving `[fd0, fd1]`.
/// @return Zero on success, or `-1`.
int socketpair(int domain, int type, int protocol, int sv[2])
{
    (void)protocol;
    if (sv == nullptr) {
        errno = EINVAL;
        return -1;
    }
    victorios::libc::detail::IpcLockGuard lock;
    victorios::ipc::IpcMessage rep { };
    const int64_t rc = victorios::libc::detail::ipcClient().posixCall(
        victorios::ipc::PosixOp::SocketPair, static_cast<uint64_t>(domain), static_cast<uint64_t>(type), 0ULL, rep);
    if (rc < 0LL) {
        errno = victorios::libc::toErrno(rc);
        return -1;
    }
    sv[0] = static_cast<int>(rep.regs[1]);
    sv[1] = static_cast<int>(rep.regs[2]);
    return 0;
}

/// @brief Map network interface name `ifname` to its one-based index.
/// @param ifname Null-terminated interface name.
/// @return One-based index, or `0` when not found.
unsigned int if_nametoindex(const char* ifname)
{
    if (ifname == nullptr)
        return 0U;
    if (strcmp(ifname, "lo") == 0)
        return 1U;
    if (strcmp(ifname, "eth0") == 0)
        return 2U;
    return 0U;
}

/// @brief Map interface index `ifindex` to its name inside `ifname`.
/// @param ifindex One-based interface index.
/// @param ifname Destination buffer of at least `IFNAMSIZ` bytes.
/// @return `ifname` on success, or `NULL` on error.
char* if_indextoname(unsigned int ifindex, char* ifname)
{
    if (ifname == nullptr) {
        errno = EINVAL;
        return nullptr;
    }
    if (ifindex == 1U) {
        memcpy(ifname, "lo", 3U);
        return ifname;
    }
    if (ifindex == 2U) {
        memcpy(ifname, "eth0", 5U);
        return ifname;
    }
    errno = ENXIO;
    return nullptr;
}

/// @brief Allocate and return array of available network interfaces.
/// @return Null-terminated `if_nameindex` array, or `NULL` on error.
struct if_nameindex* if_nameindex(void)
{
    // misra-cpp23-exempt: MISRA-M23-004 (std-byteswap-unreachable) - POSIX C library implementation
    auto* arr = static_cast<struct if_nameindex*>(calloc(3U, sizeof(struct if_nameindex)));
    if (arr == nullptr) {
        errno = ENOMEM;
        return nullptr;
    }
    arr[0].if_index = 1U;
    arr[0].if_name  = strdup("lo");
    arr[1].if_index = 2U;
    arr[1].if_name  = strdup("eth0");
    arr[2].if_index = 0U;
    arr[2].if_name  = nullptr;
    return arr;
}

/// @brief Free an array previously returned by `if_nameindex`.
/// @param ptr Array pointer, or `NULL`.
void if_freenameindex(struct if_nameindex* ptr)
{
    if (ptr == nullptr)
        return;
    for (size_t i = 0U; ptr[i].if_index != 0U || ptr[i].if_name != nullptr; ++i) {
        // misra-cpp23-exempt: MISRA-M23-004 (std-byteswap-unreachable) - POSIX C library implementation
        free(ptr[i].if_name);
    }
    // misra-cpp23-exempt: MISRA-M23-004 (std-byteswap-unreachable) - POSIX C library implementation
    free(ptr);
}

} // extern "C"
