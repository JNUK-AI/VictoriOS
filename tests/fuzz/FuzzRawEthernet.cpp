#include "victorios/net/NetFilter.hpp"
#include "victorios/net/NetIpUdp.hpp"
#include "victorios/net/NetSynCookie.hpp"
#include "victorios/net/NetTcpEngine.hpp"
#include "victorios/net/NicShmRing.hpp"

#include <assert.h>
#include <stddef.h>
#include <stdint.h>

extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size)
{
    if ((data == nullptr) || (size < 16U)) {
        return 0;
    }
    static victorios::net::NicShmRingHeader ring {};
    const uint32_t frameLen = static_cast<uint32_t>(size < 1536U ? size : 1536U);
    (void)victorios::net::ringPushFrame(ring, data, frameLen);
    uint8_t out[1536] {};
    uint32_t outLen = 0U;
    (void)victorios::net::ringPopFrame(ring, out, sizeof(out), outLen);

    victorios::net::PfState pf {};
    const uint32_t srcIp = static_cast<uint32_t>(data[0]) << 24U | static_cast<uint32_t>(data[1]) << 16U
        | static_cast<uint32_t>(data[2]) << 8U | static_cast<uint32_t>(data[3]);
    const uint32_t dstIp = static_cast<uint32_t>(data[4]) << 24U | static_cast<uint32_t>(data[5]) << 16U
        | static_cast<uint32_t>(data[6]) << 8U | static_cast<uint32_t>(data[7]);
    const uint32_t ports = (static_cast<uint32_t>(data[8]) << 24U) | (static_cast<uint32_t>(data[9]) << 16U)
        | (static_cast<uint32_t>(data[10]) << 8U) | static_cast<uint32_t>(data[11]);
    const uint32_t meta[3] { srcIp, dstIp, ports };
    (void)victorios::net::evaluatePacketFilter(pf, meta, 6U, (data[12] & 1U) != 0U, data[13]);

    const uint16_t rawMtu = static_cast<uint16_t>((static_cast<uint16_t>(data[14]) << 8U) | data[15]);
    const uint16_t mtu    = victorios::net::enforcePmtudBounds(rawMtu);
    assert((mtu >= 576U) && (mtu <= 1500U));
    assert(victorios::net::checkRfc5961Challenge(srcIp, dstIp, ports) <= 2U);
    (void)victorios::net::rejectOverlappingFragment(srcIp, dstIp, ports, dstIp + 1U);
    uint8_t synKey[16] {};
    for (size_t i = 0U; i < 16U; ++i) {
        synKey[i] = data[i];
    }
    const victorios::net::SynTuple synTuple { srcIp, dstIp, static_cast<uint16_t>(ports >> 16U),
        static_cast<uint16_t>(ports & 0xFFFFU) };
    const uint32_t epoch  = static_cast<uint32_t>(data[12]);
    const uint32_t cookie = victorios::net::computeSynCookie(synKey, synTuple, epoch);
    assert(victorios::net::verifySynCookie(synKey, synTuple, cookie, epoch));
    const uint16_t ephemPort = victorios::net::selectRfc6056Port(synKey, synTuple, epoch);
    assert(ephemPort >= 49152U);
    return 0;
}
