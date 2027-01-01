#include "victorios/net/WireGuardNoise.hpp"

#include <assert.h>
#include <stdint.h>

extern "C" unsigned long long __VERIFIER_nondet_ulonglong();

int main()
{
    victorios::net::WgHandshake hs {};
    assert(hs.acceptReplayCounter(0ULL));
    assert(!hs.acceptReplayCounter(0ULL));
    assert(!hs.isCounterFresh(0ULL));
    assert(hs.acceptReplayCounter(10ULL));
    assert(!hs.acceptReplayCounter(10ULL));

    // Stale counter older than 64-packet window must always be rejected.
    assert(hs.acceptReplayCounter(100ULL));
    const uint64_t stale = __VERIFIER_nondet_ulonglong() & 31ULL;
    assert(!hs.acceptReplayCounter(stale));
    assert(!hs.isCounterFresh(stale));

    // Reject-After-Messages guard wipes state fail-closed.
    hs.established = true;
    hs.sendCounter = victorios::net::kWgRejectAfterMessages;
    uint8_t buf[4] { 1U, 2U, 3U, 4U };
    uint8_t out[4] { 0xAAU, 0xBBU, 0xCCU, 0xDDU };
    uint8_t tag[16] {};
    assert(!victorios::net::wgTransportSeal(hs, victorios::types::Span<const uint8_t>(buf, 4U), out, tag));
    assert(!hs.established);

    // Replay rejection must wipe plaintext buffer before decryption.
    hs.established = true;
    assert(!victorios::net::wgTransportOpen(hs, 10ULL, victorios::types::Span<const uint8_t>(buf, 4U), tag, out));
    assert(out[0] == 0U && out[3] == 0U);

    // Active directional transport round-trip (initiator tx == responder rx) and symbolic tamper rejection.
    victorios::net::WgHandshake initHs {};
    victorios::net::WgHandshake respHs {};
    for (size_t i = 0U; i < 32U; ++i) {
        initHs.txKey[i] = static_cast<uint8_t>(0x10U + i);
        respHs.rxKey[i] = initHs.txKey[i];
        initHs.rxKey[i] = static_cast<uint8_t>(0xA0U + i);
        respHs.txKey[i] = initHs.rxKey[i];
    }
    initHs.established = true;
    respHs.established = true;
    uint8_t pt[4] { 0x41U, 0x42U, 0x43U, 0x44U };
    uint8_t ct[4] {};
    uint8_t dec[4] {};
    uint8_t mac[16] {};
    assert(victorios::net::wgTransportSeal(initHs, victorios::types::Span<const uint8_t>(pt, 4U), ct, mac));
    assert(victorios::net::wgTransportOpen(respHs, 0ULL, victorios::types::Span<const uint8_t>(ct, 4U), mac, dec));
    assert(dec[0] == pt[0] && dec[3] == pt[3]);
    mac[0] ^= 0x01U;
    assert(!victorios::net::wgTransportOpen(respHs, 1ULL, victorios::types::Span<const uint8_t>(ct, 4U), mac, dec));
    assert(dec[0] == 0U && dec[3] == 0U);

#ifdef VICTORIOS_BMC_VACUITY_PROBE
#if defined(CPROVER)
    __CPROVER_assert(0, "VANGUARD_VACUITY_PROBE");
#else
    __ESBMC_assert(0, "VANGUARD_VACUITY_PROBE");
#endif
#endif
    return 0;
}
