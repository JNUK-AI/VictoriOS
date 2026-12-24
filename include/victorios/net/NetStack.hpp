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
concept NetFrameDevice = requires(T& dev, victorios::types::Span<const uint8_t> tx,
    victorios::types::Span<uint8_t> rx, size_t& outLen) {
    { dev.transmitFrame(tx) } -> victorios::types::SameAs<bool>;
    { dev.receiveFrame(rx, outLen) } -> victorios::types::SameAs<bool>;
    { dev.macAddress() } -> victorios::types::SameAs<const uint8_t*>;
    { dev.isInitialized() } -> victorios::types::SameAs<bool>;
};

/// @brief Null `NetFrameDevice` used when only loopback or `AF_UNIX` sockets run.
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
        static constexpr uint8_t kZeroMac[6] { };
        return kZeroMac;
    }

    /// @brief Report uninitialized device state.
    /// @return Always false.
    static constexpr bool isInitialized() noexcept { return false; }
};

static_assert(NetFrameDevice<NullFrameDevice>, "NullFrameDevice must satisfy NetFrameDevice");

/// @brief Canonical socket address passed across Ring-3 `IPC` buffers.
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
    char unixPath[kUnixPathMax] { };
};

static_assert(sizeof(NetEndpointAddr) <= 256U, "NetEndpointAddr must fit inside SharedIpcBuffer::path");

/// @brief Lifecycle connection state of one socket slot inside `NetStack`.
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
struct DgramPacket {
    /// @brief Sender endpoint address captured on arrival.
    NetEndpointAddr src { };
    /// @brief Valid payload byte count in `data`.
    uint16_t len { 0U };
    /// @brief Datagram payload bytes.
    uint8_t data[kMaxDgramBytes] { };
};

/// @brief Per-socket descriptor state managed by `NetStack`.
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
    NetEndpointAddr localAddr { };
    /// @brief Connected peer endpoint address.
    NetEndpointAddr peerAddr { };
    /// @brief True when traffic traverses the physical `NIC` rather than loopback.
    bool isRemote { false };
    /// @brief Local loopback peer slot index, or `-1`.
    int32_t peerId { -1 };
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
    uint8_t rxBuf[kNetStreamBufBytes] { };
    /// @brief Circular queue of incoming datagram packets.
    DgramPacket dgrams[kMaxDgramQueue] { };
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
struct ArpEntry {
    /// @brief True when this cache slot holds a valid mapping.
    bool valid { false };
    /// @brief True when this entry is pinned (such as default gateway) against overwrite or eviction.
    bool pinned { false };
    /// @brief IPv4 address in host byte order.
    uint32_t ip { 0U };
    /// @brief Resolved 6-byte hardware `MAC` address.
    uint8_t mac[6] { };
};

/// @brief Queued outbound IPv4 packet waiting for an `ARP` reply.
struct PendingArpFrame {
    /// @brief True when this slot holds a pending packet.
    bool active { false };
    /// @brief Next-hop IPv4 address awaiting resolution.
    uint32_t nextHopIp { 0U };
    /// @brief Byte length of the serialised IPv4 packet.
    uint16_t ipLen { 0U };
    /// @brief Serialised IPv4 header and payload bytes.
    uint8_t ipPacket[1504] { };
};

/// @brief Freestanding IPv4, `ARP`, `ICMP`, `UDP`, `TCP`, and `AF_UNIX` network stack.
class NetStack {
public:
    /// @brief Construct a `NetStack` with default `QEMU` user-mode IPv4 settings.
    constexpr NetStack() noexcept = default;

    /// @brief Reset all sockets, `ARP` entries, pending packets, and IPv4 defaults.
    void reset() noexcept
    {
        for (size_t i = 0U; i < kMaxNetSockets; ++i)
            m_sockets[i] = NetSocket { };
        for (size_t i = 0U; i < kMaxArpEntries; ++i) {
            m_arp[i] = ArpEntry { };
            m_arpRequestedIps[i] = 0U;
            m_arpRequestedValid[i] = false;
        }
        for (size_t i = 0U; i < kMaxPendingArpFrames; ++i)
            m_pendingArp[i] = PendingArpFrame { };
        m_localIp = kDefaultLocalIp;
        m_netmask = kDefaultNetmask;
        m_gatewayIp = kDefaultGatewayIp;
        m_arpEvictCursor = 0U;
        m_ipId = 1U;
        m_lastPingReplyValid = false;
        m_lastPingReplyId = 0U;
        m_lastPingReplySeq = 0U;
        (void)m_rng.fillBytes(m_isnSecret, sizeof(m_isnSecret));
    }

    /// @brief Seed the network stack `CSPRNG` and rotate the `RFC` 6528 `TCP` `ISN` secret.
    /// @param seed Fresh entropy bytes supplied by the host or kernel `getentropy()`.
    void seedEntropy(victorios::types::Span<const uint8_t> seed) noexcept
    {
        m_rng.reseedBytes(seed.data(), seed.size());
        (void)m_rng.fillBytes(m_isnSecret, sizeof(m_isnSecret));
    }

    /// @brief Configure local IPv4 address, netmask, and default gateway.
    /// @param localIp Host IPv4 address in host byte order.
    /// @param netmask Subnet mask in host byte order.
    /// @param gatewayIp Default gateway IPv4 address in host byte order.
    void configureIpv4(uint32_t localIp, uint32_t netmask, uint32_t gatewayIp) noexcept
    {
        m_localIp = localIp;
        m_netmask = netmask;
        m_gatewayIp = gatewayIp;
    }

    /// @brief Check whether `ip` matches loopback or this host's local interface.
    /// @param ip IPv4 address in host byte order.
    /// @return True for wildcard `0.0.0.0`, `127.0.0.0/8`, or `m_localIp`.
    bool isLocalIpv4(uint32_t ip) const noexcept
    {
        return ip == 0U || (ip >> 24U) == 127U || ip == m_localIp;
    }

    /// @brief Check whether an `ARP` translation exists for `ip`.
    /// @param ip Target IPv4 address in host byte order.
    /// @return True when cached in the `ARP` table.
    bool hasArpEntry(uint32_t ip) const noexcept
    {
        uint8_t dummy[6] { };
        return lookupArp(ip, dummy);
    }

    /// @brief Return whether an `ICMP` echo reply matching `id` and `seq` arrived.
    /// @param id Expected `ICMP` echo identifier.
    /// @param seq Expected `ICMP` echo sequence number.
    /// @return True when the last received echo reply matches `id` and `seq`.
    bool hasPingReply(uint16_t id, uint16_t seq) const noexcept
    {
        return m_lastPingReplyValid && m_lastPingReplyId == id && m_lastPingReplySeq == seq;
    }

    /// @brief Broadcast an `ARP` request for `targetIp` over `dev`.
    /// @tparam Dev Frame device satisfying `NetFrameDevice`.
    /// @param dev Active frame transport device.
    /// @param targetIp Target IPv4 address to resolve.
    /// @return True when the `ARP` frame transmitted cleanly.
    template <NetFrameDevice Dev>
    bool sendArpRequest(Dev& dev, uint32_t targetIp) noexcept
    {
        if (!dev.isInitialized())
            return false;
        static constexpr uint8_t kBcast[6] = { 0xFFU, 0xFFU, 0xFFU, 0xFFU, 0xFFU, 0xFFU };
        const uint8_t* mac = dev.macAddress();
        ArpPacket pkt {
            .opcode = kArpOpRequest,
            .senderMac = { mac[0], mac[1], mac[2], mac[3], mac[4], mac[5] },
            .senderIp = m_localIp,
            .targetMac = { },
            .targetIp = targetIp,
        };
        uint8_t arpBuf[kArpPacketLen] { };
        (void)encodeArp(pkt, arpBuf);
        uint8_t ethBuf[64] { };
        const size_t ethLen = encodeEthernet(kBcast, mac, kEthTypeArp, arpBuf, ethBuf);
        const bool ok = dev.transmitFrame(victorios::types::Span<const uint8_t>(ethBuf, ethLen));
        if (ok)
            recordArpRequest(targetIp);
        return ok;
    }

    /// @brief Send an `ICMP` echo request to `dstIp` over `dev`.
    /// @tparam Dev Frame device satisfying `NetFrameDevice`.
    /// @param dev Active frame transport device.
    /// @param dstIp Destination IPv4 address in host byte order.
    /// @param id Echo identifier.
    /// @param seq Echo sequence number.
    /// @return True when queued or transmitted cleanly.
    template <NetFrameDevice Dev>
    bool sendPing(Dev& dev, uint32_t dstIp, uint16_t id, uint16_t seq) noexcept
    {
        if (!dev.isInitialized())
            return false;
        m_lastPingReplyValid = false;
        const uint8_t payload[9] = { 'v', 'i', 'c', 't', 'o', 'r', 'i', 'o', 's' };
        uint8_t icmpBuf[32] { };
        const size_t icmpLen = encodeIcmpEcho(kIcmpTypeEchoRequest, id, seq, payload, icmpBuf);
        return sendIpv4Packet(dev, dstIp, kIpProtoIcmp,
            victorios::types::Span<const uint8_t>(icmpBuf, icmpLen));
    }

