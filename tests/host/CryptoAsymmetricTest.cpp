#include "victorios/crypto/Curve25519.hpp"
#include "victorios/crypto/P256RsaVerify.hpp"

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

TEST(CryptoAsymmetricTest, Rfc7748X25519OfficialVectorsAndLowOrderReject)
{
    const auto aliceSk = fromHex("77076d0a7318a57d3c16c17251b26645df4c2f87ebc0992ab177fba51db92c2a");
    const auto alicePk = fromHex("8520f0098930a754748b7ddcb43ef75a0dbf3a0d26381af4eba4a98eaa9b4e6a");
    const auto bobSk   = fromHex("5dab087e624a8a4b79e17f8b83800ee66f3bb1292618b6fd1c2f8b27ff88e0eb");
    const auto bobPk   = fromHex("de9edb7d7b7dc1b4d35b61c2ece435373f8343c85b78674dadfc7e146f882b4f");
    const auto shared  = fromHex("4a5d9d5ba4ce2de1728e3bf480350f25e07e21c947d19e3376f09b3c1e161742");
    const std::vector<uint8_t> base9 { 9U, 0U, 0U, 0U, 0U, 0U, 0U, 0U, 0U, 0U, 0U, 0U, 0U, 0U, 0U, 0U, 0U, 0U, 0U, 0U,
        0U, 0U, 0U, 0U, 0U, 0U, 0U, 0U, 0U, 0U, 0U, 0U };

    uint8_t out[32] {};
    ASSERT_TRUE(victorios::crypto::x25519Shared(aliceSk.data(), base9.data(), out));
    EXPECT_EQ(std::vector<uint8_t>(out, out + 32U), alicePk);
    ASSERT_TRUE(victorios::crypto::x25519Shared(bobSk.data(), base9.data(), out));
    EXPECT_EQ(std::vector<uint8_t>(out, out + 32U), bobPk);
    ASSERT_TRUE(victorios::crypto::x25519Shared(aliceSk.data(), bobPk.data(), out));
    EXPECT_EQ(std::vector<uint8_t>(out, out + 32U), shared);
    ASSERT_TRUE(victorios::crypto::x25519Shared(bobSk.data(), alicePk.data(), out));
    EXPECT_EQ(std::vector<uint8_t>(out, out + 32U), shared);

    // Low-order all-zero point rejected.
    std::array<uint8_t, 32> zeroPt {};
    EXPECT_FALSE(victorios::crypto::x25519Shared(aliceSk.data(), zeroPt.data(), out));
    EXPECT_FALSE(victorios::crypto::x25519Shared(nullptr, base9.data(), out));
}

