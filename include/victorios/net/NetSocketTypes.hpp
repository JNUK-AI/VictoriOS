#pragma once

#include "victorios/abi/Syscall.hpp"
#include "victorios/net/NetProtocols.hpp"
#include "victorios/sys/Entropy.hpp"
#include "victorios/types/Freestanding.hpp"

#include <stddef.h>
#include <stdint.h>

namespace victorios::net {

/// @brief Maximum concurrent sockets managed by `NetStack`.
inline constexpr size_t kMaxNetSockets = 32U;

/// @brief Maximum simultaneous half-open passive `TCP` `SynReceived` sockets.
inline constexpr size_t kMaxHalfOpenSynSockets = 8U;

/// @brief Expiration timeout in ticks for half-open passive `TCP` `SynReceived` sockets.
inline constexpr uint64_t kSynRecvTimeoutTicks = 500ULL;

/// @brief Lowest non-privileged port number for unprivileged `AF_INET` `bind()`.
inline constexpr uint16_t kPrivilegedPortLimit = 1024U;

/// @brief Circular stream receive buffer capacity per socket in bytes.
inline constexpr size_t kNetStreamBufBytes = 2048U;

/// @brief Maximum queued datagrams per `SOCK_DGRAM` socket.
inline constexpr size_t kMaxDgramQueue = 4U;

/// @brief Maximum payload size of one queued datagram in bytes.
inline constexpr size_t kMaxDgramBytes = 1500U;

/// @brief Maximum pending incoming stream connections per listening socket.
inline constexpr size_t kMaxSocketBacklog = 8U;

/// @brief Maximum entries in the `ARP` neighbour translation cache.
inline constexpr size_t kMaxArpEntries = 16U;

/// @brief Maximum IPv4 packets queued while waiting for `ARP` resolution.
inline constexpr size_t kMaxPendingArpFrames = 8U;

/// @brief Maximum `AF_UNIX` path length stored inside `NetEndpointAddr`.
inline constexpr size_t kUnixPathMax = 108U;

/// @brief Maximum single `TCP` segment payload emitted per transmit call.
inline constexpr size_t kMaxTcpMss = 1460U;

/// @brief `UNIX` local address family constant (`AF_UNIX`).
inline constexpr int32_t kAfUnix = 1;

/// @brief IPv4 Internet address family constant (`AF_INET`).
inline constexpr int32_t kAfInet = 2;

/// @brief Stream socket type constant (`SOCK_STREAM`).
inline constexpr int32_t kSockStream = 1;

/// @brief Datagram socket type constant (`SOCK_DGRAM`).
inline constexpr int32_t kSockDgram = 2;

/// @brief Raw socket type constant (`SOCK_RAW`).
inline constexpr int32_t kSockRaw = 3;

/// @brief Socket protocol level for IPv4 options (`IPPROTO_IP`).
inline constexpr int32_t kIpProtoIp = 0;

/// @brief IPv4 socket option configuring Time To Live (`IP_TTL`).
inline constexpr int32_t kIpTtl = 2;

/// @brief `TCP` socket option disabling Nagle coalescing (`TCP_NODELAY`).
inline constexpr int32_t kTcpNoDelay = 1;

/// @brief Socket shutdown mode disabling reads (`SHUT_RD`).
inline constexpr int32_t kShutRd = 0;

/// @brief Socket shutdown mode disabling writes (`SHUT_WR`).
inline constexpr int32_t kShutWr = 1;

/// @brief Socket shutdown mode disabling reads and writes (`SHUT_RDWR`).
inline constexpr int32_t kShutRdWr = 2;

/// @brief Socket option level for generic socket options (`SOL_SOCKET`).
inline constexpr int32_t kSolSocket = 1;

/// @brief Socket option enabling local address reuse (`SO_REUSEADDR`).
inline constexpr int32_t kSoReuseAddr = 2;

/// @brief Socket option querying socket type (`SO_TYPE`).
inline constexpr int32_t kSoType = 3;

/// @brief Socket option querying and clearing pending socket error (`SO_ERROR`).
inline constexpr int32_t kSoError = 4;

/// @brief Socket option configuring receive timeout milliseconds (`SO_RCVTIMEO_OLD`).
inline constexpr int32_t kSoRcvTimeoOld = 20;

/// @brief Socket option configuring send timeout milliseconds (`SO_SNDTIMEO_OLD`).
inline constexpr int32_t kSoSndTimeoOld = 21;

/// @brief Socket option configuring receive timeout milliseconds (`SO_RCVTIMEO`).
inline constexpr int32_t kSoRcvTimeoNew = 66;

/// @brief Socket option configuring send timeout milliseconds (`SO_SNDTIMEO`).
inline constexpr int32_t kSoSndTimeoNew = 67;

/// @brief Socket option toggling broadcast permission (`SO_BROADCAST`).
inline constexpr int32_t kSoBroadcast = 6;

/// @brief Socket option querying transmit buffer capacity (`SO_SNDBUF`).
inline constexpr int32_t kSoSndBuf = 7;

/// @brief Socket option querying receive buffer capacity (`SO_RCVBUF`).
inline constexpr int32_t kSoRcvBuf = 8;

/// @brief Socket option toggling keep-alive probes (`SO_KEEPALIVE`).
inline constexpr int32_t kSoKeepAlive = 9;

/// @brief Socket option querying listening state (`SO_ACCEPTCONN`).
inline constexpr int32_t kSoAcceptConn = 30;

/// @brief Socket option querying socket protocol (`SO_PROTOCOL`).
inline constexpr int32_t kSoProtocol = 38;

/// @brief Socket option querying socket address family (`SO_DOMAIN`).
inline constexpr int32_t kSoDomain = 39;

/// @brief Default guest IPv4 address for `QEMU` user-mode networking (`10.0.2.15`).
inline constexpr uint32_t kDefaultLocalIp = 0x0A00020FU;

/// @brief Default IPv4 subnet mask (`255.255.255.0`).
inline constexpr uint32_t kDefaultNetmask = 0xFFFFFF00U;

/// @brief Default IPv4 gateway address for `QEMU` user-mode networking (`10.0.2.2`).
inline constexpr uint32_t kDefaultGatewayIp = 0x0A000202U;

/// @brief Loopback IPv4 address (`127.0.0.1`).
inline constexpr uint32_t kLoopbackIp = 0x7F000001U;

/// @brief Concept defining raw Ethernet frame transport for `NetStack`.
template <typename T>
concept NetFrameDevice
    = requires(T& dev, victorios::types::Span<const uint8_t> tx, victorios::types::Span<uint8_t> rx, size_t& outLen) {
          { dev.transmitFrame(tx) } -> victorios::types::SameAs<bool>;
          { dev.receiveFrame(rx, outLen) } -> victorios::types::SameAs<bool>;
          { dev.macAddress() } -> victorios::types::SameAs<const uint8_t*>;
          { dev.isInitialized() } -> victorios::types::SameAs<bool>;
      };

/// @brief Null `NetFrameDevice` used when only loopback or `AF_UNIX` sockets run.
/// @satisfies VICTORIOS-SRV-NET-001-09
struct NullFrameDevice {
    /// @brief Reject raw Ethernet frame transmission.
    /// @param frame Unused frame span.
    /// @return Always false.
    static constexpr bool transmitFrame(victorios::types::Span<const uint8_t> frame) noexcept
    {
        (void)frame;
        return false;
    }

