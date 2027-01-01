#include "victorios/crypto/Curve25519.hpp"
#include "victorios/crypto/P256RsaVerify.hpp"

#include <assert.h>
#include <stdint.h>

extern "C" uint8_t __VERIFIER_nondet_uchar(void);

int main()
{
    // 1. Fe25519 carry and symbolic cswap exactness.
    victorios::crypto::Fe25519 a(1LL);
    victorios::crypto::Fe25519 b(2LL);
    const int64_t symVal = static_cast<int64_t>(__VERIFIER_nondet_uchar());
    const uint64_t swap  = static_cast<uint64_t>(__VERIFIER_nondet_uchar() & 1U);
    a.v[0]               = symVal;
    victorios::crypto::Fe25519::carry(a);
    victorios::crypto::Fe25519::cswap(a, b, swap);
    if (swap != 0ULL) {
        assert(a.v[0] == 2LL && b.v[0] == symVal);
    } else {
        assert(a.v[0] == symVal && b.v[0] == 2LL);
    }

    // 2. X25519 and Ed25519 null guards.
    uint8_t buf32[32] {};
    uint8_t sig64[64] {};
    assert(!victorios::crypto::x25519Shared(nullptr, buf32, buf32));
    assert(!victorios::crypto::ed25519Verify(nullptr, buf32, sig64));

    // 3. P-256 and RSA canonical key rejection checks.
    victorios::crypto::P256PublicKey p256;
    uint8_t badSec1[65] {};
    badSec1[0] = 0x02U; // compressed encoding rejected
    assert(!victorios::crypto::parseCanonicalP256Key(badSec1, p256));
    assert(!victorios::crypto::ecdsaP256Verify(p256, buf32, buf32));

    victorios::crypto::RsaPublicKey rsa;
    uint8_t badMod[256] {};
    assert(!victorios::crypto::parseCanonicalRsaKey(badMod, 65537U, rsa));
    badMod[0]   = 0x80U;
    badMod[255] = 0x01U;
    assert(victorios::crypto::parseCanonicalRsaKey(badMod, 65537U, rsa));
    assert(!victorios::crypto::rsaPssSha256Verify(rsa, buf32, buf32));

#ifdef VICTORIOS_BMC_VACUITY_PROBE
#if defined(CPROVER)
    __CPROVER_assert(0, "VANGUARD_VACUITY_PROBE");
#else
    __ESBMC_assert(0, "VANGUARD_VACUITY_PROBE");
#endif
#endif
    return 0;
}
