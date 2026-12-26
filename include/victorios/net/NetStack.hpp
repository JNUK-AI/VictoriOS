#pragma once

#include "victorios/abi/Syscall.hpp"
#include "victorios/net/NetIpUdp.hpp"
#include "victorios/net/NetProtocols.hpp"
#include "victorios/net/NetSocketTypes.hpp"
#include "victorios/net/NetTcpEngine.hpp"
#include "victorios/sys/Entropy.hpp"
#include "victorios/types/Freestanding.hpp"

#include <stddef.h>
#include <stdint.h>

/// @brief Freestanding `IPv4`, `UDP`, `TCP`, `ARP`, `ICMP`, and `AF_UNIX` network stack.
namespace victorios::net {

/// @brief Freestanding network stack composing socket, `IPv4`/`UDP`, and `TCP` layers.
/// @satisfies VICTORIOS-SRV-NET-001-05
class NetStack final : public NetTcpBase {
public:
    /// @brief Construct an uninitialised `NetStack` instance.
    constexpr NetStack() noexcept = default;

    /// @brief Reset all sockets, `ARP` entries, pending packets, and IPv4 defaults.
    void reset() noexcept
    {
        for (size_t i = 0U; i < kMaxNetSockets; ++i)
            m_sockets[i] = NetSocket {};
        for (size_t i = 0U; i < kMaxArpEntries; ++i) {
            m_arp[i]               = ArpEntry {};
            m_arpRequestedIps[i]   = 0U;
            m_arpRequestedValid[i] = false;
        }
        for (size_t i = 0U; i < kMaxPendingArpFrames; ++i)
            m_pendingArp[i] = PendingArpFrame {};
        m_localIp            = kDefaultLocalIp;
        m_netmask            = kDefaultNetmask;
        m_gatewayIp          = kDefaultGatewayIp;
        m_arpEvictCursor     = 0U;
        m_ipId               = 1U;
        m_lastPingReplyValid = false;
        m_lastPingReplyId    = 0U;
        m_lastPingReplySeq   = 0U;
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
        m_localIp   = localIp;
        m_netmask   = netmask;
        m_gatewayIp = gatewayIp;
    }

    /// @brief Send an `ICMP` echo request to `dstIp` over `dev`.
    /// @tparam Dev Frame device satisfying `NetFrameDevice`.
    /// @param dev Active frame transport device.
    /// @param dstIp Destination IPv4 address in host byte order.
    /// @param id Echo identifier.
    /// @param seq Echo sequence number.
    /// @return True when queued or transmitted cleanly.
    template <NetFrameDevice Dev> bool sendPing(Dev& dev, uint32_t dstIp, uint16_t id, uint16_t seq) noexcept
    {
        if (!dev.isInitialized())
            return false;
        m_lastPingReplyValid     = false;
        const uint8_t payload[9] = { 'v', 'i', 'c', 't', 'o', 'r', 'i', 'o', 's' };
        uint8_t icmpBuf[32] {};
        const size_t icmpLen = encodeIcmpEcho(kIcmpTypeEchoRequest, id, seq, payload, icmpBuf);
        return sendIpv4Packet(dev, dstIp, kIpProtoIcmp, victorios::types::Span<const uint8_t>(icmpBuf, icmpLen));
    }

