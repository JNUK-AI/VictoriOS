#include "victorios/abi/Vdso.hpp"

#include <gtest/gtest.h>
#include <limits>

using namespace victorios::abi;

TEST(VdsoTest, SeqlockPublishesAndReadsConsistentSnapshots)
{
    VdsoClockData page { };
    VdsoSnapshot snap { };

    // Reject null pointer, bad magic, bad version, and stuck odd sequence.
    EXPECT_FALSE(readVdsoSnapshot(nullptr, snap));
    EXPECT_FALSE(readVdsoSnapshot(&page, snap));
    page.magic = kVdsoMagic;
    EXPECT_FALSE(readVdsoSnapshot(&page, snap));
    page.version = kVdsoVersion;
    page.timerHz = 0ULL;
    EXPECT_FALSE(readVdsoSnapshot(&page, snap));

    vdsoWriteBegin(page);
    EXPECT_EQ(page.seq & 1U, 1U);
    page.timerTicks   = 345ULL;
    page.timerHz      = 100ULL;
    page.wallSecBase  = 1700000000LL;
    page.wallNsecBase = 750000000LL;
    page.wallTickBase = 100ULL;
    page.onlineCpus   = 4U;
    EXPECT_FALSE(readVdsoSnapshot(&page, snap));
    vdsoWriteEnd(page);
    EXPECT_EQ(page.seq & 1U, 0U);

    ASSERT_TRUE(readVdsoSnapshot(&page, snap));
    EXPECT_EQ(snap.timerTicks, 345ULL);
    EXPECT_EQ(snap.timerHz, 100ULL);
    EXPECT_EQ(snap.wallSecBase, 1700000000LL);
    EXPECT_EQ(snap.wallNsecBase, 750000000LL);
    EXPECT_EQ(snap.wallTickBase, 100ULL);
    EXPECT_EQ(snap.onlineCpus, 4U);
}

TEST(VdsoTest, ComputesMonotonicAndRealtimeTimespecsWithRolloverAndGuards)
{
    VdsoSnapshot bad { };
    int64_t sec  = -1LL;
    int64_t nsec = -1LL;
    EXPECT_FALSE(computeMonotonicTimespec(bad, sec, nsec));
    EXPECT_FALSE(computeRealtimeTimespec(bad, sec, nsec));

    VdsoSnapshot snap { };
    snap.timerHz    = 100ULL;
    snap.timerTicks = 255ULL;
    ASSERT_TRUE(computeMonotonicTimespec(snap, sec, nsec));
    EXPECT_EQ(sec, 2LL);
    EXPECT_EQ(nsec, 550000000LL);

    // Overflow guard on monotonic seconds.
    snap.timerTicks = std::numeric_limits<uint64_t>::max();
    snap.timerHz    = 1ULL;
    EXPECT_FALSE(computeMonotonicTimespec(snap, sec, nsec));

    // Realtime rollover across second boundary.
    snap.timerHz      = 100ULL;
    snap.wallTickBase = 100ULL;
    snap.timerTicks   = 250ULL; // +1.50 s
    snap.wallSecBase  = 1700000000LL;
    snap.wallNsecBase = 750000000LL;
    ASSERT_TRUE(computeRealtimeTimespec(snap, sec, nsec));
    EXPECT_EQ(sec, 1700000002LL);
    EXPECT_EQ(nsec, 250000000LL);

    // Timer behind wallTickBase clamps elapsed ticks to zero.
    snap.timerTicks = 50ULL;
    ASSERT_TRUE(computeRealtimeTimespec(snap, sec, nsec));
    EXPECT_EQ(sec, 1700000000LL);
    EXPECT_EQ(nsec, 750000000LL);

    // Negative base second clamps output to zero.
    snap.wallSecBase = -5LL;
    ASSERT_TRUE(computeRealtimeTimespec(snap, sec, nsec));
    EXPECT_EQ(sec, 0LL);
    EXPECT_EQ(nsec, 0LL);

    // Reject invalid wallNsecBase, overflow on wallSecBase + deltaSec, and rollover overflow.
    snap.wallSecBase  = 10LL;
    snap.wallNsecBase = -1LL;
    EXPECT_FALSE(computeRealtimeTimespec(snap, sec, nsec));
    snap.wallNsecBase = 0LL;
    snap.wallSecBase  = std::numeric_limits<int64_t>::max();
    snap.timerTicks   = 300ULL;
    EXPECT_FALSE(computeRealtimeTimespec(snap, sec, nsec));
    snap.timerTicks   = 150ULL; // +0.50 s
    snap.wallNsecBase = 700000000LL;
    EXPECT_FALSE(computeRealtimeTimespec(snap, sec, nsec));
}