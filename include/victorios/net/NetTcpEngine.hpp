#pragma once

#include "victorios/abi/Syscall.hpp"
#include "victorios/net/NetIpUdp.hpp"
#include "victorios/net/NetProtocols.hpp"
#include "victorios/net/NetSocketTypes.hpp"
#include "victorios/types/Freestanding.hpp"

#include <stddef.h>
#include <stdint.h>

/// @brief Transmission Control Protocol (`TCP`) state machine and segment layer for `NetStack`.
namespace victorios::net {

/// @brief Non-polymorphic base implementing the `TCP` state machine and connection lifecycle.
/// @satisfies VICTORIOS-SRV-NET-001-10
class NetTcpBase : public NetIpUdpBase {
protected:
    /// @brief Generate an `RFC` 6528 keyed `ChaCha20` `TCP` Initial Sequence Number (`ISN`).
    /// @param localIp Local IPv4 address in host byte order.
    /// @param remoteIp Remote IPv4 address in host byte order.
    /// @param localPort Local `TCP` port in host byte order.
    /// @param remotePort Remote `TCP` port in host byte order.
    /// @param nowTicks Current monotonic tick count.
    /// @return Unpredictable 32-bit `TCP` initial sequence number.
    uint32_t generateTcpIsn(
        uint32_t localIp, uint32_t remoteIp, uint16_t localPort, uint16_t remotePort, uint64_t nowTicks) noexcept
    {
        uint32_t keyWords[8] {};
        for (size_t w = 0U; w < 8U; ++w) {
            const size_t b = w * 4U;
            keyWords[w]    = static_cast<uint32_t>(m_isnSecret[b]) | (static_cast<uint32_t>(m_isnSecret[b + 1U]) << 8U)
                | (static_cast<uint32_t>(m_isnSecret[b + 2U]) << 16U)
                | (static_cast<uint32_t>(m_isnSecret[b + 3U]) << 24U);
        }
        const uint32_t nonce[3] {
            localIp,
            remoteIp,
            (static_cast<uint32_t>(localPort) << 16U) | static_cast<uint32_t>(remotePort),
        };
        uint8_t block[victorios::sys::kChaChaBlockBytes] {};
        victorios::sys::EntropyPool::chacha20Block(keyWords, 0U, nonce, block);
        const uint32_t prf = static_cast<uint32_t>(block[0]) | (static_cast<uint32_t>(block[1]) << 8U)
            | (static_cast<uint32_t>(block[2]) << 16U) | (static_cast<uint32_t>(block[3]) << 24U);
        return prf + static_cast<uint32_t>(nowTicks * 25000ULL) + (m_rng.nextU32() & 0xFFFFU);
    }

    /// @brief Expire half-open `SYN_RECEIVED` sockets and retransmit timed-out `SYN` segments.
    /// @tparam Dev Frame device satisfying `NetFrameDevice`.
    /// @param dev Active frame transport device.
    /// @param nowTicks Current monotonic tick count.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates state via member call, reference, or local pointer
    template <NetFrameDevice Dev> void driveTcpSynTimers(Dev& dev, uint64_t nowTicks) noexcept
    {
        for (size_t i = 0U; i < kMaxNetSockets; ++i) {
            NetSocket& sock = m_sockets[i];
            if ((sock.state == NetSocketState::SynReceived)
                && (nowTicks >= sock.tcpLastTxTick + kSynRecvTimeoutTicks)) {
                sock = NetSocket {};
                continue;
            }
            // else: intentionally unhandled
            if ((sock.state != NetSocketState::SynSent) || (nowTicks < sock.tcpLastTxTick + 50ULL))
                continue;
            if (sock.tcpRetries >= 3U) {
                sock.lastError  = 110; // ETIMEDOUT
                sock.state      = NetSocketState::Closed;
                sock.peerClosed = true;
            } else if (dev.isInitialized()) {
                ++sock.tcpRetries;
                sock.tcpLastTxTick = nowTicks;
                // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best-effort network frame transmission
                (void)sendTcpSegment(
                    dev, makeSocketTcpHdr(sock, sock.tcpIss, 0U, kTcpFlagSyn), victorios::types::Span<const uint8_t>());
            }
            // else: intentionally unhandled
        }
    }