    /// @brief Report no pending received Ethernet frames.
    /// @param outFrame Unused destination buffer.
    /// @param outLen Zeroed output length.
    /// @return Always false.
    static constexpr bool receiveFrame(victorios::types::Span<uint8_t> outFrame, size_t& outLen) noexcept
    {
        (void)outFrame;
        outLen = 0U;
        return false;
    }

    /// @brief Return a zeroed `MAC` address placeholder.
    /// @return Pointer to six zero bytes.
    static const uint8_t* macAddress() noexcept
    {
        static constexpr uint8_t kZeroMac[6] {};
        return kZeroMac;
    }

    /// @brief Report uninitialized device state.
    /// @return Always false.
    static constexpr bool isInitialized() noexcept
    {
        return false;
    }
};

static_assert(NetFrameDevice<NullFrameDevice>, "NullFrameDevice must satisfy NetFrameDevice");

/// @brief Canonical socket address passed across Ring-3 `IPC` buffers.
/// @satisfies VICTORIOS-SRV-NET-001-09
struct NetEndpointAddr {
    /// @brief Address family (`kAfUnix` or `kAfInet`).
    uint16_t family { 0U };
    /// @brief Host-order IPv4 port number for `kAfInet`.
    uint16_t port { 0U };
    /// @brief Host-order IPv4 address for `kAfInet`.
    uint32_t ipv4 { 0U };
    /// @brief Byte length of `unixPath` excluding null terminator.
    uint32_t pathLen { 0U };
    /// @brief Null-terminated `AF_UNIX` path string.
    char unixPath[kUnixPathMax] {};
};

static_assert(sizeof(NetEndpointAddr) <= 256U, "NetEndpointAddr must fit inside SharedIpcBuffer::path");

/// @brief Lifecycle connection state of one socket slot inside `NetStack`.
/// @satisfies VICTORIOS-SRV-NET-001-09
enum class NetSocketState : uint8_t {
    /// @brief Free socket table slot.
    Unused = 0U,
    /// @brief Newly allocated unbound socket.
    Unbound = 1U,
    /// @brief Socket bound to a local port or path.
    Bound = 2U,
    /// @brief Passive stream socket accepting connections.
    Listening = 3U,
    /// @brief Active `TCP` client waiting for `SYN+ACK`.
    SynSent = 4U,
    /// @brief Connected stream or datagram socket.
    Connected = 5U,
    /// @brief Closed or torn down socket slot.
    Closed = 6U,
    /// @brief Passive `TCP` server slot completing handshake before `accept`.
    SynReceived = 7U
};

/// @brief Queued datagram entry preserving payload and sender address.
/// @satisfies VICTORIOS-SRV-NET-001-09
struct DgramPacket {
    /// @brief Sender endpoint address captured on arrival.
    NetEndpointAddr src {};
    /// @brief Valid payload byte count in `data`.
    uint16_t len { 0U };
    /// @brief Datagram payload bytes.
    uint8_t data[kMaxDgramBytes] {};
};

/// @brief Per-socket descriptor state managed by `NetStack`.
/// @satisfies VICTORIOS-SRV-NET-001-09
struct NetSocket {
    /// @brief Connection lifecycle state.
    NetSocketState state { NetSocketState::Unused };
    /// @brief Address family (`kAfUnix` or `kAfInet`).
    int32_t domain { 0 };
    /// @brief Socket type (`kSockStream` or `kSockDgram`).
    int32_t type { 0 };
    /// @brief Socket protocol identifier.
    int32_t protocol { 0 };
    /// @brief Open descriptor reference count across `dup` and `fork`.
    uint32_t refCount { 0U };
    /// @brief Bound local endpoint address.
    NetEndpointAddr localAddr {};
    /// @brief Connected peer endpoint address.
    NetEndpointAddr peerAddr {};
    /// @brief True when traffic traverses the physical `NIC` rather than loopback.
    bool isRemote { false };
    /// @brief Local loopback peer slot index, or `-1`.
    int32_t peerId { -1 };
    /// @brief Monotonic allocation generation preventing stale slot reuse peer aliasing.
    uint64_t generation { 0ULL };
    /// @brief Expected allocation generation of `peerId`.
    uint64_t peerGeneration { 0ULL };
    /// @brief True after `SHUT_RD` or `SHUT_RDWR`.
    bool readClosed { false };
    /// @brief True after `SHUT_WR` or `SHUT_RDWR`.
    bool writeClosed { false };
    /// @brief True when the peer closed or sent `FIN`.
    bool peerClosed { false };
    /// @brief Pending positive errno reported by `SO_ERROR`.
    int32_t lastError { 0 };
    /// @brief Effective user ID that created or bound this socket.
    uint32_t ownerUid { 0U };
    /// @brief `SO_REUSEADDR` option flag.
    bool reuseAddr { false };
    /// @brief `SO_BROADCAST` option flag.
    bool broadcast { false };
    /// @brief `SO_KEEPALIVE` option flag.
    bool keepAlive { false };
    /// @brief Receive timeout configured via `SO_RCVTIMEO` in milliseconds.
    uint32_t rcvTimeoutMs { 0U };
    /// @brief Send timeout configured via `SO_SNDTIMEO` in milliseconds.
    uint32_t sndTimeoutMs { 0U };
    /// @brief Configured IPv4 Time To Live (`TTL`) value.
    uint8_t ipTtl { 64U };
    /// @brief `TCP_NODELAY` option flag.
    bool tcpNoDelay { false };
    /// @brief Pending accepted child socket indices for listening sockets.
    int32_t backlog[kMaxSocketBacklog] { -1, -1, -1, -1, -1, -1, -1, -1 };
    /// @brief Count of queued entries in `backlog`.
    size_t backlogCount { 0U };
    /// @brief Circular stream receive buffer head offset.
    size_t rxHead { 0U };
    /// @brief Valid unread bytes in `rxBuf`.
    size_t rxCount { 0U };
    /// @brief Stream receive byte ring buffer.
    uint8_t rxBuf[kNetStreamBufBytes] {};
    /// @brief Circular queue of incoming datagram packets.
    DgramPacket dgrams[kMaxDgramQueue] {};
    /// @brief Head index inside `dgrams`.
    size_t dgramHead { 0U };
    /// @brief Count of queued datagrams inside `dgrams`.
    size_t dgramCount { 0U };
    /// @brief Initial `TCP` send sequence number.
    uint32_t tcpIss { 0U };
    /// @brief Next `TCP` sequence number to transmit.
    uint32_t tcpSndNxt { 0U };
    /// @brief Oldest unacknowledged `TCP` sequence number.
    uint32_t tcpSndUna { 0U };
    /// @brief Next expected incoming `TCP` sequence number.
    uint32_t tcpRcvNxt { 0U };
    /// @brief Last advertised peer `TCP` receive window.
    uint16_t tcpPeerWin { 4096U };
    /// @brief Tick timestamp of last `SYN` transmission.
    uint64_t tcpLastTxTick { 0ULL };
    /// @brief Count of `SYN` retransmission attempts.
    uint8_t tcpRetries { 0U };
};

/// @brief Neighbour `ARP` cache entry mapping one IPv4 address to a `MAC` address.
/// @satisfies VICTORIOS-SRV-NET-001-09
struct ArpEntry {
    /// @brief True when this cache slot holds a valid mapping.
    bool valid { false };
    /// @brief True when this entry is pinned (such as default gateway) against overwrite or eviction.
    bool pinned { false };
    /// @brief IPv4 address in host byte order.
    uint32_t ip { 0U };
    /// @brief Resolved 6-byte hardware `MAC` address.
    uint8_t mac[6] {};
};

/// @brief Queued outbound IPv4 packet waiting for an `ARP` reply.
/// @satisfies VICTORIOS-SRV-NET-001-09
struct PendingArpFrame {
    /// @brief True when this slot holds a pending packet.
    bool active { false };
    /// @brief Next-hop IPv4 address awaiting resolution.
    uint32_t nextHopIp { 0U };
    /// @brief Byte length of the serialised IPv4 packet.
    uint16_t ipLen { 0U };
    /// @brief Serialised IPv4 header and payload bytes.
    uint8_t ipPacket[1504] {};
};

/// @brief Shared socket state, address helpers, and validation base for `NetStack`.
/// @satisfies VICTORIOS-SRV-NET-001-09
class NetSocketBase {
public:
    /// @brief Allocate a new socket slot in `NetStack`.
    /// @param domain Address family (`kAfUnix` or `kAfInet`).
    /// @param type Socket type (`kSockStream`, `kSockDgram`, or `kSockRaw`).
    /// @param protocol Optional protocol number (`0` selects family default).
    /// @param isPrivileged True when caller holds root privileges required for `SOCK_RAW`.
    /// @param ownerUid Effective user ID owning this socket for reuse checks.
    /// @return Non-negative socket identifier, or negative errno.
    int64_t create(
        int32_t domain, int32_t type, int32_t protocol = 0, bool isPrivileged = true, uint32_t ownerUid = 0U) noexcept
    {
        int32_t resolvedProto = protocol;
        const int64_t err     = validateCreateArgs(domain, type, resolvedProto, isPrivileged);
        if (err != 0LL)
            return err;

        for (size_t i = 0U; i < kMaxNetSockets; ++i) {
            if (m_sockets[i].state != NetSocketState::Unused)
                continue;
            m_sockets[i]                  = NetSocket {};
            m_sockets[i].state            = NetSocketState::Unbound;
            m_sockets[i].domain           = domain;
            m_sockets[i].type             = type;
            m_sockets[i].protocol         = resolvedProto;
            m_sockets[i].refCount         = 1U;
            m_sockets[i].ownerUid         = ownerUid;
            m_sockets[i].generation       = m_nextSocketGen++;
            m_sockets[i].localAddr.family = static_cast<uint16_t>(domain);
            return static_cast<int64_t>(i);
        }
        return victorios::abi::kErrMFile;
    }

