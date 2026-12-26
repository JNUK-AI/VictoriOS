#include "victorios/mm/MemoryPrimitives.hpp"

#include <gtest/gtest.h>
#include <stdint.h>

using victorios::mm::memCmpBytes;
using victorios::mm::memCopyBytes;
using victorios::mm::memMoveBytes;
using victorios::mm::memSetBytes;

TEST(MemoryPrimitivesTest, CopiesMovesFillsAndComparesSafely)
{
    uint8_t src[16] { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15 };
    uint8_t dst[16] {};

    EXPECT_EQ(memCopyBytes(dst, src, 16U), dst);
    EXPECT_EQ(memCmpBytes(dst, src, 16U), 0);

    // Overlapping forward shift (dst > src).
    EXPECT_EQ(memMoveBytes(dst + 3, dst, 10U), dst + 3);
    for (uint8_t i = 0U; i < 10U; ++i)
        EXPECT_EQ(dst[3U + i], i);

    // Overlapping backward shift (dst < src).
    EXPECT_EQ(memMoveBytes(dst, dst + 3, 10U), dst);
    for (uint8_t i = 0U; i < 10U; ++i)
        EXPECT_EQ(dst[i], i);

    // Fill and unsigned lexicographical comparison (0x80 > 0x7F).
    EXPECT_EQ(memSetBytes(dst, 0x80, 4U), dst);
    uint8_t ref[4] { 0x80U, 0x80U, 0x80U, 0x7FU };
    EXPECT_GT(memCmpBytes(dst, ref, 4U), 0);
    EXPECT_LT(memCmpBytes(ref, dst, 4U), 0);
    EXPECT_EQ(memCmpBytes(dst, ref, 3U), 0);

    // Null and zero-length edge cases.
    EXPECT_EQ(memCopyBytes(nullptr, src, 4U), nullptr);
    EXPECT_EQ(memMoveBytes(dst, dst, 4U), dst);
    EXPECT_EQ(memSetBytes(nullptr, 0, 4U), nullptr);
    EXPECT_EQ(memCmpBytes(nullptr, ref, 4U), 0);
}
