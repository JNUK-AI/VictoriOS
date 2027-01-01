#include "victorios/net/NicShmRing.hpp"

#include <gtest/gtest.h>

namespace {

TEST(NicShmRingTest, PushesPopsAndEnforcesStaticBounds)
{
    static victorios::net::NicShmRingHeader ring {};
    ring.head      = 0U;
    ring.tail      = 0U;
    ring.dropCount = 0U;

    const uint8_t frame[6] { 0x11U, 0x22U, 0x33U, 0x44U, 0x55U, 0x66U };
    EXPECT_FALSE(victorios::net::ringPushFrame(ring, nullptr, 6U));
    EXPECT_FALSE(victorios::net::ringPushFrame(ring, frame, 0U));
    EXPECT_FALSE(victorios::net::ringPushFrame(ring, frame, victorios::net::kNicShmMaxFrameBytes + 1U));
    EXPECT_FALSE(victorios::net::validateSlotBounds(ring, victorios::net::kNicShmMaxFrameBytes + 1U));

    for (uint32_t i = 0U; i < victorios::net::kNicShmRingSlots - 1U; ++i) {
        ASSERT_TRUE(victorios::net::ringPushFrame(ring, frame, sizeof(frame)));
    }
    EXPECT_FALSE(victorios::net::ringPushFrame(ring, frame, sizeof(frame)));

    uint8_t out[16] {};
    uint32_t outLen = 0U;
    ASSERT_TRUE(victorios::net::ringPopFrame(ring, out, sizeof(out), outLen));
    EXPECT_EQ(outLen, sizeof(frame));
    EXPECT_EQ(out[0], 0x11U);
    EXPECT_EQ(out[5], 0x66U);
    EXPECT_FALSE(victorios::net::ringPopFrame(ring, nullptr, sizeof(out), outLen));

    // Inject corrupt length and verify drop rejection.
    ring.slots[ring.tail].length = victorios::net::kNicShmMaxFrameBytes + 10U;
    EXPECT_FALSE(victorios::net::ringPopFrame(ring, out, sizeof(out), outLen));

    // Verify rejection when frame length exceeds caller buffer capacity.
    ASSERT_TRUE(victorios::net::ringPushFrame(ring, frame, sizeof(frame)));
    uint8_t tiny[2] {};
    EXPECT_FALSE(victorios::net::ringPopFrame(ring, tiny, sizeof(tiny), outLen));
    EXPECT_EQ(outLen, 0U);

    // Verify out-of-range shared head/tail cursors fail closed without indexing out of bounds.
    ring.head = victorios::net::kNicShmRingSlots;
    EXPECT_FALSE(victorios::net::ringPushFrame(ring, frame, sizeof(frame)));
    EXPECT_FALSE(victorios::net::ringPopFrame(ring, out, sizeof(out), outLen));
    ring.head = 0U;
    ring.tail = victorios::net::kNicShmRingSlots + 3U;
    EXPECT_FALSE(victorios::net::ringPushFrame(ring, frame, sizeof(frame)));
    EXPECT_FALSE(victorios::net::ringPopFrame(ring, out, sizeof(out), outLen));
}

} // namespace
