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
/// @satisfies VICTORIOS-SRV-NET-001-07
constexpr uint16_t bswap16(uint16_t v) noexcept
{
    return static_cast<uint16_t>((v >> 8U) | (v << 8U));
}

/// @brief Byte-swap a 32-bit unsigned integer.
/// @param v Input 32-bit value.
/// @return Byte-swapped 32-bit value.
/// @satisfies VICTORIOS-SRV-NET-001-07
constexpr uint32_t bswap32(uint32_t v) noexcept
{
    return ((v & 0xFF000000U) >> 24U) | ((v & 0x00FF0000U) >> 8U) | ((v & 0x0000FF00U) << 8U)
        | ((v & 0x000000FFU) << 24U);
}

/// @brief Serialise a `POSIX` `sockaddr` into `victorios::net::NetEndpointAddr`.

} // namespace

#pragma GCC visibility push(hidden)
/// @brief Internal socket address marshalling helpers.
namespace victorios::libc::net_internal {

/// @brief Serialise a socket address into wire format.
/// @satisfies VICTORIOS-SRV-NET-001-07
bool sockaddrToWire(const struct sockaddr* addr, socklen_t len, victorios::net::NetEndpointAddr& out) noexcept
{
    out = victorios::net::NetEndpointAddr {};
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
/// @satisfies VICTORIOS-SRV-NET-001-07
void wireToSockaddr(const victorios::net::NetEndpointAddr& wire, struct sockaddr* addr, socklen_t* len) noexcept
{
    if (addr == nullptr || len == nullptr)
        return;
    if (wire.family == AF_UNIX) {
        struct sockaddr_un sun {};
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
    struct sockaddr_in sin {};
    sin.sin_family      = AF_INET;
    sin.sin_port        = bswap16(wire.port);
    sin.sin_addr.s_addr = bswap32(wire.ipv4);
    const size_t copy   = *len < sizeof(sin) ? *len : sizeof(sin);
    memcpy(addr, &sin, copy);
    *len = static_cast<socklen_t>(sizeof(sin));
}

/// @brief Check whether file descriptor `fd` has `O_NONBLOCK` enabled.
/// @satisfies VICTORIOS-SRV-NET-001-07
bool isFdNonBlock(int fd) noexcept
{
    victorios::libc::detail::IpcLockGuard lock;
    victorios::ipc::IpcMessage rep {};
    const int64_t rc = victorios::libc::detail::ipcClient().posixCall(
        victorios::ipc::PosixOp::Fcntl, static_cast<uint64_t>(fd), 3ULL, 0ULL, rep);
    return rc >= 0LL && (rc & O_NONBLOCK) != 0LL;
}

/// @brief Raise `SIGPIPE` against calling thread when socket write hits broken pipe.
/// @satisfies VICTORIOS-SRV-NET-001-07
void sendSigPipeToSelf() noexcept
{
    auto& transport = victorios::libc::detail::syscallTransport();
    const int64_t tid
        = transport.syscall3(static_cast<uint64_t>(victorios::abi::SyscallNumber::GetTid), 0ULL, 0ULL, 0ULL);
    (void)transport.syscall3(static_cast<uint64_t>(victorios::abi::SyscallNumber::KillTid),
        static_cast<uint64_t>(tid > 0LL ? tid : 1LL), 13ULL, 0ULL);
}

} // namespace victorios::libc::net_internal
#pragma GCC visibility pop

extern "C" {

/// @brief Allocate a socket descriptor for `domain`, `type`, and `protocol`.
/// @satisfies VICTORIOS-SRV-NET-001-07
int socket(int domain, int type, int protocol)
{
    victorios::libc::detail::IpcLockGuard lock;
    victorios::ipc::IpcMessage rep {};
    const int64_t rc = victorios::libc::detail::ipcClient().posixCall(victorios::ipc::PosixOp::Socket,
        static_cast<uint64_t>(domain), static_cast<uint64_t>(type), static_cast<uint64_t>(protocol), rep);
    if (rc < 0LL) {
        errno = victorios::libc::toErrno(rc);
        return -1;
    }
    return static_cast<int>(rc);
}

/// @brief Bind socket `sockfd` to local address `addr`.
/// @satisfies VICTORIOS-SRV-NET-001-07
int bind(int sockfd, const struct sockaddr* addr, socklen_t addrlen)
{
    victorios::net::NetEndpointAddr wire {};
    if (!victorios::libc::net_internal::sockaddrToWire(addr, addrlen, wire)) {
        errno = EINVAL;
        return -1;
    }
    victorios::libc::detail::IpcLockGuard lock;
    memcpy(victorios::libc::detail::syscallTransport().sharedBuffer()->path, &wire, sizeof(wire));
    victorios::ipc::IpcMessage rep {};
    const int64_t rc = victorios::libc::detail::ipcClient().posixCall(
        victorios::ipc::PosixOp::Bind, static_cast<uint64_t>(sockfd), 0ULL, 0ULL, rep);
    if (rc < 0LL) {
        errno = victorios::libc::toErrno(rc);
        return -1;
    }
    return 0;
}

/// @brief Mark bound stream socket `sockfd` as passive listener.
/// @satisfies VICTORIOS-SRV-NET-001-07
int listen(int sockfd, int backlog)
{
    (void)backlog;
    victorios::libc::detail::IpcLockGuard lock;
    victorios::ipc::IpcMessage rep {};
    const int64_t rc = victorios::libc::detail::ipcClient().posixCall(
        victorios::ipc::PosixOp::Listen, static_cast<uint64_t>(sockfd), 0ULL, 0ULL, rep);
    if (rc < 0LL) {
        errno = victorios::libc::toErrno(rc);
        return -1;
    }
    return 0;
}

/// @brief Accept an incoming connection with socket flags.
/// @satisfies VICTORIOS-SRV-NET-001-07
int accept4(int sockfd, struct sockaddr* addr, socklen_t* addrlen, int flags)
{
    if (addr != nullptr && addrlen == nullptr) {
        errno = EINVAL;
        return -1;
    }
    const bool nonBlock = victorios::libc::net_internal::isFdNonBlock(sockfd);
    auto& transport     = victorios::libc::detail::syscallTransport();
    for (;;) {
        int64_t rc = 0LL;
        victorios::net::NetEndpointAddr peerWire {};
        {
            victorios::libc::detail::IpcLockGuard lock;
            victorios::ipc::IpcMessage rep {};
            rc = victorios::libc::detail::ipcClient().posixCall(victorios::ipc::PosixOp::Accept,
                static_cast<uint64_t>(sockfd), static_cast<uint64_t>(flags), 0ULL, rep);
            if (rc >= 0LL)
                memcpy(&peerWire, transport.sharedBuffer()->path, sizeof(peerWire));
        }
        if (rc >= 0LL) {
            if (addr != nullptr && addrlen != nullptr)
                victorios::libc::net_internal::wireToSockaddr(peerWire, addr, addrlen);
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
/// @satisfies VICTORIOS-SRV-NET-001-22
int accept(int sockfd, struct sockaddr* addr, socklen_t* addrlen)
{
    return accept4(sockfd, addr, addrlen, 0);
}

/// @brief Connect socket `sockfd` to peer `addr`.
/// @satisfies VICTORIOS-SRV-NET-001-22
int connect(int sockfd, const struct sockaddr* addr, socklen_t addrlen)
{
    victorios::net::NetEndpointAddr wire {};
    if (!victorios::libc::net_internal::sockaddrToWire(addr, addrlen, wire)) {
        errno = EINVAL;
        return -1;
    }
    int64_t rc = 0LL;
    {
        victorios::libc::detail::IpcLockGuard lock;
        memcpy(victorios::libc::detail::syscallTransport().sharedBuffer()->path, &wire, sizeof(wire));
        victorios::ipc::IpcMessage rep {};
        rc = victorios::libc::detail::ipcClient().posixCall(
            victorios::ipc::PosixOp::Connect, static_cast<uint64_t>(sockfd), 0ULL, 0ULL, rep);
    }
    if (rc == 0LL)
        return 0;
    if (rc != victorios::abi::kErrInProgress) {
        errno = victorios::libc::toErrno(rc);
        return -1;
    }
    if (victorios::libc::net_internal::isFdNonBlock(sockfd)) {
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

/// @brief Check whether a socket option identifier is a `struct timeval` timeout option.
/// @satisfies VICTORIOS-SRV-NET-001-22
static bool isTimeoSockOpt(int level, int optname) noexcept
{
    if (level != SOL_SOCKET)
        return false;
    return optname == SO_RCVTIMEO || optname == SO_RCVTIMEO_OLD || optname == SO_SNDTIMEO || optname == SO_SNDTIMEO_OLD;
}
/// @brief Handle a failed `SockSend` IPC result, raising `SIGPIPE` when needed.

/// @brief Shut down receive, transmit, or both halves of `sockfd`.
/// @satisfies VICTORIOS-SRV-NET-001-22
int shutdown(int sockfd, int how)
{
    victorios::libc::detail::IpcLockGuard lock;
    victorios::ipc::IpcMessage rep {};
    const int64_t rc = victorios::libc::detail::ipcClient().posixCall(
        victorios::ipc::PosixOp::SockShutdown, static_cast<uint64_t>(sockfd), static_cast<uint64_t>(how), 0ULL, rep);
    if (rc < 0LL) {
        errno = victorios::libc::toErrno(rc);
        return -1;
    }
    return 0;
}

/// @brief Query local bound address of socket `sockfd`.
/// @satisfies VICTORIOS-SRV-NET-001-22
int getsockname(int sockfd, struct sockaddr* addr, socklen_t* addrlen)
{
    if (addr == nullptr || addrlen == nullptr) {
        errno = EINVAL;
        return -1;
    }
    victorios::libc::detail::IpcLockGuard lock;
    victorios::ipc::IpcMessage rep {};
    const int64_t rc = victorios::libc::detail::ipcClient().posixCall(
        victorios::ipc::PosixOp::SockName, static_cast<uint64_t>(sockfd), 0ULL, 0ULL, rep);
    if (rc < 0LL) {
        errno = victorios::libc::toErrno(rc);
        return -1;
    }
    victorios::net::NetEndpointAddr wire {};
    memcpy(&wire, victorios::libc::detail::syscallTransport().sharedBuffer()->path, sizeof(wire));
    victorios::libc::net_internal::wireToSockaddr(wire, addr, addrlen);
    return 0;
}

/// @brief Query connected peer address of socket `sockfd`.
/// @satisfies VICTORIOS-SRV-NET-001-22
int getpeername(int sockfd, struct sockaddr* addr, socklen_t* addrlen)
{
    if (addr == nullptr || addrlen == nullptr) {
        errno = EINVAL;
        return -1;
    }
    victorios::libc::detail::IpcLockGuard lock;
    victorios::ipc::IpcMessage rep {};
    const int64_t rc = victorios::libc::detail::ipcClient().posixCall(
        victorios::ipc::PosixOp::PeerName, static_cast<uint64_t>(sockfd), 0ULL, 0ULL, rep);
    if (rc < 0LL) {
        errno = victorios::libc::toErrno(rc);
        return -1;
    }
    victorios::net::NetEndpointAddr wire {};
    memcpy(&wire, victorios::libc::detail::syscallTransport().sharedBuffer()->path, sizeof(wire));
    victorios::libc::net_internal::wireToSockaddr(wire, addr, addrlen);
    return 0;
}

/// @brief Query socket option `optname` at `level` on `sockfd`.
/// @satisfies VICTORIOS-SRV-NET-001-22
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
    victorios::ipc::IpcMessage rep {};
    const int64_t rc = victorios::libc::detail::ipcClient().posixCall(victorios::ipc::PosixOp::GetSockOpt,
        static_cast<uint64_t>(sockfd), static_cast<uint64_t>(static_cast<int64_t>(level)),
        static_cast<uint64_t>(static_cast<int64_t>(optname)), rep);
    if (rc < 0LL) {
        errno = victorios::libc::toErrno(rc);
        return -1;
    }
    const int val = static_cast<int>(static_cast<int64_t>(rep.regs[1]));
    if (isTimeo) {
        struct timeval tv {};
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
/// @satisfies VICTORIOS-SRV-NET-001-22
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
        struct timeval tv {};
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
    victorios::ipc::IpcMessage rep {};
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
/// @satisfies VICTORIOS-SRV-NET-001-22
int socketpair(int domain, int type, int protocol, int sv[2])
{
    (void)protocol;
    if (sv == nullptr) {
        errno = EINVAL;
        return -1;
    }
    victorios::libc::detail::IpcLockGuard lock;
    victorios::ipc::IpcMessage rep {};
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
/// @satisfies VICTORIOS-SRV-NET-001-22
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
/// @satisfies VICTORIOS-SRV-NET-001-23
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
/// @satisfies VICTORIOS-SRV-NET-001-23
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
/// @satisfies VICTORIOS-SRV-NET-001-23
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
