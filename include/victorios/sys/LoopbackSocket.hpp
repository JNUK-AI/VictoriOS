#pragma once

#include "victorios/abi/Syscall.hpp"

#include <stddef.h>
#include <stdint.h>

namespace victorios::sys {

/// @brief Maximum concurrent loopback sockets managed by LoopbackSocketTable.
inline constexpr size_t kMaxLoopbackSockets = 16U;

/// @brief Circular receive byte buffer capacity per loopback socket endpoint.
inline constexpr size_t kSocketBufferBytes = 2048U;

/// @brief Maximum pending incoming stream connections queued on a listening socket.
inline constexpr size_t kMaxSocketBacklog = 4U;

/// @brief Socket domain constant for UNIX local sockets (`AF_UNIX`).
inline constexpr int32_t kAfUnix = 1;

/// @brief Socket domain constant for IPv4 loopback sockets (`AF_INET`).
inline constexpr int32_t kAfInet = 2;

/// @brief Socket type constant for reliable byte streams (`SOCK_STREAM`).
inline constexpr int32_t kSockStream = 1;

/// @brief Socket type constant for datagrams (`SOCK_DGRAM`).
inline constexpr int32_t kSockDgram = 2;

/// @brief Lifecycle connection state of one LoopbackSocket slot.
/// @satisfies VICTORIOS-SRV-POSIX-001-03
enum class SocketState : uint8_t {
    /// @brief Unallocated socket slot.
    Unused = 0U,
    /// @brief Newly created unbound socket.
    Unbound = 1U,
    /// @brief Socket bound to a local port number.
    Bound = 2U,
    /// @brief Passive listening socket awaiting accept().
    Listening = 3U,
    /// @brief Connected full-duplex stream or datagram socket.
    Connected = 4U,
    /// @brief Closed or shutdown socket endpoint.
    Closed = 5U
};

/// @brief State record for one loopback stream or datagram socket.
/// @satisfies VICTORIOS-SRV-POSIX-001-03
struct LoopbackSocket {
    /// @brief Allocation and connection state.
    SocketState state { SocketState::Unused };
    /// @brief Address family (`kAfUnix` or `kAfInet`).
    int32_t domain { 0 };
    /// @brief Socket type (`kSockStream` or `kSockDgram`).
    int32_t type { 0 };
    /// @brief Bound local loopback port number.
    uint16_t boundPort { 0U };
    /// @brief Connected peer socket index, or `-1` when unconnected.
    int32_t peerId { -1 };
    /// @brief True when peer closed or shut down its write half.
    bool peerClosed { false };
    /// @brief Queued incoming child socket indices waiting on accept().
    int32_t backlog[kMaxSocketBacklog] { -1, -1, -1, -1 };
    /// @brief Count of queued entries inside `backlog`.
    size_t backlogCount { 0U };
    /// @brief Circular receive buffer head index.
    size_t rxHead { 0U };
    /// @brief Unread byte count inside `rxBuf`.
    size_t rxCount { 0U };
    /// @brief Circular receive byte storage.
    uint8_t rxBuf[kSocketBufferBytes] {};
};

/// @brief Fixed-capacity loopback socket state machine supporting `AF_INET` and `AF_UNIX`.
/// @satisfies VICTORIOS-SRV-POSIX-001-03
class LoopbackSocketTable {
public:
    /// @brief Construct an empty LoopbackSocketTable.
    constexpr LoopbackSocketTable() noexcept = default;

    /// @brief Reset all socket slots and ephemeral port counter.
    constexpr void reset() noexcept
    {
        for (size_t i = 0U; i < kMaxLoopbackSockets; ++i)
            m_sockets[i] = LoopbackSocket {};
        m_nextEphemeralPort = 49152U;
    }

    /// @brief Allocate a new loopback socket slot.
    /// @param domain Address family (`kAfUnix` or `kAfInet`).
    /// @param type Socket type (`kSockStream` or `kSockDgram`).
    /// @return Socket index `[0..kMaxLoopbackSockets - 1]`, or negative errno.
    int64_t create(int32_t domain, int32_t type) noexcept
    {
        if (((domain != kAfUnix) && (domain != kAfInet)) || ((type != kSockStream) && (type != kSockDgram)))
            return victorios::abi::kErrInvalidArg;

        for (size_t i = 0U; i < kMaxLoopbackSockets; ++i) {
            if (m_sockets[i].state == SocketState::Unused) {
                m_sockets[i]        = LoopbackSocket {};
                m_sockets[i].state  = SocketState::Unbound;
                m_sockets[i].domain = domain;
                m_sockets[i].type   = type;
                return static_cast<int64_t>(i);
            }
        }
        return victorios::abi::kErrMFile;
    }