    /// @brief Initiate a three-way remote `TCP` handshake for `client`.
    /// @tparam Dev Frame device satisfying `NetFrameDevice`.
    /// @param dev Active frame transport device.
    /// @param client Client stream socket.
    /// @param addr Remote IPv4 endpoint address.
    /// @param nowTicks Current monotonic tick count.
    /// @return `kErrInProgress` on `SYN` transmission, or negative errno.
    template <NetFrameDevice Dev>
    int64_t connectRemoteTcp(Dev& dev, NetSocket& client, const NetEndpointAddr& addr, uint64_t nowTicks) noexcept
    {
        if (!dev.isInitialized())
            return victorios::abi::kErrNetUnreach;
        if (addr.port == 0U)
            return victorios::abi::kErrConnRefused;
        if (client.localAddr.port == 0U)
            client.localAddr.port = allocateEphemeralPort(kSockStream);
        client.localAddr.ipv4 = m_localIp;
        client.peerAddr       = addr;
        client.isRemote       = true;
        client.state          = NetSocketState::SynSent;
        client.lastError      = 0;
        client.peerClosed     = false;
        client.tcpIss         = generateTcpIsn(
            client.localAddr.ipv4, client.peerAddr.ipv4, client.localAddr.port, client.peerAddr.port, nowTicks);
        client.tcpSndUna     = client.tcpIss;
        client.tcpSndNxt     = client.tcpIss + 1U;
        client.tcpRcvNxt     = 0U;
        client.tcpLastTxTick = nowTicks;
        client.tcpRetries    = 0U;

        if (!sendTcpSegment(dev, makeSocketTcpHdr(client, client.tcpIss, 0U, kTcpFlagSyn),
                victorios::types::Span<const uint8_t>())) {
            client.state = NetSocketState::Unbound;
            return victorios::abi::kErrNetUnreach;
        }
        return victorios::abi::kErrInProgress;
    }

    /// @brief Transmit one `TCP` data segment for a connected remote stream socket.
    /// @tparam Dev Frame device satisfying `NetFrameDevice`.
    /// @param dev Active frame transport device.
    /// @param sock Connected remote stream socket.
    /// @param data Payload bytes to send.
    /// @return Bytes transmitted, or negative errno.
    template <NetFrameDevice Dev>
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates state via member call, reference, or local pointer
    int64_t sendRemoteStream(Dev& dev, NetSocket& sock, victorios::types::Span<const uint8_t> data) noexcept
    {
        if (!dev.isInitialized())
            return victorios::abi::kErrNetUnreach;
        if (data.empty())
            return 0LL;
        if (sock.tcpPeerWin == 0U)
            return victorios::abi::kErrAgain;
        const size_t mssBound = data.size() < kMaxTcpMss ? data.size() : kMaxTcpMss;
        const size_t chunk
            = mssBound < static_cast<size_t>(sock.tcpPeerWin) ? mssBound : static_cast<size_t>(sock.tcpPeerWin);
        const TcpHeaderSpec hdr = makeSocketTcpHdr(sock, sock.tcpSndNxt, sock.tcpRcvNxt,
            static_cast<unsigned char>(
                static_cast<unsigned int>(kTcpFlagPsh) | static_cast<unsigned int>(kTcpFlagAck)));
        if (!sendTcpSegment(dev, hdr, data.subspan(0U, chunk)))
            return victorios::abi::kErrNetUnreach;
        sock.tcpSndNxt += static_cast<uint32_t>(chunk);
        return static_cast<int64_t>(chunk);
    }

