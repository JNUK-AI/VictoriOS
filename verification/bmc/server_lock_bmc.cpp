// @esbmc-extra-flags: --unwind 6
#include "victorios/sys/ServerLock.hpp"

#include <stdint.h>

extern "C" {
/// @brief Symbolic unsigned 32-bit integer supplied by the model checker.
/// @return Nondeterministic 32-bit value.
uint32_t __VERIFIER_nondet_uint(void);
void __ESBMC_assume(bool);
void __ESBMC_assert(bool, const char*);
}

/// @brief Constrain symbolic execution to paths where condition holds.
#define VICTORIOS_VERIFY_ASSUME(condition) __ESBMC_assume(static_cast<bool>(condition))
/// @brief Assert that condition holds on every feasible execution path.
#define VICTORIOS_VERIFY_ASSERT(condition) __ESBMC_assert(static_cast<bool>(condition), #condition)

/// @brief Verify UserSpinMutex mutual exclusion and clean lock/unlock transitions.
static void verifySpinMutex()
{
    victorios::sys::UserSpinMutex<> mtx;
    VICTORIOS_VERIFY_ASSERT(mtx.state() == 0U);
    VICTORIOS_VERIFY_ASSERT(mtx.tryLock());
    VICTORIOS_VERIFY_ASSERT(mtx.state() == 1U);
    VICTORIOS_VERIFY_ASSERT(!mtx.tryLock());
    mtx.unlock();
    VICTORIOS_VERIFY_ASSERT(mtx.state() == 0U);

    const uint32_t rounds = __VERIFIER_nondet_uint();
    VICTORIOS_VERIFY_ASSUME((rounds >= 1U) && (rounds <= 3U));
    for (uint32_t i = 0U; i < 3U; ++i) {
        if (i < rounds) {
            mtx.lock();
            VICTORIOS_VERIFY_ASSERT(mtx.state() != 0U);
            mtx.unlock();
            VICTORIOS_VERIFY_ASSERT(mtx.state() == 0U);
        }
    }
}

/// @brief Verify UserRwLock reader sharing, blocking `lockRead`/`lockWrite`, and strict exclusion.
static void verifyRwLock()
{
    victorios::sys::UserRwLock<> rw;
    const uint32_t readers = __VERIFIER_nondet_uint();
    VICTORIOS_VERIFY_ASSUME((readers >= 1U) && (readers <= 3U));

    for (uint32_t i = 0U; i < 3U; ++i) {
        if (i < readers) {
            rw.lockRead();
        }
    }
    VICTORIOS_VERIFY_ASSERT((rw.state() & victorios::sys::kRwReaderMask) == readers);
    VICTORIOS_VERIFY_ASSERT((rw.state() & victorios::sys::kRwWriterBit) == 0U);
    VICTORIOS_VERIFY_ASSERT(!rw.tryLockWrite());

    for (uint32_t i = 0U; i < 3U; ++i) {
        if (i < readers) {
            rw.unlockRead();
        }
    }
    VICTORIOS_VERIFY_ASSERT(rw.state() == 0U);

    rw.lockWrite();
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