    /// @brief Construct an empty socket base instance.
    constexpr NetSocketBase() noexcept = default;

    /// @brief Check whether `ip` matches loopback or this host's local interface.
    /// @param ip IPv4 address in host byte order.
    /// @return True for wildcard `0.0.0.0`, `127.0.0.0/8`, or `m_localIp`.
    bool isLocalIpv4(uint32_t ip) const noexcept
    {
        return (ip == 0U) || ((ip >> 24U) == 127U) || (ip == m_localIp);
    }

    /// @brief Return whether an `ICMP` echo reply matching `id` and `seq` arrived.
    /// @param id Expected `ICMP` echo identifier.
    /// @param seq Expected `ICMP` echo sequence number.
    /// @return True when the last received echo reply matches `id` and `seq`.
    bool hasPingReply(uint16_t id, uint16_t seq) const noexcept
    {
        return m_lastPingReplyValid && (m_lastPingReplyId == id) && (m_lastPingReplySeq == seq);
    }

protected:
    /// @brief Compare two `AF_UNIX` endpoint paths for equality.
    /// @param a First endpoint address.
    /// @param b Second endpoint address.
    /// @return True when both paths match identically.
    static bool unixPathsEqual(const NetEndpointAddr& a, const NetEndpointAddr& b) noexcept
    {
        if (a.pathLen != b.pathLen)
            return false;
        for (uint32_t i = 0U; i < a.pathLen; ++i) {
            if (a.unixPath[i] != b.unixPath[i])
                return false;
        }
        return true;
    }

