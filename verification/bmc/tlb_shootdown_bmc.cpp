#include "victorios/smp/TlbShootdown.hpp"

#include <stddef.h>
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

/// @brief Verify TlbShootdownState fail-closed guards and completion protocol.
static void verifyShootdown()
{
    victorios::smp::TlbShootdownState state;
    VICTORIOS_VERIFY_ASSERT(!state.isComplete());
    VICTORIOS_VERIFY_ASSERT(!state.finish());
    VICTORIOS_VERIFY_ASSERT(!state.acknowledge(1U));

    VICTORIOS_VERIFY_ASSERT(!state.begin(16U, 0xFU, 0x1000ULL, 0x4000ULL, 1ULL));
    VICTORIOS_VERIFY_ASSERT(!state.begin(0U, 0xFU, 0x1000ULL, 0x4001ULL, 1ULL));
    VICTORIOS_VERIFY_ASSERT(!state.begin(0U, 0xFU, 0x1000ULL, 0x4000ULL, 0ULL));

    const uint32_t initiator = __VERIFIER_nondet_uint();
    VICTORIOS_VERIFY_ASSUME(initiator < 4U);
    VICTORIOS_VERIFY_ASSERT(state.begin(initiator, 0xFU, 0x4000ULL, 0x200000ULL, 2ULL));
    VICTORIOS_VERIFY_ASSERT((state.pendingMask & (1U << initiator)) == 0U);
    VICTORIOS_VERIFY_ASSERT(!state.finish());

    // Re-entrant begin fails closed.
    VICTORIOS_VERIFY_ASSERT(!state.begin(0U, 0xFU, 0x4000ULL, 0x200000ULL, 1ULL));

    for (uint32_t cpu = 0U; cpu < 4U; ++cpu) {
        if (cpu != initiator)
            VICTORIOS_VERIFY_ASSERT(state.acknowledge(cpu));
    }

    VICTORIOS_VERIFY_ASSERT(state.isComplete());
    VICTORIOS_VERIFY_ASSERT(state.finish());
    VICTORIOS_VERIFY_ASSERT(!state.active);

    // Timeout recovery via abort() clears active state and allows reuse.
    uint64_t vaOut = 0ULL;
    uint64_t pagesOut = 0ULL;
    uint64_t cr3Out = 0ULL;
    VICTORIOS_VERIFY_ASSERT(!state.targetVa(vaOut));
    VICTORIOS_VERIFY_ASSERT(!state.targetRange(vaOut, pagesOut, cr3Out));
    VICTORIOS_VERIFY_ASSERT(!state.abort());
    VICTORIOS_VERIFY_ASSERT(state.begin(initiator, 0xFU, 0x4000ULL, 0x8000ULL, 3ULL));
    VICTORIOS_VERIFY_ASSERT(state.targetVa(vaOut));
    VICTORIOS_VERIFY_ASSERT(vaOut == 0x8000ULL);
    VICTORIOS_VERIFY_ASSERT(state.targetRange(vaOut, pagesOut, cr3Out));
    VICTORIOS_VERIFY_ASSERT(vaOut == 0x8000ULL);
    VICTORIOS_VERIFY_ASSERT(pagesOut == 3ULL);
    VICTORIOS_VERIFY_ASSERT(cr3Out == 0x4000ULL);
    VICTORIOS_VERIFY_ASSERT(!state.finish());
    VICTORIOS_VERIFY_ASSERT(state.abort());
    VICTORIOS_VERIFY_ASSERT(!state.active);
    VICTORIOS_VERIFY_ASSERT(state.pendingMask == 0U);
}

/// @brief Bounded model checking entry point for TlbShootdown.hpp.
/// @return Zero when every assertion holds.
int main()
{
    verifyShootdown();

#ifdef VICTORIOS_BMC_VACUITY_PROBE
#if defined(CPROVER)
    __CPROVER_assert(0, "VANGUARD_VACUITY_PROBE");
#else
    __ESBMC_assert(0, "VANGUARD_VACUITY_PROBE");
#endif
#endif

    return 0;
}