    /// @brief Close the write half of `sock` and notify its local or remote peer.
    /// @tparam Dev Frame device satisfying `NetFrameDevice`.
    /// @param dev Active frame transport device.
    /// @param sock Socket undergoing write shutdown.
    template <NetFrameDevice Dev> void shutdownWriteHalf(Dev& dev, NetSocket& sock) noexcept
    {
        const bool firstWriteClose = !sock.writeClosed;
        sock.writeClosed           = true;
        if (!sock.isRemote && (sock.peerId >= 0)) {
            NetSocket* peer = getValidPeer(sock);
            if (peer != nullptr)
                peer->peerClosed = true;
            return;
        }
        if (firstWriteClose && sock.isRemote && (sock.state == NetSocketState::Connected) && dev.isInitialized()) {
            const TcpHeaderSpec hdr = makeSocketTcpHdr(sock, sock.tcpSndNxt, sock.tcpRcvNxt,
                static_cast<unsigned char>(
                    static_cast<unsigned int>(kTcpFlagFin) | static_cast<unsigned int>(kTcpFlagAck)));
            // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best-effort network frame transmission
            (void)sendTcpSegment(dev, hdr, victorios::types::Span<const uint8_t>());
            sock.tcpSndNxt += 1U;
        }
    }

    /// @brief Construct a `TcpHeaderSpec` from a socket's local and peer endpoints.
    /// @param sock Connected or connecting remote `TCP` socket.
    /// @param seqNum Segment sequence number.
    /// @param ackNum Segment acknowledgment number.
    /// @param flags `TCP` control flags.
    /// @return Populated `TcpHeaderSpec` with receive window set.
    static constexpr TcpHeaderSpec makeSocketTcpHdr(
        const NetSocket& sock, uint32_t seqNum, uint32_t ackNum, uint8_t flags) noexcept
    {
        return TcpHeaderSpec {
            .srcIp   = sock.localAddr.ipv4,
            .dstIp   = sock.peerAddr.ipv4,
            .srcPort = sock.localAddr.port,
            .dstPort = sock.peerAddr.port,
            .seqNum  = seqNum,
            .ackNum  = ackNum,
            .flags   = flags,
            .window  = static_cast<uint16_t>(kNetStreamBufBytes),
        };
    }

    /// @brief Encode and send a `TCP` segment inside an IPv4 packet.
    /// @tparam Dev Frame device satisfying `NetFrameDevice`.
    /// @param dev Active frame transport device.
    /// @param hdr `TCP` header parameters.
    /// @param payload Segment payload bytes.
    /// @return True when queued or transmitted cleanly.
    template <NetFrameDevice Dev>
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates state via member call, reference, or local pointer
    bool sendTcpSegment(Dev& dev, const TcpHeaderSpec& hdr, victorios::types::Span<const uint8_t> payload) noexcept
    {
        uint8_t tcpBuf[1500] {};
        const size_t tcpLen = encodeTcp(hdr, payload, tcpBuf);
        if (tcpLen == 0U)
            return false;
        return sendIpv4Packet(dev, hdr.dstIp, kIpProtoTcp, victorios::types::Span<const uint8_t>(tcpBuf, tcpLen));
    }

    /// @brief Reset unaccepted backlog clients attached to a closing listener socket.
    /// @param sock Listener socket being closed.
    void abortBacklogClients(const NetSocket& sock) noexcept
    {
        for (size_t i = 0U; i < sock.backlogCount; ++i) {
            const int32_t pending = sock.backlog[i];
            if ((pending < 0) || (static_cast<size_t>(pending) >= kMaxNetSockets))
                continue;
            NetSocket& child = m_sockets[static_cast<size_t>(pending)];
            if (child.peerId >= 0) {
                NetSocket* client = getValidPeer(child);
                if (client != nullptr) {
                    client->peerId         = -1;
                    client->peerGeneration = 0ULL;
                    client->peerClosed     = true;
                    client->lastError      = 104;
                }
            }
            child = NetSocket {};
        }
    }

    /// @brief Clear half-open `TCP` `SYN_RECEIVED` sockets tied to a closed listener generation.
    /// @param listenerId Slot index of the closed listener.
    /// @param closedGen Allocation generation of the closed listener.
    void abortHalfOpenChildren(int32_t listenerId, uint64_t closedGen) noexcept
    {
        for (size_t i = 0U; i < kMaxNetSockets; ++i) {
            NetSocket& cand = m_sockets[i];
            if ((cand.state == NetSocketState::SynReceived) && (cand.peerId == listenerId)
                && (cand.peerGeneration == closedGen)) {
                cand = NetSocket {};
            }
        }
    }