    /// @brief Return mutable socket pointer when `sockId` is active.
    /// @param sockId Zero-based socket identifier.
    /// @return Mutable socket pointer, or `nullptr` when unused or out of bounds.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - returns mutable pointer to internal storage
    NetSocket* getSocket(int32_t sockId) noexcept
    {
        if ((sockId < 0) || (static_cast<size_t>(sockId) >= kMaxNetSockets))
            return nullptr;
        NetSocket& sock = m_sockets[static_cast<size_t>(sockId)];
        return sock.state != NetSocketState::Unused ? &sock : nullptr;
    }

    /// @brief Return read-only pointer to an active socket slot, or nullptr.
    /// @param sockId Socket slot index.
    /// @return Constant active socket pointer, or nullptr.
    const NetSocket* getConstSocket(int32_t sockId) const noexcept
    {
        if ((sockId < 0) || (static_cast<size_t>(sockId) >= kMaxNetSockets))
            return nullptr;
        const NetSocket& sock = m_sockets[static_cast<size_t>(sockId)];
        return sock.state != NetSocketState::Unused ? &sock : nullptr;
    }

    /// @brief Return the active peer socket matching both `peerId` and `peerGeneration`.
    /// @param sock Socket referencing a peer slot.
    /// @return Matching active peer pointer, or `nullptr` on mismatch or closed peer.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - returns mutable pointer to internal storage
    NetSocket* getValidPeer(const NetSocket& sock) noexcept
    {
        NetSocket* peer = getSocket(sock.peerId);
        if ((peer == nullptr) || (sock.peerGeneration == 0ULL) || (peer->generation != sock.peerGeneration))
            return nullptr;
        return peer;
    }

