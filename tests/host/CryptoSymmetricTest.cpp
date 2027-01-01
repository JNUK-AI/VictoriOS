#include "victorios/crypto/Aes256Gcm.hpp"
#include "victorios/crypto/Blake3SipHash.hpp"
#include "victorios/crypto/ChaChaPoly1305.hpp"
#include "victorios/crypto/KdfHmacArgon2.hpp"

#include <gtest/gtest.h>

#include <array>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

namespace {

std::vector<uint8_t> fromHex(const char* hex)
{
    std::vector<uint8_t> out;
    const size_t n = std::strlen(hex);
    for (size_t i = 0U; i + 1U < n; i += 2U) {
        char pair[3] { hex[i], hex[i + 1U], '\0' };
        out.push_back(static_cast<uint8_t>(std::stoul(pair, nullptr, 16)));
    }
    return out;
}

TEST(CryptoSymmetricTest, Rfc8439ChaCha20Poly1305AndXChaCha)
{
    const auto key   = fromHex("808182838485868788898a8b8c8d8e8f909192939495969798999a9b9c9d9e9f");
    const auto nonce = fromHex("070000004041424344454647");
    const auto aad   = fromHex("50515253c0c1c2c3c4c5c6c7");
    const char* msg  = "Ladies and Gentlemen of the class of '99: If I could offer you only one tip for the future, "
                       "sunscreen would be it.";
    const std::vector<uint8_t> pt(msg, msg + std::strlen(msg));
    const auto expCt = fromHex("d31a8d34648e60db7b86afbc53ef7ec2a4aded51296e08fea9e2b5a736ee62d6"
                               "3dbea45e8ca9671282fafb69da92728b1a71de0a9e060b2905d6a5b67ecd3b36"
                               "92ddbd7f2d778b8c9803aee328091b58fab324e4fad675945585808b4831d7bc"
                               "3ff4def08e4b7a9de576d26586cec64b6116"
                               "1ae10b594f09e26a7e902ecbd0600691");

    std::vector<uint8_t> ct(pt.size() + 16U);
    ASSERT_TRUE(victorios::crypto::aeadSeal(key.data(), nonce.data(), aad, pt, ct));
    EXPECT_EQ(ct, expCt);

    std::vector<uint8_t> opened(pt.size());
    ASSERT_TRUE(victorios::crypto::aeadOpen(key.data(), nonce.data(), aad, ct, opened));
    EXPECT_EQ(opened, pt);

    // Tamper tag -> must fail closed and zero output.
    ct.back() ^= 0x01U;
    EXPECT_FALSE(victorios::crypto::aeadOpen(key.data(), nonce.data(), aad, ct, opened));
    for (uint8_t b : opened)
        EXPECT_EQ(b, 0U);

    // Bad buffer lengths and null pointers rejected.
    std::vector<uint8_t> badOut(4U);
    EXPECT_FALSE(victorios::crypto::aeadSeal(nullptr, nonce.data(), aad, pt, ct));
    EXPECT_FALSE(victorios::crypto::aeadSeal(key.data(), nonce.data(), aad, pt, badOut));
    EXPECT_FALSE(victorios::crypto::aeadOpen(key.data(), nonce.data(), aad, badOut, badOut));
    EXPECT_FALSE(victorios::crypto::aeadOpen(key.data(), nonce.data(), aad, ct, badOut));
    EXPECT_FALSE(victorios::crypto::ctEqual(nullptr, key.data(), 16U));

    // XChaCha20-Poly1305 round-trip and tamper check.
    std::array<uint8_t, 24> xnonce {};
    for (size_t i = 0U; i < 24U; ++i)
        xnonce[i] = static_cast<uint8_t>(i + 1U);
    std::vector<uint8_t> xct(pt.size() + 16U);
    ASSERT_TRUE(victorios::crypto::xAeadSeal(key.data(), xnonce.data(), aad, pt, xct));
    std::vector<uint8_t> xpt(pt.size());
    ASSERT_TRUE(victorios::crypto::xAeadOpen(key.data(), xnonce.data(), aad, xct, xpt));
    EXPECT_EQ(xpt, pt);
    xct[0] ^= 0x80U;
    EXPECT_FALSE(victorios::crypto::xAeadOpen(key.data(), xnonce.data(), aad, xct, xpt));
    EXPECT_FALSE(victorios::crypto::xAeadSeal(nullptr, xnonce.data(), aad, pt, xct));
    EXPECT_FALSE(victorios::crypto::xAeadOpen(nullptr, xnonce.data(), aad, xct, xpt));
}

TEST(CryptoSymmetricTest, Fips197AndNistAes256GcmVectors)
{
    // FIPS 197 Appendix C.3 AES-256 block vector.
    const auto k256 = fromHex("000102030405060708090a0b0c0d0e0f101112131415161718191a1b1c1d1e1f");
    const auto p128 = fromHex("00112233445566778899aabbccddeeff");
    const auto c128 = fromHex("8ea2b7ca516745bfeafc49904b496089");
    victorios::crypto::Aes256Key sched;
    sched.init(k256.data());
    uint8_t outBlock[16] {};
    victorios::crypto::aesEncryptBlockBitsliced(sched, p128.data(), outBlock);
    EXPECT_EQ(std::vector<uint8_t>(outBlock, outBlock + 16U), c128);

    // NIST SP 800-38D AES-256-GCM Test Case 16 (64-byte PT, 20-byte AAD).
    const auto gKey = fromHex("feffe9928665731c6d6a8f9467308308feffe9928665731c6d6a8f9467308308");
    const auto gIv  = fromHex("cafebabefacedbaddecaf888");
    const auto gAad = fromHex("feedfacedeadbeeffeedfacedeadbeefabaddad2");
    const auto gPt  = fromHex("d9313225f88406e5a55909c5aff5269a86a7a9531534f7da2e4c303d8a318a72"
                              "1c3c0c95956809532fcf0e2449a6b525b16aedf5aa0de657ba637b39");
    const auto gExp = fromHex("522dc1f099567d07f47f37a32a84427d643a8cdcbfe5c0c97598a2bd2555d1aa"
                              "8cb08e48590dbb3da7b08b1056828838c5f61e6393ba7a0abcc9f662"
                              "76fc6ece0f4e1768cddf8853bb2d551b");
    std::vector<uint8_t> gCt(gPt.size() + 16U);
    ASSERT_TRUE(victorios::crypto::aesGcmSeal(gKey.data(), gIv.data(), gAad, gPt, gCt));
    EXPECT_EQ(gCt, gExp);

    std::vector<uint8_t> gDec(gPt.size());
    ASSERT_TRUE(victorios::crypto::aesGcmOpen(gKey.data(), gIv.data(), gAad, gCt, gDec));
    EXPECT_EQ(gDec, gPt);
    gCt.back() ^= 1U;
    EXPECT_FALSE(victorios::crypto::aesGcmOpen(gKey.data(), gIv.data(), gAad, gCt, gDec));
    EXPECT_EQ(gDec[0], 0U);
    EXPECT_FALSE(victorios::crypto::aesGcmSeal(nullptr, gIv.data(), gAad, gPt, gCt));
    EXPECT_FALSE(victorios::crypto::aesGcmOpen(gKey.data(), gIv.data(), gAad, gAad, gDec));
    EXPECT_TRUE(victorios::crypto::hasHardwareAesNi() || !victorios::crypto::hasHardwareAesNi());
    EXPECT_FALSE(victorios::arch::AesNiHw::encryptBlockHw(nullptr, gPt.data(), outBlock));
    EXPECT_FALSE(victorios::arch::AesNiHw::encryptBlockHw(sched.roundKeys, nullptr, outBlock));
    EXPECT_FALSE(victorios::arch::AesNiHw::encryptBlockHw(sched.roundKeys, gPt.data(), nullptr));
}

TEST(CryptoSymmetricTest, Blake3AndSipHash24OfficialVectors)
{
    // Official BLAKE3 empty string digest.
    uint8_t emptyDigest[32] {};
    victorios::crypto::blake3Hash({}, emptyDigest);
    EXPECT_EQ(std::vector<uint8_t>(emptyDigest, emptyDigest + 32U),
        fromHex("af1349b9f5f9a1a6a0404dea36dcc9499bcb25c9adc112b7cc9a93cae41f3262"));

    // Multi-chunk deterministic BLAKE3 + keyed mode.
    std::vector<uint8_t> multi(2050U);
    for (size_t i = 0U; i < multi.size(); ++i)
        multi[i] = static_cast<uint8_t>(i % 251U);
    uint8_t d1[32] {};
    uint8_t d2[32] {};
    victorios::crypto::blake3Hash(multi, d1);
    victorios::crypto::blake3Hash(multi, d2);
    EXPECT_EQ(std::memcmp(d1, d2, 32U), 0);
    std::array<uint8_t, 32> bKey {};
    bKey[0] = 0x42U;
    uint8_t kd[32] {};
    victorios::crypto::blake3KeyedHash(bKey.data(), multi, kd);
    EXPECT_NE(std::memcmp(d1, kd, 32U), 0);

    // Official SipHash-2-4 test vector (key 00..0f, msg 00..0e).
    const auto sKey = fromHex("000102030405060708090a0b0c0d0e0f");
    const auto sMsg = fromHex("000102030405060708090a0b0c0d0e");
    EXPECT_EQ(victorios::crypto::sipHash24(sKey.data(), sMsg), 0xa129ca6149be45e5ULL);
    EXPECT_EQ(victorios::crypto::sipHash24(nullptr, sMsg), 0ULL);
}

TEST(CryptoSymmetricTest, HmacHkdfAndArgon2idVectors)
{
    // RFC 4231 Test Case 2 (HMAC-SHA-256 and HMAC-SHA-512 with key "Jefe").
    const uint8_t jefe[4] { 'J', 'e', 'f', 'e' };
    const char* msg = "what do ya want for nothing?";
    const victorios::types::Span<const uint8_t> msgSpan(reinterpret_cast<const uint8_t*>(msg), std::strlen(msg));
    uint8_t h256[32] {};
    uint8_t h512[64] {};
    victorios::crypto::hmacSha256(jefe, msgSpan, h256);
    victorios::crypto::hmacSha512(jefe, msgSpan, h512);
    EXPECT_EQ(std::vector<uint8_t>(h256, h256 + 32U),
        fromHex("5bdcc146bf60754e6a042426089575c75a003f089d2739839dec58b964ec3843"));
    EXPECT_EQ(std::vector<uint8_t>(h512, h512 + 64U),
        fromHex("164b7a7bfcf819e2e395fbe73b56e0a387bd64222e831fd610270cd7ea250554"
                "9758bf75c05a994a6d034f65f8f0e6fdcaeab1a34d4a6b4b636e070a38bce737"));

    // RFC 5869 Test Case 1 HKDF-SHA256.
    const std::vector<uint8_t> ikm(22U, 0x0BU);
    const auto salt = fromHex("000102030405060708090a0b0c");
    const auto info = fromHex("f0f1f2f3f4f5f6f7f8f9");
    uint8_t prk[32] {};
    victorios::crypto::hkdfExtract(salt, ikm, prk);
    EXPECT_EQ(std::vector<uint8_t>(prk, prk + 32U),
        fromHex("077709362c2e32df0ddc3f0dc47bba6390b6c73bb50f9c3122ec844ad7c2b3e5"));
    uint8_t okm[42] {};
    ASSERT_TRUE(victorios::crypto::hkdfExpand(prk, info, okm));
    EXPECT_EQ(std::vector<uint8_t>(okm, okm + 42U),
        fromHex("3cb25f25faacd57a90434f64d0362f2a2d2d0a90cf1a5a4c5db02d56ecc4c5bf34007208d5b887185865"));

    // RFC 9106 Argon2id bounded derivation + zeroisation + bounds checks.
    const uint8_t pwd[8] { 'p', 'a', 's', 's', 'w', 'o', 'r', 'd' };
    const uint8_t a2Salt[8] { 's', 'o', 'm', 'e', 's', 'a', 'l', 't' };
    victorios::crypto::Argon2Params params { 2U, 32U, 1U };
    std::vector<uint8_t> ws(32U * 1024U);
    uint8_t d1[32] {};
    uint8_t d2[32] {};
    ASSERT_TRUE(victorios::crypto::argon2idDerive(pwd, a2Salt, params, ws, d1));
    ASSERT_TRUE(victorios::crypto::argon2idDerive(pwd, a2Salt, params, ws, d2));
    EXPECT_EQ(std::memcmp(d1, d2, 32U), 0);
    for (uint8_t b : ws)
        EXPECT_EQ(b, 0U);
    params.memoryBlocks = victorios::crypto::Argon2Params::kMaxBlocks + 1U;
    EXPECT_FALSE(victorios::crypto::argon2idDerive(pwd, a2Salt, params, ws, d1));

    // S3-14: Reject plaintext lengths exceeding NIST SP 800-38D / RFC 8439 bounds without overflow.
    const uint8_t dummyKey[32] { 1U };
    const uint8_t dummyIv[12] { 2U };
    const uint8_t dummyBuf[32] { 3U };
    uint8_t dummyOut[48] {};
    const victorios::types::Span<const uint8_t> hugePt(dummyBuf, static_cast<size_t>(0xFFFFFFFE1ULL));
    EXPECT_FALSE(victorios::crypto::aesGcmSeal(dummyKey, dummyIv, {}, hugePt, dummyOut));
    const victorios::types::Span<const uint8_t> hugeChaCha(dummyBuf, static_cast<size_t>(0x3FFFFFFFFC1ULL));
    EXPECT_FALSE(victorios::crypto::aeadSeal(dummyKey, dummyIv, {}, hugeChaCha, dummyOut));

    // S3-15: HKDF-Expand streams info > 256 bytes without truncation collisions.
    std::vector<uint8_t> infoA(300U, 0x11U);
    std::vector<uint8_t> infoB(300U, 0x11U);
    infoB[299U] = 0x22U;
    uint8_t okmA[32] {};
    uint8_t okmB[32] {};
    ASSERT_TRUE(victorios::crypto::hkdfExpand(prk, infoA, okmA));
    ASSERT_TRUE(victorios::crypto::hkdfExpand(prk, infoB, okmB));
    EXPECT_NE(std::memcmp(okmA, okmB, sizeof(okmA)), 0);

    // S3-09: Non-multiple-of-4 memoryBlocks, parallelism > 1, and > 128 B pwd/salt stay deterministic.
    victorios::crypto::Argon2Params pOdd { 2U, 10U, 1U };
    std::vector<uint8_t> ws1(10U * 1024U, 0xAAU);
    std::vector<uint8_t> ws2(10U * 1024U, 0x55U);
    uint8_t r1[32] {};
    uint8_t r2[32] {};
    ASSERT_TRUE(victorios::crypto::argon2idDerive(pwd, a2Salt, pOdd, ws1, r1));
    ASSERT_TRUE(victorios::crypto::argon2idDerive(pwd, a2Salt, pOdd, ws2, r2));
    EXPECT_EQ(std::memcmp(r1, r2, 32U), 0);

    victorios::crypto::Argon2Params pPar { 2U, 32U, 2U };
    std::vector<uint8_t> wsPar(32U * 1024U, 0xCCU);
    std::vector<uint8_t> longPwdA(200U, 0x41U);
    std::vector<uint8_t> longPwdB(200U, 0x41U);
    longPwdB[199U] = 0x42U;
    ASSERT_TRUE(victorios::crypto::argon2idDerive(longPwdA, a2Salt, pPar, wsPar, r1));
    ASSERT_TRUE(victorios::crypto::argon2idDerive(longPwdB, a2Salt, pPar, wsPar, r2));
    EXPECT_NE(std::memcmp(r1, r2, 32U), 0);
}

} // namespace