    /// @brief Close a socket slot immediately and notify any local or remote peer.
    /// @tparam Dev Frame device satisfying `NetFrameDevice`.
    /// @param dev Active frame transport device.
    /// @param sockId Socket identifier to free.
    template <NetFrameDevice Dev> void closeImmediate(Dev& dev, int32_t sockId) noexcept
    {
        NetSocket* sock = getSocket(sockId);
        if (sock == nullptr)
            return;
        if (sock->isRemote && (sock->state == NetSocketState::Connected) && !sock->writeClosed && dev.isInitialized()) {
            const TcpHeaderSpec hdr = makeSocketTcpHdr(*sock, sock->tcpSndNxt, sock->tcpRcvNxt,
                static_cast<unsigned char>(
                    static_cast<unsigned int>(kTcpFlagFin) | static_cast<unsigned int>(kTcpFlagAck)));
            // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best-effort network frame transmission
            (void)sendTcpSegment(dev, hdr, victorios::types::Span<const uint8_t>());
        }
        if (sock->peerId >= 0) {
            NetSocket* peer = getValidPeer(*sock);
            if (peer != nullptr) {
                peer->peerClosed     = true;
                peer->peerId         = -1;
                peer->peerGeneration = 0ULL;
            }
        }
        const uint64_t closedGen = sock->generation;
        const bool wasListening  = (sock->state == NetSocketState::Listening);
        abortBacklogClients(*sock);
        if (wasListening)
            abortHalfOpenChildren(sockId, closedGen);
        *sock = NetSocket {};
    }

    /// @brief Find an existing remote `TCP` socket matching the incoming 4-tuple.
    /// @param ip Parsed IPv4 header.
    /// @param seg Parsed `TCP` segment.
    /// @param outIdx Output socket slot index on match, or `-1`.
    /// @return Pointer to matching socket, or nullptr.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - returns mutable pointer to internal storage
    NetSocket* findMatchingTcpSocket(const Ipv4View& ip, const TcpView& seg, int32_t& outIdx) noexcept
    {
        outIdx = -1;
        for (size_t i = 0U; i < kMaxNetSockets; ++i) {
            NetSocket& s = m_sockets[i];
            if (!s.isRemote || (s.domain != kAfInet) || (s.type != kSockStream))
                continue;
            const bool active = (s.state == NetSocketState::SynSent) || (s.state == NetSocketState::SynReceived)
                || (s.state == NetSocketState::Connected);
            if (active && (s.localAddr.port == seg.dstPort) && (s.peerAddr.port == seg.srcPort)
                && (s.peerAddr.ipv4 == ip.srcIp)) {
                outIdx = static_cast<int32_t>(i);
                return &s;
            }
        }
        // else: intentionally unhandled
        return nullptr;
    }

    /// @brief Locate a listening `AF_INET` stream socket accepting a `SYN` on `seg.dstPort`.
    /// @param ip Parsed IPv4 header.
    /// @param seg Parsed `TCP` `SYN` segment.
    /// @return Listener socket index, or `-1`.
    int32_t findTcpListener(const Ipv4View& ip, const TcpView& seg) const noexcept
    {
        for (size_t i = 0U; i < kMaxNetSockets; ++i) {
            const NetSocket& s = m_sockets[i];
            if ((s.state == NetSocketState::Listening) && (s.domain == kAfInet) && (s.type == kSockStream)
                && (s.localAddr.port == seg.dstPort) && ((s.localAddr.ipv4 == 0U) || (s.localAddr.ipv4 == ip.dstIp))
                && (s.backlogCount < kMaxSocketBacklog)) {
                return static_cast<int32_t>(i);
            }
        }
        return -1;
    }

