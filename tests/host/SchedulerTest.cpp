#include "victorios/sched/Scheduler.hpp"

#include <array>
#include <cstdint>
#include <gtest/gtest.h>

using namespace victorios::sched;

TEST(SchedulerTest, PreparesAlignedInitialKernelThreadStack)
{
    alignas(16) std::array<uint8_t, 4096U> stack {};
    const uint64_t top = static_cast<uint64_t>(reinterpret_cast<uintptr_t>(stack.data() + stack.size()));

    EXPECT_EQ(prepareKernelThreadStack(32ULL, 0x1000ULL, 0x2000ULL, 1ULL), 0ULL);
    EXPECT_EQ(prepareKernelThreadStack(top, 0ULL, 0x2000ULL, 1ULL), 0ULL);
    EXPECT_EQ(prepareKernelThreadStack(top, 0x1000ULL, 0ULL, 1ULL), 0ULL);

    const uint64_t savedRsp
        = prepareKernelThreadStack(top + 8ULL, 0xFFFF800000001000ULL, 0xFFFF800000002000ULL, 0x42ULL);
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
    ThreadControlBlock pool[kMaxThreads + 1U] {};
    for (size_t i = 0U; i <= kMaxThreads; ++i)
        pool[i].tid = i + 1U;

    ASSERT_TRUE(sched.initialize(&pool[0]));
    for (size_t i = 1U; i < kMaxThreads; ++i)
        ASSERT_TRUE(sched.addThread(&pool[i]));

    EXPECT_FALSE(sched.addThread(&pool[kMaxThreads]));

    pool[1].state     = ThreadState::Exited;
    pool[1].parentTid = pool[0].tid;
    bool hasRunning   = false;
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
    ThreadControlBlock* first  = sched.scheduleNext();
    ThreadControlBlock* second = sched.scheduleNext();
    EXPECT_NE(first, second);
    EXPECT_EQ(effectivePriority(*first), 30);
    EXPECT_EQ(effectivePriority(*second), 30);

    // SCHED_OTHER threads only run when no real-time thread is ready.
    fifoLow.state        = ThreadState::Blocked;
    fifoSame.state       = ThreadState::Blocked;
    rrA.state            = ThreadState::Blocked;
    rrB.state            = ThreadState::Blocked;
    rrHigh.state         = ThreadState::Ready;
    rrHigh.schedPriority = 0;
    rrHigh.schedPolicy   = kSchedOther;
    EXPECT_EQ(effectivePriority(*sched.scheduleNext()), 0);
    EXPECT_EQ(effectivePriority(other1), 0);
}

TEST(SchedulerTest, ThreadHasVmaTableForFileBackedMappings)
{
    victorios::sched::ThreadControlBlock t {};
    EXPECT_EQ(t.vmas[0].virtStart, 0ULL);
    EXPECT_EQ(t.vmas[0].fileBacked, false);
    t.vmas[0].virtStart  = 0x10000ULL;
    t.vmas[0].length     = 8192ULL;
    t.vmas[0].fileSize   = 4096ULL;
    t.vmas[0].fileBacked = true;
    EXPECT_EQ(t.vmas[0].virtStart, 0x10000ULL);
    EXPECT_TRUE(t.vmas[0].fileBacked);
}

TEST(SchedulerTest, HonorsPreferredThreadForDirectIpcHandoff)
{
    using namespace victorios::sched;
    Scheduler sched;
    ThreadControlBlock idle { .tid = 1U };
    ThreadControlBlock a { .tid = 2U };
    ThreadControlBlock b { .tid = 3U };
    ThreadControlBlock c { .tid = 4U };
    ThreadControlBlock rt { .tid = 5U, .schedPolicy = kSchedFifo, .schedPriority = 20 };

    ASSERT_TRUE(sched.initialize(&idle));
    ASSERT_TRUE(sched.addThread(&a));
    ASSERT_TRUE(sched.addThread(&b));
    ASSERT_TRUE(sched.addThread(&c));

    // Equal priority: preferred target `c` runs immediately ahead of round-robin `a`.
    EXPECT_EQ(sched.scheduleNext(false, &c), &c);
    // Blocked or stopped preferred thread falls back to normal round-robin.
    b.state = ThreadState::Blocked;
    EXPECT_EQ(sched.scheduleNext(false, &b), &a);
    b.state = ThreadState::Ready;
    // Lower priority preferred thread is ignored when a real-time thread is ready.
    ASSERT_TRUE(sched.addThread(&rt));
    EXPECT_EQ(sched.scheduleNext(false, &b), &rt);
    // Idle thread is never selected as preferred.
    rt.state = ThreadState::Blocked;
    EXPECT_NE(sched.scheduleNext(false, &idle), &idle);
}