    /// @brief Bind a socket to a local port (`0` assigns an ephemeral port).
    /// @param sockId Socket index returned by create().
    /// @param port Requested local port, or zero for auto-assignment.
    /// @param outAssignedPort Output bound port number.
    /// @return Zero on success, or negative errno.
    int64_t bind(int32_t sockId, uint16_t port, uint16_t& outAssignedPort) noexcept
    {
        LoopbackSocket* sock = getSocket(sockId);
        if (sock == nullptr)
            return victorios::abi::kErrBadCap;
        uint16_t targetPort = port;
        if (targetPort == 0U) {
            targetPort = m_nextEphemeralPort++;
            if (m_nextEphemeralPort < 49152U)
                m_nextEphemeralPort = 49152U;
        }
        for (size_t i = 0U; i < kMaxLoopbackSockets; ++i) {
            if ((i != static_cast<size_t>(sockId)) && (m_sockets[i].state != SocketState::Unused)
                && (m_sockets[i].domain == sock->domain) && (m_sockets[i].boundPort == targetPort))
                return victorios::abi::kErrAddrInUse;
        }
        sock->boundPort = targetPort;
        sock->state     = SocketState::Bound;
        outAssignedPort = targetPort;
        return 0LL;
    }

    /// @brief Transition a bound stream socket into passive listening mode.
    /// @param sockId Bound socket index.
    /// @return Zero on success, or negative errno.
    int64_t listen(int32_t sockId) noexcept
    {
        LoopbackSocket* sock = getSocket(sockId);
        if (sock == nullptr)
            return victorios::abi::kErrBadCap;
        if ((sock->type != kSockStream) || (sock->boundPort == 0U))
            return victorios::abi::kErrInvalidArg;
        sock->state = SocketState::Listening;
        return 0LL;
    }

    /// @brief Connect a client socket to a listening loopback socket on `port`.
    /// @param clientId Client socket index.
    /// @param port Target destination port.
    /// @return Zero on success, or negative errno (`kErrConnRefused` when no listener exists).
    int64_t connect(int32_t clientId, uint16_t port) noexcept
    {
        LoopbackSocket* client = getSocket(clientId);
        if (client == nullptr)
            return victorios::abi::kErrBadCap;
        if (port == 0U)
            return victorios::abi::kErrConnRefused;

        int32_t listenerId = -1;
        for (size_t i = 0U; i < kMaxLoopbackSockets; ++i) {
            if ((m_sockets[i].state == SocketState::Listening) && (m_sockets[i].domain == client->domain)
                && (m_sockets[i].boundPort == port)) {
                listenerId = static_cast<int32_t>(i);
                break;
            }
        }
        if (listenerId < 0)
            return victorios::abi::kErrConnRefused;

        LoopbackSocket& listener = m_sockets[static_cast<size_t>(listenerId)];
        if (listener.backlogCount >= kMaxSocketBacklog)
            return victorios::abi::kErrConnRefused;

        const int64_t serverConnRaw = create(listener.domain, listener.type);
        if (serverConnRaw < 0LL)
            return serverConnRaw;
        const int32_t serverConnId = static_cast<int32_t>(serverConnRaw);

        m_sockets[static_cast<size_t>(serverConnId)].state     = SocketState::Connected;
        m_sockets[static_cast<size_t>(serverConnId)].peerId    = clientId;
        m_sockets[static_cast<size_t>(serverConnId)].boundPort = listener.boundPort;
        client->state                                          = SocketState::Connected;
        client->peerId                                         = serverConnId;
        client->peerClosed                                     = false;
        listener.backlog[listener.backlogCount++]              = serverConnId;
        return 0LL;
    }

    /// @brief Dequeue the next pending incoming connection from a listening socket.
    /// @param listenerId Listening socket index.
    /// @param outPort Output connected peer port.
    /// @return Accepted socket index, `kErrAgain` when empty, or negative errno.
    int64_t accept(int32_t listenerId, uint16_t& outPort) noexcept
    {
        LoopbackSocket* listener = getSocket(listenerId);
        if (listener == nullptr)
            return victorios::abi::kErrBadCap;
        if (listener->state != SocketState::Listening)
            return victorios::abi::kErrInvalidArg;
        if (listener->backlogCount == 0U)
            return victorios::abi::kErrAgain;

        const int32_t acceptedId = listener->backlog[0];
        for (size_t i = 0U; i + 1U < listener->backlogCount; ++i)
            listener->backlog[i] = listener->backlog[i + 1U];
        listener->backlog[--listener->backlogCount] = -1;
        outPort                                     = m_sockets[static_cast<size_t>(acceptedId)].boundPort;
        return static_cast<int64_t>(acceptedId);
    }

