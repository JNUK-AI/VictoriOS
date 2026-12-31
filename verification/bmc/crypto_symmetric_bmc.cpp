#include "victorios/crypto/Aes256Gcm.hpp"
#include "victorios/crypto/Blake3SipHash.hpp"
#include "victorios/crypto/ChaChaPoly1305.hpp"
#include "victorios/crypto/KdfHmacArgon2.hpp"

#include <assert.h>
#include <stdint.h>

extern "C" unsigned char __VERIFIER_nondet_uchar();
extern "C" unsigned int __VERIFIER_nondet_uint();
extern "C" unsigned long long __VERIFIER_nondet_ulonglong();

int main()
{
    const uint8_t b0 = __VERIFIER_nondet_uchar();
    const uint8_t b1 = __VERIFIER_nondet_uchar();
    uint8_t key[32] { 0x10U, 0x21U, 0x32U, 0x43U };
    uint8_t nonce12[12] { 0x01U, 0x02U, 0x03U, 0x04U };
    uint8_t nonce24[24] { 0x05U, 0x06U, 0x07U, 0x08U };
    uint8_t aad[4] { 1U, 2U, 3U, 4U };
    uint8_t pt[4] { 0xAAU, 0xBBU, 0xCCU, 0xDDU };

    // 1. ChaCha20-Poly1305 concrete round-trip and tamper rejection.
    uint8_t ct[20] {};
    uint8_t out[4] {};
    assert(!victorios::crypto::aeadSeal(nullptr, nonce12, aad, pt, ct));
    assert(victorios::crypto::aeadSeal(key, nonce12, aad, pt, ct));
    assert(victorios::crypto::aeadOpen(key, nonce12, aad, ct, out));
    assert(victorios::crypto::ctEqual(pt, out, 4U));

    uint8_t badCt[20] {};
    for (size_t i = 0U; i < 20U; ++i)
        badCt[i] = ct[i];
    badCt[19] ^= 1U;
    assert(!victorios::crypto::aeadOpen(key, nonce12, aad, badCt, out));
    assert(out[0] == 0U && out[3] == 0U);

    // 2. Symbolic constant-time equality and wipeSecret checks.
    uint8_t symA[2] { b0, b1 };
    uint8_t symB[2] { b0, b1 };
    assert(victorios::crypto::ctEqual(symA, symB, 2U));
    symB[0] = static_cast<uint8_t>(b0 ^ 1U);
    assert(!victorios::crypto::ctEqual(symA, symB, 2U));
    victorios::crypto::ChaCha20Block::wipeSecret(symA, sizeof(symA));
    assert(symA[0] == 0U && symA[1] == 0U);

    // 3. Direct Poly1305State mutator coverage.
    victorios::crypto::Poly1305State mac;
    uint8_t tag[16] {};
    mac.init(key);
    mac.update(aad);
    mac.padToBlock(sizeof(aad));
    mac.finalize(tag);
    mac.clear();

    // 4. XChaCha20-Poly1305 null guards.
    assert(!victorios::crypto::xAeadSeal(nullptr, nonce24, aad, pt, ct));
    assert(!victorios::crypto::xAeadOpen(nullptr, nonce24, aad, ct, out));

    // 5. Aes256Key mutator, fail-closed GCM guards, and GF(2^128) zero identity.
    victorios::crypto::Aes256Key aesKey;
    aesKey.init(key);
    uint8_t shortOut[2] {};
    assert(!victorios::crypto::aesGcmSeal(key, nonce12, aad, pt, shortOut));
    assert(!victorios::crypto::aesGcmOpen(key, nonce12, aad, shortOut, out));
    uint64_t gHi       = 0ULL;
    uint64_t gLo       = 0ULL;
    const uint64_t hHi = __VERIFIER_nondet_ulonglong();
    const uint64_t hLo = __VERIFIER_nondet_ulonglong();
    victorios::crypto::AesGcmOps::gcmMulGf128(gHi, gLo, hHi, hLo);
    assert(gHi == 0ULL && gLo == 0ULL);

    // 6. Blake3Hasher mutator coverage and SipHash null guard.
    victorios::crypto::Blake3Hasher blake;
    uint8_t digest[32] {};
    blake.init();
    blake.update(pt);
    blake.finalize(digest);
    blake.initKeyed(key);
    blake.update(aad);
    blake.clear();
    assert(victorios::crypto::sipHash24(nullptr, pt) == 0ULL);
    uint64_t sv0 = 0ULL;
    uint64_t sv1 = 0ULL;
    uint64_t sv2 = 0ULL;
    uint64_t sv3 = 0ULL;
    victorios::crypto::SipHashOps::round(sv0, sv1, sv2, sv3);
    assert(sv0 == 0ULL && sv1 == 0ULL && sv2 == 0ULL && sv3 == 0ULL);
    sv0 = 1ULL;
    victorios::crypto::SipHashOps::round(sv0, sv1, sv2, sv3);
    assert(sv0 == (1ULL << 32U) && sv2 == (1ULL << 32U) && sv3 == (1ULL << 32U));

    // 7. Sha2 Ctx256/Ctx512, symbolic big-endian store, and Argon2id bounds.
    victorios::crypto::Sha2::Ctx256 s256;
    s256.update(pt);
    s256.finalize(digest);
    victorios::crypto::Sha2::Ctx512 s512;
    uint8_t digest512[64] {};
    s512.update(pt);
    s512.finalize(digest512);
    const uint32_t symWord = __VERIFIER_nondet_uint();
    uint8_t beOut[4] {};
    victorios::crypto::Sha2::storeBe32(beOut, symWord);
    assert(beOut[0] == static_cast<uint8_t>(symWord >> 24U));
    assert(beOut[3] == static_cast<uint8_t>(symWord & 0xFFU));
    victorios::crypto::Argon2Params badParams;
    const uint32_t extra   = __VERIFIER_nondet_uint();
    badParams.memoryBlocks = victorios::crypto::Argon2Params::kMaxBlocks + 1U + (extra % 64U);
    uint8_t smallWs[16] {};
    uint8_t derived[16] {};
    uint8_t salt[8] {};
    assert(!victorios::crypto::argon2idDerive(pt, salt, badParams, smallWs, derived));

#ifdef VICTORIOS_BMC_VACUITY_PROBE
#if defined(CPROVER)
    __CPROVER_assert(0, "VANGUARD_VACUITY_PROBE");
#else
    __ESBMC_assert(0, "VANGUARD_VACUITY_PROBE");
#endif
#endif
    return 0;
}
