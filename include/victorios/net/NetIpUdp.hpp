#pragma once

#include "victorios/abi/Syscall.hpp"
#include "victorios/net/NetProtocols.hpp"
#include "victorios/net/NetSocketTypes.hpp"
#include "victorios/types/Freestanding.hpp"

#include <stddef.h>
#include <stdint.h>

/// @brief `ARP`, `IPv4`, `ICMP`, `UDP`, and local socket datagram layer for `NetStack`.
namespace victorios::net {

/// @brief Non-polymorphic base implementing neighbour resolution, `IPv4`, `UDP`, `ICMP`, and `AF_UNIX`.
/// @satisfies VICTORIOS-SRV-NET-001-11
class NetIpUdpBase : public NetSocketBase {
public:
    /// @brief Broadcast an `ARP` request for `targetIp` over `dev`.
    /// @tparam Dev Frame device satisfying `NetFrameDevice`.
    /// @param dev Active frame transport device.
    /// @param targetIp Target IPv4 address to resolve.
    /// @return True when the `ARP` frame transmitted cleanly.
    template <NetFrameDevice Dev> bool sendArpRequest(Dev& dev, uint32_t targetIp) noexcept
    {
        if (!dev.isInitialized())
            return false;
        static constexpr uint8_t kBcast[6] = { 0xFFU, 0xFFU, 0xFFU, 0xFFU, 0xFFU, 0xFFU };
        const uint8_t* mac                 = dev.macAddress();
        ArpPacket pkt {
            .opcode    = kArpOpRequest,
            .senderMac = { mac[0], mac[1], mac[2], mac[3], mac[4], mac[5] },
            .senderIp  = m_localIp,
            .targetMac = {},
            .targetIp  = targetIp,
        };
        uint8_t arpBuf[kArpPacketLen] {};
        // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best-effort network frame transmission
        (void)encodeArp(pkt, arpBuf);
        uint8_t ethBuf[64] {};
        const size_t ethLen = encodeEthernet(kBcast, mac, kEthTypeArp, arpBuf, ethBuf);
        const bool ok       = dev.transmitFrame(victorios::types::Span<const uint8_t>(ethBuf, ethLen));
        if (ok)
            recordArpRequest(targetIp);
        return ok;
    }

    /// @brief Check whether the `ARP` table contains an entry for `ip`.
    /// @param ip Target IPv4 address in host byte order.
    /// @return True when an active `ARP` entry exists.
    bool hasArpEntry(uint32_t ip) const noexcept
    {
        uint8_t dummy[6] {};
        return lookupArp(ip, dummy);
    }

protected:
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
            if (m_arp[i].valid && (m_arp[i].ip == ip)) {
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
            if (m_arpRequestedValid[i] && (m_arpRequestedIps[i] == targetIp))
                return;
            if (!m_arpRequestedValid[i] && (slot == kMaxArpEntries))
                slot = i;
        }
        if (slot == kMaxArpEntries)
            slot = 0U;
        m_arpRequestedValid[slot] = true;
        m_arpRequestedIps[slot]   = targetIp;
    }

    /// @brief Consume a pending outbound `ARP` request record matching `senderIp`.
    /// @param senderIp Sender IPv4 address of an incoming `ARP` reply.
    /// @return True when an outstanding request matched `senderIp`.
    bool consumeArpRequest(uint32_t senderIp) noexcept
    {
        for (size_t i = 0U; i < kMaxArpEntries; ++i) {
            if (m_arpRequestedValid[i] && (m_arpRequestedIps[i] == senderIp)) {
                m_arpRequestedValid[i] = false;
                m_arpRequestedIps[i]   = 0U;
                return true;
            }
        }
        return false;
    }

    /// @brief Select an `ARP` cache slot to update or evict, rejecting pinned-entry conflicts.
    /// @param ip Learned IPv4 address.
    /// @param mac Learned 6-byte `MAC` address.
    /// @return Slot index in `[0, kMaxArpEntries)`, or `kMaxArpEntries` when rejected/full.
    size_t selectArpSlot(uint32_t ip, const uint8_t mac[6]) noexcept
    {
        size_t freeSlot = kMaxArpEntries;
        for (size_t i = 0U; i < kMaxArpEntries; ++i) {
            if (m_arp[i].valid && (m_arp[i].ip == ip)) {
                if (m_arp[i].pinned && !macEquals(m_arp[i].mac, mac))
                    return kMaxArpEntries;
                return i;
            }
            if (!m_arp[i].valid && (freeSlot == kMaxArpEntries))
                freeSlot = i;
        }
        if (freeSlot != kMaxArpEntries)
            return freeSlot;
        for (size_t tries = 0U; tries < kMaxArpEntries; ++tries) {
            const size_t cand = (m_arpEvictCursor + tries) % kMaxArpEntries;
            if (!m_arp[cand].pinned) {
                m_arpEvictCursor = (cand + 1U) % kMaxArpEntries;
                return cand;
            }
        }
        return kMaxArpEntries;
    }

