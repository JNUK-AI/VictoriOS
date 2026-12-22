#include "victorios/sched/Scheduler.hpp"

#include <array>
#include <cstdint>
#include <gtest/gtest.h>

using namespace victorios::sched;

TEST(SchedulerTest, PreparesAlignedInitialKernelThreadStack)
{
    alignas(16) std::array<uint8_t, 4096U> stack { };
    const uint64_t top = static_cast<uint64_t>(reinterpret_cast<uintptr_t>(stack.data() + stack.size()));

    EXPECT_EQ(prepareKernelThreadStack(32ULL, 0x1000ULL, 0x2000ULL, 1ULL), 0ULL);
    EXPECT_EQ(prepareKernelThreadStack(top, 0ULL, 0x2000ULL, 1ULL), 0ULL);
    EXPECT_EQ(prepareKernelThreadStack(top, 0x1000ULL, 0ULL, 1ULL), 0ULL);

    const uint64_t savedRsp = prepareKernelThreadStack(top + 8ULL, 0xFFFF800000001000ULL,
        0xFFFF800000002000ULL, 0x42ULL);
    ASSERT_NE(savedRsp, 0ULL);
    EXPECT_EQ(savedRsp, top - 56ULL);

    const auto* frame = reinterpret_cast<const uint64_t*>(static_cast<uintptr_t>(savedRsp));
    EXPECT_EQ(frame[0], 0ULL);
    EXPECT_EQ(frame[1], 0ULL);
    EXPECT_EQ(frame[2], 0x42ULL);
    EXPECT_EQ(frame[3], 0xFFFF800000002000ULL);
    EXPECT_EQ(frame[4], 0ULL);
    EXPECT_EQ(frame[5], 0ULL);
    EXPECT_EQ(frame[6], 0xFFFF800000001000ULL);
}

TEST(SchedulerTest, SchedulesRoundRobinBlocksWakesAndExitsCleanly)
{
    Scheduler sched;
    EXPECT_EQ(sched.currentThread(), nullptr);
    EXPECT_EQ(sched.scheduleNext(), nullptr);
    EXPECT_FALSE(sched.blockCurrent());
    EXPECT_FALSE(sched.wakeThread(1U));

    ThreadControlBlock idle { .tid = 1U };
    EXPECT_FALSE(sched.initialize(nullptr));
    ThreadControlBlock invalidIdle { .tid = kInvalidTid };
    EXPECT_FALSE(sched.initialize(&invalidIdle));
    ASSERT_TRUE(sched.initialize(&idle));

    ThreadControlBlock t1 { .tid = 2U };
    ThreadControlBlock t2 { .tid = 3U };
    ASSERT_TRUE(sched.addThread(&t1));
    ASSERT_TRUE(sched.addThread(&t2));
    EXPECT_FALSE(sched.addThread(&t1));
    EXPECT_FALSE(sched.addThread(nullptr));
    EXPECT_EQ(sched.threadCount(), 3U);
    EXPECT_EQ(sched.readyCount(), 2U);

    EXPECT_EQ(sched.scheduleNext(), &t1);
    EXPECT_EQ(t1.state, ThreadState::Running);
    EXPECT_EQ(sched.scheduleNext(), &t2);
    EXPECT_EQ(t1.state, ThreadState::Ready);
    EXPECT_EQ(t2.state, ThreadState::Running);

    EXPECT_TRUE(sched.blockCurrent());
    EXPECT_EQ(t2.state, ThreadState::Blocked);
    EXPECT_EQ(sched.findThread(3U), &t2);
    EXPECT_EQ(sched.findThread(999U), nullptr);
    EXPECT_EQ(sched.scheduleNext(), &t1);

    EXPECT_TRUE(sched.wakeThread(3U));
    EXPECT_FALSE(sched.wakeThread(999U));
    EXPECT_EQ(t2.state, ThreadState::Ready);

    sched.exitCurrent(7LL);
    EXPECT_EQ(t1.state, ThreadState::Exited);
    EXPECT_EQ(t1.exitCode, 7LL);

    EXPECT_EQ(sched.scheduleNext(), &t2);
    sched.exitCurrent(0LL);
    EXPECT_EQ(sched.scheduleNext(), &idle);
    EXPECT_FALSE(sched.blockCurrent());
    sched.exitCurrent(99LL);
    EXPECT_EQ(idle.state, ThreadState::Running);
    EXPECT_GE(sched.contextSwitchCount(), 4ULL);
}

TEST(SchedulerTest, RejectsThreadsBeyondMaxCapacity)
{
    Scheduler sched;
    ThreadControlBlock pool[kMaxThreads + 1U] { };
    for (size_t i = 0U; i <= kMaxThreads; ++i)
        pool[i].tid = i + 1U;

    ASSERT_TRUE(sched.initialize(&pool[0]));
    for (size_t i = 1U; i < kMaxThreads; ++i)
        ASSERT_TRUE(sched.addThread(&pool[i]));

    EXPECT_FALSE(sched.addThread(&pool[kMaxThreads]));

    pool[1].state = ThreadState::Exited;
    pool[1].parentTid = pool[0].tid;
    bool hasRunning = false;
    EXPECT_EQ(sched.findChildStatus(pool[0].tid, pool[1].tid, hasRunning), &pool[1]);
    EXPECT_TRUE(sched.removeExitedThread(pool[1].tid));
    EXPECT_EQ(sched.threadCount(), kMaxThreads - 1U);
    EXPECT_FALSE(sched.removeExitedThread(pool[0].tid));
    EXPECT_FALSE(sched.removeExitedThread(9999U));
}

