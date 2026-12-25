#include "victorios/mm/Zeroize.hpp"
#include "victorios/sched/Thread.hpp"

#include <stddef.h>
#include <stdint.h>

extern "C" uint8_t __VERIFIER_nondet_uchar(void);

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

/// @brief Bounded model checking entry point for eager FXSAVE state layout and sanitization.
/// @return Zero when every assertion holds.
int main()
{
    static victorios::sched::ThreadControlBlock tcb;
    VICTORIOS_VERIFY_ASSERT(sizeof(tcb.fxState) == victorios::mm::kFxsaveSize);
    VICTORIOS_VERIFY_ASSERT(alignof(victorios::sched::ThreadControlBlock) >= 16U);
    VICTORIOS_VERIFY_ASSERT(
        (offsetof(victorios::sched::ThreadControlBlock, fxState) % 16U) == 0U);
    VICTORIOS_VERIFY_ASSERT(!tcb.hasFxState);

    uint8_t fxBuf[victorios::mm::kFxsaveSize] { };
    fxBuf[0] = __VERIFIER_nondet_uchar();
    fxBuf[24] = __VERIFIER_nondet_uchar();
    fxBuf[511] = __VERIFIER_nondet_uchar();
    victorios::mm::zeroizeFxState(fxBuf);

    VICTORIOS_VERIFY_ASSERT(fxBuf[0] == 0x7FU);
    VICTORIOS_VERIFY_ASSERT(fxBuf[1] == 0x03U);
    VICTORIOS_VERIFY_ASSERT(fxBuf[24] == 0x80U);
    VICTORIOS_VERIFY_ASSERT(fxBuf[25] == 0x1FU);
    VICTORIOS_VERIFY_ASSERT(fxBuf[511] == 0U);

#ifdef VICTORIOS_BMC_VACUITY_PROBE
#if defined(CPROVER)
    __CPROVER_assert(0, "VANGUARD_VACUITY_PROBE");
#else
    __ESBMC_assert(0, "VANGUARD_VACUITY_PROBE");
#endif
#endif

    return 0;
}
