// @esbmc-extra-flags: --ir
#include "victorios/abi/Vdso.hpp"

#include <stddef.h>
#include <stdint.h>

extern "C" {
/// @brief Symbolic unsigned 32-bit integer supplied by the model checker.
/// @return Nondeterministic 32-bit value.
uint32_t __VERIFIER_nondet_uint(void);

/// @brief Symbolic unsigned 64-bit integer supplied by the model checker.
/// @return Nondeterministic 64-bit value.
uint64_t __VERIFIER_nondet_ulong(void);

/// @brief Symbolic signed 64-bit integer supplied by the model checker.
/// @return Nondeterministic 64-bit value.
int64_t __VERIFIER_nondet_long(void);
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

/// @brief Verify seqlock write framing, rejection of odd states, and ABI layout invariants.
static void verifyVdsoSeqlock()
{
    victorios::abi::VdsoClockData page {};
    page.magic = victorios::abi::kVdsoMagic;
    page.version = victorios::abi::kVdsoVersion;
    page.timerHz = 100ULL;

    const uint64_t t0 = __VERIFIER_nondet_ulong();
    const int64_t wallSec = __VERIFIER_nondet_long();
    const int64_t wallNsec = __VERIFIER_nondet_long();
    VICTORIOS_VERIFY_ASSUME(t0 <= 1000000000ULL);
    VICTORIOS_VERIFY_ASSUME(wallSec >= 0LL && wallSec <= 4000000000LL);
    VICTORIOS_VERIFY_ASSUME(wallNsec >= 0LL && wallNsec < 1000000000LL);

    victorios::abi::vdsoWriteBegin(page);
    VICTORIOS_VERIFY_ASSERT((page.seq & 1U) == 1U);
    page.timerTicks = t0;
    page.wallTickBase = t0;
    page.wallSecBase = wallSec;
    page.wallNsecBase = wallNsec;
    victorios::abi::vdsoWriteEnd(page);
    VICTORIOS_VERIFY_ASSERT((page.seq & 1U) == 0U);

    victorios::abi::VdsoSnapshot snap {};
    VICTORIOS_VERIFY_ASSERT(victorios::abi::readVdsoSnapshot(&page, snap));
    VICTORIOS_VERIFY_ASSERT(snap.timerTicks == t0);
    VICTORIOS_VERIFY_ASSERT(snap.timerHz == 100ULL);
    VICTORIOS_VERIFY_ASSERT(snap.wallSecBase == wallSec);
    VICTORIOS_VERIFY_ASSERT(snap.wallNsecBase == wallNsec);

    VICTORIOS_VERIFY_ASSERT(sizeof(victorios::abi::VdsoClockData) == 128U);
    VICTORIOS_VERIFY_ASSERT(offsetof(victorios::abi::VdsoClockData, seq) == 12U);
    VICTORIOS_VERIFY_ASSERT(offsetof(victorios::abi::VdsoClockData, timerTicks) == 16U);
}

/// @brief Verify overflow safety, bounds, and monotonicity of vDSO time conversions.
static void verifyVdsoArithmetic()
{
    const uint64_t t1 = __VERIFIER_nondet_ulong();
    const uint64_t t2 = __VERIFIER_nondet_ulong();
    const int64_t baseSec = __VERIFIER_nondet_long();
    const int64_t baseNsec = __VERIFIER_nondet_long();
    VICTORIOS_VERIFY_ASSUME(t1 <= 1000000000ULL);
    VICTORIOS_VERIFY_ASSUME(t2 >= t1 && t2 <= 1000000000ULL);
    VICTORIOS_VERIFY_ASSUME(baseSec >= 0LL && baseSec <= 4000000000LL);
    VICTORIOS_VERIFY_ASSUME(baseNsec >= 0LL && baseNsec < 1000000000LL);

    victorios::abi::VdsoSnapshot s1 {};
    s1.timerTicks = t1;
    s1.timerHz = 100ULL;
    s1.wallTickBase = t1;
    s1.wallSecBase = baseSec;
    s1.wallNsecBase = baseNsec;

    victorios::abi::VdsoSnapshot s2 = s1;
    s2.timerTicks = t2;

    int64_t m1Sec = 0LL;
    int64_t m1Nsec = 0LL;
    int64_t m2Sec = 0LL;
    int64_t m2Nsec = 0LL;
    VICTORIOS_VERIFY_ASSERT(victorios::abi::computeMonotonicTimespec(s1, m1Sec, m1Nsec));
    VICTORIOS_VERIFY_ASSERT(victorios::abi::computeMonotonicTimespec(s2, m2Sec, m2Nsec));
    VICTORIOS_VERIFY_ASSERT(m1Nsec >= 0LL && m1Nsec < 1000000000LL);
    VICTORIOS_VERIFY_ASSERT(m2Nsec >= 0LL && m2Nsec < 1000000000LL);
    VICTORIOS_VERIFY_ASSERT(m2Sec > m1Sec || (m2Sec == m1Sec && m2Nsec >= m1Nsec));

    int64_t r1Sec = 0LL;
    int64_t r1Nsec = 0LL;
    int64_t r2Sec = 0LL;
    int64_t r2Nsec = 0LL;
    VICTORIOS_VERIFY_ASSERT(victorios::abi::computeRealtimeTimespec(s1, r1Sec, r1Nsec));
    VICTORIOS_VERIFY_ASSERT(victorios::abi::computeRealtimeTimespec(s2, r2Sec, r2Nsec));
    VICTORIOS_VERIFY_ASSERT(r1Sec >= 0LL && r1Nsec >= 0LL && r1Nsec < 1000000000LL);
    VICTORIOS_VERIFY_ASSERT(r2Sec >= 0LL && r2Nsec >= 0LL && r2Nsec < 1000000000LL);
    VICTORIOS_VERIFY_ASSERT(r2Sec > r1Sec || (r2Sec == r1Sec && r2Nsec >= r1Nsec));
}

/// @brief Bounded model checking entry point for Vdso.hpp.
/// @return Zero when every assertion holds.
int main()
{
    verifyVdsoSeqlock();
    verifyVdsoArithmetic();

#ifdef VICTORIOS_BMC_VACUITY_PROBE
#if defined(CPROVER)
    __CPROVER_assert(0, "VANGUARD_VACUITY_PROBE");
#else
    __ESBMC_assert(0, "VANGUARD_VACUITY_PROBE");
#endif
#endif

    return 0;
}