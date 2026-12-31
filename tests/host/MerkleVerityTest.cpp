#include "victorios/elf/MerkleVerity.hpp"

#include <gtest/gtest.h>

namespace {

TEST(MerkleVerityTest, SignatureAndTwoLevelMerkleProof)
{
    uint8_t edSeed[32] { 0x13U, 0x24U, 0x35U, 0x46U };
    uint8_t edPub[32] {};
    uint8_t edSk[64] {};
    victorios::crypto::ed25519Keypair(edSeed, edPub, edSk);

    uint8_t pqSeed[32] { 0x71U, 0x82U, 0x93U, 0xA4U };
    victorios::crypto::MlDsa65PublicKey pqPub;
    victorios::crypto::MlDsa65SecretKey pqSec;
    victorios::crypto::mlDsa65KeyGen(pqSeed, pqPub, pqSec);

    const uint8_t page0[8] { 1U, 2U, 3U, 4U, 5U, 6U, 7U, 8U };
    const uint8_t page1[8] { 9U, 10U, 11U, 12U, 13U, 14U, 15U, 16U };
    uint8_t h0[32] {};
    uint8_t h1[32] {};
    victorios::elf::computeMerkleLeafDigest(page0, h0);
    victorios::elf::computeMerkleLeafDigest(page1, h1);

    uint8_t pair[64] {};
    for (size_t i = 0U; i < 32U; ++i) {
        pair[i]       = h0[i];
        pair[32U + i] = h1[i];
    }

    victorios::elf::VerityHeader hdr {};
    hdr.magic     = victorios::elf::kVerityHeaderMagic;
    hdr.version   = victorios::elf::kVerityHeaderVersion;
    hdr.pageCount = 2U;
    victorios::crypto::blake3Hash(pair, hdr.rootDigest);

    uint8_t payload[48] {};
    for (size_t b = 0U; b < 8U; ++b) {
        payload[b] = static_cast<uint8_t>((hdr.magic >> (b * 8U)) & 0xFFU);
    }
    for (size_t b = 0U; b < 4U; ++b) {
        payload[8U + b]  = static_cast<uint8_t>((hdr.version >> (b * 8U)) & 0xFFU);
        payload[12U + b] = static_cast<uint8_t>((hdr.pageCount >> (b * 8U)) & 0xFFU);
    }
    for (size_t i = 0U; i < 32U; ++i) {
        payload[16U + i] = hdr.rootDigest[i];
    }
    victorios::crypto::ed25519Sign(edSk, payload, hdr.ed25519Sig);
    uint8_t rnd[32] {};
    ASSERT_TRUE(victorios::crypto::mlDsa65Sign(pqSec, payload, rnd, hdr.mlDsaSig));
    EXPECT_TRUE(victorios::elf::verifyExecSignature(hdr, edPub, pqPub));
    EXPECT_FALSE(victorios::elf::verifyExecSignature(hdr, nullptr, pqPub));

    victorios::elf::MerkleProof proof0 {};
    proof0.pageIndex = 0U;
    proof0.depth     = 1U;
    for (size_t i = 0U; i < 32U; ++i) {
        proof0.siblings[0][i] = h1[i];
    }
    EXPECT_TRUE(victorios::elf::verifyMerklePage(hdr, page0, proof0));

    victorios::elf::MerkleProof proof1 {};
    proof1.pageIndex = 1U;
    proof1.depth     = 1U;
    for (size_t i = 0U; i < 32U; ++i) {
        proof1.siblings[0][i] = h0[i];
    }
    EXPECT_TRUE(victorios::elf::verifyMerklePage(hdr, page1, proof1));

    // Reject tampered byte and out-of-bounds proof.
    uint8_t badPage[8] { 9U, 10U, 11U, 12U, 13U, 14U, 15U, 99U };
    EXPECT_FALSE(victorios::elf::verifyMerklePage(hdr, badPage, proof1));
    proof1.depth = static_cast<uint32_t>(victorios::elf::kMaxMerkleDepth + 1U);
    EXPECT_FALSE(victorios::elf::verifyMerklePage(hdr, page1, proof1));
    proof1.clear();
    EXPECT_FALSE(proof1.isValidFor(0U));
}

TEST(MerkleVerityTest, NoExecMountPolicyMatrix)
{
    EXPECT_TRUE(victorios::elf::checkNoExecMountPolicy(false, true, false, true));
    EXPECT_FALSE(victorios::elf::checkNoExecMountPolicy(false, false, true, false));
    EXPECT_TRUE(victorios::elf::checkNoExecMountPolicy(true, false, false, false));
    EXPECT_FALSE(victorios::elf::checkNoExecMountPolicy(true, true, false, false));
    EXPECT_FALSE(victorios::elf::checkNoExecMountPolicy(true, false, true, false));
    EXPECT_FALSE(victorios::elf::checkNoExecMountPolicy(true, false, false, true));
}

} // namespace
