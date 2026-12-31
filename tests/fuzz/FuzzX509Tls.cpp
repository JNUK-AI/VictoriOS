#include "victorios/tls/Tls13Engine.hpp"
#include "victorios/tls/X509DerVerifier.hpp"

#include <assert.h>
#include <stddef.h>
#include <stdint.h>

extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size)
{
    if ((data == nullptr) || (size < 8U)) {
        return 0;
    }
    victorios::tls::ParsedCert cert {};
    const bool parsed = victorios::tls::parseStrictDerCert(victorios::types::Span<const uint8_t>(data, size), cert);
    if (parsed) {
        assert(cert.version == 2U);
        assert(!cert.hasUnknownCriticalExt);
    }

    victorios::tls::TlsSession session {};
    session.state    = victorios::tls::TlsState::WaitServerHello;
    const uint16_t v = static_cast<uint16_t>((static_cast<unsigned int>(data[0]) << 8U) | data[1]);
    const uint16_t g = static_cast<uint16_t>((static_cast<unsigned int>(data[2]) << 8U) | data[3]);
    const uint16_t c = static_cast<uint16_t>((static_cast<unsigned int>(data[4]) << 8U) | data[5]);
    const bool ok    = victorios::tls::serverHelloProcess(session, v, g, c);
    if (v != victorios::tls::kTlsVersion13) {
        assert(!ok);
        assert(session.state == victorios::tls::TlsState::Failed);
    }
    return 0;
}
