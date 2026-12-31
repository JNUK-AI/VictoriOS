#include "victorios/libc/AllocatorHardening.hpp"

#include <gtest/gtest.h>

namespace {

TEST(AllocatorHardeningTest, QuarantineRingAndSipHashPointerMasking)
{
    victorios::libc::UserQuarantineRing ring {};
    ring.reset();
    uintptr_t evicted = 0U;
    EXPECT_FALSE(ring.push(0U, evicted));
    EXPECT_FALSE(ring.drain(evicted));

    for (size_t i = 1U; i <= victorios::libc::kUserQuarantineCapacity; ++i) {
        ASSERT_TRUE(ring.push(static_cast<uintptr_t>(i * 64U), evicted));
        EXPECT_EQ(evicted, 0U);
    }
    ASSERT_TRUE(ring.push(static_cast<uintptr_t>(9999U), evicted));
    EXPECT_EQ(evicted, static_cast<uintptr_t>(64U));

    uintptr_t popped = 0U;
    ASSERT_TRUE(ring.drain(popped));
    EXPECT_EQ(popped, static_cast<uintptr_t>(128U));

    const uint8_t key[16] { 0x11U, 0x22U, 0x33U, 0x44U, 0x55U, 0x66U, 0x77U, 0x88U };
    const uintptr_t ptr    = static_cast<uintptr_t>(0x12345000ULL);
    const uintptr_t slot   = static_cast<uintptr_t>(0x20000000ULL);
    const uintptr_t masked = victorios::libc::maskUserNextPtr(ptr, key, slot);
    EXPECT_NE(masked, ptr);
    EXPECT_EQ(victorios::libc::maskUserNextPtr(masked, key, slot), ptr);
    EXPECT_EQ(victorios::libc::maskUserNextPtr(ptr, nullptr, slot), ptr);

    EXPECT_TRUE(victorios::libc::verifyUserChunkGuard(0xABCDEFULL, 0xABCDEFULL));
    EXPECT_FALSE(victorios::libc::verifyUserChunkGuard(0ULL, 0ULL));
    EXPECT_FALSE(victorios::libc::verifyUserChunkGuard(1ULL, 2ULL));
    EXPECT_EQ(victorios::libc::allocRandomSlot(100ULL, 0U), 0U);
    EXPECT_LT(victorios::libc::allocRandomSlot(100ULL, 7U), 7U);
}

} // namespace