TEST(CryptoAsymmetricTest, Rfc8032Ed25519VectorsAndNonCanonicalReject)
{
    // RFC 8032 Section 7.1 TEST 1 (empty message).
    const auto seed1 = fromHex("9d61b19deffd5a60ba844af492ec2cc44449c5697b326919703bac031cae7f60");
    const auto pub1  = fromHex("d75a980182b10ab7d54bfed3c964073a0ee172f3daa62325af021a68f707511a");
    const auto sig1  = fromHex("e5564300c360ac729086e2cc806e828a84877f1eb8e5d974d873e06522490155"
                               "5fb8821590a33bacc61e39701cf9b46bd25bf5f0595bbe24655141438e7a100b");

    uint8_t outPub[32] {};
    uint8_t outSk[64] {};
    uint8_t outSig[64] {};
    victorios::crypto::ed25519Keypair(seed1.data(), outPub, outSk);
    EXPECT_EQ(std::vector<uint8_t>(outPub, outPub + 32U), pub1);
    victorios::crypto::ed25519Sign(outSk, {}, outSig);
    EXPECT_EQ(std::vector<uint8_t>(outSig, outSig + 64U), sig1);
    EXPECT_TRUE(victorios::crypto::ed25519Verify(pub1.data(), {}, sig1.data()));

    // Non-canonical S >= L rejected.
    std::vector<uint8_t> badSig = sig1;
    badSig[63]                  = 0xFFU;
    EXPECT_FALSE(victorios::crypto::ed25519Verify(pub1.data(), {}, badSig.data()));

    // RFC 8032 Section 7.1 TEST 2 (single byte 0x72).
    const auto seed2 = fromHex("4ccd089b28ff96da9db6c346ec114e0f5b8a319f35aba624da8cf6ed4fb8a6fb");
    const auto pub2  = fromHex("3d4017c3e843895a92b70aa74d1b7ebc9c982ccf2ec4968cc0cd55f12af4660c");
    const uint8_t msg2[1] { 0x72U };
    const auto sig2 = fromHex("92a009a9f0d4cab8720e820b5f642540a2b27b5416503f8fb3762223ebdb69da"
                              "085ac1e43e15996e458f3613d0f11d8c387b2eaeb4302aeeb00d291612bb0c00");
    victorios::crypto::ed25519Keypair(seed2.data(), outPub, outSk);
    EXPECT_EQ(std::vector<uint8_t>(outPub, outPub + 32U), pub2);
    victorios::crypto::ed25519Sign(outSk, msg2, outSig);
    EXPECT_EQ(std::vector<uint8_t>(outSig, outSig + 64U), sig2);
    EXPECT_TRUE(victorios::crypto::ed25519Verify(pub2.data(), msg2, sig2.data()));
    EXPECT_FALSE(victorios::crypto::ed25519Verify(pub2.data(), {}, sig2.data()));
}

