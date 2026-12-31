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

    // Oversized packet length must always fail closed even when marked established.
    state.established    = true;
    const size_t overLen = victorios::tls::kSshMaxPacketBytes + 1U;
    assert(!victorios::tls::sshChachaSeal(state, victorios::types::Span<const uint8_t>(buf, overLen), out, tag));
    assert(!victorios::tls::sshChachaOpen(state, victorios::types::Span<const uint8_t>(buf, overLen), tag, out));

    state.wipe();
    assert(!state.established);
    const uint8_t idx = __VERIFIER_nondet_uchar() & 31U;
    assert(state.encKey[idx] == 0U);

#ifdef VICTORIOS_BMC_VACUITY_PROBE
#if defined(CPROVER)
    __CPROVER_assert(0, "VANGUARD_VACUITY_PROBE");
#else
    __ESBMC_assert(0, "VANGUARD_VACUITY_PROBE");
#endif
#endif
    return 0;
}