TEST(SchedulerTest, SupportsPerCpuRunQueuesAndWorkStealing)
{
    using namespace victorios::sched;
    Scheduler sched;
    ThreadControlBlock idle { .tid = 1U };
    ThreadControlBlock srv {
        .tid = 2U, .isProtectedServer = true, .pinToBsp = true, .schedPolicy = kSchedRr, .schedPriority = 99
    };
    ThreadControlBlock u1 { .tid = 3U };
    ThreadControlBlock u2 { .tid = 4U };
    ThreadControlBlock hi { .tid = 5U, .schedPolicy = kSchedFifo, .schedPriority = 40 };
    u1.state  = ThreadState::Ready;
    u2.state  = ThreadState::Ready;
    hi.state  = ThreadState::Ready;
    srv.state = ThreadState::Ready;

    ASSERT_TRUE(sched.initialize(&idle));
    sched.setCpuCount(0U);
    sched.setCpuCount(4U);
    EXPECT_FALSE(sched.enqueueReadyOnCpu(0U, nullptr));
    EXPECT_FALSE(sched.enqueueReadyOnCpu(0U, &idle));
    ASSERT_TRUE(sched.enqueueReadyOnCpu(0U, &srv));
    ASSERT_TRUE(sched.enqueueReadyOnCpu(0U, &u1));
    ASSERT_TRUE(sched.enqueueReadyOnCpu(0U, &u2));
    ASSERT_TRUE(sched.enqueueReadyOnCpu(0U, &u2)); // duplicate ignored cleanly
    ASSERT_TRUE(sched.enqueueReadyOnCpu(2U, &hi));
    EXPECT_EQ(sched.cpuQueueCount(0U), 3U);
    EXPECT_EQ(sched.cpuQueueCount(2U), 1U);
    EXPECT_EQ(sched.stealReadyThread(0U, 0U), nullptr);

    // CPU 1 steals non-server u2 from CPU 0, skipping pinned system server.
    ThreadControlBlock* stolen = sched.stealReadyThread(1U, 0U);
    ASSERT_EQ(stolen, &u2);
    EXPECT_EQ(stolen->affinityCpu, 1U);
    EXPECT_EQ(sched.cpuQueueCount(0U), 2U);
    EXPECT_EQ(sched.cpuQueueCount(1U), 1U);

    // CPU 0 picks pinned server ahead of u1; CPU 3 steals u1; CPU 2 picks hi.
    EXPECT_EQ(sched.scheduleNextForCpu(0U), &srv);
    EXPECT_EQ(sched.scheduleNextForCpu(1U), &u2);
    EXPECT_EQ(sched.scheduleNextForCpu(3U), &u1);
    EXPECT_EQ(sched.scheduleNextForCpu(2U), &hi);
    EXPECT_EQ(sched.currentThreadForCpu(0U), &srv);
    EXPECT_EQ(sched.currentThreadForCpu(1U), &u2);
    EXPECT_EQ(sched.currentThreadForCpu(2U), &hi);
    EXPECT_EQ(sched.currentThreadForCpu(3U), &u1);
    // Exiting u1 leaves CPU 3 with no runnable work, so it falls back to idle.
    sched.exitThread(&u1, 0LL);
    EXPECT_EQ(sched.scheduleNextForCpu(3U), &idle);
}

