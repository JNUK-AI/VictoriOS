#include "victorios/ipc/ServiceProtocol.hpp"
#include "victorios/net/NetProtocols.hpp"

#include <assert.h>
#include <stdint.h>

extern "C" uint16_t __VERIFIER_nondet_ushort(void);
extern "C" uint32_t __VERIFIER_nondet_uint(void);

using victorios::net::ArpPacket;
using victorios::net::encodeArp;
using victorios::net::encodeEthernet;
using victorios::net::EthernetView;
using victorios::net::Ipv4View;
using victorios::net::kArpOpRequest;
using victorios::net::kArpPacketLen;
using victorios::net::kEthHeaderLen;
using victorios::net::kEthTypeArp;
using victorios::net::kIpv4MinHeaderLen;
using victorios::net::kTcpMinHeaderLen;
using victorios::net::kUdpHeaderLen;
using victorios::net::parseArp;
using victorios::net::parseEthernet;
using victorios::net::parseIpv4;
using victorios::net::parseTcp;
using victorios::net::parseUdp;
using victorios::net::readBe16;
using victorios::net::readBe32;
using victorios::net::TcpView;
using victorios::net::UdpView;
using victorios::net::writeBe16;
using victorios::net::writeBe32;
using victorios::types::Span;

int main()
{
    // 1. Network byte-order codec round-trips.
    const uint16_t v16 = __VERIFIER_nondet_ushort();
    uint8_t b16[2] { };
    writeBe16(b16, v16);
    assert(readBe16(b16) == v16);

    const uint32_t v32 = __VERIFIER_nondet_uint();
    uint8_t b32[4] { };
    writeBe32(b32, v32);
    assert(readBe32(b32) == v32);

    // 2. Ethernet frame bounds and encode/parse round-trip.
    uint8_t ethBuf[32] { };
    EthernetView ethView { };
    assert(!parseEthernet(Span<const uint8_t>(ethBuf, kEthHeaderLen - 1U), ethView));

    const uint8_t dstMac[6] { 0xFFU, 0xFFU, 0xFFU, 0xFFU, 0xFFU, 0xFFU };
    const uint8_t srcMac[6] { 0x52U, 0x54U, 0x00U, 0x12U, 0x34U, 0x56U };
    const uint8_t payload[4] { 0xAAU, 0xBBU, 0xCCU, 0xDDU };
    assert(encodeEthernet(dstMac, srcMac, kEthTypeArp, Span<const uint8_t>(payload, 4U),
               Span<uint8_t>(ethBuf, kEthHeaderLen + 3U))
        == 0U);
    const size_t ethLen = encodeEthernet(dstMac, srcMac, kEthTypeArp,
        Span<const uint8_t>(payload, 4U), Span<uint8_t>(ethBuf, sizeof(ethBuf)));
    assert(ethLen == kEthHeaderLen + 4U);
    assert(parseEthernet(Span<const uint8_t>(ethBuf, ethLen), ethView));
    assert(ethView.etherType == kEthTypeArp);
    assert(ethView.payload.size() == 4U);

    // 3. ARP packet bounds and encode/parse round-trip.
    uint8_t arpBuf[kArpPacketLen] { };
    ArpPacket outArp { };
    assert(!parseArp(Span<const uint8_t>(arpBuf, kArpPacketLen - 1U), outArp));

    ArpPacket inArp { };
    inArp.opcode = kArpOpRequest;
    inArp.senderIp = 0x0A00020FU;
    inArp.targetIp = 0x0A000202U;
    for (size_t i = 0U; i < 6U; ++i)
        inArp.senderMac[i] = srcMac[i];
    assert(encodeArp(inArp, Span<uint8_t>(arpBuf, sizeof(arpBuf))) == kArpPacketLen);
    assert(parseArp(Span<const uint8_t>(arpBuf, sizeof(arpBuf)), outArp));
    assert(outArp.opcode == kArpOpRequest);
    assert(outArp.senderIp == inArp.senderIp && outArp.targetIp == inArp.targetIp);

    // 4. Truncated IPv4, UDP, and TCP headers fail closed.
    uint8_t shortBuf[32] { };
    Ipv4View ipView { };
    UdpView udpView { };
    TcpView tcpView { };
    assert(!parseIpv4(Span<const uint8_t>(shortBuf, kIpv4MinHeaderLen - 1U), ipView));
    assert(!parseUdp(0U, 0U, Span<const uint8_t>(shortBuf, kUdpHeaderLen - 1U), udpView));
    assert(!parseTcp(0U, 0U, Span<const uint8_t>(shortBuf, kTcpMinHeaderLen - 1U), tcpView));

    // 5. Fragmented IPv4 packets fail closed.
    const uint16_t fragField = __VERIFIER_nondet_ushort();
    uint8_t fragPkt[20] { };
    fragPkt[0] = 0x45U;
    writeBe16(fragPkt + 2U, 20U);
    writeBe16(fragPkt + 6U, fragField);
    if ((fragField & 0x3FFFU) != 0U)
        assert(!parseIpv4(Span<const uint8_t>(fragPkt, sizeof(fragPkt)), ipView));

#ifdef VICTORIOS_BMC_VACUITY_PROBE
#if defined(CPROVER)
    __CPROVER_assert(0, "VANGUARD_VACUITY_PROBE");
#else
    __ESBMC_assert(0, "VANGUARD_VACUITY_PROBE");
#endif
#endif
    return 0;
}
