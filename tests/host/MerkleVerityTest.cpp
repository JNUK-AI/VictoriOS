#include "victorios/elf/MerkleVerity.hpp"

#include <gtest/gtest.h>

#include <cstring>
#include <vector>

namespace {

TEST(MerkleVerityTest, SignatureDomainSeparatedMerkleAndExactBounds)
{
    uint8_t edSeed[32] { 0x13U, 0x24U, 0x35U, 0x46U };
    uint8_t edPub[32] {};
    uint8_t edSk[64] {};
    victorios::crypto::ed25519Keypair(edSeed, edPub, edSk);

    uint8_t pqSeed[32] { 0x71U, 0x82U, 0x93U, 0xA4U };
    victorios::crypto::MlDsa65PublicKey pqPub;
    victorios::crypto::MlDsa65SecretKey pqSec;
    victorios::crypto::mlDsa65KeyGen(pqSeed, pqPub, pqSec);

    std::vector<uint8_t> page0(victorios::elf::kVerityPageBytes, 0x11U);
    std::vector<uint8_t> page1(128U, 0x22U);
    uint8_t h0[32] {};
    uint8_t h1[32] {};
    victorios::elf::computeMerkleLeafDigest(0U, page0, h0);
    victorios::elf::computeMerkleLeafDigest(1U, page1, h1);

    victorios::elf::VerityHeader hdr {};
    hdr.magic         = victorios::elf::kVerityHeaderMagic;
    hdr.version       = victorios::elf::kVerityHeaderVersion;
    hdr.pageCount     = 2U;
    hdr.fileSizeBytes = victorios::elf::kVerityPageBytes + page1.size();
    victorios::elf::MerkleProof::hashInternalNode(h0, h1, hdr.rootDigest);

    uint8_t payload[56] {};
    hdr.serializeSignedPayload(payload);
    victorios::crypto::ed25519Sign(edSk, payload, hdr.ed25519Sig);
    uint8_t rnd[32] {};
    ASSERT_TRUE(victorios::crypto::mlDsa65Sign(pqSec, payload, rnd, hdr.mlDsaSig));
    EXPECT_TRUE(victorios::elf::verifyExecSignature(hdr, edPub, pqPub));
    EXPECT_FALSE(victorios::elf::verifyExecSignature(hdr, nullptr, pqPub));

    // Tampered fileSizeBytes breaks dual signature verification.
    victorios::elf::VerityHeader badSizeHdr = hdr;
    badSizeHdr.fileSizeBytes -= 1ULL;
    EXPECT_FALSE(victorios::elf::verifyExecSignature(badSizeHdr, edPub, pqPub));

    victorios::elf::MerkleProof proof0 {};
    proof0.pageIndex = 0U;
    proof0.depth     = 1U;
    std::memcpy(proof0.siblings[0], h1, 32U);
    EXPECT_TRUE(victorios::elf::verifyMerklePage(hdr, page0, proof0));

    victorios::elf::MerkleProof proof1 {};
    proof1.pageIndex = 1U;
    proof1.depth     = 1U;
    std::memcpy(proof1.siblings[0], h0, 32U);
    EXPECT_TRUE(victorios::elf::verifyMerklePage(hdr, page1, proof1));

    // Second-preimage attack: 64-byte interior node pair passed as depth-0 leaf must fail.
    uint8_t nodePair[64] {};
    std::memcpy(nodePair, h0, 32U);
    std::memcpy(nodePair + 32U, h1, 32U);
    victorios::elf::MerkleProof truncProof {};
    truncProof.pageIndex = 0U;
    truncProof.depth     = 0U;
    EXPECT_FALSE(victorios::elf::verifyMerklePage(hdr, nodePair, truncProof));

    // Wrong page length or swapped pageIndex must fail.
    EXPECT_FALSE(victorios::elf::verifyMerklePage(hdr, page1, proof0));
    page0[0] ^= 0x01U;
    EXPECT_FALSE(victorios::elf::verifyMerklePage(hdr, page0, proof0));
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