    /// @brief Count sockets currently in the half-open `SYN_RECEIVED` state.
    /// @return Active `SYN_RECEIVED` socket count.
    size_t countSynReceivedSockets() const noexcept
    {
        size_t count = 0U;
        for (size_t i = 0U; i < kMaxNetSockets; ++i) {
            if (m_sockets[i].state == NetSocketState::SynReceived)
                ++count;
        }
        return count;
    }

    /// @brief Accept an incoming remote `TCP` `SYN` into a half-open child socket.
    /// @tparam Dev Frame device satisfying `NetFrameDevice`.
    /// @param dev Active frame transport device.
    /// @param ip Parsed IPv4 header.
    /// @param seg Parsed `TCP` `SYN` segment.
    /// @param nowTicks Current monotonic tick count.
    /// @return True when a listener handled the `SYN`, including cap drops.
    template <NetFrameDevice Dev>
    bool handleTcpListenSyn(Dev& dev, const Ipv4View& ip, const TcpView& seg, uint64_t nowTicks) noexcept
    {
        const int32_t listenerIdx = findTcpListener(ip, seg);
        if (listenerIdx < 0)
            return false;
        if (countSynReceivedSockets() >= kMaxHalfOpenSynSockets)
            return true;
        const int64_t childId
            = create(kAfInet, kSockStream, kIpProtoTcp, false, m_sockets[static_cast<size_t>(listenerIdx)].ownerUid);
        if (childId < 0LL)
            return false;
        NetSocket& child     = m_sockets[static_cast<size_t>(childId)];
        child.state          = NetSocketState::SynReceived;
        child.isRemote       = true;
        child.peerId         = listenerIdx;
        child.peerGeneration = m_sockets[static_cast<size_t>(listenerIdx)].generation;
        child.localAddr      = NetEndpointAddr {
            .family   = static_cast<uint16_t>(kAfInet),
            .port     = seg.dstPort,
            .ipv4     = ip.dstIp,
            .pathLen  = 0U,
            .unixPath = {},
        };
        child.peerAddr = NetEndpointAddr {
            .family   = static_cast<uint16_t>(kAfInet),
            .port     = seg.srcPort,
            .ipv4     = ip.srcIp,
            .pathLen  = 0U,
            .unixPath = {},
        };
        child.tcpIss = generateTcpIsn(
            child.localAddr.ipv4, child.peerAddr.ipv4, child.localAddr.port, child.peerAddr.port, nowTicks);
        child.tcpSndUna         = child.tcpIss;
        child.tcpSndNxt         = child.tcpIss + 1U;
        child.tcpRcvNxt         = seg.seqNum + 1U;
        child.tcpPeerWin        = seg.window;
        child.tcpLastTxTick     = nowTicks;
        const TcpHeaderSpec hdr = makeSocketTcpHdr(child, child.tcpIss, child.tcpRcvNxt,
            static_cast<unsigned char>(
                static_cast<unsigned int>(kTcpFlagSyn) | static_cast<unsigned int>(kTcpFlagAck)));
        if (!sendTcpSegment(dev, hdr, victorios::types::Span<const uint8_t>()))
            child = NetSocket {};
        return true;
    }