TEST(CryptoAsymmetricTest, OpenSslP256EcdsaAndRsa2048PssVectors)
{
    const char* msgText = "VictoriOS Phase 003 crypto test";
    const victorios::types::Span<const uint8_t> msg(reinterpret_cast<const uint8_t*>(msgText), std::strlen(msgText));

    // P-256 ECDSA verify (OpenSSL prime256v1 vector).
    const auto ecPub = fromHex("047bde49013e38a13e310c7562232b513e13fdcd56db536c2a125647706005415a"
                               "b768412c748f891d18a14ba4501f414b13eed2c1b5d72a9ecefc3f778f2e6f5a");
    const auto ecSig = fromHex("64c6d5f85a43e57fa072008742a1f1315a9b6a1cc3069acc7d4828f0881bc9d5"
                               "1e04040cf03fbe3e95ea791c4c54fc01ae6320d24eb02c970e86158f6392b080");
    victorios::crypto::P256PublicKey p256;
    ASSERT_TRUE(victorios::crypto::parseCanonicalP256Key(ecPub, p256));
    EXPECT_TRUE(victorios::crypto::ecdsaP256Verify(p256, msg, ecSig));

    auto badEcSig = ecSig;
    badEcSig[0] ^= 0x01U;
    EXPECT_FALSE(victorios::crypto::ecdsaP256Verify(p256, msg, badEcSig));
    auto badEcPub = ecPub;
    badEcPub[64] ^= 0x01U;
    EXPECT_FALSE(victorios::crypto::parseCanonicalP256Key(badEcPub, p256));

    // RSA-2048-PSS-SHA256 verify (OpenSSL vector).
    const auto rsaMod = fromHex("d8a7e08db25af008f443d2a2e7e44dc5fe4ad4fac7ab39b501517528383a86c4"
                                "bf4f0417e2e32b19e34b398a81ca933a6d8815484bdfc06741c2115663c7b970"
                                "75d928d7b6f4a8e6466efebadc4df09af8f23f006839e0905da41ac8308ac76a"
                                "3f60444b65b12232075977d2b6b9c91c8dacbb04ec7bc6c6382918559b6ee02b"
                                "31245284ae6ebeb3a7e3924665769cde49829083f33fe7d4f8a9e6b31332b467"
                                "052e0e71406c7ca0726a51affbcae15e8a2777c9084f8690acb59c676547b81c"
                                "8bb3b3fdac2a393f888cc71e26086f0b7b46251a17999b6c3082b7b478b972eb"
                                "62de2e9fd2599a913fd022a9de62997e44be525be13cd7b784059626ba060043");
    const auto rsaSig = fromHex("85c2c2bb57a8d95aea36ece392dc3b71274e801c922c5bc848d5f0d646dc0143"
                                "48d5e465247e43cd9ef15f91b75b8ee2b7389e2d493dfc2848417bb29fa090cc"
                                "df5cd0fb6ee0050c1b9edfc39ab3ecc397567b73997e988b6d42cd7395058949"
                                "88768b80d55010925b8e04547e58a246bca9086b8dd4987cb0b7a62cb4203f6d"
                                "c25d05eda3120a7a7f31e46cb4da68c89338a5fbfd80c28c4452cae9349ee263"
                                "993fe39f55f87f4bee949f2854b8c3de1e6a50e7ec9415ceb4ac566927f80b02"
                                "af35dc3c4793ffd111de222fa3269a86818f41285f279c8a0952b100853af1a2"
                                "72d7d1f57e1d9273f74f982526b380d427622e055ef866a77fc639abb1782b0e");
    victorios::crypto::RsaPublicKey rsa;
    ASSERT_TRUE(victorios::crypto::parseCanonicalRsaKey(rsaMod, 65537U, rsa));
    EXPECT_TRUE(victorios::crypto::rsaPssSha256Verify(rsa, msg, rsaSig));
    auto badRsaSig = rsaSig;
    badRsaSig[10] ^= 0x80U;
    EXPECT_FALSE(victorios::crypto::rsaPssSha256Verify(rsa, msg, badRsaSig));
    EXPECT_FALSE(victorios::crypto::parseCanonicalRsaKey(rsaMod, 65536U, rsa));

    // S3-10: Verify e mod kN reduction maps kN + 5 cleanly to 5.
    uint32_t eOver[8] {};
    uint32_t zeroN[8] {};
    uint32_t five[8] { 5U };
    victorios::crypto::P256PublicKey::addMod(
        victorios::crypto::P256PublicKey::kN, zeroN, victorios::crypto::P256PublicKey::kN, eOver);
    for (uint32_t limb : eOver) {
        EXPECT_EQ(limb, 0U);
    }
    uint32_t kNPlusFive[8] {};
    uint64_t carry = 5ULL;
    for (size_t i = 0U; i < 8U; ++i) {
        const uint64_t sum = static_cast<uint64_t>(victorios::crypto::P256PublicKey::kN[i]) + carry;
        kNPlusFive[i]      = static_cast<uint32_t>(sum & 0xFFFFFFFFULL);
        carry              = sum >> 32U;
    }
    victorios::crypto::P256PublicKey::addMod(kNPlusFive, zeroN, victorios::crypto::P256PublicKey::kN, eOver);
    for (size_t i = 0U; i < 8U; ++i) {
        EXPECT_EQ(eOver[i], five[i]);
    }

    // S3-18: Verify PSS rejects non-32-byte salt length even when trailer and delimiter match.
    uint8_t emBadSalt[256] {};
    emBadSalt[255] = 0xBCU;
    uint8_t hPart[32] { 0x11U };
    for (size_t i = 0U; i < 32U; ++i) {
        emBadSalt[223U + i] = hPart[i];
    }
    uint8_t mask[223] {};
    victorios::crypto::RsaPublicKey::mgf1Sha256(
        victorios::types::Span<const uint8_t>(hPart, 32U), victorios::types::Span<uint8_t>(mask, 223U));
    // Place 0x01 delimiter at index 222 (salt length 0 != 32).
    emBadSalt[222] = 0x01U;
    for (size_t i = 0U; i < 223U; ++i) {
        emBadSalt[i] = static_cast<uint8_t>(static_cast<unsigned int>(emBadSalt[i]) ^ mask[i]);
    }
    emBadSalt[0] &= 0x7FU;
    EXPECT_FALSE(victorios::crypto::RsaPublicKey::verifyPssEncoded(emBadSalt, sizeof(emBadSalt), msg));
}

} // namespace