    /// @brief Insert or update an `ARP` cache mapping and flush matching queued packets.
    /// @tparam Dev Frame device satisfying `NetFrameDevice`.
    /// @param dev Active frame transport device.
    /// @param ip Learned IPv4 address in host byte order.
    /// @param mac Learned 6-byte `MAC` address.
    /// @param pinEntry True to pin this entry against overwrite and eviction.
    template <NetFrameDevice Dev>
    void learnArpAndFlush(Dev& dev, uint32_t ip, const uint8_t mac[6], bool pinEntry = false) noexcept
    {
        const size_t slot = selectArpSlot(ip, mac);
        if (slot == kMaxArpEntries)
            return;
        m_arp[slot].valid  = true;
        m_arp[slot].pinned = m_arp[slot].pinned || pinEntry;
        m_arp[slot].ip     = ip;
        for (size_t j = 0U; j < 6U; ++j)
            m_arp[slot].mac[j] = mac[j];

        for (size_t i = 0U; i < kMaxPendingArpFrames; ++i) {
            if (!m_pendingArp[i].active || (m_pendingArp[i].nextHopIp != ip))
                continue;
            uint8_t ethBuf[1536] {};
            const size_t ethLen = encodeEthernet(mac, dev.macAddress(), kEthTypeIpv4,
                victorios::types::Span<const uint8_t>(m_pendingArp[i].ipPacket, m_pendingArp[i].ipLen), ethBuf);
            if (ethLen > 0U)
                (void)dev.transmitFrame(victorios::types::Span<const uint8_t>(ethBuf, ethLen));
            m_pendingArp[i].active = false;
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
    bool sendIpv4Packet(Dev& dev, uint32_t dstIp, uint8_t proto, victorios::types::Span<const uint8_t> payload) noexcept
    {
        if (!dev.isInitialized())
            return false;
        uint8_t ipBuf[1504] {};
        const Ipv4HeaderSpec ipHdr {
            .srcIp = m_localIp,
            .dstIp = dstIp,
            .proto = proto,
            .id    = m_ipId++,
        };
        const size_t ipLen = encodeIpv4(ipHdr, payload, ipBuf);
        if ((ipLen == 0U) || (ipLen > 1500U))
            return false;

        const uint32_t nextHop = nextHopFor(dstIp);
        uint8_t dstMac[6] {};
        if (lookupArp(nextHop, dstMac)) {
            uint8_t ethBuf[1536] {};
            const size_t ethLen = encodeEthernet(
                dstMac, dev.macAddress(), kEthTypeIpv4, victorios::types::Span<const uint8_t>(ipBuf, ipLen), ethBuf);
            return (ethLen > 0U) && dev.transmitFrame(victorios::types::Span<const uint8_t>(ethBuf, ethLen));
        }

        for (size_t i = 0U; i < kMaxPendingArpFrames; ++i) {
            if (!m_pendingArp[i].active) {
                m_pendingArp[i].active    = true;
                m_pendingArp[i].nextHopIp = nextHop;
                m_pendingArp[i].ipLen     = static_cast<uint16_t>(ipLen);
                for (size_t j = 0U; j < ipLen; ++j)
                    m_pendingArp[i].ipPacket[j] = ipBuf[j];
                break;
            }
        }
        return sendArpRequest(dev, nextHop);
    }

    /// @brief Locate a listening local stream socket matching `client.domain` and `addr`.
    /// @param client Connecting client socket.
    /// @param addr Target listener endpoint address.
    /// @return Listener socket index, or `-1` when not found.
    int32_t findLocalStreamListener(const NetSocket& client, const NetEndpointAddr& addr) const noexcept
    {
        for (size_t i = 0U; i < kMaxNetSockets; ++i) {
            const NetSocket& s = m_sockets[i];
            if ((s.state != NetSocketState::Listening) || (s.domain != client.domain))
                continue;
            if (((client.domain == kAfInet) && (s.localAddr.port == addr.port))
                || ((client.domain == kAfUnix) && unixPathsEqual(s.localAddr, addr)))
                return static_cast<int32_t>(i);
        }
        return -1;
    }

    /// @brief Connect a local loopback or `AF_UNIX` stream socket to a listener.
    /// @param clientId Client socket slot index.
    /// @param addr Target listener endpoint address.
    /// @return Zero on success, or negative errno.
    int64_t connectLocalStream(int32_t clientId, const NetEndpointAddr& addr) noexcept
    {
        NetSocket& client = m_sockets[static_cast<size_t>(clientId)];
        if ((client.domain == kAfInet) && (addr.port == 0U))
            return victorios::abi::kErrConnRefused;
        if ((client.domain == kAfUnix) && (addr.pathLen == 0U))
            return victorios::abi::kErrInvalidArg;

        const int32_t listenerId = findLocalStreamListener(client, addr);
        if (listenerId < 0)
            return victorios::abi::kErrConnRefused;
        NetSocket& listener = m_sockets[static_cast<size_t>(listenerId)];
        if (listener.backlogCount >= kMaxSocketBacklog)
            return victorios::abi::kErrConnRefused;

        const int64_t srvRaw = create(listener.domain, listener.type, listener.protocol);
        if (srvRaw < 0LL)
            return srvRaw;
        const int32_t srvId = static_cast<int32_t>(srvRaw);
        linkLocalStreamPair(clientId, srvId, listener, addr);
        return 0LL;
    }

    /// @brief Populate addresses and link a newly accepted local stream socket pair.
    /// @param clientId Client socket index.
    /// @param srvId Accepted server child socket index.
    /// @param listener Listening socket receiving `srvId` on its backlog.
    /// @param addr Target endpoint address requested by the client.
    void linkLocalStreamPair(int32_t clientId, int32_t srvId, NetSocket& listener, const NetEndpointAddr& addr) noexcept
    {
        NetSocket& client = m_sockets[static_cast<size_t>(clientId)];
        NetSocket& srv    = m_sockets[static_cast<size_t>(srvId)];
        client.peerAddr   = addr;
        if (client.domain == kAfInet) {
            if (client.localAddr.port == 0U)
                client.localAddr.port = allocateEphemeralPort(kSockStream);
            if (client.localAddr.ipv4 == 0U)
                client.localAddr.ipv4 = kLoopbackIp;
            if (client.peerAddr.ipv4 == 0U)
                client.peerAddr.ipv4 = kLoopbackIp;
        }
        srv.state          = NetSocketState::Connected;
        srv.peerId         = clientId;
        srv.peerGeneration = client.generation;
        srv.localAddr      = listener.localAddr;
        if ((srv.domain == kAfInet) && (srv.localAddr.ipv4 == 0U))
            srv.localAddr.ipv4 = kLoopbackIp;
        srv.peerAddr                              = client.localAddr;
        client.state                              = NetSocketState::Connected;
        client.peerId                             = srvId;
        client.peerGeneration                     = srv.generation;
        client.isRemote                           = false;
        client.peerClosed                         = false;
        listener.backlog[listener.backlogCount++] = srvId;
    }

    /// @brief Deliver a datagram directly to a connected local peer socket.
    /// @param sock Sender socket.
    /// @param src Resolved source endpoint address.
    /// @param data Datagram payload bytes.
    /// @return Bytes delivered, or negative errno.
    int64_t sendLocalPeerDgram(
        NetSocket& sock, const NetEndpointAddr& src, victorios::types::Span<const uint8_t> data) noexcept
    {
        NetSocket* peer = getValidPeer(sock);
        if ((peer == nullptr) || sock.peerClosed)
            return victorios::abi::kErrPipe;
        if (sock.domain == kAfUnix) {
            size_t queuedBytes = 0U;
            for (size_t q = 0U; q < peer->dgramCount; ++q)
                queuedBytes += peer->dgrams[(peer->dgramHead + q) % kMaxDgramQueue].len;
            if ((peer->dgramCount >= kMaxDgramQueue) || (queuedBytes + data.size() > kNetStreamBufBytes))
                return victorios::abi::kErrAgain;
        }
        pushDatagram(*peer, src, data);
        return static_cast<int64_t>(data.size());
    }

    /// @brief Check whether `cand` matches the local datagram destination `target`.
    /// @param sock Sending socket state.
    /// @param cand Candidate receiving socket slot.
    /// @param target Destination endpoint address.
    /// @return True when `cand` is an eligible local receiver.
    static bool matchesLocalDgramTarget(
        const NetSocket& sock, const NetSocket& cand, const NetEndpointAddr& target) noexcept
    {
        if ((cand.state == NetSocketState::Unused) || (cand.domain != sock.domain) || (cand.type != kSockDgram))
            return false;
        if (sock.domain == kAfInet)
            return cand.localAddr.port == target.port;
        return (sock.domain == kAfUnix) && unixPathsEqual(cand.localAddr, target);
    }

    /// @brief Deliver a datagram locally to a connected peer or matching bound socket.
    /// @param sock Sender socket state.
    /// @param target Destination endpoint address.
    /// @param data Datagram payload span.
    /// @param outUnixTargetId Output receiving `AF_UNIX` socket slot index, or `-1`.
    /// @return Bytes accepted, or negative errno.
    int64_t sendLocalDgramWithTarget(NetSocket& sock, const NetEndpointAddr& target,
        victorios::types::Span<const uint8_t> data, int32_t& outUnixTargetId) noexcept
    {
        outUnixTargetId     = -1;
        NetEndpointAddr src = sock.localAddr;
        if ((src.family == static_cast<uint16_t>(kAfInet)) && (src.ipv4 == 0U))
            src.ipv4 = kLoopbackIp;
        if (sock.peerId >= 0) {
            outUnixTargetId = (sock.domain == kAfUnix) ? sock.peerId : -1;
            return sendLocalPeerDgram(sock, src, data);
        }
        for (size_t i = 0U; i < kMaxNetSockets; ++i) {
            if (matchesLocalDgramTarget(sock, m_sockets[i], target)) {
                outUnixTargetId = (sock.domain == kAfUnix) ? static_cast<int32_t>(i) : -1;
                pushDatagram(m_sockets[i], src, data);
                break;
            }
        }
        return static_cast<int64_t>(data.size());
    }

    /// @brief Deliver a datagram locally to a connected peer or matching bound socket.
    /// @param sock Sender socket state.
    /// @param target Destination endpoint address.
    /// @param data Datagram payload span.
    /// @return Bytes accepted, or negative errno.
    int64_t sendLocalDgram(
        NetSocket& sock, const NetEndpointAddr& target, victorios::types::Span<const uint8_t> data) noexcept
    {
        int32_t unusedTarget = -1;
        return sendLocalDgramWithTarget(sock, target, data, unusedTarget);
    }

    /// @brief Encode and transmit a remote `UDP` datagram over the physical `NIC`.
    /// @tparam Dev Frame device satisfying `NetFrameDevice`.
    /// @param dev Active frame transport device.
    /// @param sock Sender socket state.
    /// @param target Remote IPv4 destination endpoint.
    /// @param data Datagram payload span.
    /// @return Bytes transmitted, or negative errno.
    template <NetFrameDevice Dev>
    int64_t sendRemoteUdp(
        Dev& dev, NetSocket& sock, const NetEndpointAddr& target, victorios::types::Span<const uint8_t> data) noexcept
    {
        if (!dev.isInitialized())
            return victorios::abi::kErrNetUnreach;
        if (sock.localAddr.ipv4 == 0U)
            sock.localAddr.ipv4 = m_localIp;
        uint8_t udpBuf[1500] {};
        const UdpHeaderSpec udpHdr {
            .srcIp   = sock.localAddr.ipv4,
            .dstIp   = target.ipv4,
            .srcPort = sock.localAddr.port,
            .dstPort = target.port,
        };
        const size_t udpLen = encodeUdp(udpHdr, data, udpBuf);
        if (udpLen == 0U)
            return victorios::abi::kErrMsgSize;
        if (!sendIpv4Packet(dev, target.ipv4, kIpProtoUdp, victorios::types::Span<const uint8_t>(udpBuf, udpLen)))
            return victorios::abi::kErrNetUnreach;
        return static_cast<int64_t>(data.size());
    }

    /// @brief Send a datagram over local delivery or the physical `NIC`.
    /// @tparam Dev Frame device satisfying `NetFrameDevice`.
    /// @param dev Active frame transport device.
    /// @param sock Sender socket state.
    /// @param data Datagram payload span.
    /// @param dstAddr Optional explicit target address.
    /// @return Bytes accepted or transmitted, or negative errno.
    template <NetFrameDevice Dev>
    int64_t sendDgram(
        Dev& dev, NetSocket& sock, victorios::types::Span<const uint8_t> data, const NetEndpointAddr* dstAddr) noexcept
    {
        const NetEndpointAddr target = dstAddr != nullptr ? *dstAddr : sock.peerAddr;
        if (target.family == 0U)
            return victorios::abi::kErrDestAddrReq;
        if (target.family != static_cast<uint16_t>(sock.domain))
            return victorios::abi::kErrAfNoSupport;
        if (data.size() > kMaxDgramBytes)
            return victorios::abi::kErrMsgSize;
        if ((sock.domain == kAfInet) && (sock.localAddr.port == 0U))
            sock.localAddr.port = allocateEphemeralPort(kSockDgram);
        if ((sock.domain == kAfUnix) || isLocalIpv4(target.ipv4))
            return sendLocalDgram(sock, target, data);
        return sendRemoteUdp(dev, sock, target, data);
    }

    /// @brief Deliver an IPv4-encapsulated `ICMP` packet to all active raw `ICMP` sockets.
    /// @param srcIp Source IPv4 address in host byte order.
    /// @param ipPacket Complete IPv4 packet bytes.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates state via member call, reference, or local pointer
    void deliverRawIcmpToSockets(uint32_t srcIp, victorios::types::Span<const uint8_t> ipPacket) noexcept
    {
        const NetEndpointAddr rawSrc {
            .family   = static_cast<uint16_t>(kAfInet),
            .port     = 0U,
            .ipv4     = srcIp,
            .pathLen  = 0U,
            .unixPath = {},
        };
        for (size_t i = 0U; i < kMaxNetSockets; ++i) {
            NetSocket& rs = m_sockets[i];
            if ((rs.state != NetSocketState::Unused) && (rs.domain == kAfInet) && (rs.type == kSockRaw)
                && (rs.protocol == kIpProtoIcmp)) {
                pushDatagram(rs, rawSrc, ipPacket);
            }
        }
    }

    /// @brief Synthesize a loopback `ICMP` echo reply and deliver it to raw `ICMP` sockets.
    /// @param loopAddr Local loopback IPv4 address.
    /// @param data Raw `ICMP` echo request bytes.
    void synthesizeLoopbackIcmpReply(uint32_t loopAddr, victorios::types::Span<const uint8_t> data) noexcept
    {
        if (data[0] != kIcmpTypeEchoRequest)
            return;
        uint8_t icmpBuf[1480] {};
        for (size_t i = 0U; i < data.size(); ++i)
            icmpBuf[i] = data[i];
        icmpBuf[0]          = kIcmpTypeEchoReply;
        icmpBuf[2]          = 0U;
        icmpBuf[3]          = 0U;
        const uint16_t csum = internetChecksum(victorios::types::Span<const uint8_t>(icmpBuf, data.size()));
        icmpBuf[2]          = static_cast<uint8_t>(static_cast<unsigned int>(csum) >> 8U);
        icmpBuf[3]          = static_cast<uint8_t>(csum & 0xFFU);

        uint8_t ipBuf[1504] {};
        const Ipv4HeaderSpec ipHdr {
            .srcIp = loopAddr,
            .dstIp = loopAddr,
            .proto = kIpProtoIcmp,
            .id    = m_ipId++,
        };
        const size_t ipLen = encodeIpv4(ipHdr, victorios::types::Span<const uint8_t>(icmpBuf, data.size()), ipBuf);
        if ((ipLen > 0U) && (ipLen <= kMaxDgramBytes))
            deliverRawIcmpToSockets(loopAddr, victorios::types::Span<const uint8_t>(ipBuf, ipLen));
    }

    /// @brief Transmit a raw `ICMP` packet over loopback or the physical `NIC`.
    /// @tparam Dev Frame device satisfying `NetFrameDevice`.
    /// @param dev Active frame transport device.
    /// @param sock Sender raw socket state.
    /// @param data Raw `ICMP` header and payload bytes.
    /// @param dstAddr Optional destination address.
    /// @return Bytes transmitted cleanly, or negative errno.
    template <NetFrameDevice Dev>
    int64_t sendRawIcmp(
        Dev& dev, NetSocket& sock, victorios::types::Span<const uint8_t> data, const NetEndpointAddr* dstAddr) noexcept
    {
        const NetEndpointAddr target = dstAddr != nullptr ? *dstAddr : sock.peerAddr;
        if (target.family == 0U)
            return victorios::abi::kErrDestAddrReq;
        if (target.family != static_cast<uint16_t>(kAfInet))
            return victorios::abi::kErrAfNoSupport;
        if ((data.size() < kIcmpHeaderLen) || (data.size() > 1480U))
            return victorios::abi::kErrMsgSize;

        if (isLocalIpv4(target.ipv4)) {
            const uint32_t loopAddr = target.ipv4 == 0U ? kLoopbackIp : target.ipv4;
            synthesizeLoopbackIcmpReply(loopAddr, data);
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
    static void pushDatagram(
        NetSocket& dst, const NetEndpointAddr& src, victorios::types::Span<const uint8_t> payload) noexcept
    {
        if ((dst.dgramCount >= kMaxDgramQueue) || (payload.size() > kMaxDgramBytes))
            return;
        const size_t tail = (dst.dgramHead + dst.dgramCount) % kMaxDgramQueue;
        DgramPacket& pkt  = dst.dgrams[tail];
        pkt.src           = src;
        pkt.len           = static_cast<uint16_t>(payload.size());
        for (size_t i = 0U; i < payload.size(); ++i)
            pkt.data[i] = payload[i];
        ++dst.dgramCount;
    }

    /// @brief Process an incoming `ARP` packet, rejecting unsolicited replies and pinning gateway.
    /// @tparam Dev Frame device satisfying `NetFrameDevice`.
    /// @param dev Active frame transport device.
    /// @param payload Raw `ARP` packet span.
    template <NetFrameDevice Dev> void handleArp(Dev& dev, victorios::types::Span<const uint8_t> payload) noexcept
    {
        ArpPacket arp {};
        if (!parseArp(payload, arp))
            return;
        if ((arp.senderIp == 0U) || (arp.senderIp == m_localIp) || ((arp.senderMac[0] & 1U) != 0U))
            return;
        if (arp.targetIp != m_localIp)
            return;

        if (arp.opcode == kArpOpRequest) {
            learnArpAndFlush(dev, arp.senderIp, arp.senderMac, false);
            const uint8_t* mac = dev.macAddress();
            ArpPacket reply {
                .opcode    = kArpOpReply,
                .senderMac = { mac[0], mac[1], mac[2], mac[3], mac[4], mac[5] },
                .senderIp  = m_localIp,
                .targetMac = { arp.senderMac[0], arp.senderMac[1], arp.senderMac[2], arp.senderMac[3], arp.senderMac[4],
                    arp.senderMac[5] },
                .targetIp  = arp.senderIp,
            };
            uint8_t arpBuf[kArpPacketLen] {};
            // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best-effort network frame transmission
            (void)encodeArp(reply, arpBuf);
            uint8_t ethBuf[64] {};
            const size_t ethLen = encodeEthernet(arp.senderMac, mac, kEthTypeArp, arpBuf, ethBuf);
            (void)dev.transmitFrame(victorios::types::Span<const uint8_t>(ethBuf, ethLen));
        } else if ((arp.opcode == kArpOpReply) && consumeArpRequest(arp.senderIp)) {
            learnArpAndFlush(dev, arp.senderIp, arp.senderMac, arp.senderIp == m_gatewayIp);
        }
        // else: intentionally unhandled
    }

    /// @brief Process an incoming IPv4 `ICMP` packet, replying to echo requests.
    /// @tparam Dev Frame device satisfying `NetFrameDevice`.
    /// @param dev Active frame transport device.
    /// @param ip Parsed IPv4 header and payload.
    /// @param rawPacket Full IPv4 packet bytes for raw socket delivery.
    template <NetFrameDevice Dev>
    void handleIpv4Icmp(Dev& dev, const Ipv4View& ip, victorios::types::Span<const uint8_t> rawPacket) noexcept
    {
        deliverRawIcmpToSockets(ip.srcIp, rawPacket);
        IcmpEchoView icmp {};
        if (!parseIcmpEcho(ip.payload, icmp))
            return;
        if (icmp.type == kIcmpTypeEchoRequest) {
            const uint32_t subnetBcast = m_localIp | ~m_netmask;
            if ((ip.dstIp == 0xFFFFFFFFU) || (ip.dstIp == subnetBcast))
                return;
            uint8_t replyBuf[1480] {};
            const size_t len
                = encodeIcmpEcho(kIcmpTypeEchoReply, icmp.identifier, icmp.sequence, icmp.payload, replyBuf);
            if (len > 0U)
                // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best-effort network frame transmission
                (void)sendIpv4Packet(dev, ip.srcIp, kIpProtoIcmp, victorios::types::Span<const uint8_t>(replyBuf, len));
        } else if (icmp.type == kIcmpTypeEchoReply) {
            m_lastPingReplyValid = true;
            m_lastPingReplyId    = icmp.identifier;
            m_lastPingReplySeq   = icmp.sequence;
        }
        // else: intentionally unhandled
    }

    /// @brief Deliver an incoming IPv4 `UDP` datagram to a matching bound socket.
    /// @param ip Parsed IPv4 header and `UDP` payload.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates state via member call, reference, or local pointer
    void handleIpv4Udp(const Ipv4View& ip) noexcept
    {
        UdpView udp {};
        if (!parseUdp(ip.srcIp, ip.dstIp, ip.payload, udp))
            return;
        const NetEndpointAddr src {
            .family   = static_cast<uint16_t>(kAfInet),
            .port     = udp.srcPort,
            .ipv4     = ip.srcIp,
            .pathLen  = 0U,
            .unixPath = {},
        };
        for (size_t i = 0U; i < kMaxNetSockets; ++i) {
            NetSocket& sock = m_sockets[i];
            if ((sock.state == NetSocketState::Unused) || (sock.domain != kAfInet) || (sock.type != kSockDgram)
                || (sock.localAddr.port != udp.dstPort))
                continue;
            if ((sock.state == NetSocketState::Connected) && (sock.peerAddr.port != 0U)
                && ((sock.peerAddr.port != udp.srcPort) || (sock.peerAddr.ipv4 != ip.srcIp)))
                continue;
            pushDatagram(sock, src, udp.payload);
            break;
        }
    }
};

/// @brief Reject overlapping IPv4 fragment ranges to defeat teardrop and reassembly smuggling.
/// @param existStart Existing fragment start byte offset.
/// @param existEnd Existing fragment exclusive end byte offset.
/// @param newStart Incoming fragment start byte offset.
/// @param newEnd Incoming fragment exclusive end byte offset.
/// @return True when ranges overlap or are malformed and the fragment must drop.
/// @satisfies VICTORIOS-NET-002-03
constexpr bool rejectOverlappingFragment(
    uint32_t existStart, uint32_t existEnd, uint32_t newStart, uint32_t newEnd) noexcept
{
    if ((existEnd <= existStart) || (newEnd <= newStart)) {
        return true;
    }
    return (newStart < existEnd) && (existStart < newEnd);
}

/// @brief Clamp advertised path `MTU` discovery values inside `[576, 1500]` bytes.
/// @param reportedMtu Raw `ICMP` next-hop `MTU`.
/// @return Bounded `MTU` byte value obeying `RFC 1191` minimums.
/// @satisfies VICTORIOS-NET-002-03
constexpr uint16_t enforcePmtudBounds(uint16_t reportedMtu) noexcept
{
    if (reportedMtu < 576U) {
        return 576U;
    }
    if (reportedMtu > 1500U) {
        return 1500U;
    }
    return reportedMtu;
}

/// @brief Reserve bytes from a bounded IPv4 fragment reassembly memory pool.
/// @param usedBytes Mutable byte counter tracking active reassembly memory.
/// @param maxBytes Hard ceiling for reassembly pool usage.
/// @param requestBytes Incoming fragment payload byte count.
/// @return True when reserved within `maxBytes`, or false when pool exhausted.
/// @satisfies VICTORIOS-NET-002-03
constexpr bool allocateBoundedReasm(size_t& usedBytes, size_t maxBytes, size_t requestBytes) noexcept
{
    if ((requestBytes == 0U) || (usedBytes > maxBytes) || (requestBytes > (maxBytes - usedBytes))) {
        return false;
    }
    usedBytes += requestBytes;
    return true;
}

} // namespace victorios::net
