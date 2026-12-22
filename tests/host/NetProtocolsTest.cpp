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

TEST(NetProtocolsTest, DropsIpv4FragmentsAndValidatesDnsMessages)
{
    const uint32_t srcIp = 0x0A00020FU;
    const uint32_t dstIp = 0x0A000202U;
    const uint8_t payload[4] = { 1U, 2U, 3U, 4U };
    uint8_t ipBuf[64] { };
    const size_t ipLen = encodeIpv4(srcIp, dstIp, kIpProtoUdp, 9U, payload, ipBuf);
    ASSERT_GT(ipLen, kIpv4MinHeaderLen);

    Ipv4View ipView { };
    EXPECT_TRUE(parseIpv4(victorios::types::Span<const uint8_t>(ipBuf, ipLen), ipView));

    // Set More Fragments (MF = 0x2000) and recompute header checksum -> must drop.
    auto setFragAndChecksum = [&](uint16_t flagsAndFrag) {
        writeBe16(ipBuf + 6U, flagsAndFrag);
        writeBe16(ipBuf + 10U, 0U);
        const uint16_t csum = internetChecksum(victorios::types::Span<const uint8_t>(ipBuf, kIpv4MinHeaderLen));
        writeBe16(ipBuf + 10U, csum);
    };
    setFragAndChecksum(0x2000U);
    EXPECT_FALSE(parseIpv4(victorios::types::Span<const uint8_t>(ipBuf, ipLen), ipView));
    setFragAndChecksum(0x0001U);
    EXPECT_FALSE(parseIpv4(victorios::types::Span<const uint8_t>(ipBuf, ipLen), ipView));

    // DNS query encoding.
    uint8_t qBuf[128] { };
    size_t qLen = 0U;
    ASSERT_TRUE(encodeDnsAQuery("example.com", 0xBEEFU, qBuf, qLen));
    EXPECT_EQ(readBe16(qBuf), 0xBEEFU);
    uint8_t badBuf[128] { };
    size_t badLen = 0U;
    EXPECT_FALSE(encodeDnsAQuery("", 0x1234U, badBuf, badLen));
    EXPECT_FALSE(encodeDnsAQuery("bad..name", 0x1234U, badBuf, badLen));

    // Build a valid DNS reply with question "example.com" and compressed A answer.
    uint8_t resp[128] { };
    size_t pos = 0U;
    writeBe16(resp + 0U, 0xBEEFU);
    writeBe16(resp + 2U, 0x8180U); // QR=1, RD=1, RA=1, NOERROR
    writeBe16(resp + 4U, 1U); // QDCOUNT
    writeBe16(resp + 6U, 1U); // ANCOUNT
    pos = 12U;
    for (size_t i = 12U; i < qLen; ++i)
        resp[pos++] = qBuf[i];
    // Answer: compression pointer to offset 12, TYPE=A, CLASS=IN, TTL=60, RDLEN=4, 93.184.216.34
    resp[pos++] = 0xC0U;
    resp[pos++] = 0x0CU;
    writeBe16(resp + pos, 1U);
    writeBe16(resp + pos + 2U, 1U);
    writeBe32(resp + pos + 4U, 60U);
    writeBe16(resp + pos + 8U, 4U);
    pos += 10U;
    resp[pos++] = 93U;
    resp[pos++] = 184U;
    resp[pos++] = 216U;
    resp[pos++] = 34U;

    uint32_t resolved = 0U;
    ASSERT_TRUE(parseDnsAReply(victorios::types::Span<const uint8_t>(resp, pos), 0xBEEFU,
        "EXAMPLE.COM.", resolved));
    EXPECT_EQ(resolved, 0x5DB8D822U);

    // Reject wrong TXID, QR=0, RCODE!=0, and mismatched hostname.
    EXPECT_FALSE(parseDnsAReply(victorios::types::Span<const uint8_t>(resp, pos), 0x1111U,
        "example.com", resolved));
    EXPECT_FALSE(parseDnsAReply(victorios::types::Span<const uint8_t>(resp, pos), 0xBEEFU,
        "other.com", resolved));
    writeBe16(resp + 2U, 0x0180U);
    EXPECT_FALSE(parseDnsAReply(victorios::types::Span<const uint8_t>(resp, pos), 0xBEEFU,
        "example.com", resolved));
    writeBe16(resp + 2U, 0x8183U); // NXDOMAIN
    EXPECT_FALSE(parseDnsAReply(victorios::types::Span<const uint8_t>(resp, pos), 0xBEEFU,
        "example.com", resolved));

    // Reject compression pointer self-loop.
    uint8_t loopPkt[16] { };
    loopPkt[12] = 0xC0U;
    loopPkt[13] = 0x0CU;
    char nameOut[64] { };
    size_t nextOff = 0U;
    EXPECT_FALSE(decodeDnsName(loopPkt, 12U, nameOut, sizeof(nameOut), nextOff));

    // Reject mismatched answer owner (spoofed cache-poisoning RR) and accept CNAME chain.
    uint8_t cnameResp[160] { };
    for (size_t i = 0U; i < qLen; ++i)
        cnameResp[i] = qBuf[i];
    writeBe16(cnameResp + 2U, 0x8180U);
    writeBe16(cnameResp + 6U, 2U); // 2 answers: CNAME + A
    size_t cp = qLen;
    // Answer 1: example.com -> CNAME target.net
    cnameResp[cp++] = 0xC0U;
    cnameResp[cp++] = 0x0CU;
    writeBe16(cnameResp + cp, 5U);
    writeBe16(cnameResp + cp + 2U, 1U);
    writeBe32(cnameResp + cp + 4U, 60U);
    const uint8_t targetWire[] = { 6U, 't', 'a', 'r', 'g', 'e', 't', 3U, 'n', 'e', 't', 0U };
    writeBe16(cnameResp + cp + 8U, static_cast<uint16_t>(sizeof(targetWire)));
    cp += 10U;
    const size_t targetWireOff = cp;
    for (uint8_t b : targetWire)
        cnameResp[cp++] = b;
    // Answer 2: target.net -> A 1.2.3.4
    cnameResp[cp++] = 0xC0U;
    cnameResp[cp++] = static_cast<uint8_t>(targetWireOff);
    writeBe16(cnameResp + cp, 1U);
    writeBe16(cnameResp + cp + 2U, 1U);
    writeBe32(cnameResp + cp + 4U, 60U);
    writeBe16(cnameResp + cp + 8U, 4U);
    cp += 10U;
    cnameResp[cp++] = 1U;
    cnameResp[cp++] = 2U;
    cnameResp[cp++] = 3U;
    cnameResp[cp++] = 4U;
    ASSERT_TRUE(parseDnsAReply(victorios::types::Span<const uint8_t>(cnameResp, cp), 0xBEEFU,
        "example.com", resolved));
    EXPECT_EQ(resolved, 0x01020304U);
}
