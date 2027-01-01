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

    // Application records must fail closed while handshake is unauthenticated.
    uint8_t pt[4] { 1U, 2U, 3U, 4U };
    uint8_t ct[5] {};
    uint8_t tag[16] {};
    assert(!victorios::tls::sealRecord(session, victorios::types::Span<const uint8_t>(pt, 4U), ct, tag));
    session.state = victorios::tls::TlsState::WaitCertificate;
    assert(!victorios::tls::sealRecord(session, victorios::types::Span<const uint8_t>(pt, 4U), ct, tag));
    session.state = victorios::tls::TlsState::WaitFinished;
    assert(!victorios::tls::sealRecord(session, victorios::types::Span<const uint8_t>(pt, 4U), ct, tag));

    // Active Connected round-trip and tag tamper rejection.
    victorios::tls::TlsSession client {};
    victorios::tls::TlsSession server {};
    for (size_t i = 0U; i < 32U; ++i) {
        client.clientWriteKey[i] = static_cast<uint8_t>(0x30U + i);
        server.serverWriteKey[i] = client.clientWriteKey[i];
        client.serverWriteKey[i] = static_cast<uint8_t>(0x60U + i);
        server.clientWriteKey[i] = client.serverWriteKey[i];
    }
    for (size_t i = 0U; i < 12U; ++i) {
        client.clientWriteIv[i] = static_cast<uint8_t>(0x01U + i);
        server.serverWriteIv[i] = client.clientWriteIv[i];
        client.serverWriteIv[i] = static_cast<uint8_t>(0x11U + i);
        server.clientWriteIv[i] = client.serverWriteIv[i];
    }
    client.state = victorios::tls::TlsState::Connected;
    server.state = victorios::tls::TlsState::Connected;
    assert(victorios::tls::sealRecord(client, victorios::types::Span<const uint8_t>(pt, 4U), ct, tag));
    uint8_t dec[4] {};
    assert(victorios::tls::openRecord(server, victorios::types::Span<const uint8_t>(ct, 5U), tag, dec));
    assert(dec[0] == pt[0] && dec[3] == pt[3]);
    tag[0] ^= 0xFFU;
    assert(!victorios::tls::openRecord(server, victorios::types::Span<const uint8_t>(ct, 5U), tag, dec));

    // Sequence exhaustion must wipe state and transition to Failed.
    session.state   = victorios::tls::TlsState::Connected;
    session.sendSeq = UINT64_MAX;
    assert(!victorios::tls::sealRecord(session, victorios::types::Span<const uint8_t>(pt, 4U), ct, tag));
    assert(session.state == victorios::tls::TlsState::Failed);
    assert(!victorios::tls::openRecord(session, victorios::types::Span<const uint8_t>(ct, 5U), tag, pt));

#ifdef VICTORIOS_BMC_VACUITY_PROBE
#if defined(CPROVER)
    __CPROVER_assert(0, "VANGUARD_VACUITY_PROBE");
#else
    __ESBMC_assert(0, "VANGUARD_VACUITY_PROBE");
#endif
#endif
    return 0;
}