    /// @brief Return the const active peer socket matching both `peerId` and `peerGeneration`.
    /// @param sock Socket referencing a peer slot.
    /// @return Matching const peer pointer, or `nullptr` on mismatch or closed peer.
    const NetSocket* getValidConstPeer(const NetSocket& sock) const noexcept
    {
        const NetSocket* peer = getConstSocket(sock.peerId);
        if ((peer == nullptr) || (sock.peerGeneration == 0ULL) || (peer->generation != sock.peerGeneration))
            return nullptr;
        return peer;
    }

    /// @brief Compare two 6-byte `MAC` addresses for equality.
    /// @param a First `MAC` address.
    /// @param b Second `MAC` address.
    /// @return True when all 6 bytes match.
    static bool macEquals(const uint8_t a[6], const uint8_t b[6]) noexcept
    {
        for (size_t i = 0U; i < 6U; ++i) {
            if (a[i] != b[i])
                return false;
        }
        return true;
    }

    /// @brief Allocate a randomized unused ephemeral port in `[49152, 65535]`.
    /// @param type Socket type (`kSockStream` or `kSockDgram`).
    /// @return Unused ephemeral port number in host byte order.
    uint16_t allocateEphemeralPort(int32_t type) noexcept
    {
        const uint16_t startOff = static_cast<uint16_t>(m_rng.nextU32() & 0x3FFFU);
        for (uint32_t tries = 0U; tries < 16384U; ++tries) {
            const uint16_t candidate = static_cast<uint16_t>(49152U + ((startOff + tries) & 0x3FFFU));
            bool inUse               = false;
            for (size_t i = 0U; i < kMaxNetSockets; ++i) {
                if ((m_sockets[i].state != NetSocketState::Unused) && (m_sockets[i].domain == kAfInet)
                    && (m_sockets[i].type == type) && (m_sockets[i].localAddr.port == candidate)) {
                    inUse = true;
                    break;
                }
            }
            if (!inUse)
                return candidate;
        }
        return static_cast<uint16_t>(49152U + startOff);
    }