    /// @brief Create a pre-connected bidirectional socket pair (`socketpair`).
    /// @param domain Address family (`kAfUnix` or `kAfInet`).
    /// @param type Socket type (`kSockStream` or `kSockDgram`).
    /// @param outA First connected socket index.
    /// @param outB Second connected socket index.
    /// @return Zero on success, or negative errno.
    int64_t createPair(int32_t domain, int32_t type, int32_t& outA, int32_t& outB) noexcept
    {
        const int64_t a = create(domain, type);
        if (a < 0LL)
            return a;
        const int64_t b = create(domain, type);
        if (b < 0LL) {
            close(static_cast<int32_t>(a));
            return b;
        }
        outA                                        = static_cast<int32_t>(a);
        outB                                        = static_cast<int32_t>(b);
        m_sockets[static_cast<size_t>(outA)].state  = SocketState::Connected;
        m_sockets[static_cast<size_t>(outA)].peerId = outB;
        m_sockets[static_cast<size_t>(outB)].state  = SocketState::Connected;
        m_sockets[static_cast<size_t>(outB)].peerId = outA;
        return 0LL;
    }

    /// @brief Push payload bytes into the connected peer's receive buffer.
    /// @param sockId Connected sender socket index.
    /// @param src Source payload bytes.
    /// @param len Byte length to transmit.
    /// @return Bytes queued, or negative errno.
    int64_t send(int32_t sockId, const uint8_t* src, size_t len) noexcept
    {
        LoopbackSocket* sock = getSocket(sockId);
        if (sock == nullptr)
            return victorios::abi::kErrBadCap;
        if ((sock->state != SocketState::Connected) || (sock->peerId < 0))
            return victorios::abi::kErrNotConn;
        LoopbackSocket* peer = getSocket(sock->peerId);
        if ((peer == nullptr) || sock->peerClosed)
            return victorios::abi::kErrPipe;
        if (len == 0U)
            return 0LL;
        if (src == nullptr)
            return victorios::abi::kErrFault;

        const size_t space = kSocketBufferBytes - peer->rxCount;
        if (space == 0U)
            return victorios::abi::kErrAgain;
        const size_t toWrite = len < space ? len : space;
        for (size_t i = 0U; i < toWrite; ++i) {
            const size_t tail = (peer->rxHead + peer->rxCount) % kSocketBufferBytes;
            peer->rxBuf[tail] = src[i];
            ++peer->rxCount;
        }
        return static_cast<int64_t>(toWrite);
    }

    /// @brief Read queued payload bytes from `sockId` receive buffer.
    /// @param sockId Connected receiver socket index.
    /// @param dst Destination byte buffer.
    /// @param maxLen Maximum byte count to read.
    /// @return Bytes read, `0` on End-Of-File (EOF) after peer close, `kErrAgain` when empty, or negative errno.
    int64_t recv(int32_t sockId, uint8_t* dst, size_t maxLen) noexcept
    {
        LoopbackSocket* sock = getSocket(sockId);
        if (sock == nullptr)
            return victorios::abi::kErrBadCap;
        if ((maxLen > 0U) && (dst == nullptr))
            return victorios::abi::kErrFault;
        if (sock->rxCount == 0U) {
            if (sock->peerClosed)
                return 0LL;
            return sock->state == SocketState::Connected ? victorios::abi::kErrAgain : victorios::abi::kErrNotConn;
        }
        const size_t toRead = maxLen < sock->rxCount ? maxLen : sock->rxCount;
        for (size_t i = 0U; i < toRead; ++i) {
            dst[i]       = sock->rxBuf[sock->rxHead];
            sock->rxHead = (sock->rxHead + 1U) % kSocketBufferBytes;
            --sock->rxCount;
        }
        return static_cast<int64_t>(toRead);
    }