    /// @brief Drain incoming frames from `dev` and drive `ARP`, `ICMP`, `UDP`, and `TCP` states.
    /// @tparam Dev Frame device satisfying `NetFrameDevice`.
    /// @param dev Active frame transport device.
    /// @param nowTicks Current monotonic tick count for `TCP` retransmission checks.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates state via member call, reference, or local pointer
    template <NetFrameDevice Dev> void pollRx(Dev& dev, uint64_t nowTicks) noexcept
    {
        if (dev.isInitialized())
            drainRxFrames(dev, nowTicks);
        driveTcpSynTimers(dev, nowTicks);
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
    /// @return True when the last reference closed `sockId`, or false otherwise.
    template <NetFrameDevice Dev> bool release(Dev& dev, int32_t sockId) noexcept
    {
        NetSocket* sock = getSocket(sockId);
        if (sock == nullptr)
            return false;
        if (sock->refCount > 1U) {
            --sock->refCount;
            return false;
        }
        closeImmediate(dev, sockId);
        return true;
    }

    /// @brief Bind `sockId` to a local `AF_INET` port or `AF_UNIX` path.
    /// @param sockId Socket identifier.
    /// @param addr Requested local address.
    /// @param outBound Output bound address with any ephemeral port populated.
    /// @param isPrivileged True when caller holds root privileges for ports below `1024`.
    /// @param callerUid Effective user ID binding this socket.
    /// @return Zero on success, or negative errno.
    int64_t bind(int32_t sockId, const NetEndpointAddr& addr, NetEndpointAddr& outBound, bool isPrivileged = true,
        uint32_t callerUid = 0U) noexcept
    {
        NetSocket* sock = getSocket(sockId);
        if (sock == nullptr)
            return victorios::abi::kErrBadCap;
        if (addr.family != static_cast<uint16_t>(sock->domain))
            return victorios::abi::kErrAfNoSupport;

        NetEndpointAddr target = addr;
        const int64_t err = (sock->domain == kAfUnix) ? validateUnixBind(sockId, target)
                                                      : prepareInetBind(sockId, *sock, target, isPrivileged, callerUid);
        if (err != 0LL)
            return err;

        sock->localAddr = target;
        sock->ownerUid  = callerUid;
        sock->state     = NetSocketState::Bound;
        outBound        = target;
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
        if ((sock->domain == kAfInet) && (sock->localAddr.port == 0U))
            sock->localAddr.port = allocateEphemeralPort(sock->type);
        if ((sock->domain == kAfUnix) && (sock->localAddr.pathLen == 0U))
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
        outPeer                                     = m_sockets[static_cast<size_t>(acceptedId)].peerAddr;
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
        if ((client->type == kSockDgram) || (client->type == kSockRaw))
            return connectConnectionless(*client, addr);
        if (client->state == NetSocketState::Connected)
            return victorios::abi::kErrIsConn;
        if (client->state == NetSocketState::SynSent)
            return victorios::abi::kErrAlready;
        if ((client->domain == kAfUnix) || isLocalIpv4(addr.ipv4))
            return connectLocalStream(sockId, addr);
        return connectRemoteTcp(dev, *client, addr, nowTicks);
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
        if ((type != kSockStream) && (type != kSockDgram))
            return victorios::abi::kErrOpNotSupp;
        const int64_t a = create(domain, type, 0, false);
        if (a < 0LL)
            return a;
        const int64_t b = create(domain, type, 0, false);
        if (b < 0LL) {
            m_sockets[static_cast<size_t>(a)] = NetSocket {};
            return b;
        }
        outA                                                 = static_cast<int32_t>(a);
        outB                                                 = static_cast<int32_t>(b);
        m_sockets[static_cast<size_t>(outA)].state           = NetSocketState::Connected;
        m_sockets[static_cast<size_t>(outA)].peerId          = outB;
        m_sockets[static_cast<size_t>(outA)].peerGeneration  = m_sockets[static_cast<size_t>(outB)].generation;
        m_sockets[static_cast<size_t>(outA)].peerAddr.family = static_cast<uint16_t>(domain);
        m_sockets[static_cast<size_t>(outB)].state           = NetSocketState::Connected;
        m_sockets[static_cast<size_t>(outB)].peerId          = outA;
        m_sockets[static_cast<size_t>(outB)].peerGeneration  = m_sockets[static_cast<size_t>(outA)].generation;
        m_sockets[static_cast<size_t>(outB)].peerAddr.family = static_cast<uint16_t>(domain);
        return 0LL;
    }

    /// @brief Transmit stream or datagram payload bytes and report any `AF_UNIX` target socket ID.
    /// @tparam Dev Frame device satisfying `NetFrameDevice`.
    /// @param dev Active frame transport device.
    /// @param sockId Sender socket identifier.
    /// @param data Payload byte span.
    /// @param dstAddr Optional explicit destination address for `SOCK_DGRAM`.
    /// @param outUnixTargetId Output receiving `AF_UNIX` socket slot index, or `-1`.
    /// @return Bytes accepted or transmitted, or negative errno.
    template <NetFrameDevice Dev>
    int64_t sendToWithTarget(Dev& dev, int32_t sockId, victorios::types::Span<const uint8_t> data,
        const NetEndpointAddr* dstAddr, int32_t& outUnixTargetId) noexcept
    {
        outUnixTargetId = -1;
        NetSocket* sock = getSocket(sockId);
        if (sock == nullptr)
            return victorios::abi::kErrBadCap;
        if (sock->writeClosed)
            return victorios::abi::kErrPipe;
        if ((data.size() > 0U) && (data.data() == nullptr))
            return victorios::abi::kErrFault;
        if (sock->type == kSockDgram)
            return dispatchSendDgramWithTarget(dev, *sock, data, dstAddr, outUnixTargetId);
        if (sock->type == kSockRaw)
            return sendRawIcmp(dev, *sock, data, dstAddr);
        return dispatchSendStreamWithTarget(dev, *sock, data, outUnixTargetId);
    }

    /// @brief Transmit stream or datagram payload bytes through `sockId`.
    /// @tparam Dev Frame device satisfying `NetFrameDevice`.
    /// @param dev Active frame transport device.
    /// @param sockId Sender socket identifier.
    /// @param data Payload byte span.
    /// @param dstAddr Optional explicit destination address for `SOCK_DGRAM`.
    /// @return Bytes accepted or transmitted, or negative errno.
    template <NetFrameDevice Dev>
    int64_t sendTo(
        Dev& dev, int32_t sockId, victorios::types::Span<const uint8_t> data, const NetEndpointAddr* dstAddr) noexcept
    {
        int32_t unusedTarget = -1;
        return sendToWithTarget(dev, sockId, data, dstAddr, unusedTarget);
    }

    /// @brief Receive queued stream bytes or the next datagram packet from `sockId`.
    /// @param sockId Receiver socket identifier.
    /// @param outData Destination byte buffer.
    /// @param outSrc Optional output pointer populated with sender address.
    /// @param peek True when `MSG_PEEK` leaves bytes queued.
    /// @return Bytes copied, `0` on `EOF`, `kErrAgain` when idle, or negative errno.
    int64_t recvFrom(
        int32_t sockId, victorios::types::Span<uint8_t> outData, NetEndpointAddr* outSrc, bool peek = false) noexcept
    {
        NetSocket* sock = getSocket(sockId);
        if (sock == nullptr)
            return victorios::abi::kErrBadCap;
        if ((outData.size() > 0U) && (outData.data() == nullptr))
            return victorios::abi::kErrFault;
        if (sock->readClosed)
            return 0LL;
        if ((sock->type == kSockDgram) || (sock->type == kSockRaw))
            return recvDgramQueue(*sock, outData, outSrc, peek);
        return recvStreamQueue(*sock, outData, outSrc, peek);
    }

    /// @brief Shut down read, write, or both halves of `sockId`.
    /// @tparam Dev Frame device satisfying `NetFrameDevice`.
    /// @param dev Active frame transport device.
    /// @param sockId Socket identifier.
    /// @param how Shutdown mode (`kShutRd`, `kShutWr`, or `kShutRdWr`).
    /// @return Zero on success, or negative errno.
    template <NetFrameDevice Dev> int64_t shutdown(Dev& dev, int32_t sockId, int32_t how) noexcept
    {
        if ((how != kShutRd) && (how != kShutWr) && (how != kShutRdWr))
            return victorios::abi::kErrInvalidArg;
        NetSocket* sock = getSocket(sockId);
        if (sock == nullptr)
            return victorios::abi::kErrBadCap;
        if ((how == kShutRd) || (how == kShutRdWr))
            sock->readClosed = true;
        if ((how == kShutWr) || (how == kShutRdWr))
            shutdownWriteHalf(dev, *sock);
        return 0LL;
    }

    /// @brief Test whether `sockId` can receive traffic from the hardware `NIC`.
    /// @param sockId Socket identifier to inspect.
    /// @return True when polling hardware `RX` is needed, or false for local sockets.
    bool needsHardwareRx(int32_t sockId) const noexcept
    {
        if ((sockId < 0) || (static_cast<size_t>(sockId) >= kMaxNetSockets))
            return false;
        const NetSocket& sock = m_sockets[static_cast<size_t>(sockId)];
        if ((sock.state == NetSocketState::Unused) || (sock.domain != kAfInet))
            return false;
        if ((sock.peerId >= 0) || (sock.localAddr.ipv4 == kLoopbackIp))
            return false;
        return true;
    }

    /// @brief Query POSIX `poll` readiness bitmask for `sockId`.
    /// @param sockId Socket identifier.
    /// @param outEvents Output readiness bits (`0x01=POLLIN`, `0x04=POLLOUT`, `0x08=POLLERR`, `0x10=POLLHUP`).
    /// @return Zero on success, or `kErrBadCap` when invalid.
    int64_t pollEvents(int32_t sockId, uint32_t& outEvents) const noexcept
    {
        outEvents             = 0U;
        const NetSocket* sock = getConstSocket(sockId);
        if (sock == nullptr)
            return victorios::abi::kErrBadCap;
        if (sock->state == NetSocketState::Listening) {
            if (sock->backlogCount > 0U)
                outEvents |= 0x01U;
            return 0LL;
        }
        if (sock->lastError != 0)
            outEvents |= 0x08U | 0x01U | 0x04U;
        if ((sock->type == kSockDgram) || (sock->type == kSockRaw)) {
            pollDgramEvents(*sock, outEvents);
            return 0LL;
        }
        if ((sock->rxCount > 0U) || sock->peerClosed)
            outEvents |= 0x01U;
        if (sock->peerClosed)
            outEvents |= 0x10U;
        if (isStreamWritable(*sock))
            outEvents |= 0x04U;
        return 0LL;
    }

    /// @brief Query local bound address for `sockId`.
    /// @param sockId Socket identifier.
    /// @param outAddr Output local endpoint address.
    /// @return Zero on success, or negative errno.
    int64_t getSockName(int32_t sockId, NetEndpointAddr& outAddr) const noexcept
    {
        if ((sockId < 0) || (static_cast<size_t>(sockId) >= kMaxNetSockets)
            || (m_sockets[static_cast<size_t>(sockId)].state == NetSocketState::Unused)) {
            return victorios::abi::kErrBadCap;
        }
        outAddr = m_sockets[static_cast<size_t>(sockId)].localAddr;
        if ((outAddr.family == static_cast<uint16_t>(kAfInet)) && (outAddr.ipv4 == 0U)
            && (m_sockets[static_cast<size_t>(sockId)].state == NetSocketState::Connected)) {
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
        if ((sockId < 0) || (static_cast<size_t>(sockId) >= kMaxNetSockets)
            || (m_sockets[static_cast<size_t>(sockId)].state == NetSocketState::Unused)) {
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
            if (optName != kIpTtl)
                return victorios::abi::kErrNoProtoOpt;
            outValue = static_cast<int32_t>(sock->ipTtl);
            return 0LL;
        }
        if (level == kIpProtoTcp) {
            if (optName != kTcpNoDelay)
                return victorios::abi::kErrNoProtoOpt;
            outValue = sock->tcpNoDelay ? 1 : 0;
            return 0LL;
        }
        if (level != kSolSocket)
            return victorios::abi::kErrNoProtoOpt;
        if (getSolSocketIdentityOpt(*sock, optName, outValue))
            return 0LL;
        return getSolSocketFlagOpt(*sock, optName, outValue);
    }

    /// @brief Return configured `SO_RCVTIMEO` timeout in milliseconds for `sockId`.
    /// @param sockId Socket descriptor index inside the network stack.
    /// @return Receive timeout milliseconds, or `0` when unset or invalid.
    uint32_t getRcvTimeoutMs(int32_t sockId) const noexcept
    {
        if ((sockId < 0) || (static_cast<size_t>(sockId) >= kMaxNetSockets))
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
            if (optName != kIpTtl)
                return victorios::abi::kErrNoProtoOpt;
            if ((value < 1) || (value > 255))
                return victorios::abi::kErrInvalidArg;
            sock->ipTtl = static_cast<uint8_t>(value);
            return 0LL;
        }
        if (level == kIpProtoTcp) {
            if (optName != kTcpNoDelay)
                return victorios::abi::kErrNoProtoOpt;
            sock->tcpNoDelay = (value != 0);
            return 0LL;
        }
        if (level != kSolSocket)
            return victorios::abi::kErrNoProtoOpt;
        return setSolSocketOpt(*sock, optName, value);
    }

private:
    /// @brief Dispatch a datagram send while recording any receiving `AF_UNIX` socket slot.
    /// @tparam Dev Frame device satisfying `NetFrameDevice`.
    /// @param dev Active frame transport device.
    /// @param sock Sender socket state.
    /// @param data Payload byte span.
    /// @param dstAddr Optional explicit destination address.
    /// @param outUnixTargetId Output receiving `AF_UNIX` socket slot index, or `-1`.
    /// @return Bytes accepted or transmitted, or negative errno.
    template <NetFrameDevice Dev>
    int64_t dispatchSendDgramWithTarget(Dev& dev, NetSocket& sock, victorios::types::Span<const uint8_t> data,
        const NetEndpointAddr* dstAddr, int32_t& outUnixTargetId) noexcept
    {
        const NetEndpointAddr target = dstAddr != nullptr ? *dstAddr : sock.peerAddr;
        if ((sock.domain == kAfUnix) && (target.family == static_cast<uint16_t>(kAfUnix))
            && (data.size() <= kMaxDgramBytes)) {
            return sendLocalDgramWithTarget(sock, target, data, outUnixTargetId);
        }
        return sendDgram(dev, sock, data, dstAddr);
    }

    /// @brief Dispatch a stream send while recording any receiving `AF_UNIX` peer slot.
    /// @tparam Dev Frame device satisfying `NetFrameDevice`.
    /// @param dev Active frame transport device.
    /// @param sock Sender socket state.
    /// @param data Payload byte span.
    /// @param outUnixTargetId Output receiving `AF_UNIX` peer slot index, or `-1`.
    /// @return Bytes accepted or transmitted, or negative errno.
    template <NetFrameDevice Dev>
    int64_t dispatchSendStreamWithTarget(
        Dev& dev, NetSocket& sock, victorios::types::Span<const uint8_t> data, int32_t& outUnixTargetId) noexcept
    {
        if (sock.state == NetSocketState::SynSent)
            return victorios::abi::kErrAgain;
        if (sock.state != NetSocketState::Connected)
            return victorios::abi::kErrNotConn;
        outUnixTargetId = ((sock.domain == kAfUnix) && !sock.isRemote) ? sock.peerId : -1;
        return sock.isRemote ? sendRemoteStream(dev, sock, data) : sendLocalStream(sock, data);
    }

    /// @brief Drain up to 32 Ethernet frames from `dev` and dispatch `ARP` and IPv4 packets.
    /// @tparam Dev Frame device satisfying `NetFrameDevice`.
    /// @param dev Active frame transport device.
    /// @param nowTicks Current monotonic tick count.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates state via member call, reference, or local pointer
    template <NetFrameDevice Dev> void drainRxFrames(Dev& dev, uint64_t nowTicks) noexcept
    {
        uint8_t frameBuf[1600] {};
        for (size_t count = 0U; count < 32U; ++count) {
            size_t rxLen = 0U;
            if (!dev.receiveFrame(frameBuf, rxLen))
                break;
            EthernetView eth {};
            if (!parseEthernet(victorios::types::Span<const uint8_t>(frameBuf, rxLen), eth))
                continue;
            if (eth.etherType == kEthTypeArp)
                handleArp(dev, eth.payload);
            else if (eth.etherType == kEthTypeIpv4)
                handleIpv4(dev, eth.payload, nowTicks);
        }
    }

    /// @brief Dispatch a validated IPv4 packet to `ICMP`, `UDP`, or `TCP` handlers.
    /// @tparam Dev Frame device satisfying `NetFrameDevice`.
    /// @param dev Active frame transport device.
    /// @param payload Raw IPv4 packet span.
    /// @param nowTicks Current monotonic tick count.
    template <NetFrameDevice Dev>
    void handleIpv4(Dev& dev, victorios::types::Span<const uint8_t> payload, uint64_t nowTicks) noexcept
    {
        Ipv4View ip {};
        if (!parseIpv4(payload, ip))
            return;
        const uint32_t subnetBcast = m_localIp | ~m_netmask;
        if ((ip.dstIp != m_localIp) && (ip.dstIp != 0xFFFFFFFFU) && (ip.dstIp != subnetBcast))
            return;
        if (ip.protocol == kIpProtoIcmp) {
            handleIpv4Icmp(dev, ip, payload);
        } else if (ip.protocol == kIpProtoUdp) {
            handleIpv4Udp(ip);
        } else if (ip.protocol == kIpProtoTcp) {
            handleTcp(dev, ip, nowTicks);
        } else {
            (void)nowTicks;
        }
    }

    /// @brief Read identity and buffer-size `SOL_SOCKET` options.
    /// @param sock Active socket.
    /// @param optName Option identifier.
    /// @param outValue Output option integer value.
    /// @return True when `optName` matched one of these options.
    static bool getSolSocketIdentityOpt(const NetSocket& sock, int32_t optName, int32_t& outValue) noexcept
    {
        switch (optName) {
        case kSoType:
            outValue = sock.type;
            return true;
        case kSoDomain:
            outValue = sock.domain;
            return true;
        case kSoProtocol:
            outValue = sock.protocol;
            return true;
        case kSoAcceptConn:
            outValue = (sock.state == NetSocketState::Listening) ? 1 : 0;
            return true;
        case kSoSndBuf:
        case kSoRcvBuf:
            outValue = static_cast<int32_t>(kNetStreamBufBytes);
            return true;
        default:
            return false;
        }
    }

    /// @brief Read flag, error, and timeout `SOL_SOCKET` options.
    /// @param sock Active socket.
    /// @param optName Option identifier.
    /// @param outValue Output option integer value.
    /// @return Zero on success, or `kErrNoProtoOpt`.
    static int64_t getSolSocketFlagOpt(NetSocket& sock, int32_t optName, int32_t& outValue) noexcept
    {
        switch (optName) {
        case kSoError:
            outValue       = sock.lastError;
            sock.lastError = 0;
            return 0LL;
        case kSoReuseAddr:
            outValue = sock.reuseAddr ? 1 : 0;
            return 0LL;
        case kSoBroadcast:
            outValue = sock.broadcast ? 1 : 0;
            return 0LL;
        case kSoKeepAlive:
            outValue = sock.keepAlive ? 1 : 0;
            return 0LL;
        case kSoRcvTimeoOld:
        case kSoRcvTimeoNew:
            outValue = static_cast<int32_t>(sock.rcvTimeoutMs);
            return 0LL;
        case kSoSndTimeoOld:
        case kSoSndTimeoNew:
            outValue = static_cast<int32_t>(sock.sndTimeoutMs);
            return 0LL;
        default:
            return victorios::abi::kErrNoProtoOpt;
        }
    }

    /// @brief Apply a `SOL_SOCKET` option update on `sock`.
    /// @param sock Active socket.
    /// @param optName Option identifier.
    /// @param value Option integer value.
    /// @return Zero on success, or negative errno.
    static int64_t setSolSocketOpt(NetSocket& sock, int32_t optName, int32_t value) noexcept
    {
        switch (optName) {
        case kSoReuseAddr:
            sock.reuseAddr = (value != 0);
            return 0LL;
        case kSoBroadcast:
            sock.broadcast = (value != 0);
            return 0LL;
        case kSoKeepAlive:
            sock.keepAlive = (value != 0);
            return 0LL;
        case kSoRcvTimeoOld:
        case kSoRcvTimeoNew:
            if (value < 0)
                return victorios::abi::kErrInvalidArg;
            sock.rcvTimeoutMs = static_cast<uint32_t>(value);
            return 0LL;
        case kSoSndTimeoOld:
        case kSoSndTimeoNew:
            if (value < 0)
                return victorios::abi::kErrInvalidArg;
            sock.sndTimeoutMs = static_cast<uint32_t>(value);
            return 0LL;
        case kSoSndBuf:
        case kSoRcvBuf:
            return 0LL;
        default:
            return victorios::abi::kErrNoProtoOpt;
        }
    }
};

} // namespace victorios::net
