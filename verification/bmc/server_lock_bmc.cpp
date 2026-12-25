// @esbmc-extra-flags: --unwind 8 --no-unwinding-assertions
#include "victorios/sys/ServerLock.hpp"

#include <stdint.h>

extern "C" {
/// @brief Symbolic unsigned 32-bit integer supplied by the model checker.
/// @return Nondeterministic 32-bit value.
uint32_t __VERIFIER_nondet_uint(void);
}

#if defined(__ESBMC__)
extern "C" void __VERIFIER_assume(int condition);
extern "C" void __VERIFIER_assert(int condition);
/// @brief Constrain symbolic execution to paths where condition holds.
#define VICTORIOS_VERIFY_ASSUME(condition) __VERIFIER_assume(condition)
/// @brief Assert that condition holds on every feasible execution path.
#define VICTORIOS_VERIFY_ASSERT(condition) __VERIFIER_assert(condition)
#elif defined(CPROVER)
/// @brief Constrain symbolic execution to paths where condition holds.
#define VICTORIOS_VERIFY_ASSUME(condition) __CPROVER_assume(condition)
/// @brief Assert that condition holds on every feasible execution path.
#define VICTORIOS_VERIFY_ASSERT(condition) __CPROVER_assert((condition), #condition)
#else
#include <assert.h>
/// @brief Constrain symbolic execution to paths where condition holds.
#define VICTORIOS_VERIFY_ASSUME(condition) \
    do {                                   \
        if (!(condition))                  \
            return;                        \
    } while (0)
/// @brief Assert that condition holds on every feasible execution path.
#define VICTORIOS_VERIFY_ASSERT(condition) assert(condition)
#endif

/// @brief Verify UserSpinMutex mutual exclusion and clean unlock state transitions.
static void verifySpinMutex()
{
    victorios::sys::UserSpinMutex<> mtx;
    VICTORIOS_VERIFY_ASSERT(mtx.state() == 0U);
    VICTORIOS_VERIFY_ASSERT(mtx.tryLock());
    VICTORIOS_VERIFY_ASSERT(mtx.state() == 1U);
    VICTORIOS_VERIFY_ASSERT(!mtx.tryLock());
    mtx.unlock();
    VICTORIOS_VERIFY_ASSERT(mtx.state() == 0U);

    // Bounded lock/unlock transition restores state to unlocked.
    const uint32_t rounds = __VERIFIER_nondet_uint();
    VICTORIOS_VERIFY_ASSUME(rounds >= 1U && rounds <= 4U);
    for (uint32_t i = 0U; i < rounds; ++i) {
        mtx.lock();
        VICTORIOS_VERIFY_ASSERT(mtx.state() != 0U);
        mtx.unlock();
        VICTORIOS_VERIFY_ASSERT(mtx.state() == 0U);
    }
}

/// @brief Verify UserRwLock reader sharing and strict reader-writer exclusion.
static void verifyRwLock()
{
    victorios::sys::UserRwLock<> rw;
    const uint32_t readers = __VERIFIER_nondet_uint();
    VICTORIOS_VERIFY_ASSUME(readers >= 1U && readers <= 4U);

    for (uint32_t i = 0U; i < readers; ++i)
        VICTORIOS_VERIFY_ASSERT(rw.tryLockRead());
    VICTORIOS_VERIFY_ASSERT((rw.state() & victorios::sys::kRwReaderMask) == readers);
    VICTORIOS_VERIFY_ASSERT((rw.state() & victorios::sys::kRwWriterBit) == 0U);
    VICTORIOS_VERIFY_ASSERT(!rw.tryLockWrite());

    for (uint32_t i = 0U; i < readers; ++i)
        rw.unlockRead();
    VICTORIOS_VERIFY_ASSERT(rw.state() == 0U);

    VICTORIOS_VERIFY_ASSERT(rw.tryLockWrite());
    VICTORIOS_VERIFY_ASSERT((rw.state() & victorios::sys::kRwWriterBit) != 0U);
    VICTORIOS_VERIFY_ASSERT(!rw.tryLockRead());
    VICTORIOS_VERIFY_ASSERT(!rw.tryLockWrite());
    rw.unlockWrite();
    VICTORIOS_VERIFY_ASSERT(rw.state() == 0U);
}

/// @brief Bounded model checking entry point for ServerLock.hpp.
/// @return Zero when every assertion holds.
int main()
{
    verifySpinMutex();
    verifyRwLock();

#ifdef VICTORIOS_BMC_VACUITY_PROBE
#if defined(CPROVER)
    __CPROVER_assert(0, "VANGUARD_VACUITY_PROBE");
#else
    __ESBMC_assert(0, "VANGUARD_VACUITY_PROBE");
#endif
#endif

    return 0;
}