    /// @brief Send an `RFC` 9293 reset segment for an unmatched non-`RST` `TCP` packet.
    /// @tparam Dev Frame device satisfying `NetFrameDevice`.
    /// @param dev Active frame transport device.
    /// @param ip Parsed IPv4 header.
    /// @param seg Unmatched `TCP` segment.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates state via member call, reference, or local pointer
    template <NetFrameDevice Dev> void sendTcpUnmatchedRst(Dev& dev, const Ipv4View& ip, const TcpView& seg) noexcept
    {
        const uint32_t subnetBcast = m_localIp | ~m_netmask;
        if ((ip.dstIp == 0xFFFFFFFFU) || (ip.dstIp == subnetBcast))
            return;
        if ((static_cast<unsigned int>(seg.flags) & static_cast<unsigned int>(kTcpFlagRst)) != 0U)
            return;
        const uint32_t rstSeq
            = (static_cast<unsigned int>(seg.flags) & static_cast<unsigned int>(kTcpFlagAck)) != 0U ? seg.ackNum : 0U;
        const uint32_t rstAck = seg.seqNum + static_cast<uint32_t>(seg.payload.size())
            + (((static_cast<unsigned int>(seg.flags)
                    & (static_cast<unsigned int>(kTcpFlagSyn) | static_cast<unsigned int>(kTcpFlagFin)))
                   != 0U)
                    ? 1U
                    : 0U);
        const uint8_t rstFlags = static_cast<uint8_t>(kTcpFlagRst
            | ((static_cast<unsigned int>(seg.flags) & static_cast<unsigned int>(kTcpFlagAck)) == 0U ? kTcpFlagAck
                                                                                                     : 0U));
        const TcpHeaderSpec hdr {
            .srcIp   = ip.dstIp,
            .dstIp   = ip.srcIp,
            .srcPort = seg.dstPort,
            .dstPort = seg.srcPort,
            .seqNum  = rstSeq,
            .ackNum  = rstAck,
            .flags   = rstFlags,
            .window  = static_cast<uint16_t>(kNetStreamBufBytes),
        };
        // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best-effort network frame transmission
        (void)sendTcpSegment(dev, hdr, victorios::types::Span<const uint8_t>());
    }

    /// @brief Process a `TCP` `RST` segment against a matched remote socket.
    /// @tparam Dev Frame device satisfying `NetFrameDevice`.
    /// @param dev Active frame transport device.
    /// @param match Matched remote `TCP` socket.
    /// @param seg Parsed `TCP` reset segment.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates state via member call, reference, or local pointer
    template <NetFrameDevice Dev> void handleTcpRst(Dev& dev, NetSocket& match, const TcpView& seg) noexcept
    {
        if (match.state == NetSocketState::SynSent) {
            if (((static_cast<unsigned int>(seg.flags) & static_cast<unsigned int>(kTcpFlagAck)) == 0U)
                || (seg.ackNum != match.tcpSndNxt))
                return;
            match.lastError  = 111;
            match.peerClosed = true;
            match.state      = NetSocketState::Closed;
            return;
        }
        if (seg.seqNum != match.tcpRcvNxt) {
            if (static_cast<uint32_t>(seg.seqNum - match.tcpRcvNxt) < kNetStreamBufBytes) {
                const TcpHeaderSpec hdr = makeSocketTcpHdr(match, match.tcpSndNxt, match.tcpRcvNxt, kTcpFlagAck);
                // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best-effort network frame transmission
                (void)sendTcpSegment(dev, hdr, victorios::types::Span<const uint8_t>());
            }
            return;
        }
        if (match.state == NetSocketState::SynReceived) {
            match = NetSocket {};
            return;
        }
        match.lastError  = 104;
        match.peerClosed = true;
        match.state      = NetSocketState::Closed;
    }

    /// @brief Complete the client handshake upon receiving a valid `SYN+ACK` in `SynSent`.
    /// @tparam Dev Frame device satisfying `NetFrameDevice`.
    /// @param dev Active frame transport device.
    /// @param match Client socket in `SynSent`.
    /// @param seg Incoming `TCP` segment.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates state via member call, reference, or local pointer
    template <NetFrameDevice Dev> void handleTcpSynSent(Dev& dev, NetSocket& match, const TcpView& seg) noexcept
    {
        if (((static_cast<unsigned int>(seg.flags)
                 & (static_cast<unsigned int>(kTcpFlagSyn) | static_cast<unsigned int>(kTcpFlagAck)))
                != (static_cast<unsigned int>(kTcpFlagSyn) | static_cast<unsigned int>(kTcpFlagAck)))
            || (seg.ackNum != match.tcpSndNxt))
            return;
        match.tcpSndUna         = seg.ackNum;
        match.tcpRcvNxt         = seg.seqNum + 1U;
        match.tcpPeerWin        = seg.window;
        match.state             = NetSocketState::Connected;
        const TcpHeaderSpec hdr = makeSocketTcpHdr(match, match.tcpSndNxt, match.tcpRcvNxt, kTcpFlagAck);
        // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best-effort network frame transmission
        (void)sendTcpSegment(dev, hdr, victorios::types::Span<const uint8_t>());
    }