    /// @brief Validate `SOCK_RAW` creation permissions and protocol selection.
    /// @param domain Address family.
    /// @param ioProtocol Input/output protocol number updated to `kIpProtoIcmp`.
    /// @param isPrivileged True when caller holds root privileges.
    /// @return Zero on success, or negative errno.
    static int64_t validateRawSocketArgs(int32_t domain, int32_t& ioProtocol, bool isPrivileged) noexcept
    {
        if (!isPrivileged)
            return victorios::abi::kErrPerm;
        if ((domain != kAfInet) || ((ioProtocol != 0) && (ioProtocol != kIpProtoIcmp)))
            return victorios::abi::kErrProtoNoSupport;
        ioProtocol = kIpProtoIcmp;
        return 0LL;
    }

    /// @brief Validate `create()` arguments and resolve default protocol numbers.
    /// @param domain Address family.
    /// @param type Socket type.
    /// @param ioProtocol Input/output protocol number.
    /// @param isPrivileged True when caller holds root privileges.
    /// @return Zero on success, or negative errno.
    static int64_t validateCreateArgs(int32_t domain, int32_t type, int32_t& ioProtocol, bool isPrivileged) noexcept
    {
        if ((domain != kAfUnix) && (domain != kAfInet))
            return victorios::abi::kErrAfNoSupport;
        if ((type != kSockStream) && (type != kSockDgram) && (type != kSockRaw))
            return victorios::abi::kErrInvalidArg;
        if (type == kSockRaw)
            return validateRawSocketArgs(domain, ioProtocol, isPrivileged);
        if (ioProtocol == 0)
            ioProtocol = (domain == kAfInet) ? (type == kSockStream ? kIpProtoTcp : kIpProtoUdp) : 0;
        return 0LL;
    }

    /// @brief Check `AF_UNIX` bind path validity and uniqueness.
    /// @param sockId Socket slot being bound.
    /// @param target Requested Unix endpoint address.
    /// @return Zero on success, or negative errno.
    int64_t validateUnixBind(int32_t sockId, const NetEndpointAddr& target) const noexcept
    {
        if ((target.pathLen == 0U) || (target.pathLen >= kUnixPathMax))
            return victorios::abi::kErrInvalidArg;
        for (size_t i = 0U; i < kMaxNetSockets; ++i) {
            if ((i != static_cast<size_t>(sockId)) && (m_sockets[i].state != NetSocketState::Unused)
                && (m_sockets[i].domain == kAfUnix) && unixPathsEqual(m_sockets[i].localAddr, target))
                return victorios::abi::kErrAddrInUse;
        }
        return 0LL;
    }

    /// @brief Check whether another `AF_INET` socket conflicts with binding `port`.
    /// @param sockId Socket slot being bound.
    /// @param sock Socket being bound.
    /// @param port Candidate local port.
    /// @param callerUid Effective user ID binding this socket.
    /// @return True when an incompatible socket already occupies `port`.
    bool hasInetPortConflict(int32_t sockId, const NetSocket& sock, uint16_t port, uint32_t callerUid) const noexcept
    {
        for (size_t i = 0U; i < kMaxNetSockets; ++i) {
            const NetSocket& other = m_sockets[i];
            if ((i == static_cast<size_t>(sockId)) || (other.state == NetSocketState::Unused)
                || (other.domain != kAfInet) || (other.type != sock.type) || (other.localAddr.port != port))
                continue;
            if ((other.state == NetSocketState::Listening) || !sock.reuseAddr || !other.reuseAddr
                || (other.ownerUid != callerUid))
                return true;
        }
        return false;
    }