    /// @brief Close a loopback socket and notify its peer of EOF.
    /// @param sockId Socket index to close.
    void close(int32_t sockId) noexcept
    {
        LoopbackSocket* sock = getSocket(sockId);
        if (sock == nullptr)
            return;
        if (sock->peerId >= 0) {
            LoopbackSocket* peer = getSocket(sock->peerId);
            if (peer != nullptr) {
                peer->peerClosed = true;
                peer->peerId     = -1;
            }
        }
        for (size_t i = 0U; i < sock->backlogCount; ++i) {
            const int32_t pendingId = sock->backlog[i];
            if ((pendingId >= 0) && (static_cast<size_t>(pendingId) < kMaxLoopbackSockets)) {
                LoopbackSocket& pending = m_sockets[static_cast<size_t>(pendingId)];
                if (pending.peerId >= 0) {
                    LoopbackSocket* clientPeer = getSocket(pending.peerId);
                    if (clientPeer != nullptr) {
                        clientPeer->peerClosed = true;
                        clientPeer->peerId     = -1;
                    }
                }
                pending = LoopbackSocket {};
            }
        }
        *sock = LoopbackSocket {};
    }

    /// @brief Query the local bound port of `sockId`.
    /// @param sockId Socket index.
    /// @return Bound port number, or zero when unbound or invalid.
    uint16_t boundPort(int32_t sockId) const noexcept
    {
        if ((sockId < 0) || (static_cast<size_t>(sockId) >= kMaxLoopbackSockets)
            || (m_sockets[static_cast<size_t>(sockId)].state == SocketState::Unused))
            return 0U;
        return m_sockets[static_cast<size_t>(sockId)].boundPort;
    }

    /// @brief Query POSIX `poll` readiness bitmask for a loopback socket slot.
    /// @param sockId Socket index.
    /// @param outEvents Output readiness bits (`0x01=POLLIN`, `0x04=POLLOUT`, `0x10=POLLHUP`).
    /// @return Zero on success, or kErrBadCap when `sockId` is invalid or unused.
    int64_t pollEvents(int32_t sockId, uint32_t& outEvents) const noexcept
    {
        outEvents                  = 0U;
        const LoopbackSocket* sock = getConstSocket(sockId);
        if (sock == nullptr)
            return victorios::abi::kErrBadCap;
        if (sock->state == SocketState::Listening) {
            if (sock->backlogCount > 0U)
                outEvents |= 0x01U;
            return 0LL;
        }
        if ((sock->rxCount > 0U) || sock->peerClosed)
            outEvents |= 0x01U;
        if (sock->peerClosed)
            outEvents |= 0x10U;
        if (canWriteSocket(*sock))
            outEvents |= 0x04U;
        return 0LL;
    }

private:
    /// @brief Return read-only pointer to an active socket slot, or nullptr when invalid.
    /// @param sockId Zero-based socket index.
    /// @return Constant active LoopbackSocket pointer, or nullptr.
    const LoopbackSocket* getConstSocket(int32_t sockId) const noexcept
    {
        if ((sockId < 0) || (static_cast<size_t>(sockId) >= kMaxLoopbackSockets))
            return nullptr;
        const LoopbackSocket& sock = m_sockets[static_cast<size_t>(sockId)];
        return sock.state != SocketState::Unused ? &sock : nullptr;
    }

    /// @brief Check whether a non-listening loopback socket accepts write operations.
    /// @param sock Active loopback socket to inspect.
    /// @return True when writes do not block.
    bool canWriteSocket(const LoopbackSocket& sock) const noexcept
    {
        if (sock.state != SocketState::Connected)
            return true;
        if (sock.peerClosed || (sock.peerId < 0))
            return false;
        return m_sockets[static_cast<size_t>(sock.peerId)].rxCount < kSocketBufferBytes;
    }
    /// @brief Return mutable pointer to an active socket slot, or nullptr when invalid.
    /// @param sockId Zero-based socket index.
    /// @return Active LoopbackSocket pointer, or nullptr.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - returns mutable pointer to internal storage
    LoopbackSocket* getSocket(int32_t sockId) noexcept
    {
        if ((sockId < 0) || (static_cast<size_t>(sockId) >= kMaxLoopbackSockets))
            return nullptr;
        LoopbackSocket& sock = m_sockets[static_cast<size_t>(sockId)];
        return sock.state != SocketState::Unused ? &sock : nullptr;
    }

    /// @brief Fixed pool of loopback socket slots.
    LoopbackSocket m_sockets[kMaxLoopbackSockets] {};
    /// @brief Next ephemeral port assigned on `bind(..., 0)`.
    uint16_t m_nextEphemeralPort { 49152U };
};

} // namespace victorios::sys
