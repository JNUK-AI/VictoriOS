#include "victorios/boot/KaslrLayout.hpp"

#include <gtest/gtest.h>

namespace {

TEST(KaslrLayoutTest, DerivesDistinctAlignedNonOverlappingOffsets)
{
    const uint8_t entropyA[32] { 0x01U, 0x23U, 0x45U, 0x67U, 0x89U, 0xABU, 0xCDU, 0xEFU };
    const uint8_t entropyB[32] { 0xFEU, 0xDCU, 0xBAU, 0x98U, 0x76U, 0x54U, 0x32U, 0x10U };
    const uint64_t sizes[victorios::boot::kKaslrSectionCount] { 12000ULL, 5000ULL, 4096ULL, 16384ULL };

    victorios::boot::KaslrSectionMap mapA {};
    victorios::boot::KaslrSectionMap mapB {};
    ASSERT_TRUE(victorios::boot::deriveKaslrOffsets(entropyA, sizes, mapA));
    ASSERT_TRUE(victorios::boot::deriveKaslrOffsets(entropyB, sizes, mapB));
    EXPECT_TRUE(victorios::boot::verifyNoSectionOverlap(mapA));
    EXPECT_TRUE(victorios::boot::verifyNoSectionOverlap(mapB));
    EXPECT_NE(mapA.offsets[0], mapB.offsets[0]);

    for (size_t i = 0U; i < victorios::boot::kKaslrSectionCount; ++i) {
        EXPECT_EQ(mapA.offsets[i] % victorios::boot::kKaslrPageAlign, 0ULL);
        EXPECT_EQ(mapA.sizes[i] % victorios::boot::kKaslrPageAlign, 0ULL);
    }

    EXPECT_FALSE(victorios::boot::deriveKaslrOffsets(nullptr, sizes, mapA));
    const uint64_t badSizes[victorios::boot::kKaslrSectionCount] { 0ULL, 4096ULL, 4096ULL, 4096ULL };
    EXPECT_FALSE(victorios::boot::deriveKaslrOffsets(entropyA, badSizes, mapA));

    mapB.offsets[1] = mapB.offsets[0];
    EXPECT_FALSE(victorios::boot::verifyNoSectionOverlap(mapB));
}

} // namespace
