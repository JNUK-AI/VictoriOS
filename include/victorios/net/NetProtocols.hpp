#pragma once

#include "victorios/types/Freestanding.hpp"

#include <stddef.h>
#include <stdint.h>

/// @brief Network protocol codecs and freestanding IPv4, `UDP`, `TCP`, `ARP`, and `ICMP` stack.
namespace victorios::net {

/// @brief Ethernet type-2 header length in bytes.
inline constexpr size_t kEthHeaderLen = 14U;

/// @brief Ethernet type code for IPv4 packets.
inline constexpr uint16_t kEthTypeIpv4 = 0x0800U;

/// @brief Ethernet type code for Address Resolution Protocol (`ARP`) frames.
inline constexpr uint16_t kEthTypeArp = 0x0806U;

/// @brief `ARP` IPv4-over-Ethernet packet length in bytes.
inline constexpr size_t kArpPacketLen = 28U;

/// @brief `ARP` operation code for address request.
inline constexpr uint16_t kArpOpRequest = 1U;

/// @brief `ARP` operation code for address reply.
inline constexpr uint16_t kArpOpReply = 2U;

/// @brief Minimum IPv4 header length in bytes.
inline constexpr size_t kIpv4MinHeaderLen = 20U;

/// @brief IPv4 protocol number for Internet Control Message Protocol (`ICMP`).
inline constexpr uint8_t kIpProtoIcmp = 1U;

/// @brief IPv4 protocol number for `TCP`.
inline constexpr uint8_t kIpProtoTcp = 6U;

/// @brief IPv4 protocol number for `UDP`.
inline constexpr uint8_t kIpProtoUdp = 17U;

/// @brief `ICMP` echo header length in bytes.
inline constexpr size_t kIcmpHeaderLen = 8U;

/// @brief `ICMP` message type for echo reply.
inline constexpr uint8_t kIcmpTypeEchoReply = 0U;

/// @brief `ICMP` message type for echo request.
inline constexpr uint8_t kIcmpTypeEchoRequest = 8U;

/// @brief `UDP` header length in bytes.
inline constexpr size_t kUdpHeaderLen = 8U;

/// @brief Minimum `TCP` header length in bytes.
inline constexpr size_t kTcpMinHeaderLen = 20U;

/// @brief `TCP` finish flag (`FIN`).
inline constexpr uint8_t kTcpFlagFin = 0x01U;

/// @brief `TCP` synchronize flag (`SYN`).
inline constexpr uint8_t kTcpFlagSyn = 0x02U;

/// @brief `TCP` reset flag (`RST`).
inline constexpr uint8_t kTcpFlagRst = 0x04U;

/// @brief `TCP` push flag (`PSH`).
inline constexpr uint8_t kTcpFlagPsh = 0x08U;

/// @brief `TCP` acknowledgment flag (`ACK`).
inline constexpr uint8_t kTcpFlagAck = 0x10U;

/// @brief Read a big-endian 16-bit unsigned integer from `src`.
/// @param src Pointer to two bytes in network byte order.
/// @return Decoded host-order 16-bit unsigned integer.
constexpr uint16_t readBe16(const uint8_t* src) noexcept
{
    return static_cast<uint16_t>((static_cast<uint16_t>(src[0]) << 8U)
        | static_cast<uint16_t>(src[1]));
}

/// @brief Write a host-order 16-bit unsigned integer into `dst` in network byte order.
/// @param dst Destination pointer with space for two bytes.
/// @param val Host-order 16-bit value to encode.
constexpr void writeBe16(uint8_t* dst, uint16_t val) noexcept
{
    dst[0] = static_cast<uint8_t>((val >> 8U) & 0xFFU);
    dst[1] = static_cast<uint8_t>(val & 0xFFU);
}

/// @brief Read a big-endian 32-bit unsigned integer from `src`.
/// @param src Pointer to four bytes in network byte order.
/// @return Decoded host-order 32-bit unsigned integer.
constexpr uint32_t readBe32(const uint8_t* src) noexcept
{
    return (static_cast<uint32_t>(src[0]) << 24U)
        | (static_cast<uint32_t>(src[1]) << 16U)
        | (static_cast<uint32_t>(src[2]) << 8U)
        | static_cast<uint32_t>(src[3]);
}

/// @brief Write a host-order 32-bit unsigned integer into `dst` in network byte order.
/// @param dst Destination pointer with space for four bytes.
/// @param val Host-order 32-bit value to encode.
constexpr void writeBe32(uint8_t* dst, uint32_t val) noexcept
{
    dst[0] = static_cast<uint8_t>((val >> 24U) & 0xFFU);
    dst[1] = static_cast<uint8_t>((val >> 16U) & 0xFFU);
    dst[2] = static_cast<uint8_t>((val >> 8U) & 0xFFU);
    dst[3] = static_cast<uint8_t>(val & 0xFFU);
}

/// @brief Compute an Internet one's-complement checksum over `data`.
/// @param data Input byte span.
/// @return Host-order 16-bit checksum.
inline uint16_t internetChecksum(victorios::types::Span<const uint8_t> data) noexcept
{
    uint32_t sum = 0U;
    size_t i = 0U;
    while (i + 1U < data.size()) {
        sum += readBe16(data.data() + i);
        i += 2U;
    }
    if (i < data.size())
        sum += static_cast<uint32_t>(data[i]) << 8U;
    sum = (sum & 0xFFFFU) + (sum >> 16U);
    sum = (sum & 0xFFFFU) + (sum >> 16U);
    return static_cast<uint16_t>(~sum & 0xFFFFU);
}

/// @brief Compute a `TCP` or `UDP` checksum including the IPv4 pseudo-header.
/// @param srcIp Source IPv4 address in host byte order.
/// @param dstIp Destination IPv4 address in host byte order.
/// @param proto IPv4 transport protocol number (`kIpProtoTcp` or `kIpProtoUdp`).
/// @param segment Transport header and payload byte span.
/// @return Host-order 16-bit checksum.
inline uint16_t transportChecksum(uint32_t srcIp, uint32_t dstIp, uint8_t proto,
    victorios::types::Span<const uint8_t> segment) noexcept
{
    uint32_t sum = 0U;
    sum += (srcIp >> 16U) & 0xFFFFU;
    sum += srcIp & 0xFFFFU;
    sum += (dstIp >> 16U) & 0xFFFFU;
    sum += dstIp & 0xFFFFU;
    sum += static_cast<uint32_t>(proto);
    sum += static_cast<uint32_t>(segment.size());

    size_t i = 0U;
    while (i + 1U < segment.size()) {
        sum += readBe16(segment.data() + i);
        i += 2U;
    }
    if (i < segment.size())
        sum += static_cast<uint32_t>(segment[i]) << 8U;
    sum = (sum & 0xFFFFU) + (sum >> 16U);
    sum = (sum & 0xFFFFU) + (sum >> 16U);
    return static_cast<uint16_t>(~sum & 0xFFFFU);
}

/// @brief Parsed Ethernet type-2 frame header and payload span.
struct EthernetView {
    /// @brief Destination Media Access Control (`MAC`) address bytes.
    uint8_t dstMac[6] { };
    /// @brief Source `MAC` address bytes.
    uint8_t srcMac[6] { };
    /// @brief Big-endian EtherType protocol identifier decoded to host order.
    uint16_t etherType { 0U };
    /// @brief Payload span following the 14-byte Ethernet header.
    victorios::types::Span<const uint8_t> payload { };
};

/// @brief Decoded `ARP` packet fields for IPv4 over Ethernet.
struct ArpPacket {
    /// @brief Operation code (`kArpOpRequest` or `kArpOpReply`).
    uint16_t opcode { 0U };
    /// @brief Sender hardware `MAC` address.
    uint8_t senderMac[6] { };
    /// @brief Sender IPv4 address in host byte order.
    uint32_t senderIp { 0U };
    /// @brief Target hardware `MAC` address.
    uint8_t targetMac[6] { };
    /// @brief Target IPv4 address in host byte order.
    uint32_t targetIp { 0U };
};

/// @brief Parsed IPv4 datagram header and payload span.
struct Ipv4View {
    /// @brief Source IPv4 address in host byte order.
    uint32_t srcIp { 0U };
    /// @brief Destination IPv4 address in host byte order.
    uint32_t dstIp { 0U };
    /// @brief Encapsulated protocol identifier.
    uint8_t protocol { 0U };
    /// @brief Time-to-live hop counter.
    uint8_t ttl { 64U };
    /// @brief Packet identification number.
    uint16_t identification { 0U };
    /// @brief Payload span inside the IPv4 datagram.
    victorios::types::Span<const uint8_t> payload { };
};

/// @brief Parsed `ICMP` echo request or reply message.
struct IcmpEchoView {
    /// @brief `ICMP` message type (`kIcmpTypeEchoRequest` or `kIcmpTypeEchoReply`).
    uint8_t type { 0U };
    /// @brief `ICMP` message subtype code.
    uint8_t code { 0U };
    /// @brief Echo session identifier.
    uint16_t identifier { 0U };
    /// @brief Echo sequence number.
    uint16_t sequence { 0U };
    /// @brief Echo data payload span.
    victorios::types::Span<const uint8_t> payload { };
};

/// @brief Parsed `UDP` datagram header and payload span.
struct UdpView {
    /// @brief Source `UDP` port in host byte order.
    uint16_t srcPort { 0U };
    /// @brief Destination `UDP` port in host byte order.
    uint16_t dstPort { 0U };
    /// @brief `UDP` payload span.
    victorios::types::Span<const uint8_t> payload { };
};

/// @brief Parsed `TCP` segment header and payload span.
struct TcpView {
    /// @brief Source `TCP` port in host byte order.
    uint16_t srcPort { 0U };
    /// @brief Destination `TCP` port in host byte order.
    uint16_t dstPort { 0U };
    /// @brief Sequence number in host byte order.
    uint32_t seqNum { 0U };
    /// @brief Acknowledgment number in host byte order.
    uint32_t ackNum { 0U };
    /// @brief `TCP` control flags (`FIN`, `SYN`, `RST`, `PSH`, `ACK`).
    uint8_t flags { 0U };
    /// @brief Advertised receive window in bytes.
    uint16_t window { 0U };
    /// @brief `TCP` payload span after the data offset.
    victorios::types::Span<const uint8_t> payload { };
};

/// @brief Parse an Ethernet type-2 frame into `outView`.
/// @param frame Raw Ethernet frame bytes.
/// @param outView Output parsed Ethernet header and payload.
/// @return True when `frame` holds at least `kEthHeaderLen` bytes.
inline bool parseEthernet(victorios::types::Span<const uint8_t> frame, EthernetView& outView) noexcept
{
    if (frame.size() < kEthHeaderLen)
        return false;
    for (size_t i = 0U; i < 6U; ++i) {
        outView.dstMac[i] = frame[i];
        outView.srcMac[i] = frame[6U + i];
    }
    outView.etherType = readBe16(frame.data() + 12U);
    outView.payload = frame.subspan(kEthHeaderLen, frame.size() - kEthHeaderLen);
    return true;
}

/// @brief Encode an Ethernet type-2 frame header and payload into `outBuf`.
/// @param dstMac Six-byte destination `MAC` address.
/// @param srcMac Six-byte source `MAC` address.
/// @param etherType Host-order EtherType identifier.
/// @param payload Upper-layer frame payload bytes.
/// @param outBuf Destination Ethernet frame buffer.
/// @return Total encoded byte count, or zero on overflow.
inline size_t encodeEthernet(const uint8_t dstMac[6], const uint8_t srcMac[6], uint16_t etherType,
    victorios::types::Span<const uint8_t> payload, victorios::types::Span<uint8_t> outBuf) noexcept
{
    const size_t total = kEthHeaderLen + payload.size();
    if (dstMac == nullptr || srcMac == nullptr || outBuf.size() < total)
        return 0U;
    for (size_t i = 0U; i < 6U; ++i) {
        outBuf[i] = dstMac[i];
        outBuf[6U + i] = srcMac[i];
    }
    writeBe16(outBuf.data() + 12U, etherType);
    for (size_t i = 0U; i < payload.size(); ++i)
        outBuf[kEthHeaderLen + i] = payload[i];
    return total;
}

/// @brief Parse an IPv4-over-Ethernet `ARP` packet.
/// @param data `ARP` payload bytes following the Ethernet header.
/// @param outArp Output decoded `ARP` fields.
/// @return True when `data` represents a valid IPv4/Ethernet `ARP` packet.
inline bool parseArp(victorios::types::Span<const uint8_t> data, ArpPacket& outArp) noexcept
{
    if (data.size() < kArpPacketLen)
        return false;
    if (readBe16(data.data() + 0U) != 1U || readBe16(data.data() + 2U) != kEthTypeIpv4)
        return false;
    if (data[4] != 6U || data[5] != 4U)
        return false;
    outArp.opcode = readBe16(data.data() + 6U);
    for (size_t i = 0U; i < 6U; ++i) {
        outArp.senderMac[i] = data[8U + i];
        outArp.targetMac[i] = data[18U + i];
    }
    outArp.senderIp = readBe32(data.data() + 14U);
    outArp.targetIp = readBe32(data.data() + 24U);
    return true;
}

/// @brief Encode an IPv4-over-Ethernet `ARP` packet into `outBuf`.
/// @param pkt `ARP` fields to serialize.
/// @param outBuf Destination byte buffer with space for at least `kArpPacketLen` bytes.
/// @return `kArpPacketLen` on success, or zero when `outBuf` is too small.
inline size_t encodeArp(const ArpPacket& pkt, victorios::types::Span<uint8_t> outBuf) noexcept
{
    if (outBuf.size() < kArpPacketLen)
        return 0U;
    writeBe16(outBuf.data() + 0U, 1U);
    writeBe16(outBuf.data() + 2U, kEthTypeIpv4);
    outBuf[4] = 6U;
    outBuf[5] = 4U;
    writeBe16(outBuf.data() + 6U, pkt.opcode);
    for (size_t i = 0U; i < 6U; ++i) {
        outBuf[8U + i] = pkt.senderMac[i];
        outBuf[18U + i] = pkt.targetMac[i];
    }
    writeBe32(outBuf.data() + 14U, pkt.senderIp);
    writeBe32(outBuf.data() + 24U, pkt.targetIp);
    return kArpPacketLen;
}

/// @brief Parse and validate an IPv4 packet and its header checksum.
/// @param data Raw IPv4 packet bytes.
/// @param outIp Output decoded IPv4 header and payload span.
/// @return True when version, header length, total length, and checksum match.
inline bool parseIpv4(victorios::types::Span<const uint8_t> data, Ipv4View& outIp) noexcept
{
    if (data.size() < kIpv4MinHeaderLen)
        return false;
    const uint8_t ver = data[0] >> 4U;
    const size_t ihl = static_cast<size_t>(data[0] & 0x0FU) * 4U;
    const size_t totalLen = static_cast<size_t>(readBe16(data.data() + 2U));
    if (ver != 4U || ihl < kIpv4MinHeaderLen || totalLen < ihl || totalLen > data.size())
        return false;
    // Drop IPv4 fragments (More Fragments bit or non-zero fragment offset) before checksum work.
    const uint16_t flagsAndFrag = readBe16(data.data() + 6U);
    if ((flagsAndFrag & 0x3FFFU) != 0U)
        return false;
    if (internetChecksum(data.subspan(0U, ihl)) != 0U)
        return false;

    outIp.identification = readBe16(data.data() + 4U);
    outIp.ttl = data[8];
    outIp.protocol = data[9];
    outIp.srcIp = readBe32(data.data() + 12U);
    outIp.dstIp = readBe32(data.data() + 16U);
    outIp.payload = data.subspan(ihl, totalLen - ihl);
    return true;
}

/// @brief Encode an IPv4 header and payload into `outBuf` with computed header checksum.
/// @param srcIp Source IPv4 address in host byte order.
/// @param dstIp Destination IPv4 address in host byte order.
/// @param proto Encapsulated IPv4 protocol number.
/// @param id Packet identification field.
/// @param payload Upper-layer payload bytes.
/// @param outBuf Destination packet buffer.
/// @return Total encoded IPv4 byte length, or zero on overflow.
inline size_t encodeIpv4(uint32_t srcIp, uint32_t dstIp, uint8_t proto, uint16_t id,
    victorios::types::Span<const uint8_t> payload, victorios::types::Span<uint8_t> outBuf) noexcept
{
    const size_t total = kIpv4MinHeaderLen + payload.size();
    if (total > 65535U || outBuf.size() < total)
        return 0U;
    outBuf[0] = 0x45U;
    outBuf[1] = 0x00U;
    writeBe16(outBuf.data() + 2U, static_cast<uint16_t>(total));
    writeBe16(outBuf.data() + 4U, id);
    writeBe16(outBuf.data() + 6U, 0x4000U); // Don't Fragment
    outBuf[8] = 64U;
    outBuf[9] = proto;
    writeBe16(outBuf.data() + 10U, 0U);
    writeBe32(outBuf.data() + 12U, srcIp);
    writeBe32(outBuf.data() + 16U, dstIp);
    const uint16_t csum = internetChecksum(victorios::types::Span<const uint8_t>(outBuf.data(), kIpv4MinHeaderLen));
    writeBe16(outBuf.data() + 10U, csum);
    for (size_t i = 0U; i < payload.size(); ++i)
        outBuf[kIpv4MinHeaderLen + i] = payload[i];
    return total;
}

/// @brief Parse and verify an `ICMP` echo request or reply message.
/// @param data Raw `ICMP` payload from an IPv4 packet.
/// @param outIcmp Output decoded `ICMP` fields and data span.
/// @return True when length and `ICMP` checksum verify cleanly.
inline bool parseIcmpEcho(victorios::types::Span<const uint8_t> data, IcmpEchoView& outIcmp) noexcept
{
    if (data.size() < kIcmpHeaderLen || internetChecksum(data) != 0U)
        return false;
    outIcmp.type = data[0];
    outIcmp.code = data[1];
    outIcmp.identifier = readBe16(data.data() + 4U);
    outIcmp.sequence = readBe16(data.data() + 6U);
    outIcmp.payload = data.subspan(kIcmpHeaderLen, data.size() - kIcmpHeaderLen);
    return true;
}

/// @brief Encode an `ICMP` echo request or reply message into `outBuf`.
/// @param type `ICMP` type (`kIcmpTypeEchoRequest` or `kIcmpTypeEchoReply`).
/// @param id Echo identifier.
/// @param seq Echo sequence number.
/// @param payload Echo payload bytes.
/// @param outBuf Destination buffer.
/// @return Total encoded byte length, or zero on overflow.
inline size_t encodeIcmpEcho(uint8_t type, uint16_t id, uint16_t seq,
    victorios::types::Span<const uint8_t> payload, victorios::types::Span<uint8_t> outBuf) noexcept
{
    const size_t total = kIcmpHeaderLen + payload.size();
    if (outBuf.size() < total)
        return 0U;
    outBuf[0] = type;
    outBuf[1] = 0U;
    writeBe16(outBuf.data() + 2U, 0U);
    writeBe16(outBuf.data() + 4U, id);
    writeBe16(outBuf.data() + 6U, seq);
    for (size_t i = 0U; i < payload.size(); ++i)
        outBuf[kIcmpHeaderLen + i] = payload[i];
    const uint16_t csum = internetChecksum(victorios::types::Span<const uint8_t>(outBuf.data(), total));
    writeBe16(outBuf.data() + 2U, csum);
    return total;
}

/// @brief Parse and verify a `UDP` datagram inside an IPv4 packet.
/// @param srcIp Source IPv4 address for pseudo-header checksum verification.
/// @param dstIp Destination IPv4 address for pseudo-header checksum verification.
/// @param data Raw `UDP` segment bytes.
/// @param outUdp Output decoded `UDP` ports and payload span.
/// @return True when header bounds and optional checksum pass validation.
inline bool parseUdp(uint32_t srcIp, uint32_t dstIp, victorios::types::Span<const uint8_t> data,
    UdpView& outUdp) noexcept
{
    if (data.size() < kUdpHeaderLen)
        return false;
    const size_t udpLen = static_cast<size_t>(readBe16(data.data() + 4U));
    if (udpLen < kUdpHeaderLen || udpLen > data.size())
        return false;
    const uint16_t rxCsum = readBe16(data.data() + 6U);
    if (rxCsum != 0U && transportChecksum(srcIp, dstIp, kIpProtoUdp, data.subspan(0U, udpLen)) != 0U)
        return false;

    outUdp.srcPort = readBe16(data.data() + 0U);
    outUdp.dstPort = readBe16(data.data() + 2U);
    outUdp.payload = data.subspan(kUdpHeaderLen, udpLen - kUdpHeaderLen);
    return true;
}

/// @brief Encode a `UDP` datagram and compute its IPv4 pseudo-header checksum.
/// @param srcIp Source IPv4 address in host byte order.
/// @param dstIp Destination IPv4 address in host byte order.
/// @param srcPort Source `UDP` port in host byte order.
/// @param dstPort Destination `UDP` port in host byte order.
/// @param payload `UDP` payload bytes.
/// @param outBuf Destination buffer.
/// @return Total encoded byte length, or zero on overflow.
inline size_t encodeUdp(uint32_t srcIp, uint32_t dstIp, uint16_t srcPort, uint16_t dstPort,
    victorios::types::Span<const uint8_t> payload, victorios::types::Span<uint8_t> outBuf) noexcept
{
    const size_t total = kUdpHeaderLen + payload.size();
    if (total > 65535U || outBuf.size() < total)
        return 0U;
    writeBe16(outBuf.data() + 0U, srcPort);
    writeBe16(outBuf.data() + 2U, dstPort);
    writeBe16(outBuf.data() + 4U, static_cast<uint16_t>(total));
    writeBe16(outBuf.data() + 6U, 0U);
    for (size_t i = 0U; i < payload.size(); ++i)
        outBuf[kUdpHeaderLen + i] = payload[i];
    uint16_t csum = transportChecksum(srcIp, dstIp, kIpProtoUdp,
        victorios::types::Span<const uint8_t>(outBuf.data(), total));
    if (csum == 0U)
        csum = 0xFFFFU;
    writeBe16(outBuf.data() + 6U, csum);
    return total;
}

/// @brief Parse and verify a `TCP` segment inside an IPv4 packet.
/// @param srcIp Source IPv4 address for pseudo-header checksum verification.
/// @param dstIp Destination IPv4 address for pseudo-header checksum verification.
/// @param data Raw `TCP` segment bytes.
/// @param outTcp Output decoded `TCP` header and payload span.
/// @return True when data offset and checksum validate cleanly.
inline bool parseTcp(uint32_t srcIp, uint32_t dstIp, victorios::types::Span<const uint8_t> data,
    TcpView& outTcp) noexcept
{
    if (data.size() < kTcpMinHeaderLen)
        return false;
    const size_t dataOff = static_cast<size_t>((data[12] >> 4U) & 0x0FU) * 4U;
    if (dataOff < kTcpMinHeaderLen || dataOff > data.size())
        return false;
    if (transportChecksum(srcIp, dstIp, kIpProtoTcp, data) != 0U)
        return false;

    outTcp.srcPort = readBe16(data.data() + 0U);
    outTcp.dstPort = readBe16(data.data() + 2U);
    outTcp.seqNum = readBe32(data.data() + 4U);
    outTcp.ackNum = readBe32(data.data() + 8U);
    outTcp.flags = data[13];
    outTcp.window = readBe16(data.data() + 14U);
    outTcp.payload = data.subspan(dataOff, data.size() - dataOff);
    return true;
}

/// @brief Encode a `TCP` segment and compute its IPv4 pseudo-header checksum.
/// @param srcIp Source IPv4 address in host byte order.
/// @param dstIp Destination IPv4 address in host byte order.
/// @param srcPort Source `TCP` port in host byte order.
/// @param dstPort Destination `TCP` port in host byte order.
/// @param seqNum Sequence number in host byte order.
/// @param ackNum Acknowledgment number in host byte order.
/// @param flags Control flags (`kTcpFlag*`).
/// @param window Receive window size in bytes.
/// @param payload `TCP` payload bytes.
/// @param outBuf Destination buffer.
/// @return Total encoded byte length, or zero on overflow.
inline size_t encodeTcp(uint32_t srcIp, uint32_t dstIp, uint16_t srcPort, uint16_t dstPort,
    uint32_t seqNum, uint32_t ackNum, uint8_t flags, uint16_t window,
    victorios::types::Span<const uint8_t> payload, victorios::types::Span<uint8_t> outBuf) noexcept
{
    const size_t total = kTcpMinHeaderLen + payload.size();
    if (outBuf.size() < total)
        return 0U;
    writeBe16(outBuf.data() + 0U, srcPort);
    writeBe16(outBuf.data() + 2U, dstPort);
    writeBe32(outBuf.data() + 4U, seqNum);
    writeBe32(outBuf.data() + 8U, ackNum);
    outBuf[12] = 0x50U; // 20-byte header
    outBuf[13] = flags;
    writeBe16(outBuf.data() + 14U, window);
    writeBe16(outBuf.data() + 16U, 0U);
    writeBe16(outBuf.data() + 18U, 0U);
    for (size_t i = 0U; i < payload.size(); ++i)
        outBuf[kTcpMinHeaderLen + i] = payload[i];
    const uint16_t csum = transportChecksum(srcIp, dstIp, kIpProtoTcp,
        victorios::types::Span<const uint8_t>(outBuf.data(), total));
    writeBe16(outBuf.data() + 16U, csum);
    return total;
}

/// @brief Maximum `DNS` header size in bytes.
inline constexpr size_t kDnsHeaderLen = 12U;

/// @brief Maximum compressed `DNS` name length in bytes.
inline constexpr size_t kDnsMaxNameLen = 255U;

/// @brief Maximum `DNS` label length in bytes.
inline constexpr size_t kDnsMaxLabelLen = 63U;

/// @brief Maximum compression pointer jumps allowed while decoding one `DNS` name.
inline constexpr size_t kDnsMaxPtrJumps = 8U;

/// @brief Convert one ASCII byte to lowercase.
/// @param c Input byte character.
/// @return Lowercase ASCII byte.
constexpr char dnsLowerAscii(char c) noexcept
{
    return (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c;
}

/// @brief Compare two `DNS` domain names ignoring case and an optional trailing dot.
/// @param a First domain name view.
/// @param b Second domain name view.
/// @return True when both names match identically.
inline bool dnsNamesEqual(victorios::types::StringView a, victorios::types::StringView b) noexcept
{
    size_t lenA = a.size();
    size_t lenB = b.size();
    if (lenA > 0U && a[lenA - 1U] == '.')
        --lenA;
    if (lenB > 0U && b[lenB - 1U] == '.')
        --lenB;
    if (lenA != lenB)
        return false;
    for (size_t i = 0U; i < lenA; ++i) {
        if (dnsLowerAscii(a[i]) != dnsLowerAscii(b[i]))
            return false;
    }
    return true;
}

/// @brief Encode a standard recursive `DNS` `A`-record query into `outBuf`.
/// @param hostname Domain name string without leading or empty labels.
/// @param txid Randomized 16-bit transaction identifier.
/// @param outBuf Destination packet buffer.
/// @param outLen Output total encoded query byte count.
/// @return True when `hostname` is valid and fits in `outBuf`.
inline bool encodeDnsAQuery(victorios::types::StringView hostname, uint16_t txid,
    victorios::types::Span<uint8_t> outBuf, size_t& outLen) noexcept
{
    outLen = 0U;
    if (hostname.empty() || hostname.size() > kDnsMaxNameLen || outBuf.size() < kDnsHeaderLen + 6U)
        return false;
    for (size_t i = 0U; i < kDnsHeaderLen; ++i)
        outBuf[i] = 0U;
    writeBe16(outBuf.data() + 0U, txid);
    writeBe16(outBuf.data() + 2U, 0x0100U); // RD=1
    writeBe16(outBuf.data() + 4U, 1U); // QDCOUNT=1

    size_t pos = kDnsHeaderLen;
    size_t idx = 0U;
    size_t end = hostname.size();
    if (end > 0U && hostname[end - 1U] == '.')
        --end;
    if (end == 0U)
        return false;
    while (idx < end) {
        size_t dot = idx;
        while (dot < end && hostname[dot] != '.')
            ++dot;
        const size_t labelLen = dot - idx;
        if (labelLen == 0U || labelLen > kDnsMaxLabelLen
            || pos + 1U + labelLen + 5U > outBuf.size())
            return false;
        outBuf[pos++] = static_cast<uint8_t>(labelLen);
        for (size_t i = 0U; i < labelLen; ++i)
            outBuf[pos++] = static_cast<uint8_t>(hostname[idx + i]);
        idx = (dot < end && hostname[dot] == '.') ? (dot + 1U) : dot;
    }
    outBuf[pos++] = 0U;
    writeBe16(outBuf.data() + pos, 1U); // QTYPE = A
    writeBe16(outBuf.data() + pos + 2U, 1U); // QCLASS = IN
    pos += 4U;
    outLen = pos;
    return true;
}

/// @brief Decode a `DNS` domain name with bounded compression pointer validation.
/// @param pkt Complete `DNS` packet bytes.
/// @param startOffset Offset of the name inside `pkt`.
/// @param outName Output buffer receiving null-terminated dotted name.
/// @param outCap Capacity of `outName` in bytes.
/// @param outNextOffset Output byte offset immediately after the wire name at `startOffset`.
/// @return True when the name decodes cleanly without loops or out-of-bounds jumps.
inline bool decodeDnsName(victorios::types::Span<const uint8_t> pkt, size_t startOffset,
    char* outName, size_t outCap, size_t& outNextOffset) noexcept
{
    if (outName == nullptr || outCap == 0U || startOffset >= pkt.size())
        return false;
    size_t pos = startOffset;
    size_t outPos = 0U;
    size_t jumps = 0U;
    size_t nextOffset = 0U;
    bool jumped = false;

    for (size_t steps = 0U; steps < kDnsMaxNameLen; ++steps) {
        if (pos >= pkt.size())
            return false;
        const uint8_t len = pkt[pos];
        if (len == 0U) {
            if (!jumped)
                nextOffset = pos + 1U;
            outName[outPos] = '\0';
            outNextOffset = nextOffset;
            return true;
        }
        if ((len & 0xC0U) == 0xC0U) {
            if (pos + 1U >= pkt.size() || jumps >= kDnsMaxPtrJumps)
                return false;
            const size_t target = (static_cast<size_t>(len & 0x3FU) << 8U)
                | static_cast<size_t>(pkt[pos + 1U]);
            // Reject self-references and forward pointers to prevent compression loops.
            if (target >= pos || target >= pkt.size())
                return false;
            if (!jumped)
                nextOffset = pos + 2U;
            jumped = true;
            ++jumps;
            pos = target;
            continue;
        }
        if ((len & 0xC0U) != 0U || len > kDnsMaxLabelLen || pos + 1U + len > pkt.size())
            return false;
        if (outPos > 0U) {
            if (outPos + 1U >= outCap)
                return false;
            outName[outPos++] = '.';
        }
        if (outPos + len >= outCap)
            return false;
        for (size_t i = 0U; i < len; ++i)
            outName[outPos++] = static_cast<char>(pkt[pos + 1U + i]);
        pos += 1U + static_cast<size_t>(len);
    }
    return false;
}

/// @brief Validate a `DNS` reply packet and extract the first matching `A` record.
/// @param resp Raw `DNS` reply packet bytes.
/// @param expectedTxid Transaction identifier sent in the query.
/// @param expectedHostname Queried domain name.
/// @param outIpHost Output host-order IPv4 address.
/// @return True when transaction ID, header flags, question, and answer owner all validate.
inline bool parseDnsAReply(victorios::types::Span<const uint8_t> resp, uint16_t expectedTxid,
    victorios::types::StringView expectedHostname, uint32_t& outIpHost) noexcept
{
    if (resp.size() < kDnsHeaderLen || expectedHostname.empty())
        return false;
    if (readBe16(resp.data() + 0U) != expectedTxid)
        return false;
    const uint16_t flags = readBe16(resp.data() + 2U);
    if ((flags & 0x8000U) == 0U) // QR must be 1 (response)
        return false;
    if ((flags & 0x7800U) != 0U) // Opcode must be QUERY (0)
        return false;
    if ((flags & 0x0200U) != 0U) // TC must be 0 (not truncated)
        return false;
    if ((flags & 0x000FU) != 0U) // RCODE must be NOERROR (0)
        return false;

    const uint16_t qdCount = readBe16(resp.data() + 4U);
    const uint16_t anCount = readBe16(resp.data() + 6U);
    if (qdCount != 1U || anCount == 0U || anCount > 64U)
        return false;

    char qName[kDnsMaxNameLen + 1U] { };
    size_t cur = kDnsHeaderLen;
    if (!decodeDnsName(resp, cur, qName, sizeof(qName), cur))
        return false;
    if (!dnsNamesEqual(victorios::types::StringView(qName), expectedHostname))
        return false;
    if (cur + 4U > resp.size())
        return false;
    const uint16_t qType = readBe16(resp.data() + cur);
    const uint16_t qClass = readBe16(resp.data() + cur + 2U);
    if (qType != 1U || qClass != 1U)
        return false;
    cur += 4U;

    char targetName[kDnsMaxNameLen + 1U] { };
    size_t targetLen = expectedHostname.size() < kDnsMaxNameLen
        ? expectedHostname.size()
        : kDnsMaxNameLen;
    for (size_t i = 0U; i < targetLen; ++i)
        targetName[i] = expectedHostname[i];
    targetName[targetLen] = '\0';
    size_t cnameHops = 0U;

    for (uint16_t i = 0U; i < anCount; ++i) {
        char ownerName[kDnsMaxNameLen + 1U] { };
        size_t nextCur = 0U;
        if (!decodeDnsName(resp, cur, ownerName, sizeof(ownerName), nextCur))
            return false;
        if (nextCur + 10U > resp.size())
            return false;
        const uint16_t rType = readBe16(resp.data() + nextCur);
        const uint16_t rClass = readBe16(resp.data() + nextCur + 2U);
        const uint16_t rdLen = readBe16(resp.data() + nextCur + 8U);
        const size_t rdataOff = nextCur + 10U;
        if (rdataOff + rdLen > resp.size())
            return false;

        if (rClass == 1U
            && dnsNamesEqual(victorios::types::StringView(ownerName),
                victorios::types::StringView(targetName))) {
            if (rType == 1U && rdLen == 4U) {
                outIpHost = readBe32(resp.data() + rdataOff);
                return true;
            }
            if (rType == 5U && cnameHops < 4U) {
                char aliasName[kDnsMaxNameLen + 1U] { };
                size_t aliasEnd = 0U;
                if (!decodeDnsName(resp, rdataOff, aliasName, sizeof(aliasName), aliasEnd))
                    return false;
                size_t aLen = 0U;
                while (aLen < kDnsMaxNameLen && aliasName[aLen] != '\0') {
                    targetName[aLen] = aliasName[aLen];
                    ++aLen;
                }
                targetName[aLen] = '\0';
                ++cnameHops;
            }
        }
        cur = rdataOff + rdLen;
    }
    return false;
}

} // namespace victorios::net
