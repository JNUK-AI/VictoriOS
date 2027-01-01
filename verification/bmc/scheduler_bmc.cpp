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

/// @brief Bounded model checking entry point for single-CPU Scheduler.hpp invariants.
/// @return Zero when every assertion holds.
int main()
{
    victorios::sched::ThreadControlBlock t;
    t.schedPolicy     = __VERIFIER_nondet_int();
    t.schedPriority   = __VERIFIER_nondet_int();
    const int32_t eff = victorios::sched::effectivePriority(t);
    VICTORIOS_VERIFY_ASSERT(eff >= 0 && eff <= victorios::sched::kSchedPriorityMax);

    victorios::sched::Scheduler sched;
    victorios::sched::ThreadControlBlock idle;
    idle.tid = 1ULL;
    victorios::sched::ThreadControlBlock normal;
    normal.tid         = 2ULL;
    normal.schedPolicy = victorios::sched::kSchedOther;
    victorios::sched::ThreadControlBlock rt;
    rt.tid           = 3ULL;
    rt.schedPolicy   = victorios::sched::kSchedFifo;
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

#ifdef VICTORIOS_BMC_VACUITY_PROBE
#if defined(CPROVER)
    __CPROVER_assert(0, "VANGUARD_VACUITY_PROBE");
#else
    __ESBMC_assert(0, "VANGUARD_VACUITY_PROBE");
#endif
#endif

    return 0;
}
