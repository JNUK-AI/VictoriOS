#include "victorios/sys/Entropy.hpp"

#include <gtest/gtest.h>

#include <array>
#include <cstdint>
#include <cstring>

namespace {

TEST(EntropyTest, MultiSourceReseedAndJitterAccumulation)
{
    victorios::sys::EntropyPool pool;
    EXPECT_EQ(pool.jitterEventCount(), 0ULL);
    EXPECT_EQ(pool.reseedCount(), 0ULL);
    EXPECT_FALSE(pool.reseedFromRdseed(0U));

    for (uint32_t i = 0U; i < 8U; ++i)
        pool.mixIrqJitter(0x123456789ABCDEF0ULL + i, 32U + i);
    EXPECT_EQ(pool.jitterEventCount(), 8ULL);
    EXPECT_EQ(pool.reseedCount(), 2ULL);

    const uint8_t bootSeed[16] { 1U, 2U, 3U, 4U, 5U, 6U, 7U, 8U, 9U, 10U, 11U, 12U, 13U, 14U, 15U, 16U };
    pool.reseedMultiPool(bootSeed, sizeof(bootSeed), 0xFEEDFACEULL, 48U);
    EXPECT_EQ(pool.jitterEventCount(), 9ULL);
    EXPECT_GE(pool.reseedCount(), 3ULL);

    std::array<uint8_t, 32> b1 {};
    std::array<uint8_t, 32> b2 {};
    ASSERT_TRUE(pool.fillBytes(b1.data(), b1.size()));
    ASSERT_TRUE(pool.fillBytes(b2.data(), b2.size()));
    EXPECT_NE(std::memcmp(b1.data(), b2.data(), b1.size()), 0);
}

TEST(EntropyTest, NullBootPoolAndBoundsRejected)
{
    victorios::sys::EntropyPool pool;
    pool.reseedMultiPool(nullptr, 0U, 0x42ULL, 1U);
    EXPECT_GE(pool.reseedCount(), 2ULL);
    std::array<uint8_t, 16> out {};
    EXPECT_FALSE(pool.fillBytes(out.data(), victorios::sys::kMaxGetEntropyBytes + 1U));
    EXPECT_FALSE(pool.fillBytes(nullptr, 4U));
    EXPECT_TRUE(pool.fillBytes(out.data(), 0U));
}

} // namespace
