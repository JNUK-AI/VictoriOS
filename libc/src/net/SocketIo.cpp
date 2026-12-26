#include "../ipc/IpcClient.hpp"
#include "victorios/net/NetStack.hpp"
#include "victorios/net/ScmRightsOps.hpp"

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

#pragma GCC visibility push(hidden)
/// @brief Internal socket address marshalling helpers.
namespace victorios::libc::net_internal {

/// @brief Convert a socket address structure into wire format. @param addr Input. @param len Input. @param out Input.
/// @return Result.
bool sockaddrToWire(const struct sockaddr* addr, socklen_t len, victorios::net::NetEndpointAddr& out) noexcept;

/// @brief Convert a wire endpoint address into a caller socket address buffer. @param wire Input. @param addr Input.
/// @param len Input.
void wireToSockaddr(const victorios::net::NetEndpointAddr& wire, struct sockaddr* addr, socklen_t* len) noexcept;

/// @brief Check whether a file descriptor has non-blocking mode enabled. @param fd Input. @return Result.
bool isFdNonBlock(int fd) noexcept;

/// @brief Send a broken-pipe signal to the calling thread.
void sendSigPipeToSelf() noexcept;

} // namespace victorios::libc::net_internal
#pragma GCC visibility pop

extern "C" {

/// @brief Yield briefly while waiting for socket readiness.
/// @satisfies VICTORIOS-SRV-NET-001-13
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
/// @satisfies VICTORIOS-SRV-NET-001-13
static int64_t sockSendOnce(int sockfd, const uint8_t* src, size_t chunk,
    const victorios::net::NetEndpointAddr* dstWire, bool& fdNonBlock) noexcept
{
    victorios::libc::detail::IpcLockGuard lock;
    auto* shared = victorios::libc::detail::syscallTransport().sharedBuffer();
    if (dstWire != nullptr)
        memcpy(shared->path, dstWire, sizeof(*dstWire));
    if (chunk > 0U)
        __builtin_memcpy(shared->data, src, chunk);
    victorios::ipc::IpcMessage rep {};
    const int64_t rc = victorios::libc::detail::ipcClient().posixCall(victorios::ipc::PosixOp::SockSend,
        static_cast<uint64_t>(sockfd), static_cast<uint64_t>(chunk), dstWire != nullptr ? 1ULL : 0ULL, rep);
    fdNonBlock       = fdNonBlock || (rep.regs[1] != 0ULL);
    return rc;
}

/// @brief Receive metadata returned alongside a `SockRecv` IPC reply.
/// @satisfies VICTORIOS-SRV-NET-001-13
struct SockRecvMeta {
    /// @brief True when the socket is non-blocking.
    bool fdNonBlock { false };
    /// @brief Configured `SO_RCVTIMEO` timeout in milliseconds.
    uint64_t rcvTimeoutMs { 0ULL };
    /// @brief Sender wire endpoint address.
    victorios::net::NetEndpointAddr srcWire {};
};

/// @brief Execute one `SockRecv` IPC call under `IpcLockGuard`.
/// @satisfies VICTORIOS-SRV-NET-001-13
static int64_t sockRecvOnce(int sockfd, void* buf, size_t chunk, uint64_t peekFlag, SockRecvMeta& meta) noexcept
{
    victorios::libc::detail::IpcLockGuard lock;
    auto* shared = victorios::libc::detail::syscallTransport().sharedBuffer();
    victorios::ipc::IpcMessage rep {};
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
/// @satisfies VICTORIOS-SRV-NET-001-13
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

/// @brief Map a failed socket send status into errno and signal handling.
/// @satisfies VICTORIOS-SRV-NET-001-24
static ssize_t finishSockSendError(int64_t rc, int flags) noexcept
{
    if (rc == victorios::abi::kErrPipe && (flags & MSG_NOSIGNAL) == 0)
        victorios::libc::net_internal::sendSigPipeToSelf();
    errno = victorios::libc::toErrno(rc);
    return -1L;
}

/// @brief Transmit bytes on socket `sockfd` to optional `dstWire`.
/// @satisfies VICTORIOS-SRV-NET-001-24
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
/// @brief Transmit bytes on socket `sockfd` to optional `dest_addr`.
/// @satisfies VICTORIOS-SRV-NET-001-24
ssize_t sendto(int sockfd, const void* buf, size_t len, int flags, const struct sockaddr* dest_addr, socklen_t addrlen)
{
    if (buf == nullptr && len > 0U) {
        errno = EINVAL;
        return -1L;
    }
    victorios::net::NetEndpointAddr dstWire {};
    const bool hasAddr = (dest_addr != nullptr && addrlen > 0U);
    if (hasAddr && !victorios::libc::net_internal::sockaddrToWire(dest_addr, addrlen, dstWire)) {
        errno = EINVAL;
        return -1L;
    }
    return sendtoLoop(sockfd, static_cast<const uint8_t*>(buf), len, flags, hasAddr ? &dstWire : nullptr);
}

/// @brief Transmit bytes on connected socket `sockfd`.
/// @satisfies VICTORIOS-SRV-NET-001-24
ssize_t send(int sockfd, const void* buf, size_t len, int flags)
{
    return sendto(sockfd, buf, len, flags, nullptr, 0U);
}

/// @brief Retry loop for `recvfrom` with optional timeout and peer output.
/// @satisfies VICTORIOS-SRV-NET-001-24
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
        SockRecvMeta meta {};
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
/// @brief Receive bytes from socket `sockfd` with optional sender address.
/// @satisfies VICTORIOS-SRV-NET-001-24
ssize_t recvfrom(int sockfd, void* buf, size_t len, int flags, struct sockaddr* src_addr, socklen_t* addrlen)
{
    if (buf == nullptr && len > 0U) {
        errno = EINVAL;
        return -1L;
    }
    const size_t chunk = len < victorios::ipc::kIpcDataMax ? len : victorios::ipc::kIpcDataMax;
    victorios::net::NetEndpointAddr srcWire {};
    const ssize_t rc = recvfromLoop(sockfd, buf, chunk, flags, srcWire);
    if (rc >= 0L && src_addr != nullptr && addrlen != nullptr && srcWire.family != 0U)
        victorios::libc::net_internal::wireToSockaddr(srcWire, src_addr, addrlen);
    return rc;
}

/// @brief Receive bytes from connected socket `sockfd`.
/// @satisfies VICTORIOS-SRV-NET-001-24
ssize_t recv(int sockfd, void* buf, size_t len, int flags)
{
    return recvfrom(sockfd, buf, len, flags, nullptr, nullptr);
}

/// @brief Pack scatter-gather `iovec` bytes up to `cap` into `dst`.
/// @param msg Source message header.
/// @param dst Destination linear wire buffer.
/// @param cap Maximum bytes to copy into `dst`.
/// @return Bytes copied into `dst`.
/// @satisfies VICTORIOS-SRV-NET-001-24
static size_t gatherIovBytes(const struct msghdr* msg, uint8_t* dst, size_t cap) noexcept
{
    size_t copied = 0U;
    for (int i = 0; (i < msg->msg_iovlen) && (copied < cap); ++i) {
        if ((msg->msg_iov[i].iov_base == nullptr) || (msg->msg_iov[i].iov_len == 0U))
            continue;
        const size_t avail = cap - copied;
        const size_t take  = msg->msg_iov[i].iov_len < avail ? msg->msg_iov[i].iov_len : avail;
        __builtin_memcpy(dst + copied, msg->msg_iov[i].iov_base, take);
        copied += take;
    }
    return copied;
}

/// @brief Scatter linear received payload bytes across `msg->msg_iov`.
/// @param msg Destination message header.
/// @param src Linear wire payload buffer.
/// @param len Number of valid bytes in `src`.
/// @satisfies VICTORIOS-SRV-NET-001-24
static void scatterIovBytes(const struct msghdr* msg, const uint8_t* src, size_t len) noexcept
{
    size_t copied = 0U;
    for (int i = 0; (i < msg->msg_iovlen) && (copied < len); ++i) {
        if ((msg->msg_iov[i].iov_base == nullptr) || (msg->msg_iov[i].iov_len == 0U))
            continue;
        const size_t avail = len - copied;
        const size_t take  = msg->msg_iov[i].iov_len < avail ? msg->msg_iov[i].iov_len : avail;
        __builtin_memcpy(msg->msg_iov[i].iov_base, src + copied, take);
        copied += take;
    }
}

/// @brief Sum total byte capacity across `msg->msg_iov`.
/// @param msg Message header containing scatter-gather vectors.
/// @return Total byte length capped at `SIZE_MAX`.
/// @satisfies VICTORIOS-SRV-NET-001-24
static size_t totalIovLen(const struct msghdr* msg) noexcept
{
    size_t total = 0U;
    for (int i = 0; i < msg->msg_iovlen; ++i) {
        if (msg->msg_iov[i].iov_len > (SIZE_MAX - total))
            return SIZE_MAX;
        total += msg->msg_iov[i].iov_len;
    }
    return total;
}

/// @brief Execute one `SockSendMsg` IPC call carrying control bytes and initial payload.
/// @satisfies VICTORIOS-SRV-NET-001-13
/// @param sockfd Socket descriptor.
/// @param msg Message header containing optional address, `iovec`, and `msg_control`.
/// @param dstWire Optional serialised destination address.
/// @param fdNonBlock In/out non-blocking mode indicator.
/// @return Bytes sent, or negative kernel errno.
static int64_t marshalScmSendOnce(
    int sockfd, const struct msghdr* msg, const victorios::net::NetEndpointAddr* dstWire, bool& fdNonBlock) noexcept
{
    victorios::libc::detail::IpcLockGuard lock;
    auto* shared         = victorios::libc::detail::syscallTransport().sharedBuffer();
    const size_t ctrlLen = static_cast<size_t>(msg->msg_controllen);
    if (dstWire != nullptr)
        memcpy(shared->path, dstWire, sizeof(*dstWire));
    if (ctrlLen > 0U)
        __builtin_memcpy(shared->data, msg->msg_control, ctrlLen);
    const size_t payloadLen = gatherIovBytes(
        msg, shared->data + victorios::net::kMaxScmWireControlBytes, victorios::net::kMaxScmWirePayloadBytes);
    const uint64_t packedLen = static_cast<uint64_t>(payloadLen) | (static_cast<uint64_t>(ctrlLen) << 32U);
    victorios::ipc::IpcMessage rep {};
    const int64_t rc = victorios::libc::detail::ipcClient().posixCall(victorios::ipc::PosixOp::SockSendMsg,
        static_cast<uint64_t>(sockfd), packedLen, dstWire != nullptr ? 1ULL : 0ULL, rep);
    fdNonBlock       = fdNonBlock || (rep.regs[1] != 0ULL);
    return rc;
}

/// @brief Transmit an `SCM_RIGHTS` control message and payload with blocking retry.
/// @satisfies VICTORIOS-SRV-NET-001-13
/// @param sockfd Socket descriptor.
/// @param msg Message header containing `msg_control` and `msg_iov`.
/// @param flags Send flags (`MSG_*`).
/// @return Bytes transmitted, or `-1` with `errno` set.
static ssize_t sendScmMsg(int sockfd, const struct msghdr* msg, int flags) noexcept
{
    if (msg->msg_controllen > victorios::net::kMaxScmWireControlBytes) {
        errno = EINVAL;
        return -1L;
    }
    victorios::net::NetEndpointAddr dstWire {};
    const bool hasAddr = (msg->msg_name != nullptr) && (msg->msg_namelen > 0U);
    if (hasAddr
        && !victorios::libc::net_internal::sockaddrToWire(
            static_cast<const struct sockaddr*>(msg->msg_name), msg->msg_namelen, dstWire)) {
        errno = EINVAL;
        return -1L;
    }
    const bool callerNonBlock = (static_cast<uint32_t>(flags) & MSG_DONTWAIT) != 0U;
    uint32_t yieldSpins       = 0U;
    for (;;) {
        bool fdNonBlock  = callerNonBlock;
        const int64_t rc = marshalScmSendOnce(sockfd, msg, hasAddr ? &dstWire : nullptr, fdNonBlock);
        if (rc >= 0LL)
            return static_cast<ssize_t>(rc);
        if ((rc == victorios::abi::kErrAgain) && !fdNonBlock) {
            if (!waitSocketBackoff(yieldSpins))
                return -1L;
            continue;
        }
        return finishSockSendError(rc, flags);
    }
}

/// @brief Execute one `SockRecvMsg` IPC call receiving payload and optional `SCM_RIGHTS`.
/// @satisfies VICTORIOS-SRV-NET-001-13
/// @param sockfd Socket descriptor.
/// @param msg Destination message header updated on success.
/// @param flags Receive flags (`MSG_PEEK`, `MSG_CMSG_CLOEXEC`, `MSG_CMSG_CLOFORK`).
/// @param meta In/out non-blocking, timeout, and peer address metadata.
/// @return Payload bytes received, or negative kernel errno.
static int64_t marshalScmRecvOnce(int sockfd, struct msghdr* msg, uint32_t flags, SockRecvMeta& meta) noexcept
{
    victorios::libc::detail::IpcLockGuard lock;
    auto* shared          = victorios::libc::detail::syscallTransport().sharedBuffer();
    const size_t totalCap = totalIovLen(msg);
    const size_t maxPayload
        = totalCap < victorios::net::kMaxScmWirePayloadBytes ? totalCap : victorios::net::kMaxScmWirePayloadBytes;
    const size_t maxCtrl      = msg->msg_control != nullptr ? static_cast<size_t>(msg->msg_controllen) : 0U;
    const uint64_t packedLens = static_cast<uint64_t>(maxPayload) | (static_cast<uint64_t>(maxCtrl) << 32U);
    victorios::ipc::IpcMessage rep {};
    const int64_t rc = victorios::libc::detail::ipcClient().posixCall(victorios::ipc::PosixOp::SockRecvMsg,
        static_cast<uint64_t>(sockfd), packedLens, static_cast<uint64_t>(flags), rep);
    meta.fdNonBlock  = meta.fdNonBlock || ((rep.regs[1] & 1ULL) != 0ULL);
    if (rc < 0LL) {
        meta.rcvTimeoutMs = rep.regs[2];
        return rc;
    }
    const size_t gotPayload = static_cast<size_t>(rc) < maxPayload ? static_cast<size_t>(rc) : maxPayload;
    if (gotPayload > 0U)
        scatterIovBytes(msg, shared->data + victorios::net::kMaxScmWireControlBytes, gotPayload);
    const size_t gotCtrl = static_cast<size_t>(rep.regs[2]) < maxCtrl ? static_cast<size_t>(rep.regs[2]) : maxCtrl;
    if (gotCtrl > 0U)
        __builtin_memcpy(msg->msg_control, shared->data, gotCtrl);
    msg->msg_controllen = static_cast<socklen_t>(gotCtrl);
    msg->msg_flags      = static_cast<int>(rep.regs[1] >> 32U);
    memcpy(&meta.srcWire, shared->path, sizeof(meta.srcWire));
    return static_cast<int64_t>(gotPayload);
}

/// @brief Transmit scatter-gather message `msg` and optional `SCM_RIGHTS` control data.
/// @satisfies VICTORIOS-SRV-NET-001-13
ssize_t sendmsg(int sockfd, const struct msghdr* msg, int flags)
{
    if ((msg == nullptr) || (msg->msg_iovlen < 0) || ((msg->msg_control == nullptr) && (msg->msg_controllen > 0U))) {
        errno = EINVAL;
        return -1L;
    }
    if (msg->msg_controllen > 0U)
        return sendScmMsg(sockfd, msg, flags);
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

/// @brief Receive scatter-gather message `msg` and optional `SCM_RIGHTS` control data.
/// @satisfies VICTORIOS-SRV-NET-001-13
ssize_t recvmsg(int sockfd, struct msghdr* msg, int flags)
{
    if ((msg == nullptr) || (msg->msg_iovlen < 0) || ((msg->msg_control == nullptr) && (msg->msg_controllen > 0U))) {
        errno = EINVAL;
        return -1L;
    }
    msg->msg_flags            = 0;
    const uint32_t uFlags     = static_cast<uint32_t>(flags);
    const bool callerNonBlock = (uFlags & MSG_DONTWAIT) != 0U;
    uint64_t rcvTimeoutTicks  = 0ULL;
    uint64_t startTicks       = 0ULL;
    bool timeoutInit          = false;
    uint32_t yieldSpins       = 0U;
    for (;;) {
        SockRecvMeta meta {};
        meta.fdNonBlock  = callerNonBlock;
        const int64_t rc = marshalScmRecvOnce(sockfd, msg, uFlags, meta);
        if (rc >= 0LL) {
            if ((msg->msg_name != nullptr) && (meta.srcWire.family != 0U)) {
                victorios::libc::net_internal::wireToSockaddr(
                    meta.srcWire, static_cast<struct sockaddr*>(msg->msg_name), &msg->msg_namelen);
            }
            return static_cast<ssize_t>(rc);
        }
        if ((rc == victorios::abi::kErrAgain) && !meta.fdNonBlock) {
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

} // extern "C"
