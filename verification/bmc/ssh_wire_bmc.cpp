#include "victorios/tls/SshTransportAuth.hpp"

#include <assert.h>
#include <stdint.h>

extern "C" unsigned char __VERIFIER_nondet_uchar();

int main()
{
    victorios::tls::SshKexState state {};
    uint8_t buf[4] { 1U, 2U, 3U, 4U };
    uint8_t out[4] {};
    uint8_t tag[16] {};

    // Unestablished SSH transport must reject seal and open.
    assert(!victorios::tls::sshChachaSeal(state, victorios::types::Span<const uint8_t>(buf, 4U), out, tag));
    assert(!victorios::tls::sshChachaOpen(state, victorios::types::Span<const uint8_t>(buf, 4U), tag, out));

    // Active directional round-trip (c2s != s2c) and reflection rejection.
    victorios::tls::SshKexState client {};
    victorios::tls::SshKexState server {};
    for (size_t i = 0U; i < 32U; ++i) {
        client.txKey[i] = static_cast<uint8_t>(0x21U + i);
        server.rxKey[i] = client.txKey[i];
        client.rxKey[i] = static_cast<uint8_t>(0x81U + i);
        server.txKey[i] = client.rxKey[i];
    }
    client.established = true;
    server.established = true;
    uint8_t dec[4] {};
    assert(victorios::tls::sshChachaSeal(client, victorios::types::Span<const uint8_t>(buf, 4U), out, tag));
    assert(victorios::tls::sshChachaOpen(server, victorios::types::Span<const uint8_t>(out, 4U), tag, dec));
    assert(dec[0] == buf[0] && dec[3] == buf[3]);
    assert(!victorios::tls::sshChachaOpen(client, victorios::types::Span<const uint8_t>(out, 4U), tag, dec));

    // Sequence exhaustion must wipe state fail-closed.
    state.established = true;
    state.sendSeq     = UINT64_MAX;
    assert(!victorios::tls::sshChachaSeal(state, victorios::types::Span<const uint8_t>(buf, 4U), out, tag));
    assert(!state.established);

    state.established    = true;
    const size_t overLen = victorios::tls::kSshMaxPacketBytes + 1U;
    assert(!victorios::tls::sshChachaSeal(state, victorios::types::Span<const uint8_t>(buf, overLen), out, tag));
    assert(!victorios::tls::sshChachaOpen(state, victorios::types::Span<const uint8_t>(buf, overLen), tag, out));

    state.wipe();
    assert(!state.established);
    const uint8_t idx = __VERIFIER_nondet_uchar() & 31U;
    assert(state.txKey[idx] == 0U && state.rxKey[idx] == 0U);

#ifdef VICTORIOS_BMC_VACUITY_PROBE
#if defined(CPROVER)
    __CPROVER_assert(0, "VANGUARD_VACUITY_PROBE");
#else
    __ESBMC_assert(0, "VANGUARD_VACUITY_PROBE");
#endif
#endif
    return 0;
}