TEST(SchedulerTest, ScheduleNextForCpuReenqueuesPrevPreservesFifoAndPreferredHandoff)
{
    using namespace victorios::sched;
    Scheduler sched;
    ThreadControlBlock idle { .tid = 1U };
    ThreadControlBlock a { .tid = 2U };
    ThreadControlBlock b { .tid = 3U };
    ThreadControlBlock rt { .tid = 4U, .schedPolicy = kSchedFifo, .schedPriority = 50 };
    ThreadControlBlock stopped { .tid = 5U, .schedPolicy = kSchedFifo, .schedPriority = 80, .stoppedBySignal = true };

    ASSERT_TRUE(sched.initialize(&idle));
    sched.setCpuCount(2U);
    ASSERT_TRUE(sched.addThread(&a));
    ASSERT_TRUE(sched.addThread(&b));
    ASSERT_TRUE(sched.addThread(&stopped));

    // Preferred handoff runs b ahead of a; stopped higher-priority thread is skipped.
    EXPECT_EQ(sched.scheduleNextForCpu(0U, false, &b), &b);
    EXPECT_EQ(sched.currentThread(), &b);
    EXPECT_GE(sched.contextSwitchCount(), 1U);

    // Next pick re-enqueues b and selects a; simulate finishContextSwitch() clearing prev->onCpu.
    EXPECT_EQ(sched.scheduleNextForCpu(0U), &a);
    b.onCpu = 0U;
    EXPECT_EQ(sched.currentThread(), &a);

    // Adding a higher-priority SCHED_FIFO thread preempts a and keeps running without voluntary yield.
    ASSERT_TRUE(sched.addThread(&rt));
    EXPECT_EQ(sched.scheduleNextForCpu(0U), &rt);
    a.onCpu = 0U;
    EXPECT_EQ(sched.scheduleNextForCpu(0U, false), &rt);
    EXPECT_EQ(sched.scheduleNextForCpu(0U, true, &b), &rt);

    // Exiting and removing rt restores round-robin execution between a and b.
    sched.exitCurrent(0LL);
    ASSERT_TRUE(sched.removeExitedThread(rt.tid, true));
    EXPECT_EQ(sched.scheduleNextForCpu(0U, false, &b), &b);
}

TEST(SchedulerTest, PerCpuIdleThreadsOnCpuExclusionAndThreadOps)
{
    using namespace victorios::sched;
    Scheduler sched;
    sched.setCpuCount(2U);
    ThreadControlBlock idle0 { .tid = 1U };
    ThreadControlBlock idle1 { .tid = 2U };
    ThreadControlBlock srv { .tid = 3U, .isProtectedServer = true, .pinToBsp = true };
    ThreadControlBlock u1 { .tid = 4U };

    ASSERT_TRUE(sched.initialize(&idle0));
    ASSERT_TRUE(sched.setCpuIdleThread(1U, &idle1));
    EXPECT_EQ(sched.currentThreadForCpu(0U), &idle0);
    EXPECT_EQ(sched.currentThreadForCpu(1U), &idle1);
    EXPECT_FALSE(sched.blockThread(&idle1));

    // System servers are forced onto CPU 0 even when queued for CPU 1.
    ASSERT_TRUE(sched.addThread(&srv));
    ASSERT_TRUE(sched.enqueueReadyOnCpu(1U, &srv));
    EXPECT_EQ(srv.affinityCpu, 0U);
    ASSERT_TRUE(sched.addThread(&u1));
    ASSERT_TRUE(sched.enqueueReadyOnCpu(1U, &u1));

    EXPECT_EQ(sched.scheduleNextForCpu(0U), &srv);
    EXPECT_EQ(srv.onCpu, 1U);
    EXPECT_EQ(sched.scheduleNextForCpu(1U), &u1);
    EXPECT_EQ(u1.onCpu, 1U);
    EXPECT_EQ(sched.currentThreadForCpu(0U), &srv);
    EXPECT_EQ(sched.currentThreadForCpu(1U), &u1);

    // A peer CPU cannot steal or pick a thread whose onCpu flag is still set.
    EXPECT_EQ(sched.stealReadyThread(0U, 1U), nullptr);
    u1.state = ThreadState::Ready;
    ASSERT_TRUE(sched.enqueueReadyOnCpu(0U, &u1));
    EXPECT_EQ(sched.stealReadyThread(1U, 0U), nullptr);
    u1.state = ThreadState::Running;
    EXPECT_TRUE(sched.blockThread(&u1));
    EXPECT_EQ(u1.state, ThreadState::Blocked);
    EXPECT_EQ(sched.scheduleNextForCpu(1U), &idle1);

    // Explicit exitThread marks only the targeted thread exited.
    sched.exitThread(&srv, 7LL);
    EXPECT_EQ(srv.state, ThreadState::Exited);
    EXPECT_EQ(srv.exitCode, 7LL);
    EXPECT_EQ(sched.scheduleNextForCpu(0U), &idle0);
}

