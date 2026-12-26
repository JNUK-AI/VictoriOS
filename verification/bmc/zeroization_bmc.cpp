#include "victorios/mm/Zeroize.hpp"
#include "victorios/types/Freestanding.hpp"
#include "victorios/types/Ownership.hpp"

#include <stddef.h>
#include <stdint.h>

extern "C" {
/// @brief Symbolic unsigned 8-bit integer supplied by the model checker.
/// @return Nondeterministic 8-bit value.
uint8_t __VERIFIER_nondet_uchar(void);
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

/// @brief Bounded model checking entry point for Zeroize.hpp.
/// @return Zero when every assertion holds.
int main()
{
    uint8_t buf[8];
    for (size_t i = 0U; i < 8U; ++i)
        buf[i] = __VERIFIER_nondet_uchar();

    victorios::mm::zeroizeBytes(nullptr, 8U);
    victorios::mm::zeroizeBytes(buf, 0U);
    victorios::mm::zeroizeBytes(buf, sizeof(buf));
    for (size_t i = 0U; i < 8U; ++i)
        VICTORIOS_VERIFY_ASSERT(buf[i] == 0U);

    uint8_t fx[victorios::mm::kFxsaveSize] { };
    fx[0] = __VERIFIER_nondet_uchar();
    fx[24] = __VERIFIER_nondet_uchar();
    fx[511] = __VERIFIER_nondet_uchar();
    victorios::mm::zeroizeFxState(fx);

    VICTORIOS_VERIFY_ASSERT(fx[0] == 0x7FU);
    VICTORIOS_VERIFY_ASSERT(fx[1] == 0x03U);
    VICTORIOS_VERIFY_ASSERT(fx[24] == 0x80U);
    VICTORIOS_VERIFY_ASSERT(fx[25] == 0x1FU);
    VICTORIOS_VERIFY_ASSERT(fx[26] == 0U);
    VICTORIOS_VERIFY_ASSERT(fx[27] == 0U);
    VICTORIOS_VERIFY_ASSERT(fx[511] == 0U);

    const victorios::types::Span<uint8_t> sp(buf, sizeof(buf));
    VICTORIOS_VERIFY_ASSERT(sp.size() == 8U && !sp.empty());
    bool cleaned = false;
    {
        auto guard = victorios::types::makeScopeExit([&]() noexcept { cleaned = true; });
        (void)guard;
    }
    VICTORIOS_VERIFY_ASSERT(cleaned);

#ifdef VICTORIOS_BMC_VACUITY_PROBE
#if defined(CPROVER)
    __CPROVER_assert(0, "VANGUARD_VACUITY_PROBE");
#else
    __ESBMC_assert(0, "VANGUARD_VACUITY_PROBE");
#endif
#endif

    return 0;
}