    /// @brief Drain incoming frames from `dev` and drive `ARP`, `ICMP`, `UDP`, and `TCP` states.
    /// @tparam Dev Frame device satisfying `NetFrameDevice`.
    /// @param dev Active frame transport device.
    /// @param nowTicks Current monotonic tick count for `TCP` retransmission checks.
    template <NetFrameDevice Dev>
    void pollRx(Dev& dev, uint64_t nowTicks) noexcept
    {
        if (dev.isInitialized()) {
            uint8_t frameBuf[1600] { };
            for (size_t count = 0U; count < 32U; ++count) {
                size_t rxLen = 0U;
                if (!dev.receiveFrame(frameBuf, rxLen))
                    break;
                EthernetView eth { };
                if (!parseEthernet(victorios::types::Span<const uint8_t>(frameBuf, rxLen), eth))
                    continue;
                if (eth.etherType == kEthTypeArp)
                    handleArp(dev, eth.payload);
                else if (eth.etherType == kEthTypeIpv4)
                    handleIpv4(dev, eth.payload, nowTicks);
            }
        }

        for (size_t i = 0U; i < kMaxNetSockets; ++i) {
            NetSocket& sock = m_sockets[i];
            if (sock.state == NetSocketState::SynReceived
                && nowTicks >= sock.tcpLastTxTick + kSynRecvTimeoutTicks) {
                sock = NetSocket { };
                continue;
            }
            if (sock.state == NetSocketState::SynSent && nowTicks >= sock.tcpLastTxTick + 50ULL) {
                if (sock.tcpRetries >= 3U) {
                    sock.lastError = 110; // ETIMEDOUT
                    sock.state = NetSocketState::Closed;
                    sock.peerClosed = true;
                } else if (dev.isInitialized()) {
                    ++sock.tcpRetries;
                    sock.tcpLastTxTick = nowTicks;
                    (void)sendTcpSegment(dev, sock.localAddr.ipv4, sock.peerAddr.ipv4,
                        sock.localAddr.port, sock.peerAddr.port, sock.tcpIss, 0U,
                        kTcpFlagSyn, victorios::types::Span<const uint8_t>());
                }
            }
        }
    }

    /// @brief Allocate a new socket slot in `NetStack`.
    /// @param domain Address family (`kAfUnix` or `kAfInet`).
    /// @param type Socket type (`kSockStream`, `kSockDgram`, or `kSockRaw`).
    /// @param protocol Optional protocol number (`0` selects family default).
    /// @param isPrivileged True when caller holds root privileges required for `SOCK_RAW`.
    /// @param ownerUid Effective user ID owning this socket for reuse checks.
    /// @return Non-negative socket identifier, or negative errno.
    int64_t create(int32_t domain, int32_t type, int32_t protocol = 0,
        bool isPrivileged = true, uint32_t ownerUid = 0U) noexcept
    {
        if (domain != kAfUnix && domain != kAfInet)
            return victorios::abi::kErrAfNoSupport;
        if (type != kSockStream && type != kSockDgram && type != kSockRaw)
            return victorios::abi::kErrInvalidArg;
        if (type == kSockRaw) {
            if (!isPrivileged)
                return victorios::abi::kErrPerm;
            if (domain != kAfInet || (protocol != 0 && protocol != kIpProtoIcmp))
                return victorios::abi::kErrProtoNoSupport;
            protocol = kIpProtoIcmp;
        } else if (protocol == 0) {
            protocol = (domain == kAfInet) ? (type == kSockStream ? kIpProtoTcp : kIpProtoUdp) : 0;
        }

        for (size_t i = 0U; i < kMaxNetSockets; ++i) {
            if (m_sockets[i].state == NetSocketState::Unused) {
                m_sockets[i] = NetSocket { };
                m_sockets[i].state = NetSocketState::Unbound;
                m_sockets[i].domain = domain;
                m_sockets[i].type = type;
                m_sockets[i].protocol = protocol;
                m_sockets[i].refCount = 1U;
                m_sockets[i].ownerUid = ownerUid;
                m_sockets[i].localAddr.family = static_cast<uint16_t>(domain);
                return static_cast<int64_t>(i);
            }
        }
        return victorios::abi::kErrMFile;
    }

    /// @brief Increment open descriptor reference count on `sockId`.
    /// @param sockId Socket identifier.
    /// @return Zero on success, or negative errno.
    int64_t addRef(int32_t sockId) noexcept
    {
        NetSocket* sock = getSocket(sockId);
        if (sock == nullptr)
            return victorios::abi::kErrBadCap;
        ++sock->refCount;
        return 0LL;
    }

    /// @brief Decrement reference count and close `sockId` when it reaches zero.
    /// @tparam Dev Frame device satisfying `NetFrameDevice`.
    /// @param dev Active frame transport device.
    /// @param sockId Socket identifier.
    template <NetFrameDevice Dev>
    void release(Dev& dev, int32_t sockId) noexcept
    {
        NetSocket* sock = getSocket(sockId);
        if (sock == nullptr)
            return;
        if (sock->refCount > 1U) {
            --sock->refCount;
            return;
        }
        closeImmediate(dev, sockId);
    }

    /// @brief Bind `sockId` to a local `AF_INET` port or `AF_UNIX` path.
    /// @param sockId Socket identifier.
    /// @param addr Requested local address.
    /// @param outBound Output bound address with any ephemeral port populated.
    /// @param isPrivileged True when caller holds root privileges for ports below `1024`.
    /// @param callerUid Effective user ID binding this socket.
    /// @return Zero on success, or negative errno.
    int64_t bind(int32_t sockId, const NetEndpointAddr& addr, NetEndpointAddr& outBound,
        bool isPrivileged = true, uint32_t callerUid = 0U) noexcept
    {
        NetSocket* sock = getSocket(sockId);
        if (sock == nullptr)
            return victorios::abi::kErrBadCap;
        if (addr.family != static_cast<uint16_t>(sock->domain))
            return victorios::abi::kErrAfNoSupport;

        NetEndpointAddr target = addr;
        if (sock->domain == kAfUnix) {
            if (target.pathLen == 0U || target.pathLen >= kUnixPathMax)
                return victorios::abi::kErrInvalidArg;
            for (size_t i = 0U; i < kMaxNetSockets; ++i) {
                if (i != static_cast<size_t>(sockId) && m_sockets[i].state != NetSocketState::Unused
                    && m_sockets[i].domain == kAfUnix
                    && unixPathsEqual(m_sockets[i].localAddr, target))
                    return victorios::abi::kErrAddrInUse;
            }
        } else {
            if (!isLocalIpv4(target.ipv4))
                return victorios::abi::kErrAddrNotAvail;
            if (sock->type == kSockRaw) {
                target.port = 0U;
            } else {
                if (target.port != 0U && target.port < kPrivilegedPortLimit && !isPrivileged)
                    return victorios::abi::kErrPermission;
                if (target.port == 0U)
                    target.port = allocateEphemeralPort(sock->type);
                for (size_t i = 0U; i < kMaxNetSockets; ++i) {
                    if (i != static_cast<size_t>(sockId) && m_sockets[i].state != NetSocketState::Unused
                        && m_sockets[i].domain == kAfInet && m_sockets[i].type == sock->type
                        && m_sockets[i].localAddr.port == target.port
                        && (m_sockets[i].state == NetSocketState::Listening || !sock->reuseAddr
                            || !m_sockets[i].reuseAddr || m_sockets[i].ownerUid != callerUid)) {
                        return victorios::abi::kErrAddrInUse;
                    }
                }
            }
        }

        sock->localAddr = target;
        sock->ownerUid = callerUid;
        sock->state = NetSocketState::Bound;
        outBound = target;
        return 0LL;
    }

    /// @brief Transition a bound stream socket into passive listening mode.
    /// @param sockId Socket identifier.
    /// @return Zero on success, or negative errno.
    int64_t listen(int32_t sockId) noexcept
    {
        NetSocket* sock = getSocket(sockId);
        if (sock == nullptr)
            return victorios::abi::kErrBadCap;
        if (sock->type != kSockStream)
            return victorios::abi::kErrOpNotSupp;
        if (sock->domain == kAfInet && sock->localAddr.port == 0U)
            sock->localAddr.port = allocateEphemeralPort(sock->type);
        if (sock->domain == kAfUnix && sock->localAddr.pathLen == 0U)
            return victorios::abi::kErrInvalidArg;
        sock->state = NetSocketState::Listening;
        return 0LL;
    }

    /// @brief Dequeue the next pending connection from a listening socket.
    /// @param listenerId Listening socket identifier.
    /// @param outPeer Output connected peer endpoint address.
    /// @return Accepted child socket identifier, `kErrAgain`, or negative errno.
    int64_t accept(int32_t listenerId, NetEndpointAddr& outPeer) noexcept
    {
        NetSocket* listener = getSocket(listenerId);
        if (listener == nullptr)
            return victorios::abi::kErrBadCap;
        if (listener->type != kSockStream)
            return victorios::abi::kErrOpNotSupp;
        if (listener->state != NetSocketState::Listening)
            return victorios::abi::kErrInvalidArg;
        if (listener->backlogCount == 0U)
            return victorios::abi::kErrAgain;

        const int32_t acceptedId = listener->backlog[0];
        for (size_t i = 0U; i + 1U < listener->backlogCount; ++i)
            listener->backlog[i] = listener->backlog[i + 1U];
        listener->backlog[--listener->backlogCount] = -1;
        outPeer = m_sockets[static_cast<size_t>(acceptedId)].peerAddr;
        return static_cast<int64_t>(acceptedId);
    }

