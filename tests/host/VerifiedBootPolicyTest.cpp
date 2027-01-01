#include "victorios/boot/VerifiedBootPolicy.hpp"

#include <gtest/gtest.h>

namespace {

TEST(VerifiedBootPolicyTest, DualSignatureAcceptsValidAndRejectsTampered)
{
    uint8_t edSeed[32] { 0x11U, 0x22U, 0x33U, 0x44U };
    uint8_t edPub[32] {};
    uint8_t edSk[64] {};
    victorios::crypto::ed25519Keypair(edSeed, edPub, edSk);

    uint8_t pqSeed[32] { 0x55U, 0x66U, 0x77U, 0x88U };
    victorios::crypto::MlDsa65PublicKey pqPub;
    victorios::crypto::MlDsa65SecretKey pqSec;
    victorios::crypto::mlDsa65KeyGen(pqSeed, pqPub, pqSec);

    victorios::boot::BootManifest manifest {};
    manifest.magic            = victorios::boot::kBootManifestMagic;
    manifest.version          = victorios::boot::kBootManifestVersion;
    manifest.flags            = 1U;
    manifest.securityVersion  = 3U;
    manifest.kernelDigest[0]  = 0xAAU;
    manifest.ramdiskDigest[0] = 0xBBU;

    uint8_t header[84] {};
    victorios::boot::serializeBootManifestHeader(manifest, header);

    victorios::crypto::ed25519Sign(edSk, header, manifest.ed25519Sig);
    uint8_t rnd[32] {};
    ASSERT_TRUE(victorios::crypto::mlDsa65Sign(pqSec, header, rnd, manifest.mlDsaSig));
    EXPECT_TRUE(victorios::boot::verifyDualBootSignature(manifest, edPub, pqPub, 3U));
    EXPECT_FALSE(victorios::boot::verifyDualBootSignature(manifest, edPub, pqPub, 4U));

    // Reject null key and tampered kernel digest.
    EXPECT_FALSE(victorios::boot::verifyDualBootSignature(manifest, nullptr, pqPub));
    manifest.kernelDigest[0] ^= 0x01U;
    EXPECT_FALSE(victorios::boot::verifyDualBootSignature(manifest, edPub, pqPub));
    manifest.kernelDigest[0] ^= 0x01U;

    // Reject tampered classical or post-quantum signature.
    manifest.ed25519Sig[0] ^= 0x01U;
    EXPECT_FALSE(victorios::boot::verifyDualBootSignature(manifest, edPub, pqPub));
    manifest.ed25519Sig[0] ^= 0x01U;
    manifest.mlDsaSig.bytes[0] ^= 0x01U;
    EXPECT_FALSE(victorios::boot::verifyDualBootSignature(manifest, edPub, pqPub));

    // Reject bad magic or empty kernel/ramdisk digest.
    manifest.magic = 0ULL;
    EXPECT_FALSE(manifest.isHeaderValid());
    manifest.magic           = victorios::boot::kBootManifestMagic;
    manifest.kernelDigest[0] = 0U;
    EXPECT_FALSE(manifest.isHeaderValid());
    manifest.kernelDigest[0]  = 0xAAU;
    manifest.ramdiskDigest[0] = 0U;
    EXPECT_FALSE(manifest.isHeaderValid());
}

TEST(VerifiedBootPolicyTest, PcrExtensionAndFallbackPolicy)
{
    victorios::boot::PcrBankState bank {};
    bank.reset();
    const uint8_t m1[32] { 0x01U, 0x02U, 0x03U };
    EXPECT_FALSE(victorios::boot::extendPcrDigest(bank, victorios::boot::kPcrBankCount, m1));
    EXPECT_FALSE(victorios::boot::extendPcrDigest(bank, 0U, nullptr));
    EXPECT_TRUE(victorios::boot::extendPcrDigest(bank, 8U, m1));
    EXPECT_EQ(bank.extendCounts[8], 1U);

    uint8_t first[32] {};
    for (size_t i = 0U; i < 32U; ++i) {
        first[i] = bank.values[8][i];
    }
    EXPECT_TRUE(victorios::boot::extendPcrDigest(bank, 8U, m1));
    EXPECT_EQ(bank.extendCounts[8], 2U);
    EXPECT_FALSE(victorios::crypto::ctEqual(first, bank.values[8], 32U));

    EXPECT_EQ(victorios::boot::evaluateBootFallbackPolicy(true, true, true),
        victorios::boot::BootTpmDecision::UseHardwareTpm2);
    EXPECT_EQ(victorios::boot::evaluateBootFallbackPolicy(false, true, true),
        victorios::boot::BootTpmDecision::FailClosedHalt);
    EXPECT_EQ(victorios::boot::evaluateBootFallbackPolicy(true, true, false),
        victorios::boot::BootTpmDecision::FailClosedHalt);
    EXPECT_EQ(victorios::boot::evaluateBootFallbackPolicy(false, false, false),
        victorios::boot::BootTpmDecision::FailClosedHalt);
    EXPECT_EQ(victorios::boot::evaluateBootFallbackPolicy(true, false, false),
        victorios::boot::BootTpmDecision::FailClosedHalt);
    EXPECT_EQ(victorios::boot::evaluateBootFallbackPolicy(false, false, false, false),
        victorios::boot::BootTpmDecision::SoftwareArgon2Fallback);
    EXPECT_EQ(victorios::boot::evaluateBootFallbackPolicy(true, false, false, false),
        victorios::boot::BootTpmDecision::UseHardwareTpm2);
}

} // namespace