TEST(SchedulerTest, DirectHandoffAndWakeDirectEnforceGuards)
{
    using namespace victorios::sched;
    Scheduler sched;
    sched.setCpuCount(2U);
    ThreadControlBlock idle0 { .tid = 1U };
    ThreadControlBlock idle1 { .tid = 2U };
    ThreadControlBlock srv { .tid = 3U, .isProtectedServer = true, .pinToBsp = true };
    ThreadControlBlock u1 { .tid = 4U };
    ThreadControlBlock hi { .tid = 5U, .schedPolicy = kSchedFifo, .schedPriority = 50 };

    ASSERT_TRUE(sched.initialize(&idle0));
    ASSERT_TRUE(sched.setCpuIdleThread(1U, &idle1));
    ASSERT_TRUE(sched.addThread(&srv));
    ASSERT_TRUE(sched.addThread(&u1));
    ASSERT_TRUE(sched.addThread(&hi));
    hi.state  = ThreadState::Blocked;
    srv.state = ThreadState::Blocked;
    u1.state  = ThreadState::Running;
    u1.onCpu  = 1U;

    // Reject null, self, idle, non-blocked, onCpu != 0, server on AP, and foreign fpuOwnerCpu.
    EXPECT_FALSE(sched.directHandoff(0U, &u1, nullptr));
    EXPECT_FALSE(sched.directHandoff(0U, &u1, &u1));
    EXPECT_FALSE(sched.directHandoff(0U, &u1, &idle0));
    EXPECT_FALSE(sched.directHandoff(1U, &u1, &srv));
    srv.onCpu = 1U;
    EXPECT_FALSE(sched.directHandoff(0U, &u1, &srv));
    srv.onCpu       = 0U;
    srv.fpuOwnerCpu = 1;
    EXPECT_FALSE(sched.directHandoff(0U, &u1, &srv));
    srv.fpuOwnerCpu = -1;

    // Reject handoff when a higher-priority runnable thread is queued on the target CPU.
    EXPECT_TRUE(sched.wakeThreadDirect(&hi));
    EXPECT_FALSE(sched.directHandoff(0U, &u1, &srv));
    EXPECT_EQ(hi.state, ThreadState::Ready);
    hi.state = ThreadState::Blocked;

    // Valid same-CPU direct handoff bypasses run queues and switches state immediately.
    EXPECT_TRUE(sched.directHandoff(0U, &u1, &srv));
    EXPECT_EQ(u1.state, ThreadState::Blocked);
    EXPECT_EQ(srv.state, ThreadState::Running);
    EXPECT_EQ(srv.onCpu, 1U);
    EXPECT_EQ(sched.currentThreadForCpu(0U), &srv);

    // wakeThreadDirect pins non-server thread to fpuOwnerCpu and rejects non-Blocked threads.
    EXPECT_FALSE(sched.wakeThreadDirect(nullptr));
    EXPECT_FALSE(sched.wakeThreadDirect(&srv));
    u1.fpuOwnerCpu = 1;
    EXPECT_TRUE(sched.wakeThreadDirect(&u1));
    EXPECT_EQ(u1.state, ThreadState::Ready);
    EXPECT_EQ(u1.affinityCpu, 1U);

    // Protected worker without pinToBsp can run on an AP via directHandoff.
    ThreadControlBlock worker { .tid = 6U, .isProtectedServer = true, .pinToBsp = false };
    ASSERT_TRUE(sched.addThread(&worker));
    worker.state   = ThreadState::Blocked;
    worker.onCpu   = 0U;
    u1.state       = ThreadState::Running;
    u1.fpuOwnerCpu = -1;
    EXPECT_TRUE(sched.directHandoff(1U, &u1, &worker));
    EXPECT_EQ(worker.affinityCpu, 1U);
    EXPECT_EQ(sched.currentThreadForCpu(1U), &worker);
}

TEST(SchedulerTest, ReportsWhetherAnyPerCpuRunQueueHasQueuedThreads)
{
    using namespace victorios::sched;
    Scheduler sched;
    sched.setCpuCount(2U);
    ThreadControlBlock idle0 { .tid = 1U };
    ThreadControlBlock idle1 { .tid = 2U };
    ThreadControlBlock t1 { .tid = 3U };
    ASSERT_TRUE(sched.initialize(&idle0));
    ASSERT_TRUE(sched.setCpuIdleThread(1U, &idle1));
    EXPECT_FALSE(sched.hasAnyQueuedReady());

    t1.state = ThreadState::Ready;
    ASSERT_TRUE(sched.enqueueReadyOnCpu(1U, &t1));
    EXPECT_TRUE(sched.hasAnyQueuedReady());
    EXPECT_EQ(sched.scheduleNextForCpu(1U), &t1);
    EXPECT_FALSE(sched.hasAnyQueuedReady());
}
