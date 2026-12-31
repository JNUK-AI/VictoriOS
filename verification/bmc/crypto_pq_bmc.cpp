#include "victorios/crypto/MlDsa65.hpp"
#include "victorios/crypto/MlKem768.hpp"

#include <assert.h>
#include <stdint.h>

extern "C" uint8_t __VERIFIER_nondet_uchar(void);

int main()
{
    // 1. KeccakSponge bounded init/absorb/squeeze checks.
    victorios::crypto::KeccakSponge sp;
    sp.init(136U, 0x06U);
    uint8_t in[4] { __VERIFIER_nondet_uchar(), 1U, 2U, 3U };
    uint8_t out32[32] {};
    sp.absorb(in);
    sp.finalizeAbsorb();
    sp.squeeze(out32);

    // 2. Hybrid combiner rejects all-zero X25519 shared secret.
    uint8_t zero[32] {};
    uint8_t nonZero[32] { 1U };
    assert(!victorios::crypto::x25519MlKem768Combine(nonZero, zero, out32));
    assert(victorios::crypto::x25519MlKem768Combine(nonZero, nonZero, out32));

    // 3. ML-KEM non-canonical public key coefficient (>= 3329) rejected.
    victorios::crypto::MlKem768PublicKey badEk;
    badEk.bytes[0] = 0xFFU;
    badEk.bytes[1] = 0x0FU; // 4095 >= 3329
    uint8_t ct[1088] {};
    assert(!victorios::crypto::mlKem768Encaps(badEk, nonZero, ct, out32));
    victorios::crypto::KemOps::Poly kp {};
    assert(!victorios::crypto::KemOps::polyDecode12Checked(badEk.bytes, kp));

    // 4. ML-DSA norm check and out-of-range hint count rejected.
    victorios::crypto::DsaOps::Poly p;
    p.c[0] = 100;
    assert(victorios::crypto::DsaOps::checkNorm(p, 200));
    p.c[0] = 250;
    assert(!victorios::crypto::DsaOps::checkNorm(p, 200));

    victorios::crypto::MlDsa65PublicKey pk;
    victorios::crypto::MlDsa65Signature badSig;
    badSig.bytes[48U + 3200U + 55U] = 60U; // > omega (55)
    assert(!victorios::crypto::mlDsa65Verify(pk, in, badSig));
    int32_t dHi = 0;
    int32_t dLo = 0;
    victorios::crypto::DsaOps::decompose(1000, dHi, dLo);
    victorios::crypto::DsaOps::power2Round(1000, dHi, dLo);

#ifdef VICTORIOS_BMC_VACUITY_PROBE
#if defined(CPROVER)
    __CPROVER_assert(0, "VANGUARD_VACUITY_PROBE");
#else
    __ESBMC_assert(0, "VANGUARD_VACUITY_PROBE");
#endif
#endif
    return 0;
}
