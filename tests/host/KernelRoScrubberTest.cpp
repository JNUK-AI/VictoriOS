#include "victorios/mm/KernelRoScrubber.hpp"

#include <gtest/gtest.h>

using victorios::mm::KernelRoScrubber;
using victorios::mm::NullCacheFlushPolicy;

namespace {

struct CountingRoFlushPolicy {
    static inline size_t calls = 0U;
    static void flushPage4K(const void* ptr) noexcept
    {
        (void)ptr;
        ++calls;
    }
};

} // namespace

TEST(KernelRoScrubberTest, RegistersDeduplicatesAndBoundsPages)
{
    KernelRoScrubber<2U, CountingRoFlushPolicy, 8U> scrubber {};
    EXPECT_EQ(scrubber.pageCount(), 0U);
    EXPECT_EQ(scrubber.nextCursor(), 2U);
    EXPECT_EQ(scrubber.virtAt(0U), 0ULL);
    EXPECT_EQ(scrubber.expectedCrcAt(0U), 0U);

    alignas(64) uint64_t pageA[8] { 1ULL, 2ULL, 3ULL, 4ULL, 5ULL, 6ULL, 7ULL, 8ULL };
    alignas(64) uint64_t pageB[8] { 11ULL, 22ULL, 33ULL, 44ULL, 55ULL, 66ULL, 77ULL, 88ULL };
    alignas(64) uint64_t pageC[8] { 9ULL, 9ULL, 9ULL, 9ULL, 9ULL, 9ULL, 9ULL, 9ULL };

    EXPECT_FALSE(scrubber.registerPage(0ULL, pageA));
    EXPECT_FALSE(scrubber.registerPage(0xFFFFFFFF80000123ULL, pageA));
    EXPECT_FALSE(scrubber.registerPage(0xFFFFFFFF80000000ULL, nullptr));

    EXPECT_TRUE(scrubber.registerPage(0xFFFFFFFF80000000ULL, pageA));
    EXPECT_TRUE(scrubber.registerPage(0xFFFFFFFF80000000ULL, pageA));
    EXPECT_EQ(scrubber.pageCount(), 1U);
    EXPECT_TRUE(scrubber.registerPage(0xFFFFFFFF80001000ULL, pageB));
    EXPECT_EQ(scrubber.pageCount(), 2U);
    EXPECT_FALSE(scrubber.registerPage(0xFFFFFFFF80002000ULL, pageC));

    EXPECT_EQ(scrubber.virtAt(0U), 0xFFFFFFFF80000000ULL);
    EXPECT_EQ(scrubber.virtAt(1U), 0xFFFFFFFF80001000ULL);
    EXPECT_NE(scrubber.expectedCrcAt(0U), 0U);
    EXPECT_EQ(scrubber.expectedCrcAt(0U) == scrubber.expectedCrcAt(1U), false);

    EXPECT_EQ(scrubber.nextCursor(), 0U);
    EXPECT_EQ(scrubber.nextCursor(), 1U);
    EXPECT_EQ(scrubber.nextCursor(), 0U);

    scrubber.clear();
    EXPECT_EQ(scrubber.pageCount(), 0U);
    EXPECT_EQ(scrubber.checkedPages(), 0ULL);
    EXPECT_EQ(scrubber.mismatchCount(), 0ULL);
}

TEST(KernelRoScrubberTest, DetectsSingleBitCorruptionAndFlushesCache)
{
    KernelRoScrubber<4U, CountingRoFlushPolicy, 8U> scrubber {};
    CountingRoFlushPolicy::calls = 0U;
    alignas(64) uint64_t page[8] { 0x1122334455667788ULL, 0x99AABBCCDDEEFF00ULL, 3ULL, 4ULL, 5ULL, 6ULL, 7ULL, 8ULL };

    EXPECT_FALSE(scrubber.verifySlot(0U, page, false));
    ASSERT_TRUE(scrubber.registerPage(0xFFFFFFFF80010000ULL, page));
    EXPECT_FALSE(scrubber.verifySlot(1U, page, false));
    EXPECT_FALSE(scrubber.verifySlot(0U, nullptr, false));

    EXPECT_TRUE(scrubber.verifySlot(0U, page, false));
    EXPECT_EQ(CountingRoFlushPolicy::calls, 0U);
    EXPECT_TRUE(scrubber.verifySlot(0U, page, true));
    EXPECT_EQ(CountingRoFlushPolicy::calls, 1U);
    EXPECT_EQ(scrubber.checkedPages(), 2ULL);
    EXPECT_EQ(scrubber.mismatchCount(), 0ULL);

    page[1] ^= (1ULL << 19U);
    EXPECT_FALSE(scrubber.verifySlot(0U, page, true));
    EXPECT_EQ(CountingRoFlushPolicy::calls, 2U);
    EXPECT_EQ(scrubber.checkedPages(), 3ULL);
    EXPECT_EQ(scrubber.mismatchCount(), 1ULL);

    KernelRoScrubber<2U, NullCacheFlushPolicy, 4U> nullScrubber {};
    EXPECT_TRUE(nullScrubber.registerPage(0xFFFFFFFF80020000ULL, page));
    EXPECT_TRUE(nullScrubber.verifySlot(0U, page, true));
}
