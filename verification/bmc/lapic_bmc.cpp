#include "victorios/hal/LocalApic.hpp"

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

/// @brief Minimal register recorder satisfying MmioDevice for LocalApic checks.
struct MockLapicMmio {
    /// @brief Recorded ICR high value.
    static inline uint32_t icrHigh { 0U };
    /// @brief Recorded ICR low value.
    static inline uint32_t icrLow { 0U };
    /// @brief Recorded SVR value.
    static inline uint32_t svr { 0U };

    /// @brief Read a mocked LAPIC register.
    /// @param base Unused base address.
    /// @param offset Register byte offset.
    /// @return Recorded register value.
    static uint32_t read32(uintptr_t base, uint32_t offset) noexcept
    {
        (void)base;
        if (offset == victorios::hal::kLapicRegIcrLow)
            return icrLow;
        if (offset == victorios::hal::kLapicRegIcrHigh)
            return icrHigh;
        if (offset == victorios::hal::kLapicRegSpurious)
            return svr;
        return 0U;
    }

    /// @brief Write a mocked LAPIC register.
    /// @param base Unused base address.
    /// @param offset Register byte offset.
    /// @param value Value written to the register.
    static void write32(uintptr_t base, uint32_t offset, uint32_t value) noexcept
    {
        (void)base;
        if (offset == victorios::hal::kLapicRegIcrLow)
            icrLow = value;
        else if (offset == victorios::hal::kLapicRegIcrHigh)
            icrHigh = value;
        else if (offset == victorios::hal::kLapicRegSpurious)
            svr = value;
    }
};

/// @brief Bounded model checking entry point for LocalApic.hpp INIT/SIPI/IPI encoding.
/// @return Zero when every assertion holds.
int main()
{
    const uint8_t destApic = __VERIFIER_nondet_uchar();
    const uint8_t pageVec = __VERIFIER_nondet_uchar();
    const uint8_t ipiVec = __VERIFIER_nondet_uchar();

    victorios::hal::LocalApic<MockLapicMmio> lapic(0U);
    lapic.initialize(0xFFU);
    VICTORIOS_VERIFY_ASSERT(MockLapicMmio::svr == (victorios::hal::kLapicSpuriousEnableBit | 0xFFU));

    lapic.sendInitIpi(destApic);
    VICTORIOS_VERIFY_ASSERT((MockLapicMmio::icrHigh >> 24U) == destApic);
    VICTORIOS_VERIFY_ASSERT(
        MockLapicMmio::icrLow
        == (victorios::hal::kLapicIcrDeliveryInit | victorios::hal::kLapicIcrLevelAssert
            | victorios::hal::kLapicIcrTriggerLevel));

    lapic.sendStartupIpi(destApic, pageVec);
    VICTORIOS_VERIFY_ASSERT((MockLapicMmio::icrHigh >> 24U) == destApic);
    VICTORIOS_VERIFY_ASSERT(
        MockLapicMmio::icrLow == (victorios::hal::kLapicIcrDeliveryStartup | pageVec));

    lapic.sendFixedIpi(destApic, ipiVec);
    VICTORIOS_VERIFY_ASSERT((MockLapicMmio::icrHigh >> 24U) == destApic);
    VICTORIOS_VERIFY_ASSERT(MockLapicMmio::icrLow == ipiVec);

#ifdef VICTORIOS_BMC_VACUITY_PROBE
#if defined(CPROVER)
    __CPROVER_assert(0, "VANGUARD_VACUITY_PROBE");
#else
    __ESBMC_assert(0, "VANGUARD_VACUITY_PROBE");
#endif
#endif

    return 0;
}
