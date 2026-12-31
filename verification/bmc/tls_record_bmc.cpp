#include "victorios/tls/Tls13Engine.hpp"

#include <assert.h>
#include <stdint.h>

extern "C" unsigned short __VERIFIER_nondet_ushort();

int main()
{
    victorios::tls::TlsSession session {};
    uint8_t rnd[32] {};
    rnd[0] = 0x5AU;
    uint8_t ch[40] {};
    assert(victorios::tls::clientHelloEncode(session, rnd, ch, sizeof(ch)) == 40U);
    assert(session.state == victorios::tls::TlsState::WaitServerHello);

    const uint16_t badVer = __VERIFIER_nondet_ushort();
    if (badVer != victorios::tls::kTlsVersion13) {
        assert(!victorios::tls::serverHelloProcess(
            session, badVer, victorios::tls::kGroupX25519MlKem768, victorios::tls::kCipherChacha20Poly1305));
        assert(session.state == victorios::tls::TlsState::Failed);
    }

    session.state = victorios::tls::TlsState::WaitServerHello;
    assert(victorios::tls::serverHelloProcess(session, victorios::tls::kTlsVersion13,
        victorios::tls::kGroupX25519MlKem768, victorios::tls::kCipherChacha20Poly1305));
    assert(session.state == victorios::tls::TlsState::HandshakeReady);
    session.wipe();
    assert(session.state == victorios::tls::TlsState::Failed);

    // Ensure non-null record guards fail closed while disconnected.
    uint8_t out[4] {};
    uint8_t tag[16] {};
    assert(!victorios::tls::sealRecord(session, victorios::types::Span<const uint8_t>(rnd, 4U), out, tag));
    assert(!victorios::tls::openRecord(session, victorios::types::Span<const uint8_t>(out, 4U), tag, out));

#ifdef VICTORIOS_BMC_VACUITY_PROBE
#if defined(CPROVER)
    __CPROVER_assert(0, "VANGUARD_VACUITY_PROBE");
#else
    __ESBMC_assert(0, "VANGUARD_VACUITY_PROBE");
#endif
#endif
    return 0;
}
