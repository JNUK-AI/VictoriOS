#include "victorios/fs/BlkCryptoVolume.hpp"

#include <gtest/gtest.h>

namespace {

TEST(BlkCryptoVolumeTest, XtsRoundTripAndMerkleAuthentication)
{
    victorios::fs::VolumeKeySlot slot;
    EXPECT_FALSE(slot.active);

    uint8_t k1[32] {};
    uint8_t k2[32] {};
    uint8_t mk[32] {};
    for (size_t i = 0U; i < 32U; ++i) {
        k1[i] = static_cast<uint8_t>(0x10U + i);
        k2[i] = static_cast<uint8_t>(0x40U + i);
        mk[i] = static_cast<uint8_t>(0x80U + i);
    }

    EXPECT_FALSE(slot.load(nullptr, k2, mk));
    EXPECT_FALSE(slot.load(k1, nullptr, mk));
    EXPECT_FALSE(slot.load(k1, k2, nullptr));
    // Reject all-zero keys and K1 == K2.
    uint8_t zeros[32] {};
    EXPECT_FALSE(slot.load(zeros, k2, mk));
    EXPECT_FALSE(slot.load(k1, zeros, mk));
    EXPECT_FALSE(slot.load(k1, k2, zeros));
    EXPECT_FALSE(slot.load(k1, k1, mk));
    ASSERT_TRUE(slot.load(k1, k2, mk));
    EXPECT_TRUE(slot.active);
    EXPECT_TRUE(slot.advanceGeneration(3ULL));
    EXPECT_FALSE(slot.advanceGeneration(2ULL));

    uint8_t plain[victorios::fs::kBlkCryptoSectorBytes] {};
    for (size_t i = 0U; i < sizeof(plain); ++i) {
        plain[i] = static_cast<uint8_t>((i * 37U) & 0xFFU);
    }
    uint8_t cipher0[victorios::fs::kBlkCryptoSectorBytes] {};
    uint8_t cipher1[victorios::fs::kBlkCryptoSectorBytes] {};
    uint8_t decrypted[victorios::fs::kBlkCryptoSectorBytes] {};

    ASSERT_TRUE(victorios::fs::xtsEncryptSector(slot, 42ULL, plain, cipher0));
    ASSERT_TRUE(victorios::fs::xtsEncryptSector(slot, 43ULL, plain, cipher1));
    EXPECT_FALSE(victorios::crypto::ctEqual(cipher0, plain, sizeof(plain)));
    EXPECT_FALSE(victorios::crypto::ctEqual(cipher0, cipher1, sizeof(plain)));

    ASSERT_TRUE(victorios::fs::xtsDecryptSector(slot, 42ULL, cipher0, decrypted));
    EXPECT_TRUE(victorios::crypto::ctEqual(plain, decrypted, sizeof(plain)));

    uint8_t tag[victorios::fs::kBlkMerkleTagBytes] {};
    ASSERT_TRUE(victorios::fs::computeSectorMerkleTag(slot, 42ULL, cipher0, tag));
    EXPECT_TRUE(victorios::fs::verifySectorMerkleTag(slot, 42ULL, cipher0, tag));
    EXPECT_FALSE(victorios::fs::verifySectorMerkleTag(slot, 43ULL, cipher0, tag));

    cipher0[17] ^= 0x01U;
    EXPECT_FALSE(victorios::fs::verifySectorMerkleTag(slot, 42ULL, cipher0, tag));

    // Verify-then-decrypt API zeroes plainOut on tampered tag or generation rollback.
    uint8_t authCt[victorios::fs::kBlkCryptoSectorBytes] {};
    uint8_t authTag[victorios::fs::kBlkMerkleTagBytes] {};
    ASSERT_TRUE(victorios::fs::xtsEncryptAndTagSector(slot, 7ULL, plain, authCt, authTag));
    ASSERT_TRUE(victorios::fs::xtsVerifyAndDecryptSector(slot, 7ULL, authCt, authTag, decrypted));
    EXPECT_TRUE(victorios::crypto::ctEqual(plain, decrypted, sizeof(plain)));
    authTag[0] ^= 0xFFU;
    EXPECT_FALSE(victorios::fs::xtsVerifyAndDecryptSector(slot, 7ULL, authCt, authTag, decrypted));
    EXPECT_EQ(decrypted[0], 0U);
    authTag[0] ^= 0xFFU;
    ASSERT_TRUE(slot.advanceGeneration(4ULL));
    EXPECT_FALSE(victorios::fs::xtsVerifyAndDecryptSector(slot, 7ULL, authCt, authTag, decrypted));

    // Null arguments and post-zeroise rejection.
    EXPECT_FALSE(victorios::fs::xtsEncryptSector(slot, 0ULL, nullptr, cipher0));
    EXPECT_FALSE(victorios::fs::xtsDecryptSector(slot, 0ULL, nullptr, decrypted));
    EXPECT_FALSE(victorios::fs::computeSectorMerkleTag(slot, 0ULL, nullptr, tag));
    EXPECT_FALSE(victorios::fs::verifySectorMerkleTag(slot, 0ULL, nullptr, tag));

    victorios::fs::zeroiseVolumeKey(slot);
    EXPECT_FALSE(slot.active);
    EXPECT_EQ(slot.dataKey[0], 0U);
    EXPECT_EQ(slot.tweakKey[0], 0U);
    EXPECT_EQ(slot.merkleKey[0], 0U);
    EXPECT_FALSE(victorios::fs::xtsEncryptSector(slot, 0ULL, plain, cipher0));
    EXPECT_FALSE(victorios::fs::xtsDecryptSector(slot, 0ULL, cipher0, decrypted));
    EXPECT_FALSE(victorios::fs::verifySectorMerkleTag(slot, 0ULL, cipher0, tag));
}

TEST(BlkCryptoVolumeTest, GfMulXReductionMatchesIeee1619)
{
    uint8_t tweak[16] {};
    tweak[15] = 0x80U;
    victorios::fs::XtsOps::gfMulX(tweak);
    EXPECT_EQ(tweak[0], 0x87U);
    EXPECT_EQ(tweak[15], 0x00U);
}

} // namespace