TEST(SchedulerTest, RemoveExitedThreadPreservesCurrentIndex)
{
    Scheduler sched;
    ThreadControlBlock idle { .tid = 1U };
    ThreadControlBlock t1 { .tid = 2U };
    ThreadControlBlock t2 { .tid = 3U };
    ThreadControlBlock t3 { .tid = 4U };
    ASSERT_TRUE(sched.initialize(&idle));
    ASSERT_TRUE(sched.addThread(&t1));
    ASSERT_TRUE(sched.addThread(&t2));
    ASSERT_TRUE(sched.addThread(&t3));

    ASSERT_EQ(sched.scheduleNext(), &t1);
    ASSERT_EQ(sched.scheduleNext(), &t2);
    t1.state = ThreadState::Exited;
    EXPECT_TRUE(sched.removeExitedThread(t1.tid));
    EXPECT_EQ(sched.currentThread(), &t2);
    EXPECT_EQ(sched.threadCount(), 3U);
}

TEST(SchedulerTest, PrefersHigherPriorityRealTimeThreads)
{
    Scheduler sched;
    ThreadControlBlock idle { .tid = 1U };
    ASSERT_TRUE(sched.initialize(&idle));

    ThreadControlBlock other1 { .tid = 2U, .schedPolicy = kSchedOther, .schedPriority = 0 };
    ThreadControlBlock fifoLow { .tid = 3U, .schedPolicy = kSchedFifo, .schedPriority = 10 };
    ThreadControlBlock rrHigh { .tid = 4U, .schedPolicy = kSchedRr, .schedPriority = 50 };
    ASSERT_TRUE(sched.addThread(&other1));
    ASSERT_TRUE(sched.addThread(&fifoLow));
    ASSERT_TRUE(sched.addThread(&rrHigh));

    // Highest effective priority wins over SCHED_OTHER.
    EXPECT_EQ(sched.scheduleNext(), &rrHigh);
    // SCHED_FIFO keeps running while it holds the top priority.
    EXPECT_EQ(sched.scheduleNext(), &rrHigh);

    // Lower the RR thread priority below the FIFO thread.
    rrHigh.schedPriority = 5;
    EXPECT_EQ(sched.scheduleNext(), &fifoLow);
    // SCHED_FIFO does not yield to an equal-priority thread.
    ThreadControlBlock fifoSame { .tid = 5U, .schedPolicy = kSchedFifo, .schedPriority = 10 };
    ASSERT_TRUE(sched.addThread(&fifoSame));
    EXPECT_EQ(sched.scheduleNext(), &fifoLow);

    // Once the FIFO thread blocks, the next-highest priority runs.
    ASSERT_TRUE(sched.blockCurrent());
    EXPECT_EQ(sched.scheduleNext(), &fifoSame);

    // SCHED_RR rotates among equal priorities.
    ThreadControlBlock rrA { .tid = 6U, .schedPolicy = kSchedRr, .schedPriority = 30 };
    ThreadControlBlock rrB { .tid = 7U, .schedPolicy = kSchedRr, .schedPriority = 30 };
    ASSERT_TRUE(sched.addThread(&rrA));
    ASSERT_TRUE(sched.addThread(&rrB));
    ASSERT_TRUE(sched.blockCurrent());
    ThreadControlBlock* first = sched.scheduleNext();
    ThreadControlBlock* second = sched.scheduleNext();
    EXPECT_NE(first, second);
    EXPECT_EQ(effectivePriority(*first), 30);
    EXPECT_EQ(effectivePriority(*second), 30);

    // SCHED_OTHER threads only run when no real-time thread is ready.
    fifoLow.state = ThreadState::Blocked;
    fifoSame.state = ThreadState::Blocked;
    rrA.state = ThreadState::Blocked;
    rrB.state = ThreadState::Blocked;
    rrHigh.state = ThreadState::Ready;
    rrHigh.schedPriority = 0;
    rrHigh.schedPolicy = kSchedOther;
    EXPECT_EQ(effectivePriority(*sched.scheduleNext()), 0);
    EXPECT_EQ(effectivePriority(other1), 0);
}

TEST(SchedulerTest, ThreadHasVmaTableForFileBackedMappings)
{
    victorios::sched::ThreadControlBlock t { };
    EXPECT_EQ(t.vmas[0].virtStart, 0ULL);
    EXPECT_EQ(t.vmas[0].fileBacked, false);
    t.vmas[0].virtStart = 0x10000ULL;
    t.vmas[0].length = 8192ULL;
    t.vmas[0].fileSize = 4096ULL;
    t.vmas[0].fileBacked = true;
    EXPECT_EQ(t.vmas[0].virtStart, 0x10000ULL);
    EXPECT_TRUE(t.vmas[0].fileBacked);
}