    /// @brief Connect a socket to a local loopback, `AF_UNIX`, or remote IPv4 peer.
    /// @tparam Dev Frame device satisfying `NetFrameDevice`.
    /// @param dev Active frame transport device.
    /// @param sockId Client socket identifier.
    /// @param addr Destination peer address.
    /// @param nowTicks Current monotonic tick count.
    /// @return Zero on immediate connect, `kErrInProgress` for remote `TCP`, or negative errno.
    template <NetFrameDevice Dev>
    int64_t connect(Dev& dev, int32_t sockId, const NetEndpointAddr& addr, uint64_t nowTicks) noexcept
    {
        NetSocket* client = getSocket(sockId);
        if (client == nullptr)
            return victorios::abi::kErrBadCap;
        if (addr.family != static_cast<uint16_t>(client->domain))
            return victorios::abi::kErrAfNoSupport;

        if (client->type == kSockDgram || client->type == kSockRaw) {
            if (client->domain == kAfInet && client->type == kSockDgram
                && client->localAddr.port == 0U)
                client->localAddr.port = allocateEphemeralPort(kSockDgram);
            client->peerAddr = addr;
            client->isRemote = (client->domain == kAfInet) && !isLocalIpv4(addr.ipv4);
            if (client->isRemote && client->localAddr.ipv4 == 0U)
                client->localAddr.ipv4 = m_localIp;
            client->state = NetSocketState::Connected;
            return 0LL;
        }

        if (client->state == NetSocketState::Connected)
            return victorios::abi::kErrIsConn;
        if (client->state == NetSocketState::SynSent)
            return victorios::abi::kErrAlready;

        const bool localTarget = (client->domain == kAfUnix) || isLocalIpv4(addr.ipv4);
        if (localTarget)
            return connectLocalStream(sockId, addr);

        if (!dev.isInitialized())
            return victorios::abi::kErrNetUnreach;
        if (addr.port == 0U)
            return victorios::abi::kErrConnRefused;

        if (client->localAddr.port == 0U)
            client->localAddr.port = allocateEphemeralPort(kSockStream);
        client->localAddr.ipv4 = m_localIp;
        client->peerAddr = addr;
        client->isRemote = true;
        client->state = NetSocketState::SynSent;
        client->lastError = 0;
        client->peerClosed = false;
        client->tcpIss = generateTcpIsn(client->localAddr.ipv4, client->peerAddr.ipv4,
            client->localAddr.port, client->peerAddr.port, nowTicks);
        client->tcpSndUna = client->tcpIss;
        client->tcpSndNxt = client->tcpIss + 1U;
        client->tcpRcvNxt = 0U;
        client->tcpLastTxTick = nowTicks;
        client->tcpRetries = 0U;

        if (!sendTcpSegment(dev, client->localAddr.ipv4, client->peerAddr.ipv4,
                client->localAddr.port, client->peerAddr.port, client->tcpIss, 0U,
                kTcpFlagSyn, victorios::types::Span<const uint8_t>())) {
            client->state = NetSocketState::Unbound;
            return victorios::abi::kErrNetUnreach;
        }
        return victorios::abi::kErrInProgress;
    }

    /// @brief Create a pre-connected local `AF_UNIX` socket pair (`socketpair`).
    /// @param domain Address family (must equal `kAfUnix`).
    /// @param type Socket type (`kSockStream` or `kSockDgram`).
    /// @param outA First socket identifier.
    /// @param outB Second socket identifier.
    /// @return Zero on success, or negative errno.
    int64_t createPair(int32_t domain, int32_t type, int32_t& outA, int32_t& outB) noexcept
    {
        if (domain != kAfUnix)
            return victorios::abi::kErrAfNoSupport;
        if (type != kSockStream && type != kSockDgram)
            return victorios::abi::kErrOpNotSupp;
        const int64_t a = create(domain, type, 0, false);
        if (a < 0LL)
            return a;
        const int64_t b = create(domain, type, 0, false);
        if (b < 0LL) {
            m_sockets[static_cast<size_t>(a)] = NetSocket { };
            return b;
        }
        outA = static_cast<int32_t>(a);
        outB = static_cast<int32_t>(b);
        m_sockets[static_cast<size_t>(outA)].state = NetSocketState::Connected;
        m_sockets[static_cast<size_t>(outA)].peerId = outB;
        m_sockets[static_cast<size_t>(outA)].peerAddr.family = static_cast<uint16_t>(domain);
        m_sockets[static_cast<size_t>(outB)].state = NetSocketState::Connected;
        m_sockets[static_cast<size_t>(outB)].peerId = outA;
        m_sockets[static_cast<size_t>(outB)].peerAddr.family = static_cast<uint16_t>(domain);
        return 0LL;
    }

