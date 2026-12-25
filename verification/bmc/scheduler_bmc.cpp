#include "victorios/sched/Scheduler.hpp"

#include <stddef.h>
#include <stdint.h>

extern "C" {
/// @brief Symbolic signed 32-bit integer supplied by the model checker.
/// @return Nondeterministic 32-bit value.
int32_t __VERIFIER_nondet_int(void);
}

#if defined(__ESBMC__)
extern "C" void __VERIFIER_assert(int condition);
/// @brief Assert that condition holds on every feasible execution path.
#define VICTORIOS_VERIFY_ASSERT(condition) __VERIFIER_assert(condition)
#elif defined(CPROVER)
/// @brief Assert that condition holds on every feasible execution path.
#define VICTORIOS_VERIFY_ASSERT(condition) __CPROVER_assert((condition), #condition)
#else
#include <assert.h>
/// @brief Assert that condition holds on every feasible execution path.
#define VICTORIOS_VERIFY_ASSERT(condition) assert(condition)
#endif

/// @brief Bounded model checking entry point for Scheduler.hpp.
/// @return Zero when every assertion holds.
int main()
{
    victorios::sched::ThreadControlBlock t;
    t.schedPolicy = __VERIFIER_nondet_int();
    t.schedPriority = __VERIFIER_nondet_int();
    const int32_t eff = victorios::sched::effectivePriority(t);
    VICTORIOS_VERIFY_ASSERT(eff >= 0 && eff <= victorios::sched::kSchedPriorityMax);

    victorios::sched::Scheduler sched;
    victorios::sched::ThreadControlBlock idle;
    idle.tid = 1ULL;
    victorios::sched::ThreadControlBlock normal;
    normal.tid = 2ULL;
    normal.schedPolicy = victorios::sched::kSchedOther;
    victorios::sched::ThreadControlBlock rt;
    rt.tid = 3ULL;
    rt.schedPolicy = victorios::sched::kSchedFifo;
    rt.schedPriority = 50;

    VICTORIOS_VERIFY_ASSERT(sched.initialize(&idle));
    VICTORIOS_VERIFY_ASSERT(!sched.blockCurrent());
    VICTORIOS_VERIFY_ASSERT(sched.addThread(&normal));
    VICTORIOS_VERIFY_ASSERT(sched.addThread(&rt));

    // Real-time SCHED_FIFO thread preempts SCHED_OTHER thread.
    VICTORIOS_VERIFY_ASSERT(sched.scheduleNext() == &rt);
    VICTORIOS_VERIFY_ASSERT(sched.blockCurrent());
    VICTORIOS_VERIFY_ASSERT(rt.state == victorios::sched::ThreadState::Blocked);
    VICTORIOS_VERIFY_ASSERT(sched.scheduleNext() == &normal);
    VICTORIOS_VERIFY_ASSERT(sched.wakeThread(rt.tid));
    VICTORIOS_VERIFY_ASSERT(rt.state == victorios::sched::ThreadState::Ready);

    // Removing a lower-index exited thread must preserve currentThread().
    VICTORIOS_VERIFY_ASSERT(sched.scheduleNext() == &rt);
    normal.state = victorios::sched::ThreadState::Exited;
    VICTORIOS_VERIFY_ASSERT(sched.removeExitedThread(normal.tid));
    VICTORIOS_VERIFY_ASSERT(sched.currentThread() == &rt);

    // Per-CPU run-queue enqueue, work stealing, idle threads, and server pinning invariants.
    victorios::sched::Scheduler smpSched;
    smpSched.setCpuCount(2U);
    victorios::sched::ThreadControlBlock idle2;
    idle2.tid = 10ULL;
    victorios::sched::ThreadControlBlock idleAp;
    idleAp.tid = 13ULL;
    victorios::sched::ThreadControlBlock srv;
    srv.tid = 11ULL;
    srv.isProtectedServer = true;
    srv.pinToBsp = true;
    srv.state = victorios::sched::ThreadState::Ready;
    victorios::sched::ThreadControlBlock worker;
    worker.tid = 12ULL;
    worker.state = victorios::sched::ThreadState::Ready;
    VICTORIOS_VERIFY_ASSERT(smpSched.initialize(&idle2));
    VICTORIOS_VERIFY_ASSERT(smpSched.setCpuIdleThread(1U, &idleAp));
    VICTORIOS_VERIFY_ASSERT(smpSched.enqueueReadyOnCpu(0U, &srv));
    VICTORIOS_VERIFY_ASSERT(smpSched.enqueueReadyOnCpu(0U, &worker));
    VICTORIOS_VERIFY_ASSERT(smpSched.stealReadyThread(1U, 0U) == &worker);
    VICTORIOS_VERIFY_ASSERT(smpSched.stealReadyThread(1U, 0U) == nullptr);
    VICTORIOS_VERIFY_ASSERT(smpSched.scheduleNextForCpu(0U) == &srv);
    VICTORIOS_VERIFY_ASSERT(smpSched.scheduleNextForCpu(1U) == &worker);
    VICTORIOS_VERIFY_ASSERT(smpSched.currentThreadForCpu(0U) == &srv);
    VICTORIOS_VERIFY_ASSERT(smpSched.currentThreadForCpu(1U) == &worker);
    VICTORIOS_VERIFY_ASSERT(srv.onCpu == 1U && worker.onCpu == 1U);
    VICTORIOS_VERIFY_ASSERT(smpSched.blockThread(&worker));
    VICTORIOS_VERIFY_ASSERT(smpSched.scheduleNextForCpu(1U) == &idleAp);
    smpSched.exitThread(&srv, 0LL);
    VICTORIOS_VERIFY_ASSERT(srv.state == victorios::sched::ThreadState::Exited);

#ifdef VICTORIOS_BMC_VACUITY_PROBE
#if defined(CPROVER)
    __CPROVER_assert(0, "VANGUARD_VACUITY_PROBE");
#else
    __ESBMC_assert(0, "VANGUARD_VACUITY_PROBE");
#endif
#endif

    return 0;
}