    /// @brief Promote a half-open `SynReceived` socket to `Connected` and enqueue it on its listener.
    /// @tparam Dev Frame device satisfying `NetFrameDevice`.
    /// @param dev Active frame transport device.
    /// @param match Half-open child socket.
    /// @param matchIdx Slot index of `match`.
    /// @param seg Incoming `TCP` segment.
    /// @return True when `match` transitioned to `Connected` and remains open.
    template <NetFrameDevice Dev>
    bool handleTcpSynReceived(Dev& dev, NetSocket& match, int32_t matchIdx, const TcpView& seg) noexcept
    {
        if (((static_cast<unsigned int>(seg.flags) & static_cast<unsigned int>(kTcpFlagAck)) == 0U)
            || (seg.ackNum != match.tcpSndNxt))
            return false;
        match.tcpSndUna = seg.ackNum;
        match.state     = NetSocketState::Connected;
        if (match.peerId < 0)
            return true;
        NetSocket* listener  = getValidPeer(match);
        match.peerId         = -1;
        match.peerGeneration = 0ULL;
        if ((listener != nullptr) && (listener->state == NetSocketState::Listening) && (listener->domain == kAfInet)
            && (listener->type == kSockStream) && (listener->localAddr.port == match.localAddr.port)
            && (listener->backlogCount < kMaxSocketBacklog)) {
            listener->backlog[listener->backlogCount++] = matchIdx;
            return true;
        }
        closeImmediate(dev, matchIdx);
        return false;
    }

    /// @brief Process acknowledgments, payload data, and `FIN` on a connected remote `TCP` socket.
    /// @tparam Dev Frame device satisfying `NetFrameDevice`.
    /// @param dev Active frame transport device.
    /// @param match Connected remote `TCP` socket.
    /// @param seg Incoming `TCP` segment.
    template <NetFrameDevice Dev> void handleTcpConnected(Dev& dev, NetSocket& match, const TcpView& seg) noexcept
    {
        if ((static_cast<unsigned int>(seg.flags) & static_cast<unsigned int>(kTcpFlagAck)) != 0U) {
            const uint32_t delta    = static_cast<uint32_t>(seg.ackNum - match.tcpSndUna);
            const uint32_t inflight = static_cast<uint32_t>(match.tcpSndNxt - match.tcpSndUna);
            if (delta <= inflight) {
                match.tcpSndUna  = seg.ackNum;
                match.tcpPeerWin = seg.window;
            }
        }
        bool ackNeeded     = false;
        size_t acceptBytes = 0U;
        if (!seg.payload.empty() && (seg.seqNum == match.tcpRcvNxt)) {
            const size_t space = kNetStreamBufBytes - match.rxCount;
            acceptBytes        = seg.payload.size() < space ? seg.payload.size() : space;
            for (size_t i = 0U; i < acceptBytes; ++i) {
                const size_t tail = (match.rxHead + match.rxCount) % kNetStreamBufBytes;
                match.rxBuf[tail] = seg.payload[i];
                ++match.rxCount;
            }
            match.tcpRcvNxt += static_cast<uint32_t>(acceptBytes);
            ackNeeded = true;
        }
        if (((static_cast<unsigned int>(seg.flags) & static_cast<unsigned int>(kTcpFlagFin)) != 0U) && !match.peerClosed
            && (static_cast<uint32_t>(seg.seqNum + static_cast<uint32_t>(acceptBytes)) == match.tcpRcvNxt)) {
            match.tcpRcvNxt += 1U;
            match.peerClosed = true;
            ackNeeded        = true;
        }
        if (ackNeeded) {
            const TcpHeaderSpec hdr = makeSocketTcpHdr(match, match.tcpSndNxt, match.tcpRcvNxt, kTcpFlagAck);
            // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best-effort network frame transmission
            (void)sendTcpSegment(dev, hdr, victorios::types::Span<const uint8_t>());
        }
    }

