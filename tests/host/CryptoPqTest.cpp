#include "victorios/crypto/MlDsa65.hpp"
#include "victorios/crypto/MlKem768.hpp"

#include <gtest/gtest.h>

#include <array>
#include <cstdint>
#include <cstring>

namespace {

TEST(CryptoPqTest, MlKem768RoundTripImplicitRejectAndHybrid)
{
    std::array<uint8_t, 32> d {};
    std::array<uint8_t, 32> z {};
    std::array<uint8_t, 32> m {};
    for (size_t i = 0U; i < 32U; ++i) {
        d[i] = static_cast<uint8_t>(i + 1U);
        z[i] = static_cast<uint8_t>(i + 65U);
        m[i] = static_cast<uint8_t>(i + 129U);
    }

    victorios::crypto::MlKem768PublicKey ek;
    victorios::crypto::MlKem768SecretKey dk;
    victorios::crypto::mlKem768KeyGen(d.data(), z.data(), ek, dk);

    uint8_t ct[1088] {};
    uint8_t ssEnc[32] {};
    uint8_t ssDec[32] {};
    ASSERT_TRUE(victorios::crypto::mlKem768Encaps(ek, m.data(), ct, ssEnc));
    victorios::crypto::mlKem768Decaps(dk, ct, ssDec);
    EXPECT_EQ(std::memcmp(ssEnc, ssDec, 32U), 0);

    // Tampered ciphertext yields deterministic implicit rejection key != ssEnc.
    ct[0] ^= 0x55U;
    uint8_t ssBad1[32] {};
    uint8_t ssBad2[32] {};
    victorios::crypto::mlKem768Decaps(dk, ct, ssBad1);
    victorios::crypto::mlKem768Decaps(dk, ct, ssBad2);
    EXPECT_EQ(std::memcmp(ssBad1, ssBad2, 32U), 0);
    EXPECT_NE(std::memcmp(ssBad1, ssEnc, 32U), 0);

    // Non-canonical public key coefficient (>= 3329) rejected.
    victorios::crypto::MlKem768PublicKey badEk = ek;
    badEk.bytes[0]                             = 0xFFU;
    badEk.bytes[1]                             = 0x0FU;
    EXPECT_FALSE(victorios::crypto::mlKem768Encaps(badEk, m.data(), ct, ssEnc));

    // X25519MLKEM768 hybrid combiner rejects zero X25519 secret.
    uint8_t zero[32] {};
    uint8_t hybrid[32] {};
    EXPECT_FALSE(victorios::crypto::x25519MlKem768Combine(ssEnc, zero, hybrid));
    EXPECT_TRUE(victorios::crypto::x25519MlKem768Combine(ssEnc, m.data(), hybrid));

    // S3-16: Corrupted H(ek) or non-canonical embedded ek in dk must fail closed with zeroed ssOut.
    victorios::crypto::MlKem768SecretKey badDkHash;
    std::memcpy(badDkHash.bytes, dk.bytes, sizeof(dk.bytes));
    badDkHash.bytes[2336U] ^= 0x01U;
    std::memset(ssDec, 0xAA, sizeof(ssDec));
    victorios::crypto::mlKem768Decaps(badDkHash, ct, ssDec);
    EXPECT_EQ(std::memcmp(ssDec, zero, 32U), 0);

    victorios::crypto::MlKem768SecretKey badDkEk;
    std::memcpy(badDkEk.bytes, dk.bytes, sizeof(dk.bytes));
    badDkEk.bytes[1152U] = 0xFFU;
    badDkEk.bytes[1153U] = 0x0FU;
    std::memset(ssDec, 0xAA, sizeof(ssDec));
    victorios::crypto::mlKem768Decaps(badDkEk, ct, ssDec);
    EXPECT_EQ(std::memcmp(ssDec, zero, 32U), 0);
}

TEST(CryptoPqTest, MlDsa65KeyGenSignVerifyAndTamperReject)
{
    std::array<uint8_t, 32> seed {};
    std::array<uint8_t, 32> rnd {};
    for (size_t i = 0U; i < 32U; ++i)
        seed[i] = static_cast<uint8_t>(i * 3U + 7U);

    victorios::crypto::MlDsa65PublicKey pk;
    victorios::crypto::MlDsa65SecretKey sk;
    victorios::crypto::mlDsa65KeyGen(seed.data(), pk, sk);

    const uint8_t msg[] { 'V', 'i', 'c', 't', 'o', 'r', 'i', 'O', 'S' };
    victorios::crypto::MlDsa65Signature sig;
    ASSERT_TRUE(victorios::crypto::mlDsa65Sign(sk, msg, rnd.data(), sig));
    EXPECT_TRUE(victorios::crypto::mlDsa65Verify(pk, msg, sig));

    // Tampered message rejected.
    const uint8_t badMsg[] { 'V', 'i', 'c', 't', 'o', 'r', 'i', 'O', 'X' };
    EXPECT_FALSE(victorios::crypto::mlDsa65Verify(pk, badMsg, sig));

    // Tampered signature rejected.
    victorios::crypto::MlDsa65Signature badSig = sig;
    badSig.bytes[0] ^= 0x01U;
    EXPECT_FALSE(victorios::crypto::mlDsa65Verify(pk, msg, badSig));

    // Invalid hint count (> omega) rejected.
    badSig                          = sig;
    badSig.bytes[48U + 3200U + 55U] = 99U;
    EXPECT_FALSE(victorios::crypto::mlDsa65Verify(pk, msg, badSig));

    // useHint with a1 == 0 and a0 <= 0 wraps cleanly to 15 without unsigned overflow.
    EXPECT_EQ(victorios::crypto::DsaOps::useHint(1, 0), 15);
}

} // namespace