    /// @brief Validate and populate an `AF_INET` bind target, assigning an ephemeral port when zero.
    /// @param sockId Socket slot being bound.
    /// @param sock Socket being bound.
    /// @param target Mutable endpoint address receiving the bound port.
    /// @param isPrivileged True when caller holds root privileges.
    /// @param callerUid Effective user ID binding this socket.
    /// @return Zero on success, or negative errno.
    int64_t prepareInetBind(
        int32_t sockId, const NetSocket& sock, NetEndpointAddr& target, bool isPrivileged, uint32_t callerUid) noexcept
    {
        if (!isLocalIpv4(target.ipv4))
            return victorios::abi::kErrAddrNotAvail;
        if (sock.type == kSockRaw) {
            target.port = 0U;
            return 0LL;
        }
        if ((target.port != 0U) && (target.port < kPrivilegedPortLimit) && !isPrivileged)
            return victorios::abi::kErrPermission;
        if (target.port == 0U)
            target.port = allocateEphemeralPort(sock.type);
        return hasInetPortConflict(sockId, sock, target.port, callerUid) ? victorios::abi::kErrAddrInUse : 0LL;
    }

    /// @brief Record default peer address on a datagram or raw socket.
    /// @param client Socket to connect.
    /// @param addr Destination peer address.
    /// @return Zero on success.
    int64_t connectConnectionless(NetSocket& client, const NetEndpointAddr& addr) noexcept
    {
        if ((client.domain == kAfInet) && (client.type == kSockDgram) && (client.localAddr.port == 0U))
            client.localAddr.port = allocateEphemeralPort(kSockDgram);
        client.peerAddr = addr;
        client.isRemote = (client.domain == kAfInet) && !isLocalIpv4(addr.ipv4);
        if (client.isRemote && (client.localAddr.ipv4 == 0U))
            client.localAddr.ipv4 = m_localIp;
        client.state = NetSocketState::Connected;
        return 0LL;
    }

    /// @brief Copy stream bytes into a local connected peer's ring buffer.
    /// @param sock Connected local stream socket.
    /// @param data Payload bytes to write.
    /// @return Bytes written, or negative errno.
    int64_t sendLocalStream(NetSocket& sock, victorios::types::Span<const uint8_t> data) noexcept
    {
        NetSocket* peer = getValidPeer(sock);
        if ((peer == nullptr) || sock.peerClosed)
            return victorios::abi::kErrPipe;
        if (data.empty())
            return 0LL;
        const size_t space = kNetStreamBufBytes - peer->rxCount;
        if (space == 0U)
            return victorios::abi::kErrAgain;
        const size_t toWrite = data.size() < space ? data.size() : space;
        for (size_t i = 0U; i < toWrite; ++i) {
            const size_t tail = (peer->rxHead + peer->rxCount) % kNetStreamBufBytes;
            peer->rxBuf[tail] = data[i];
            ++peer->rxCount;
        }
        return static_cast<int64_t>(toWrite);
    }

    /// @brief Dequeue or peek the next datagram from `sock`.
    /// @param sock Datagram or raw socket.
    /// @param outData Destination byte buffer.
    /// @param outSrc Optional sender endpoint output.
    /// @param peek True to leave the datagram queued.
    /// @return Bytes copied, zero on `EOF`, or `kErrAgain`.
    static int64_t recvDgramQueue(
        NetSocket& sock, victorios::types::Span<uint8_t> outData, NetEndpointAddr* outSrc, bool peek) noexcept
    {
        if (sock.dgramCount == 0U)
            return sock.peerClosed ? 0LL : victorios::abi::kErrAgain;
        const DgramPacket& pkt = sock.dgrams[sock.dgramHead];
        const size_t copyLen   = outData.size() < pkt.len ? outData.size() : pkt.len;
        for (size_t i = 0U; i < copyLen; ++i)
            outData[i] = pkt.data[i];
        if (outSrc != nullptr)
            *outSrc = pkt.src;
        if (!peek) {
            sock.dgramHead = (sock.dgramHead + 1U) % kMaxDgramQueue;
            --sock.dgramCount;
        }
        return static_cast<int64_t>(copyLen);
    }