    /// @brief Advance remote `TCP` connection state machines on segment arrival.
    /// @tparam Dev Frame device satisfying `NetFrameDevice`.
    /// @param dev Active frame transport device.
    /// @param ip Parsed IPv4 packet carrying the `TCP` segment.
    /// @param nowTicks Current monotonic tick count.
    template <NetFrameDevice Dev> void handleTcp(Dev& dev, const Ipv4View& ip, uint64_t nowTicks) noexcept
    {
        TcpView seg {};
        if (!parseTcp(ip.srcIp, ip.dstIp, ip.payload, seg))
            return;

        int32_t matchIdx = -1;
        NetSocket* match = findMatchingTcpSocket(ip, seg, matchIdx);
        if (match == nullptr) {
            if (((static_cast<unsigned int>(seg.flags) & static_cast<unsigned int>(kTcpFlagSyn)) != 0U)
                && ((static_cast<unsigned int>(seg.flags) & static_cast<unsigned int>(kTcpFlagAck)) == 0U)
                && handleTcpListenSyn(dev, ip, seg, nowTicks))
                return;
            sendTcpUnmatchedRst(dev, ip, seg);
            return;
        }
        if ((static_cast<unsigned int>(seg.flags) & static_cast<unsigned int>(kTcpFlagRst)) != 0U) {
            handleTcpRst(dev, *match, seg);
            return;
        }
        if (match->state == NetSocketState::SynSent) {
            handleTcpSynSent(dev, *match, seg);
            return;
        }
        if ((match->state == NetSocketState::SynReceived) && !handleTcpSynReceived(dev, *match, matchIdx, seg))
            return;
        if (match->state == NetSocketState::Connected)
            handleTcpConnected(dev, *match, seg);
    }
};

/// @brief Evaluate an incoming `RST` or `SYN` sequence against `RFC 5961` challenge-`ACK` rules.
/// @param rcvNext Expected next receive sequence number (`RCV.NXT`).
/// @param rcvWindow Current receive window size (`RCV.WND`).
/// @param segSeq Observed segment sequence number (`SEG.SEQ`).
/// @return `0` accept exact match, `1` send challenge `ACK`, `2` drop out-of-window.
/// @satisfies VICTORIOS-NET-002-02
constexpr uint8_t checkRfc5961Challenge(uint32_t rcvNext, uint32_t rcvWindow, uint32_t segSeq) noexcept
{
    if (segSeq == rcvNext) {
        return 0U;
    }
    const uint32_t delta = segSeq - rcvNext;
    if (delta < rcvWindow) {
        return 1U;
    }
    return 2U;
}

/// @brief Validate an echoed stateless `SYN`-cookie acknowledgment (`ackNum - 1 == expectedCookie`).
/// @param ackNum Incoming `ACK` sequence number.
/// @param expectedCookie Recomputed stateless `SYN` cookie.
/// @return True when the handshake `ACK` proves client reachability.
/// @satisfies VICTORIOS-NET-002-02
constexpr bool handleSynCookieAck(uint32_t ackNum, uint32_t expectedCookie) noexcept
{
    return (expectedCookie != 0U) && ((ackNum - 1U) == expectedCookie);
}

/// @brief Insert a bounded `SACK` range into a fixed 4-entry pool.
/// @param starts Start sequence array of length `4`.
/// @param ends End sequence array of length `4`.
/// @param count Mutable active `SACK` count (`<= 4`).
/// @param segStart Inclusive start sequence.
/// @param segEnd Exclusive end sequence.
/// @return True when inserted cleanly, or false on invalid range or full pool.
/// @satisfies VICTORIOS-NET-002-02
constexpr bool insertBoundedSack(
    uint32_t starts[4], uint32_t ends[4], size_t& count, uint32_t segStart, uint32_t segEnd) noexcept
{
    if ((starts == nullptr) || (ends == nullptr) || (count >= 4U) || (segEnd <= segStart)) {
        return false;
    }
    starts[count] = segStart;
    ends[count]   = segEnd;
    ++count;
    return true;
}

} // namespace victorios::net
