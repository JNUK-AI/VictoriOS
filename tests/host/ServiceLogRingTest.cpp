#include "victorios/sys/ServiceLogRing.hpp"

#include <gtest/gtest.h>
#include <stdint.h>
#include <string.h>

namespace {

using victorios::sys::kServiceLogRingBytes;
using victorios::sys::ServiceLogRing;

TEST(ServiceLogRingTest, EmptyAndNullReadEdgeCases)
{
    ServiceLogRing ring;
    EXPECT_EQ(ring.size(), 0U);
    EXPECT_EQ(ring.capacity(), kServiceLogRingBytes);
    EXPECT_EQ(ring.droppedBytes(), 0ULL);

    uint8_t out[16] {};
    EXPECT_EQ(ring.read(nullptr, sizeof(out)), 0U);
    EXPECT_EQ(ring.read(out, 0U), 0U);
    EXPECT_EQ(ring.read(out, sizeof(out)), 0U);
}

TEST(ServiceLogRingTest, WriteReadChronologicalAndNonDestructive)
{
    ServiceLogRing ring;
    const uint8_t msg1[] = { 'h', 'e', 'l', 'l', 'o', ' ' };
    const uint8_t msg2[] = { 's', 'v', 'c', '\n' };
    EXPECT_EQ(ring.write(victorios::types::Span<const uint8_t>(msg1, sizeof(msg1))), sizeof(msg1));
    EXPECT_EQ(ring.write(victorios::types::Span<const uint8_t>(msg2, sizeof(msg2))), sizeof(msg2));
    EXPECT_EQ(ring.size(), sizeof(msg1) + sizeof(msg2));
    EXPECT_EQ(ring.droppedBytes(), 0ULL);

    uint8_t out[16] {};
    EXPECT_EQ(ring.read(out, 5U), 5U);
    EXPECT_EQ(memcmp(out, "hello", 5U), 0);

    EXPECT_EQ(ring.read(out, sizeof(out)), 10U);
    EXPECT_EQ(memcmp(out, "hello svc\n", 10U), 0);
}

TEST(ServiceLogRingTest, WrapAroundOverwritesOldestAndResetZeroises)
{
    ServiceLogRing ring;
    uint8_t chunk[kServiceLogRingBytes + 64U] {};
    for (size_t i = 0U; i < sizeof(chunk); ++i) {
        chunk[i] = static_cast<uint8_t>(i & 0xFFU);
    }

    EXPECT_EQ(ring.write(victorios::types::Span<const uint8_t>(chunk, sizeof(chunk))), sizeof(chunk));
    EXPECT_EQ(ring.size(), kServiceLogRingBytes);
    EXPECT_EQ(ring.droppedBytes(), 64ULL);

    uint8_t out[kServiceLogRingBytes] {};
    EXPECT_EQ(ring.read(out, sizeof(out)), kServiceLogRingBytes);
    for (size_t i = 0U; i < kServiceLogRingBytes; ++i) {
        EXPECT_EQ(out[i], static_cast<uint8_t>((i + 64U) & 0xFFU));
    }

    ring.reset();
    EXPECT_EQ(ring.size(), 0U);
    EXPECT_EQ(ring.droppedBytes(), 0ULL);
    EXPECT_EQ(ring.read(out, 16U), 0U);
}

} // namespace
