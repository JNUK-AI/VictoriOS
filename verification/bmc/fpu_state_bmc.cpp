#include "victorios/mm/Zeroize.hpp"
#include "victorios/sched/Thread.hpp"

#include <stddef.h>
#include <stdint.h>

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
    victorios::sched::ThreadControlBlock tcb;
    VICTORIOS_VERIFY_ASSERT(sizeof(tcb.fxState) == victorios::mm::kFxsaveSize);
    VICTORIOS_VERIFY_ASSERT(alignof(victorios::sched::ThreadControlBlock) >= 16U);
    VICTORIOS_VERIFY_ASSERT(
        (offsetof(victorios::sched::ThreadControlBlock, fxState) % 16U) == 0U);
    VICTORIOS_VERIFY_ASSERT(!tcb.hasFxState);

    tcb.fxState[0] = 0xFFU;
    tcb.fxState[24] = 0xAAU;
    tcb.fxState[511] = 0x55U;
    victorios::mm::zeroizeFxState(tcb.fxState);

    VICTORIOS_VERIFY_ASSERT(tcb.fxState[0] == 0x7FU);
    VICTORIOS_VERIFY_ASSERT(tcb.fxState[1] == 0x03U);
    VICTORIOS_VERIFY_ASSERT(tcb.fxState[24] == 0x80U);
    VICTORIOS_VERIFY_ASSERT(tcb.fxState[25] == 0x1FU);
    VICTORIOS_VERIFY_ASSERT(tcb.fxState[511] == 0U);

#ifdef VICTORIOS_BMC_VACUITY_PROBE
    VICTORIOS_VERIFY_ASSERT(false);
#endif

    return 0;
}
