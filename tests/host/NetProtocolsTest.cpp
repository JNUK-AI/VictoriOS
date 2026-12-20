#include "victorios/net/NetProtocols.hpp"

#include <gtest/gtest.h>
#include <vector>

using namespace victorios::net;

TEST(NetProtocolsTest, RoundTripsEthernetAndArpPackets)
{
    const uint8_t srcMac[6] = { 0x52U, 0x54U, 0x00U, 0x12U, 0x34U, 0x56U };
    const uint8_t bcastMac[6] = { 0xFFU, 0xFFU, 0xFFU, 0xFFU, 0xFFU, 0xFFU };
    const uint8_t zeroMac[6] = { 0U, 0U, 0U, 0U, 0U, 0U };

    ArpPacket arp {
        .opcode = kArpOpRequest,
        .senderMac = { 0x52U, 0x54U, 0x00U, 0x12U, 0x34U, 0x56U },
        .senderIp = 0x0A00020FU,
        .targetMac = { },
        .targetIp = 0x0A000202U,
    };
    (void)zeroMac;

    uint8_t arpBuf[kArpPacketLen] { };
    ASSERT_EQ(encodeArp(arp, arpBuf), kArpPacketLen);

    uint8_t ethBuf[64] { };
    const size_t ethLen = encodeEthernet(bcastMac, srcMac, kEthTypeArp, arpBuf, ethBuf);
    ASSERT_EQ(ethLen, kEthHeaderLen + kArpPacketLen);

    EthernetView ev { };
    ASSERT_TRUE(parseEthernet(victorios::types::Span<const uint8_t>(ethBuf, ethLen), ev));
    EXPECT_EQ(ev.etherType, kEthTypeArp);

    ArpPacket decoded { };
    ASSERT_TRUE(parseArp(ev.payload, decoded));
    EXPECT_EQ(decoded.opcode, kArpOpRequest);
    EXPECT_EQ(decoded.senderIp, 0x0A00020FU);
    EXPECT_EQ(decoded.targetIp, 0x0A000202U);

    // Reject truncated or invalid frames.
    EXPECT_FALSE(parseEthernet(victorios::types::Span<const uint8_t>(ethBuf, 8U), ev));
    EXPECT_FALSE(parseArp(victorios::types::Span<const uint8_t>(arpBuf, 10U), decoded));
    arpBuf[4] = 8U;
    EXPECT_FALSE(parseArp(arpBuf, decoded));
}

TEST(NetProtocolsTest, RoundTripsIpv4IcmpUdpAndTcpWithChecksumValidation)
{
    const uint32_t srcIp = 0x0A00020FU;
    const uint32_t dstIp = 0x0A000202U;
    const uint8_t payload[5] = { 'h', 'e', 'l', 'l', 'o' };

    // ICMP Echo
    uint8_t icmpBuf[32] { };
    const size_t icmpLen = encodeIcmpEcho(kIcmpTypeEchoRequest, 0x1234U, 1U, payload, icmpBuf);
    ASSERT_EQ(icmpLen, kIcmpHeaderLen + 5U);

    uint8_t ipBuf[128] { };
    const size_t ipIcmpLen = encodeIpv4(srcIp, dstIp, kIpProtoIcmp, 7U,
        victorios::types::Span<const uint8_t>(icmpBuf, icmpLen), ipBuf);
    ASSERT_EQ(ipIcmpLen, kIpv4MinHeaderLen + icmpLen);

    Ipv4View ipView { };
    ASSERT_TRUE(parseIpv4(victorios::types::Span<const uint8_t>(ipBuf, ipIcmpLen), ipView));
    EXPECT_EQ(ipView.protocol, kIpProtoIcmp);
    IcmpEchoView icmpView { };
    ASSERT_TRUE(parseIcmpEcho(ipView.payload, icmpView));
    EXPECT_EQ(icmpView.type, kIcmpTypeEchoRequest);
    EXPECT_EQ(icmpView.identifier, 0x1234U);
    EXPECT_EQ(icmpView.sequence, 1U);
    EXPECT_EQ(icmpView.payload.size(), 5U);

    // Corrupt IPv4 checksum -> reject
    ipBuf[10] ^= 0xFFU;
    EXPECT_FALSE(parseIpv4(victorios::types::Span<const uint8_t>(ipBuf, ipIcmpLen), ipView));

    // UDP
    uint8_t udpBuf[64] { };
    const size_t udpLen = encodeUdp(srcIp, dstIp, 50000U, 53U, payload, udpBuf);
    ASSERT_EQ(udpLen, kUdpHeaderLen + 5U);
    UdpView udpView { };
    ASSERT_TRUE(parseUdp(srcIp, dstIp, victorios::types::Span<const uint8_t>(udpBuf, udpLen), udpView));
    EXPECT_EQ(udpView.srcPort, 50000U);
    EXPECT_EQ(udpView.dstPort, 53U);
    EXPECT_EQ(udpView.payload.size(), 5U);

    // Corrupt UDP checksum -> reject
    udpBuf[kUdpHeaderLen] ^= 0x01U;
    EXPECT_FALSE(parseUdp(srcIp, dstIp, victorios::types::Span<const uint8_t>(udpBuf, udpLen), udpView));

    // TCP
    uint8_t tcpBuf[64] { };
    const size_t tcpLen = encodeTcp(srcIp, dstIp, 49152U, 80U, 1000U, 2000U,
        kTcpFlagPsh | kTcpFlagAck, 8192U, payload, tcpBuf);
    ASSERT_EQ(tcpLen, kTcpMinHeaderLen + 5U);
    TcpView tcpView { };
    ASSERT_TRUE(parseTcp(srcIp, dstIp, victorios::types::Span<const uint8_t>(tcpBuf, tcpLen), tcpView));
    EXPECT_EQ(tcpView.srcPort, 49152U);
    EXPECT_EQ(tcpView.dstPort, 80U);
    EXPECT_EQ(tcpView.seqNum, 1000U);
    EXPECT_EQ(tcpView.ackNum, 2000U);
    EXPECT_EQ(tcpView.flags, kTcpFlagPsh | kTcpFlagAck);
    EXPECT_EQ(tcpView.payload.size(), 5U);

    // Corrupt TCP checksum -> reject
    tcpBuf[16] ^= 0x01U;
    EXPECT_FALSE(parseTcp(srcIp, dstIp, victorios::types::Span<const uint8_t>(tcpBuf, tcpLen), tcpView));
}