    /// @brief Transmit stream or datagram payload bytes through `sockId`.
    /// @tparam Dev Frame device satisfying `NetFrameDevice`.
    /// @param dev Active frame transport device.
    /// @param sockId Sender socket identifier.
    /// @param data Payload byte span.
    /// @param dstAddr Optional explicit destination address for `SOCK_DGRAM`.
    /// @return Bytes accepted or transmitted, or negative errno.
    template <NetFrameDevice Dev>
    int64_t sendTo(Dev& dev, int32_t sockId, victorios::types::Span<const uint8_t> data,
        const NetEndpointAddr* dstAddr) noexcept
    {
        NetSocket* sock = getSocket(sockId);
        if (sock == nullptr)
            return victorios::abi::kErrBadCap;
        if (sock->writeClosed)
            return victorios::abi::kErrPipe;
        if (data.size() > 0U && data.data() == nullptr)
            return victorios::abi::kErrFault;

        if (sock->type == kSockDgram)
            return sendDgram(dev, *sock, data, dstAddr);
        if (sock->type == kSockRaw)
            return sendRawIcmp(dev, *sock, data, dstAddr);

        if (sock->state == NetSocketState::SynSent)
            return victorios::abi::kErrAgain;
        if (sock->state != NetSocketState::Connected)
            return victorios::abi::kErrNotConn;

        if (!sock->isRemote) {
            NetSocket* peer = getSocket(sock->peerId);
            if (peer == nullptr || sock->peerClosed)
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

        if (!dev.isInitialized())
            return victorios::abi::kErrNetUnreach;
        if (data.empty())
            return 0LL;
        const size_t chunk = data.size() < kMaxTcpMss ? data.size() : kMaxTcpMss;
        if (!sendTcpSegment(dev, sock->localAddr.ipv4, sock->peerAddr.ipv4,
                sock->localAddr.port, sock->peerAddr.port, sock->tcpSndNxt, sock->tcpRcvNxt,
                kTcpFlagPsh | kTcpFlagAck, data.subspan(0U, chunk))) {
            return victorios::abi::kErrNetUnreach;
        }
        sock->tcpSndNxt += static_cast<uint32_t>(chunk);
        return static_cast<int64_t>(chunk);
    }

    /// @brief Receive queued stream bytes or the next datagram packet from `sockId`.
    /// @param sockId Receiver socket identifier.
    /// @param outData Destination byte buffer.
    /// @param outSrc Optional output pointer populated with sender address.
    /// @param peek True when `MSG_PEEK` leaves bytes queued.
    /// @return Bytes copied, `0` on `EOF`, `kErrAgain` when idle, or negative errno.
    int64_t recvFrom(int32_t sockId, victorios::types::Span<uint8_t> outData,
        NetEndpointAddr* outSrc, bool peek = false) noexcept
    {
        NetSocket* sock = getSocket(sockId);
        if (sock == nullptr)
            return victorios::abi::kErrBadCap;
        if (outData.size() > 0U && outData.data() == nullptr)
            return victorios::abi::kErrFault;
        if (sock->readClosed)
            return 0LL;

        if (sock->type == kSockDgram || sock->type == kSockRaw) {
            if (sock->dgramCount == 0U)
                return sock->peerClosed ? 0LL : victorios::abi::kErrAgain;
            const DgramPacket& pkt = sock->dgrams[sock->dgramHead];
            const size_t copyLen = outData.size() < pkt.len ? outData.size() : pkt.len;
            for (size_t i = 0U; i < copyLen; ++i)
                outData[i] = pkt.data[i];
            if (outSrc != nullptr)
                *outSrc = pkt.src;
            if (!peek) {
                sock->dgramHead = (sock->dgramHead + 1U) % kMaxDgramQueue;
                --sock->dgramCount;
            }
            return static_cast<int64_t>(copyLen);
        }

        if (sock->rxCount == 0U) {
            if (sock->lastError != 0) {
                const int32_t err = sock->lastError;
                sock->lastError = 0;
                return -static_cast<int64_t>(err);
            }
            if (sock->peerClosed)
                return 0LL;
            return sock->state == NetSocketState::Connected
                ? victorios::abi::kErrAgain
                : victorios::abi::kErrNotConn;
        }

        const size_t toRead = outData.size() < sock->rxCount ? outData.size() : sock->rxCount;
        size_t head = sock->rxHead;
        for (size_t i = 0U; i < toRead; ++i) {
            outData[i] = sock->rxBuf[head];
            head = (head + 1U) % kNetStreamBufBytes;
        }
        if (!peek) {
            sock->rxHead = head;
            sock->rxCount -= toRead;
        }
        if (outSrc != nullptr)
            *outSrc = sock->peerAddr;
        return static_cast<int64_t>(toRead);
    }

    /// @brief Shut down read, write, or both halves of `sockId`.
    /// @tparam Dev Frame device satisfying `NetFrameDevice`.
    /// @param dev Active frame transport device.
    /// @param sockId Socket identifier.
    /// @param how Shutdown mode (`kShutRd`, `kShutWr`, or `kShutRdWr`).
    /// @return Zero on success, or negative errno.
    template <NetFrameDevice Dev>
    int64_t shutdown(Dev& dev, int32_t sockId, int32_t how) noexcept
    {
        if (how != kShutRd && how != kShutWr && how != kShutRdWr)
            return victorios::abi::kErrInvalidArg;
        NetSocket* sock = getSocket(sockId);
        if (sock == nullptr)
            return victorios::abi::kErrBadCap;

        if (how == kShutRd || how == kShutRdWr)
            sock->readClosed = true;
        if (how == kShutWr || how == kShutRdWr) {
            const bool firstWriteClose = !sock->writeClosed;
            sock->writeClosed = true;
            if (!sock->isRemote && sock->peerId >= 0) {
                NetSocket* peer = getSocket(sock->peerId);
                if (peer != nullptr)
                    peer->peerClosed = true;
            } else if (firstWriteClose && sock->isRemote && sock->state == NetSocketState::Connected
                && dev.isInitialized()) {
                (void)sendTcpSegment(dev, sock->localAddr.ipv4, sock->peerAddr.ipv4,
                    sock->localAddr.port, sock->peerAddr.port, sock->tcpSndNxt, sock->tcpRcvNxt,
                    kTcpFlagFin | kTcpFlagAck, victorios::types::Span<const uint8_t>());
                sock->tcpSndNxt += 1U;
            }
        }
        return 0LL;
    }

    /// @brief Test whether `sockId` can receive traffic from the hardware `NIC`.
    /// @param sockId Socket identifier to inspect.
    /// @return True when polling hardware `RX` is needed, or false for local sockets.
    bool needsHardwareRx(int32_t sockId) const noexcept
    {
        if (sockId < 0 || static_cast<size_t>(sockId) >= kMaxNetSockets)
            return false;
        const NetSocket& sock = m_sockets[static_cast<size_t>(sockId)];
        if (sock.state == NetSocketState::Unused || sock.domain != kAfInet)
            return false;
        if (sock.peerId >= 0 || sock.localAddr.ipv4 == kLoopbackIp)
            return false;
        return true;
    }

    /// @brief Query POSIX `poll` readiness bitmask for `sockId`.
    /// @param sockId Socket identifier.
    /// @param outEvents Output readiness bits (`0x01=POLLIN`, `0x04=POLLOUT`, `0x08=POLLERR`, `0x10=POLLHUP`).
    /// @return Zero on success, or `kErrBadCap` when invalid.
    int64_t pollEvents(int32_t sockId, uint32_t& outEvents) const noexcept
    {
        outEvents = 0U;
        if (sockId < 0 || static_cast<size_t>(sockId) >= kMaxNetSockets
            || m_sockets[static_cast<size_t>(sockId)].state == NetSocketState::Unused) {
            return victorios::abi::kErrBadCap;
        }
        const NetSocket& sock = m_sockets[static_cast<size_t>(sockId)];
        if (sock.state == NetSocketState::Listening) {
            if (sock.backlogCount > 0U)
                outEvents |= 0x01U;
            return 0LL;
        }
        if (sock.lastError != 0)
            outEvents |= 0x08U | 0x01U | 0x04U;
        if (sock.type == kSockDgram || sock.type == kSockRaw) {
            if (sock.dgramCount > 0U || sock.peerClosed)
                outEvents |= 0x01U;
            if (!sock.writeClosed)
                outEvents |= 0x04U;
            return 0LL;
        }
        if (sock.rxCount > 0U || sock.peerClosed)
            outEvents |= 0x01U;
        if (sock.peerClosed)
            outEvents |= 0x10U;
        if (sock.state == NetSocketState::Connected) {
            if (!sock.isRemote && sock.peerId >= 0) {
                const NetSocket& peer = m_sockets[static_cast<size_t>(sock.peerId)];
                if (!sock.peerClosed && !sock.writeClosed && peer.rxCount < kNetStreamBufBytes)
                    outEvents |= 0x04U;
            } else if (sock.isRemote && !sock.writeClosed) {
                outEvents |= 0x04U;
            }
        } else if (sock.state != NetSocketState::SynSent && !sock.writeClosed) {
            outEvents |= 0x04U;
        }
        return 0LL;
    }

    /// @brief Query local bound address for `sockId`.
    /// @param sockId Socket identifier.
    /// @param outAddr Output local endpoint address.
    /// @return Zero on success, or negative errno.
    int64_t getSockName(int32_t sockId, NetEndpointAddr& outAddr) const noexcept
    {
        if (sockId < 0 || static_cast<size_t>(sockId) >= kMaxNetSockets
            || m_sockets[static_cast<size_t>(sockId)].state == NetSocketState::Unused) {
            return victorios::abi::kErrBadCap;
        }
        outAddr = m_sockets[static_cast<size_t>(sockId)].localAddr;
        if (outAddr.family == static_cast<uint16_t>(kAfInet) && outAddr.ipv4 == 0U
            && m_sockets[static_cast<size_t>(sockId)].state == NetSocketState::Connected) {
            outAddr.ipv4 = m_sockets[static_cast<size_t>(sockId)].isRemote ? m_localIp : kLoopbackIp;
        }
        return 0LL;
    }

    /// @brief Query connected peer address for `sockId`.
    /// @param sockId Socket identifier.
    /// @param outAddr Output peer endpoint address.
    /// @return Zero on success, or `kErrNotConn` when unconnected.
    int64_t getPeerName(int32_t sockId, NetEndpointAddr& outAddr) const noexcept
    {
        if (sockId < 0 || static_cast<size_t>(sockId) >= kMaxNetSockets
            || m_sockets[static_cast<size_t>(sockId)].state == NetSocketState::Unused) {
            return victorios::abi::kErrBadCap;
        }
        const NetSocket& sock = m_sockets[static_cast<size_t>(sockId)];
        if (sock.state != NetSocketState::Connected)
            return victorios::abi::kErrNotConn;
        outAddr = sock.peerAddr;
        return 0LL;
    }

    /// @brief Read an integer or millisecond-timeout socket option.
    /// @param sockId Socket identifier.
    /// @param level Protocol level (`kSolSocket`, `kIpProtoIp`, or `kIpProtoTcp`).
    /// @param optName Option identifier (`kSo*`, `kIpTtl`, or `kTcpNoDelay`).
    /// @param outValue Output option integer value.
    /// @return Zero on success, or negative errno.
    int64_t getSockOpt(int32_t sockId, int32_t level, int32_t optName, int32_t& outValue) noexcept
    {
        NetSocket* sock = getSocket(sockId);
        if (sock == nullptr)
            return victorios::abi::kErrBadCap;
        if (level == kIpProtoIp) {
            if (optName == kIpTtl) {
                outValue = static_cast<int32_t>(sock->ipTtl);
                return 0LL;
            }
            return victorios::abi::kErrNoProtoOpt;
        }
        if (level == kIpProtoTcp) {
            if (optName == kTcpNoDelay) {
                outValue = sock->tcpNoDelay ? 1 : 0;
                return 0LL;
            }
            return victorios::abi::kErrNoProtoOpt;
        }
        if (level != kSolSocket)
            return victorios::abi::kErrNoProtoOpt;

        switch (optName) {
        case kSoType:
            outValue = sock->type;
            return 0LL;
        case kSoDomain:
            outValue = sock->domain;
            return 0LL;
        case kSoProtocol:
            outValue = sock->protocol;
            return 0LL;
        case kSoAcceptConn:
            outValue = (sock->state == NetSocketState::Listening) ? 1 : 0;
            return 0LL;
        case kSoError:
            outValue = sock->lastError;
            sock->lastError = 0;
            return 0LL;
        case kSoReuseAddr:
            outValue = sock->reuseAddr ? 1 : 0;
            return 0LL;
        case kSoBroadcast:
            outValue = sock->broadcast ? 1 : 0;
            return 0LL;
        case kSoKeepAlive:
            outValue = sock->keepAlive ? 1 : 0;
            return 0LL;
        case kSoRcvTimeoOld:
        case kSoRcvTimeoNew:
            outValue = static_cast<int32_t>(sock->rcvTimeoutMs);
            return 0LL;
        case kSoSndTimeoOld:
        case kSoSndTimeoNew:
            outValue = static_cast<int32_t>(sock->sndTimeoutMs);
            return 0LL;
        case kSoSndBuf:
        case kSoRcvBuf:
            outValue = static_cast<int32_t>(kNetStreamBufBytes);
            return 0LL;
        default:
            return victorios::abi::kErrNoProtoOpt;
        }
    }

    /// @brief Return configured `SO_RCVTIMEO` timeout in milliseconds for `sockId`.
    /// @param sockId Socket descriptor index inside the network stack.
    /// @return Receive timeout milliseconds, or `0` when unset or invalid.
    uint32_t getRcvTimeoutMs(int32_t sockId) const noexcept
    {
        if (sockId < 0 || static_cast<size_t>(sockId) >= kMaxNetSockets)
            return 0U;
        const NetSocket& sock = m_sockets[static_cast<size_t>(sockId)];
        return sock.state != NetSocketState::Unused ? sock.rcvTimeoutMs : 0U;
    }

    /// @brief Update a socket option under `SOL_SOCKET`, `IPPROTO_IP`, or `IPPROTO_TCP`.
    /// @param sockId Socket identifier.
    /// @param level Protocol level (`kSolSocket`, `kIpProtoIp`, or `kIpProtoTcp`).
    /// @param optName Option identifier (`kSo*`, `kIpTtl`, or `kTcpNoDelay`).
    /// @param value Option integer value.
    /// @return Zero on success, or negative errno.
    int64_t setSockOpt(int32_t sockId, int32_t level, int32_t optName, int32_t value) noexcept
    {
        NetSocket* sock = getSocket(sockId);
        if (sock == nullptr)
            return victorios::abi::kErrBadCap;
        if (level == kIpProtoIp) {
            if (optName == kIpTtl) {
                if (value < 1 || value > 255)
                    return victorios::abi::kErrInvalidArg;
                sock->ipTtl = static_cast<uint8_t>(value);
                return 0LL;
            }
            return victorios::abi::kErrNoProtoOpt;
        }
        if (level == kIpProtoTcp) {
            if (optName == kTcpNoDelay) {
                sock->tcpNoDelay = (value != 0);
                return 0LL;
            }
            return victorios::abi::kErrNoProtoOpt;
        }
        if (level != kSolSocket)
            return victorios::abi::kErrNoProtoOpt;

        switch (optName) {
        case kSoReuseAddr:
            sock->reuseAddr = (value != 0);
            return 0LL;
        case kSoBroadcast:
            sock->broadcast = (value != 0);
            return 0LL;
        case kSoKeepAlive:
            sock->keepAlive = (value != 0);
            return 0LL;
        case kSoRcvTimeoOld:
        case kSoRcvTimeoNew:
            if (value < 0)
                return victorios::abi::kErrInvalidArg;
            sock->rcvTimeoutMs = static_cast<uint32_t>(value);
            return 0LL;
        case kSoSndTimeoOld:
        case kSoSndTimeoNew:
            if (value < 0)
                return victorios::abi::kErrInvalidArg;
            sock->sndTimeoutMs = static_cast<uint32_t>(value);
            return 0LL;
        case kSoSndBuf:
        case kSoRcvBuf:
            return 0LL;
        default:
            return victorios::abi::kErrNoProtoOpt;
        }
    }

private:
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
    NetSocket* getSocket(int32_t sockId) noexcept
    {
        if (sockId < 0 || static_cast<size_t>(sockId) >= kMaxNetSockets)
            return nullptr;
        NetSocket& sock = m_sockets[static_cast<size_t>(sockId)];
        return sock.state != NetSocketState::Unused ? &sock : nullptr;
    }

    /// @brief Generate an `RFC` 6528 keyed `ChaCha20` `TCP` Initial Sequence Number (`ISN`).
    /// @param localIp Local IPv4 address in host byte order.
    /// @param remoteIp Remote IPv4 address in host byte order.
    /// @param localPort Local `TCP` port in host byte order.
    /// @param remotePort Remote `TCP` port in host byte order.
    /// @param nowTicks Current monotonic tick count.
    /// @return Unpredictable 32-bit `TCP` initial sequence number.
    uint32_t generateTcpIsn(uint32_t localIp, uint32_t remoteIp, uint16_t localPort,
        uint16_t remotePort, uint64_t nowTicks) noexcept
    {
        uint32_t keyWords[8] { };
        for (size_t w = 0U; w < 8U; ++w) {
            const size_t b = w * 4U;
            keyWords[w] = static_cast<uint32_t>(m_isnSecret[b])
                | (static_cast<uint32_t>(m_isnSecret[b + 1U]) << 8U)
                | (static_cast<uint32_t>(m_isnSecret[b + 2U]) << 16U)
                | (static_cast<uint32_t>(m_isnSecret[b + 3U]) << 24U);
        }
        const uint32_t nonce[3] {
            localIp,
            remoteIp,
            (static_cast<uint32_t>(localPort) << 16U) | static_cast<uint32_t>(remotePort),
        };
        uint8_t block[victorios::sys::kChaChaBlockBytes] { };
        victorios::sys::EntropyPool::chacha20Block(keyWords, 0U, nonce, block);
        const uint32_t prf = static_cast<uint32_t>(block[0])
            | (static_cast<uint32_t>(block[1]) << 8U)
            | (static_cast<uint32_t>(block[2]) << 16U)
            | (static_cast<uint32_t>(block[3]) << 24U);
        return prf + static_cast<uint32_t>(nowTicks * 25000ULL)
            + (m_rng.nextU32() & 0xFFFFU);
    }

    /// @brief Allocate a randomized unused ephemeral port in `[49152, 65535]`.
    /// @param type Socket type (`kSockStream` or `kSockDgram`).
    /// @return Unused ephemeral port number in host byte order.
    uint16_t allocateEphemeralPort(int32_t type) noexcept
    {
        const uint16_t startOff = static_cast<uint16_t>(m_rng.nextU32() & 0x3FFFU);
        for (uint32_t tries = 0U; tries < 16384U; ++tries) {
            const uint16_t candidate
                = static_cast<uint16_t>(49152U + ((startOff + tries) & 0x3FFFU));
            bool inUse = false;
            for (size_t i = 0U; i < kMaxNetSockets; ++i) {
                if (m_sockets[i].state != NetSocketState::Unused && m_sockets[i].domain == kAfInet
                    && m_sockets[i].type == type && m_sockets[i].localAddr.port == candidate) {
                    inUse = true;
                    break;
                }
            }
            if (!inUse)
                return candidate;
        }
        return static_cast<uint16_t>(49152U + startOff);
    }

    /// @brief Compute the next-hop IPv4 address for routing `dstIp`.
    /// @param dstIp Target IPv4 address in host byte order.
    /// @return Direct destination IPv4 or default gateway IPv4.
    uint32_t nextHopFor(uint32_t dstIp) const noexcept
    {
        if ((dstIp & m_netmask) == (m_localIp & m_netmask))
            return dstIp;
        return m_gatewayIp;
    }

    /// @brief Look up a cached `MAC` address for `ip`.
    /// @param ip Target IPv4 address in host byte order.
    /// @param outMac Destination 6-byte `MAC` buffer.
    /// @return True when an `ARP` entry matched `ip`.
    bool lookupArp(uint32_t ip, uint8_t outMac[6]) const noexcept
    {
        for (size_t i = 0U; i < kMaxArpEntries; ++i) {
            if (m_arp[i].valid && m_arp[i].ip == ip) {
                for (size_t j = 0U; j < 6U; ++j)
                    outMac[j] = m_arp[i].mac[j];
                return true;
            }
        }
        return false;
    }

    /// @brief Record an outbound `ARP` request target IPv4 address to validate replies.
    /// @param targetIp Target IPv4 address queried on the link.
    void recordArpRequest(uint32_t targetIp) noexcept
    {
        size_t slot = kMaxArpEntries;
        for (size_t i = 0U; i < kMaxArpEntries; ++i) {
            if (m_arpRequestedValid[i] && m_arpRequestedIps[i] == targetIp)
                return;
            if (!m_arpRequestedValid[i] && slot == kMaxArpEntries)
                slot = i;
        }
        if (slot == kMaxArpEntries)
            slot = 0U;
        m_arpRequestedValid[slot] = true;
        m_arpRequestedIps[slot] = targetIp;
    }

    /// @brief Consume a pending outbound `ARP` request record matching `senderIp`.
    /// @param senderIp Sender IPv4 address of an incoming `ARP` reply.
    /// @return True when an outstanding request matched `senderIp`.
    bool consumeArpRequest(uint32_t senderIp) noexcept
    {
        for (size_t i = 0U; i < kMaxArpEntries; ++i) {
            if (m_arpRequestedValid[i] && m_arpRequestedIps[i] == senderIp) {
                m_arpRequestedValid[i] = false;
                m_arpRequestedIps[i] = 0U;
                return true;
            }
        }
        return false;
    }

    /// @brief Insert or update an `ARP` cache mapping and flush matching queued packets.
    /// @tparam Dev Frame device satisfying `NetFrameDevice`.
    /// @param dev Active frame transport device.
    /// @param ip Learned IPv4 address in host byte order.
    /// @param mac Learned 6-byte `MAC` address.
    /// @param pinEntry True to pin this entry against overwrite and eviction.
    template <NetFrameDevice Dev>
    void learnArpAndFlush(Dev& dev, uint32_t ip, const uint8_t mac[6],
        bool pinEntry = false) noexcept
    {
        size_t slot = kMaxArpEntries;
        for (size_t i = 0U; i < kMaxArpEntries; ++i) {
            if (m_arp[i].valid && m_arp[i].ip == ip) {
                if (m_arp[i].pinned) {
                    bool sameMac = true;
                    for (size_t j = 0U; j < 6U; ++j) {
                        if (m_arp[i].mac[j] != mac[j]) {
                            sameMac = false;
                            break;
                        }
                    }
                    if (!sameMac)
                        return;
                }
                slot = i;
                break;
            }
            if (!m_arp[i].valid && slot == kMaxArpEntries)
                slot = i;
        }
        if (slot == kMaxArpEntries) {
            for (size_t tries = 0U; tries < kMaxArpEntries; ++tries) {
                const size_t cand = (m_arpEvictCursor + tries) % kMaxArpEntries;
                if (!m_arp[cand].pinned) {
                    slot = cand;
                    m_arpEvictCursor = (cand + 1U) % kMaxArpEntries;
                    break;
                }
            }
            if (slot == kMaxArpEntries)
                return;
        }
        m_arp[slot].valid = true;
        m_arp[slot].pinned = m_arp[slot].pinned || pinEntry;
        m_arp[slot].ip = ip;
        for (size_t j = 0U; j < 6U; ++j)
            m_arp[slot].mac[j] = mac[j];

        for (size_t i = 0U; i < kMaxPendingArpFrames; ++i) {
            if (m_pendingArp[i].active && m_pendingArp[i].nextHopIp == ip) {
                uint8_t ethBuf[1536] { };
                const size_t ethLen = encodeEthernet(mac, dev.macAddress(), kEthTypeIpv4,
                    victorios::types::Span<const uint8_t>(m_pendingArp[i].ipPacket, m_pendingArp[i].ipLen),
                    ethBuf);
                if (ethLen > 0U)
                    (void)dev.transmitFrame(victorios::types::Span<const uint8_t>(ethBuf, ethLen));
                m_pendingArp[i].active = false;
            }
        }
    }

    /// @brief Encode and transmit an IPv4 packet or queue it pending `ARP` resolution.
    /// @tparam Dev Frame device satisfying `NetFrameDevice`.
    /// @param dev Active frame transport device.
    /// @param dstIp Destination IPv4 address in host byte order.
    /// @param proto Encapsulated IPv4 protocol number.
    /// @param payload Upper-layer payload bytes.
    /// @return True when sent immediately or queued behind an `ARP` request.
    template <NetFrameDevice Dev>
    bool sendIpv4Packet(Dev& dev, uint32_t dstIp, uint8_t proto,
        victorios::types::Span<const uint8_t> payload) noexcept
    {
        if (!dev.isInitialized())
            return false;
        uint8_t ipBuf[1504] { };
        const size_t ipLen = encodeIpv4(m_localIp, dstIp, proto, m_ipId++, payload, ipBuf);
        if (ipLen == 0U || ipLen > 1500U)
            return false;

        const uint32_t nextHop = nextHopFor(dstIp);
        uint8_t dstMac[6] { };
        if (lookupArp(nextHop, dstMac)) {
            uint8_t ethBuf[1536] { };
            const size_t ethLen = encodeEthernet(dstMac, dev.macAddress(), kEthTypeIpv4,
                victorios::types::Span<const uint8_t>(ipBuf, ipLen), ethBuf);
            return ethLen > 0U && dev.transmitFrame(victorios::types::Span<const uint8_t>(ethBuf, ethLen));
        }

        for (size_t i = 0U; i < kMaxPendingArpFrames; ++i) {
            if (!m_pendingArp[i].active) {
                m_pendingArp[i].active = true;
                m_pendingArp[i].nextHopIp = nextHop;
                m_pendingArp[i].ipLen = static_cast<uint16_t>(ipLen);
                for (size_t j = 0U; j < ipLen; ++j)
                    m_pendingArp[i].ipPacket[j] = ipBuf[j];
                break;
            }
        }
        return sendArpRequest(dev, nextHop);
    }

    /// @brief Encode and send a `TCP` segment inside an IPv4 packet.
    /// @tparam Dev Frame device satisfying `NetFrameDevice`.
    /// @param dev Active frame transport device.
    /// @param srcIp Source IPv4 address in host byte order.
    /// @param dstIp Destination IPv4 address in host byte order.
    /// @param srcPort Source `TCP` port.
    /// @param dstPort Destination `TCP` port.
    /// @param seqNum Segment sequence number.
    /// @param ackNum Segment acknowledgment number.
    /// @param flags `TCP` control flags.
    /// @param payload Segment payload bytes.
    /// @return True when queued or transmitted cleanly.
    template <NetFrameDevice Dev>
    bool sendTcpSegment(Dev& dev, uint32_t srcIp, uint32_t dstIp, uint16_t srcPort,
        uint16_t dstPort, uint32_t seqNum, uint32_t ackNum, uint8_t flags,
        victorios::types::Span<const uint8_t> payload) noexcept
    {
        uint8_t tcpBuf[1500] { };
        const size_t tcpLen = encodeTcp(srcIp, dstIp, srcPort, dstPort, seqNum, ackNum,
            flags, static_cast<uint16_t>(kNetStreamBufBytes), payload, tcpBuf);
        if (tcpLen == 0U)
            return false;
        return sendIpv4Packet(dev, dstIp, kIpProtoTcp,
            victorios::types::Span<const uint8_t>(tcpBuf, tcpLen));
    }

    /// @brief Connect a local loopback or `AF_UNIX` stream socket to a listener.
    /// @param clientId Client socket slot index.
    /// @param addr Target listener endpoint address.
    /// @return Zero on success, or negative errno.
    int64_t connectLocalStream(int32_t clientId, const NetEndpointAddr& addr) noexcept
    {
        NetSocket& client = m_sockets[static_cast<size_t>(clientId)];
        if (client.domain == kAfInet && addr.port == 0U)
            return victorios::abi::kErrConnRefused;
        if (client.domain == kAfUnix && addr.pathLen == 0U)
            return victorios::abi::kErrInvalidArg;

        int32_t listenerId = -1;
        for (size_t i = 0U; i < kMaxNetSockets; ++i) {
            const NetSocket& s = m_sockets[i];
            if (s.state != NetSocketState::Listening || s.domain != client.domain)
                continue;
            if ((client.domain == kAfInet && s.localAddr.port == addr.port)
                || (client.domain == kAfUnix && unixPathsEqual(s.localAddr, addr))) {
                listenerId = static_cast<int32_t>(i);
                break;
            }
        }
        if (listenerId < 0)
            return victorios::abi::kErrConnRefused;

        NetSocket& listener = m_sockets[static_cast<size_t>(listenerId)];
        if (listener.backlogCount >= kMaxSocketBacklog)
            return victorios::abi::kErrConnRefused;

        const int64_t srvRaw = create(listener.domain, listener.type, listener.protocol);
        if (srvRaw < 0LL)
            return srvRaw;
        const int32_t srvId = static_cast<int32_t>(srvRaw);

        if (client.domain == kAfInet && client.localAddr.port == 0U)
            client.localAddr.port = allocateEphemeralPort(kSockStream);
        if (client.domain == kAfInet && client.localAddr.ipv4 == 0U)
            client.localAddr.ipv4 = kLoopbackIp;

        client.peerAddr = addr;
        if (client.domain == kAfInet && client.peerAddr.ipv4 == 0U)
            client.peerAddr.ipv4 = kLoopbackIp;

        NetSocket& srv = m_sockets[static_cast<size_t>(srvId)];
        srv.state = NetSocketState::Connected;
        srv.peerId = clientId;
        srv.localAddr = listener.localAddr;
        if (srv.domain == kAfInet && srv.localAddr.ipv4 == 0U)
            srv.localAddr.ipv4 = kLoopbackIp;
        srv.peerAddr = client.localAddr;

        client.state = NetSocketState::Connected;
        client.peerId = srvId;
        client.isRemote = false;
        client.peerClosed = false;
        listener.backlog[listener.backlogCount++] = srvId;
        return 0LL;
    }

    /// @brief Send a datagram over local delivery or the physical `NIC`.
    /// @tparam Dev Frame device satisfying `NetFrameDevice`.
    /// @param dev Active frame transport device.
    /// @param sock Sender socket state.
    /// @param data Datagram payload span.
    /// @param dstAddr Optional explicit target address.
    /// @return Bytes accepted or transmitted, or negative errno.
    template <NetFrameDevice Dev>
    int64_t sendDgram(Dev& dev, NetSocket& sock, victorios::types::Span<const uint8_t> data,
        const NetEndpointAddr* dstAddr) noexcept
    {
        NetEndpointAddr target = dstAddr != nullptr ? *dstAddr : sock.peerAddr;
        if (target.family == 0U)
            return victorios::abi::kErrDestAddrReq;
        if (target.family != static_cast<uint16_t>(sock.domain))
            return victorios::abi::kErrAfNoSupport;
        if (data.size() > kMaxDgramBytes)
            return victorios::abi::kErrMsgSize;

        if (sock.domain == kAfInet && sock.localAddr.port == 0U)
            sock.localAddr.port = allocateEphemeralPort(kSockDgram);

        const bool localTarget = (sock.domain == kAfUnix) || isLocalIpv4(target.ipv4);
        if (localTarget) {
            NetEndpointAddr src = sock.localAddr;
            if (src.family == static_cast<uint16_t>(kAfInet) && src.ipv4 == 0U)
                src.ipv4 = kLoopbackIp;

            if (sock.peerId >= 0) {
                NetSocket* peer = getSocket(sock.peerId);
                if (peer == nullptr || sock.peerClosed)
                    return victorios::abi::kErrPipe;
                if (sock.domain == kAfUnix) {
                    size_t queuedBytes = 0U;
                    for (size_t q = 0U; q < peer->dgramCount; ++q)
                        queuedBytes += peer->dgrams[(peer->dgramHead + q) % kMaxDgramQueue].len;
                    if (peer->dgramCount >= kMaxDgramQueue || queuedBytes + data.size() > kNetStreamBufBytes)
                        return victorios::abi::kErrAgain;
                }
                pushDatagram(*peer, src, data);
                return static_cast<int64_t>(data.size());
            }

            for (size_t i = 0U; i < kMaxNetSockets; ++i) {
                NetSocket& cand = m_sockets[i];
                if (cand.state == NetSocketState::Unused || cand.domain != sock.domain
                    || cand.type != kSockDgram)
                    continue;
                if ((sock.domain == kAfInet && cand.localAddr.port == target.port)
                    || (sock.domain == kAfUnix && unixPathsEqual(cand.localAddr, target))) {
                    pushDatagram(cand, src, data);
                    break;
                }
            }
            return static_cast<int64_t>(data.size());
        }

        if (!dev.isInitialized())
            return victorios::abi::kErrNetUnreach;
        if (sock.localAddr.ipv4 == 0U)
            sock.localAddr.ipv4 = m_localIp;

        uint8_t udpBuf[1500] { };
        const size_t udpLen = encodeUdp(sock.localAddr.ipv4, target.ipv4,
            sock.localAddr.port, target.port, data, udpBuf);
        if (udpLen == 0U)
            return victorios::abi::kErrMsgSize;
        if (!sendIpv4Packet(dev, target.ipv4, kIpProtoUdp,
                victorios::types::Span<const uint8_t>(udpBuf, udpLen))) {
            return victorios::abi::kErrNetUnreach;
        }
        return static_cast<int64_t>(data.size());
    }

    /// @brief Transmit a raw `ICMP` packet over loopback or the physical `NIC`.
    /// @tparam Dev Frame device satisfying `NetFrameDevice`.
    /// @param dev Active frame transport device.
    /// @param sock Sender raw socket state.
    /// @param data Raw `ICMP` header and payload bytes.
    /// @param dstAddr Optional destination address.
    /// @return Bytes transmitted cleanly, or negative errno.
    template <NetFrameDevice Dev>
    int64_t sendRawIcmp(Dev& dev, NetSocket& sock, victorios::types::Span<const uint8_t> data,
        const NetEndpointAddr* dstAddr) noexcept
    {
        NetEndpointAddr target = dstAddr != nullptr ? *dstAddr : sock.peerAddr;
        if (target.family == 0U)
            return victorios::abi::kErrDestAddrReq;
        if (target.family != static_cast<uint16_t>(kAfInet))
            return victorios::abi::kErrAfNoSupport;
        if (data.size() < kIcmpHeaderLen || data.size() > 1480U)
            return victorios::abi::kErrMsgSize;

        if (isLocalIpv4(target.ipv4)) {
            const uint32_t loopAddr = target.ipv4 == 0U ? kLoopbackIp : target.ipv4;
            if (data[0] == kIcmpTypeEchoRequest) {
                uint8_t icmpBuf[1480] { };
                for (size_t i = 0U; i < data.size(); ++i)
                    icmpBuf[i] = data[i];
                icmpBuf[0] = kIcmpTypeEchoReply;
                icmpBuf[2] = 0U;
                icmpBuf[3] = 0U;
                const uint16_t csum = internetChecksum(victorios::types::Span<const uint8_t>(icmpBuf, data.size()));
                icmpBuf[2] = static_cast<uint8_t>(csum >> 8U);
                icmpBuf[3] = static_cast<uint8_t>(csum & 0xFFU);

                uint8_t ipBuf[1504] { };
                const size_t ipLen = encodeIpv4(loopAddr, loopAddr, kIpProtoIcmp, m_ipId++,
                    victorios::types::Span<const uint8_t>(icmpBuf, data.size()), ipBuf);
                if (ipLen > 0U && ipLen <= kMaxDgramBytes) {
                    const NetEndpointAddr src {
                        .family = static_cast<uint16_t>(kAfInet),
                        .port = 0U,
                        .ipv4 = loopAddr,
                        .pathLen = 0U,
                        .unixPath = { },
                    };
                    for (size_t i = 0U; i < kMaxNetSockets; ++i) {
                        NetSocket& rs = m_sockets[i];
                        if (rs.state != NetSocketState::Unused && rs.domain == kAfInet
                            && rs.type == kSockRaw && rs.protocol == kIpProtoIcmp) {
                            pushDatagram(rs, src, victorios::types::Span<const uint8_t>(ipBuf, ipLen));
                        }
                    }
                }
            }
            return static_cast<int64_t>(data.size());
        }

        if (!dev.isInitialized())
            return victorios::abi::kErrNetUnreach;
        if (!sendIpv4Packet(dev, target.ipv4, kIpProtoIcmp, data))
            return victorios::abi::kErrNetUnreach;
        return static_cast<int64_t>(data.size());
    }

    /// @brief Push one datagram into a socket's bounded receive queue.
    /// @param dst Target socket receiving the packet.
    /// @param src Sender endpoint address.
    /// @param payload Datagram payload bytes.
    static void pushDatagram(NetSocket& dst, const NetEndpointAddr& src,
        victorios::types::Span<const uint8_t> payload) noexcept
    {
        if (dst.dgramCount >= kMaxDgramQueue || payload.size() > kMaxDgramBytes)
            return;
        const size_t tail = (dst.dgramHead + dst.dgramCount) % kMaxDgramQueue;
        DgramPacket& pkt = dst.dgrams[tail];
        pkt.src = src;
        pkt.len = static_cast<uint16_t>(payload.size());
        for (size_t i = 0U; i < payload.size(); ++i)
            pkt.data[i] = payload[i];
        ++dst.dgramCount;
    }

    /// @brief Close a socket slot immediately and notify any local or remote peer.
    /// @tparam Dev Frame device satisfying `NetFrameDevice`.
    /// @param dev Active frame transport device.
    /// @param sockId Socket identifier to free.
    template <NetFrameDevice Dev>
    void closeImmediate(Dev& dev, int32_t sockId) noexcept
    {
        NetSocket* sock = getSocket(sockId);
        if (sock == nullptr)
            return;
        if (sock->isRemote && sock->state == NetSocketState::Connected && !sock->writeClosed
            && dev.isInitialized()) {
            (void)sendTcpSegment(dev, sock->localAddr.ipv4, sock->peerAddr.ipv4,
                sock->localAddr.port, sock->peerAddr.port, sock->tcpSndNxt, sock->tcpRcvNxt,
                kTcpFlagFin | kTcpFlagAck, victorios::types::Span<const uint8_t>());
        }
        if (sock->peerId >= 0) {
            NetSocket* peer = getSocket(sock->peerId);
            if (peer != nullptr) {
                peer->peerClosed = true;
                peer->peerId = -1;
            }
        }
        for (size_t i = 0U; i < sock->backlogCount; ++i) {
            const int32_t pending = sock->backlog[i];
            if (pending >= 0 && static_cast<size_t>(pending) < kMaxNetSockets)
                m_sockets[static_cast<size_t>(pending)] = NetSocket { };
        }
        *sock = NetSocket { };
    }

    /// @brief Process an incoming `ARP` packet, rejecting unsolicited replies and pinning gateway.
    /// @tparam Dev Frame device satisfying `NetFrameDevice`.
    /// @param dev Active frame transport device.
    /// @param payload Raw `ARP` packet span.
    template <NetFrameDevice Dev>
    void handleArp(Dev& dev, victorios::types::Span<const uint8_t> payload) noexcept
    {
        ArpPacket arp { };
        if (!parseArp(payload, arp))
            return;
        if (arp.senderIp == 0U || arp.senderIp == m_localIp || (arp.senderMac[0] & 1U) != 0U)
            return;
        if (arp.targetIp != m_localIp)
            return;

        if (arp.opcode == kArpOpRequest) {
            learnArpAndFlush(dev, arp.senderIp, arp.senderMac, false);
            const uint8_t* mac = dev.macAddress();
            ArpPacket reply {
                .opcode = kArpOpReply,
                .senderMac = { mac[0], mac[1], mac[2], mac[3], mac[4], mac[5] },
                .senderIp = m_localIp,
                .targetMac = { arp.senderMac[0], arp.senderMac[1], arp.senderMac[2],
                    arp.senderMac[3], arp.senderMac[4], arp.senderMac[5] },
                .targetIp = arp.senderIp,
            };
            uint8_t arpBuf[kArpPacketLen] { };
            (void)encodeArp(reply, arpBuf);
            uint8_t ethBuf[64] { };
            const size_t ethLen = encodeEthernet(arp.senderMac, mac, kEthTypeArp, arpBuf, ethBuf);
            (void)dev.transmitFrame(victorios::types::Span<const uint8_t>(ethBuf, ethLen));
        } else if (arp.opcode == kArpOpReply && consumeArpRequest(arp.senderIp)) {
            learnArpAndFlush(dev, arp.senderIp, arp.senderMac, arp.senderIp == m_gatewayIp);
        }
    }

    /// @brief Dispatch a validated IPv4 packet to `ICMP`, `UDP`, or `TCP` handlers.
    /// @tparam Dev Frame device satisfying `NetFrameDevice`.
    /// @param dev Active frame transport device.
    /// @param payload Raw IPv4 packet span.
    /// @param nowTicks Current monotonic tick count.
    template <NetFrameDevice Dev>
    void handleIpv4(Dev& dev, victorios::types::Span<const uint8_t> payload,
        uint64_t nowTicks) noexcept
    {
        Ipv4View ip { };
        if (!parseIpv4(payload, ip))
            return;
        const uint32_t subnetBcast = m_localIp | ~m_netmask;
        if (ip.dstIp != m_localIp && ip.dstIp != 0xFFFFFFFFU && ip.dstIp != subnetBcast)
            return;

        if (ip.protocol == kIpProtoIcmp) {
            const NetEndpointAddr rawSrc {
                .family = static_cast<uint16_t>(kAfInet),
                .port = 0U,
                .ipv4 = ip.srcIp,
                .pathLen = 0U,
                .unixPath = { },
            };
            for (size_t i = 0U; i < kMaxNetSockets; ++i) {
                NetSocket& rs = m_sockets[i];
                if (rs.state != NetSocketState::Unused && rs.domain == kAfInet
                    && rs.type == kSockRaw && rs.protocol == kIpProtoIcmp) {
                    pushDatagram(rs, rawSrc, payload);
                }
            }

            IcmpEchoView icmp { };
            if (!parseIcmpEcho(ip.payload, icmp))
                return;
            if (icmp.type == kIcmpTypeEchoRequest) {
                uint8_t replyBuf[1480] { };
                const size_t len = encodeIcmpEcho(kIcmpTypeEchoReply, icmp.identifier,
                    icmp.sequence, icmp.payload, replyBuf);
                if (len > 0U) {
                    (void)sendIpv4Packet(dev, ip.srcIp, kIpProtoIcmp,
                        victorios::types::Span<const uint8_t>(replyBuf, len));
                }
            } else if (icmp.type == kIcmpTypeEchoReply) {
                m_lastPingReplyValid = true;
                m_lastPingReplyId = icmp.identifier;
                m_lastPingReplySeq = icmp.sequence;
            }
            return;
        }

        if (ip.protocol == kIpProtoUdp) {
            UdpView udp { };
            if (!parseUdp(ip.srcIp, ip.dstIp, ip.payload, udp))
                return;
            NetEndpointAddr src {
                .family = static_cast<uint16_t>(kAfInet),
                .port = udp.srcPort,
                .ipv4 = ip.srcIp,
                .pathLen = 0U,
                .unixPath = { },
            };
            for (size_t i = 0U; i < kMaxNetSockets; ++i) {
                NetSocket& sock = m_sockets[i];
                if (sock.state == NetSocketState::Unused || sock.domain != kAfInet
                    || sock.type != kSockDgram || sock.localAddr.port != udp.dstPort)
                    continue;
                if (sock.state == NetSocketState::Connected && sock.peerAddr.port != 0U
                    && (sock.peerAddr.port != udp.srcPort || sock.peerAddr.ipv4 != ip.srcIp))
                    continue;
                pushDatagram(sock, src, udp.payload);
                break;
            }
            return;
        }

        if (ip.protocol == kIpProtoTcp)
            handleTcp(dev, ip, nowTicks);
    }

    /// @brief Advance remote `TCP` connection state machines on segment arrival.
    /// @tparam Dev Frame device satisfying `NetFrameDevice`.
    /// @param dev Active frame transport device.
    /// @param ip Parsed IPv4 packet carrying the `TCP` segment.
    /// @param nowTicks Current monotonic tick count.
    template <NetFrameDevice Dev>
    void handleTcp(Dev& dev, const Ipv4View& ip, uint64_t nowTicks) noexcept
    {
        TcpView seg { };
        if (!parseTcp(ip.srcIp, ip.dstIp, ip.payload, seg))
            return;

        NetSocket* match = nullptr;
        int32_t matchIdx = -1;
        for (size_t i = 0U; i < kMaxNetSockets; ++i) {
            NetSocket& s = m_sockets[i];
            if (!s.isRemote || s.domain != kAfInet || s.type != kSockStream)
                continue;
            if ((s.state == NetSocketState::SynSent || s.state == NetSocketState::SynReceived
                    || s.state == NetSocketState::Connected)
                && s.localAddr.port == seg.dstPort && s.peerAddr.port == seg.srcPort
                && s.peerAddr.ipv4 == ip.srcIp) {
                match = &s;
                matchIdx = static_cast<int32_t>(i);
                break;
            }
        }
        if (match == nullptr) {
            if ((seg.flags & kTcpFlagSyn) != 0U && (seg.flags & kTcpFlagAck) == 0U) {
                int32_t listenerIdx = -1;
                for (size_t i = 0U; i < kMaxNetSockets; ++i) {
                    const NetSocket& s = m_sockets[i];
                    if (s.state == NetSocketState::Listening && s.domain == kAfInet
                        && s.type == kSockStream && s.localAddr.port == seg.dstPort
                        && (s.localAddr.ipv4 == 0U || s.localAddr.ipv4 == ip.dstIp)
                        && s.backlogCount < kMaxSocketBacklog) {
                        listenerIdx = static_cast<int32_t>(i);
                        break;
                    }
                }
                if (listenerIdx >= 0) {
                    size_t synRecvCount = 0U;
                    for (size_t i = 0U; i < kMaxNetSockets; ++i) {
                        if (m_sockets[i].state == NetSocketState::SynReceived)
                            ++synRecvCount;
                    }
                    if (synRecvCount >= kMaxHalfOpenSynSockets)
                        return;
                    const int64_t childId = create(kAfInet, kSockStream, kIpProtoTcp, false,
                        m_sockets[static_cast<size_t>(listenerIdx)].ownerUid);
                    if (childId >= 0LL) {
                        NetSocket& child = m_sockets[static_cast<size_t>(childId)];
                        child.state = NetSocketState::SynReceived;
                        child.isRemote = true;
                        child.peerId = listenerIdx;
                        child.localAddr = NetEndpointAddr {
                            .family = static_cast<uint16_t>(kAfInet),
                            .port = seg.dstPort,
                            .ipv4 = ip.dstIp,
                            .pathLen = 0U,
                            .unixPath = { },
                        };
                        child.peerAddr = NetEndpointAddr {
                            .family = static_cast<uint16_t>(kAfInet),
                            .port = seg.srcPort,
                            .ipv4 = ip.srcIp,
                            .pathLen = 0U,
                            .unixPath = { },
                        };
                        child.tcpIss = generateTcpIsn(child.localAddr.ipv4, child.peerAddr.ipv4,
                            child.localAddr.port, child.peerAddr.port, nowTicks);
                        child.tcpSndUna = child.tcpIss;
                        child.tcpSndNxt = child.tcpIss + 1U;
                        child.tcpRcvNxt = seg.seqNum + 1U;
                        child.tcpPeerWin = seg.window;
                        child.tcpLastTxTick = nowTicks;
                        if (!sendTcpSegment(dev, child.localAddr.ipv4, child.peerAddr.ipv4,
                                child.localAddr.port, child.peerAddr.port, child.tcpIss,
                                child.tcpRcvNxt, kTcpFlagSyn | kTcpFlagAck,
                                victorios::types::Span<const uint8_t>())) {
                            child = NetSocket { };
                        }
                        return;
                    }
                }
            }
            if ((seg.flags & kTcpFlagRst) == 0U) {
                const uint32_t rstSeq = (seg.flags & kTcpFlagAck) != 0U ? seg.ackNum : 0U;
                const uint32_t rstAck = seg.seqNum + static_cast<uint32_t>(seg.payload.size())
                    + (((seg.flags & (kTcpFlagSyn | kTcpFlagFin)) != 0U) ? 1U : 0U);
                const uint8_t rstFlags = static_cast<uint8_t>(
                    kTcpFlagRst | ((seg.flags & kTcpFlagAck) == 0U ? kTcpFlagAck : 0U));
                (void)sendTcpSegment(dev, ip.dstIp, ip.srcIp, seg.dstPort, seg.srcPort,
                    rstSeq, rstAck, rstFlags, victorios::types::Span<const uint8_t>());
            }
            return;
        }

        if ((seg.flags & kTcpFlagRst) != 0U) {
            if (match->state == NetSocketState::SynSent) {
                if ((seg.flags & kTcpFlagAck) == 0U || seg.ackNum != match->tcpSndNxt)
                    return;
                match->lastError = 111;
                match->peerClosed = true;
                match->state = NetSocketState::Closed;
                return;
            }
            if (seg.seqNum != match->tcpRcvNxt) {
                if (static_cast<uint32_t>(seg.seqNum - match->tcpRcvNxt) < kNetStreamBufBytes) {
                    (void)sendTcpSegment(dev, match->localAddr.ipv4, match->peerAddr.ipv4,
                        match->localAddr.port, match->peerAddr.port, match->tcpSndNxt,
                        match->tcpRcvNxt, kTcpFlagAck, victorios::types::Span<const uint8_t>());
                }
                return;
            }
            if (match->state == NetSocketState::SynReceived) {
                *match = NetSocket { };
                return;
            }
            match->lastError = 104;
            match->peerClosed = true;
            match->state = NetSocketState::Closed;
            return;
        }

        if (match->state == NetSocketState::SynSent) {
            if ((seg.flags & (kTcpFlagSyn | kTcpFlagAck)) == (kTcpFlagSyn | kTcpFlagAck)
                && seg.ackNum == match->tcpSndNxt) {
                match->tcpSndUna = seg.ackNum;
                match->tcpRcvNxt = seg.seqNum + 1U;
                match->tcpPeerWin = seg.window;
                match->state = NetSocketState::Connected;
                (void)sendTcpSegment(dev, match->localAddr.ipv4, match->peerAddr.ipv4,
                    match->localAddr.port, match->peerAddr.port, match->tcpSndNxt,
                    match->tcpRcvNxt, kTcpFlagAck, victorios::types::Span<const uint8_t>());
            }
            return;
        }

        if (match->state == NetSocketState::SynReceived) {
            if ((seg.flags & kTcpFlagAck) != 0U && seg.ackNum == match->tcpSndNxt) {
                match->tcpSndUna = seg.ackNum;
                match->state = NetSocketState::Connected;
                if (match->peerId >= 0) {
                    NetSocket* listener = getSocket(match->peerId);
                    match->peerId = -1;
                    if (listener != nullptr && listener->state == NetSocketState::Listening
                        && listener->backlogCount < kMaxSocketBacklog) {
                        listener->backlog[listener->backlogCount++] = matchIdx;
                    } else {
                        closeImmediate(dev, matchIdx);
                        return;
                    }
                }
            } else {
                return;
            }
        }

        if (match->state == NetSocketState::Connected) {
            if ((seg.flags & kTcpFlagAck) != 0U) {
                const uint32_t delta = static_cast<uint32_t>(seg.ackNum - match->tcpSndUna);
                const uint32_t inflight
                    = static_cast<uint32_t>(match->tcpSndNxt - match->tcpSndUna);
                if (delta <= inflight)
                    match->tcpSndUna = seg.ackNum;
            }
            bool ackNeeded = false;
            size_t acceptBytes = 0U;
            if (!seg.payload.empty() && seg.seqNum == match->tcpRcvNxt) {
                const size_t space = kNetStreamBufBytes - match->rxCount;
                acceptBytes = seg.payload.size() < space ? seg.payload.size() : space;
                for (size_t i = 0U; i < acceptBytes; ++i) {
                    const size_t tail = (match->rxHead + match->rxCount) % kNetStreamBufBytes;
                    match->rxBuf[tail] = seg.payload[i];
                    ++match->rxCount;
                }
                match->tcpRcvNxt += static_cast<uint32_t>(acceptBytes);
                ackNeeded = true;
            }
            if ((seg.flags & kTcpFlagFin) != 0U && !match->peerClosed
                && static_cast<uint32_t>(seg.seqNum + static_cast<uint32_t>(acceptBytes))
                    == match->tcpRcvNxt) {
                match->tcpRcvNxt += 1U;
                match->peerClosed = true;
                ackNeeded = true;
            }
            if (ackNeeded) {
                (void)sendTcpSegment(dev, match->localAddr.ipv4, match->peerAddr.ipv4,
                    match->localAddr.port, match->peerAddr.port, match->tcpSndNxt,
                    match->tcpRcvNxt, kTcpFlagAck, victorios::types::Span<const uint8_t>());
            }
        }
    }

    /// @brief Fixed pool of socket slots.
    NetSocket m_sockets[kMaxNetSockets] { };
    /// @brief Fixed `ARP` neighbour translation table.
    ArpEntry m_arp[kMaxArpEntries] { };
    /// @brief IPv4 addresses with pending outbound `ARP` requests.
    uint32_t m_arpRequestedIps[kMaxArpEntries] { };
    /// @brief Validity flags for `m_arpRequestedIps`.
    bool m_arpRequestedValid[kMaxArpEntries] { };
    /// @brief Round-robin eviction cursor skipping pinned `ARP` entries.
    size_t m_arpEvictCursor { 0U };
    /// @brief Pending IPv4 packets awaiting `ARP` resolution.
    PendingArpFrame m_pendingArp[kMaxPendingArpFrames] { };
    /// @brief Configured local IPv4 address.
    uint32_t m_localIp { kDefaultLocalIp };
    /// @brief Configured IPv4 subnet mask.
    uint32_t m_netmask { kDefaultNetmask };
    /// @brief Configured IPv4 default gateway address.
    uint32_t m_gatewayIp { kDefaultGatewayIp };
    /// @brief `ChaCha20` `CSPRNG` backing ephemeral ports and `TCP` `ISN` jitter.
    victorios::sys::EntropyPool m_rng { };
    /// @brief 256-bit `RFC` 6528 keyed secret for `TCP` Initial Sequence Numbers.
    uint8_t m_isnSecret[victorios::sys::kEntropyKeyBytes] { };
    /// @brief Monotonic IPv4 packet identification counter.
    uint16_t m_ipId { 1U };
    /// @brief Flag indicating a recorded `ICMP` echo reply.
    bool m_lastPingReplyValid { false };
    /// @brief Identifier of the last received `ICMP` echo reply.
    uint16_t m_lastPingReplyId { 0U };
    /// @brief Sequence number of the last received `ICMP` echo reply.
    uint16_t m_lastPingReplySeq { 0U };
};

} // namespace victorios::net