    /// @brief Dequeue or peek stream bytes from `sock`.
    /// @param sock Stream socket.
    /// @param outData Destination byte buffer.
    /// @param outSrc Optional peer endpoint output.
    /// @param peek True to leave bytes queued.
    /// @return Bytes copied, zero on `EOF`, or negative errno.
    static int64_t recvStreamQueue(
        NetSocket& sock, victorios::types::Span<uint8_t> outData, NetEndpointAddr* outSrc, bool peek) noexcept
    {
        if (sock.rxCount == 0U) {
            if (sock.lastError != 0) {
                const int32_t err = sock.lastError;
                sock.lastError    = 0;
                return -static_cast<int64_t>(err);
            }
            if (sock.peerClosed)
                return 0LL;
            return sock.state == NetSocketState::Connected ? victorios::abi::kErrAgain : victorios::abi::kErrNotConn;
        }
        const size_t toRead = outData.size() < sock.rxCount ? outData.size() : sock.rxCount;
        size_t head         = sock.rxHead;
        for (size_t i = 0U; i < toRead; ++i) {
            outData[i] = sock.rxBuf[head];
            head       = (head + 1U) % kNetStreamBufBytes;
        }
        if (!peek) {
            sock.rxHead = head;
            sock.rxCount -= toRead;
        }
        if (outSrc != nullptr)
            *outSrc = sock.peerAddr;
        return static_cast<int64_t>(toRead);
    }

    /// @brief Populate `poll` readiness bits for a datagram or raw socket.
    /// @param sock Active datagram or raw socket.
    /// @param outEvents Output readiness mask updated in place.
    static void pollDgramEvents(const NetSocket& sock, uint32_t& outEvents) noexcept
    {
        if ((sock.dgramCount > 0U) || sock.peerClosed)
            outEvents = outEvents | 0x01U;
        if (!sock.writeClosed)
            outEvents = outEvents | 0x04U;
    }

    /// @brief Check whether a non-listening stream socket accepts write operations.
    /// @param sock Active stream socket.
    /// @return True when `POLLOUT` applies.
    bool isStreamWritable(const NetSocket& sock) const noexcept
    {
        if (sock.writeClosed)
            return false;
        if (sock.state != NetSocketState::Connected)
            return sock.state != NetSocketState::SynSent;
        if (sock.isRemote)
            return true;
        if (sock.peerClosed || (sock.peerId < 0))
            return false;
        const NetSocket* peer = getValidConstPeer(sock);
        return (peer != nullptr) && (peer->rxCount < kNetStreamBufBytes);
    }

    /// @brief Fixed pool of socket slots.
    NetSocket m_sockets[kMaxNetSockets] {};
    /// @brief Fixed `ARP` neighbour translation table.
    ArpEntry m_arp[kMaxArpEntries] {};
    /// @brief IPv4 addresses with pending outbound `ARP` requests.
    uint32_t m_arpRequestedIps[kMaxArpEntries] {};
    /// @brief Validity flags for `m_arpRequestedIps`.
    bool m_arpRequestedValid[kMaxArpEntries] {};
    /// @brief Round-robin eviction cursor skipping pinned `ARP` entries.
    size_t m_arpEvictCursor { 0U };
    /// @brief Pending IPv4 packets awaiting `ARP` resolution.
    PendingArpFrame m_pendingArp[kMaxPendingArpFrames] {};
    /// @brief Configured local IPv4 address.
    uint32_t m_localIp { kDefaultLocalIp };
    /// @brief Configured IPv4 subnet mask.
    uint32_t m_netmask { kDefaultNetmask };
    /// @brief Configured IPv4 default gateway address.
    uint32_t m_gatewayIp { kDefaultGatewayIp };
    /// @brief `ChaCha20` `CSPRNG` backing ephemeral ports and `TCP` `ISN` jitter.
    victorios::sys::EntropyPool m_rng {};
    /// @brief 256-bit `RFC` 6528 keyed secret for `TCP` Initial Sequence Numbers.
    uint8_t m_isnSecret[victorios::sys::kEntropyKeyBytes] {};
    /// @brief Monotonic IPv4 packet identification counter.
    uint16_t m_ipId { 1U };
    /// @brief Flag indicating a recorded `ICMP` echo reply.
    bool m_lastPingReplyValid { false };
    /// @brief Identifier of the last received `ICMP` echo reply.
    uint16_t m_lastPingReplyId { 0U };
    /// @brief Sequence number of the last received `ICMP` echo reply.
    uint16_t m_lastPingReplySeq { 0U };
    /// @brief Monotonic socket generation counter preventing stale slot reuse peer aliasing.
    uint64_t m_nextSocketGen { 1ULL };
};

} // namespace victorios::net
