#include "victorios/smp/SpinLock.hpp"

#include <stddef.h>
#include <stdint.h>

extern "C" uint32_t __VERIFIER_nondet_uint(void);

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

/// @brief Mock interrupt policy tracking disable and restore transitions.
struct BmcIrqPolicy {
    /// @brief Simulated CPU interrupt enable flag.
    static inline bool enabled { true };

    /// @brief Save and clear the simulated interrupt flag.
    /// @return Previous interrupt flag encoded as `0x200` or `0`.
    static uint64_t saveAndDisable() noexcept
    {
        const uint64_t saved = enabled ? 0x200ULL : 0ULL;
        enabled = false;
        return saved;
    }

    /// @brief Restore the simulated interrupt flag.
    /// @param savedFlags Previously saved interrupt flag word.
    static void restore(uint64_t savedFlags) noexcept
    {
        enabled = (savedFlags & 0x200ULL) != 0ULL;
    }
};

/// @brief Bounded model checking entry point for SpinLock.hpp.
/// @return Zero when every assertion holds.
int main()
{
    using victorios::smp::canAcquireLockLevel;
    using victorios::smp::IrqSpinLock;
    using victorios::smp::LockLevel;
    using victorios::smp::lockLevelBit;
    using victorios::smp::ScopedLockGuard;
    using victorios::smp::SpinLock;

    VICTORIOS_VERIFY_ASSERT(canAcquireLockLevel(0U, LockLevel::L1_ProcessTable));
    VICTORIOS_VERIFY_ASSERT(
        canAcquireLockLevel(lockLevelBit(LockLevel::L1_ProcessTable), LockLevel::L2_AddressSpace));
    VICTORIOS_VERIFY_ASSERT(
        !canAcquireLockLevel(lockLevelBit(LockLevel::L2_AddressSpace), LockLevel::L2_AddressSpace));
    VICTORIOS_VERIFY_ASSERT(
        !canAcquireLockLevel(lockLevelBit(LockLevel::L4_Scheduler), LockLevel::L2_AddressSpace));

    // Symbolic hierarchy check: acquiring a held or lower level is always denied.
    const uint32_t symHeld = __VERIFIER_nondet_uint();
    const uint32_t l2Bit = lockLevelBit(LockLevel::L2_AddressSpace);
    if ((symHeld & l2Bit) != 0U)
        VICTORIOS_VERIFY_ASSERT(!canAcquireLockLevel(symHeld, LockLevel::L2_AddressSpace));

    SpinLock<LockLevel::L1_ProcessTable> spin;
    VICTORIOS_VERIFY_ASSERT(!spin.isLocked());
    VICTORIOS_VERIFY_ASSERT(spin.tryLock());
    VICTORIOS_VERIFY_ASSERT(spin.isLocked());
    VICTORIOS_VERIFY_ASSERT(!spin.tryLock());
    spin.unlock();
    VICTORIOS_VERIFY_ASSERT(!spin.isLocked());

    BmcIrqPolicy::enabled = true;
    IrqSpinLock<LockLevel::L4_Scheduler, BmcIrqPolicy> irqLock;
    {
        ScopedLockGuard<IrqSpinLock<LockLevel::L4_Scheduler, BmcIrqPolicy>> guard(irqLock);
        VICTORIOS_VERIFY_ASSERT(irqLock.isLocked());
        VICTORIOS_VERIFY_ASSERT(!BmcIrqPolicy::enabled);
    }
    VICTORIOS_VERIFY_ASSERT(!irqLock.isLocked());
    VICTORIOS_VERIFY_ASSERT(BmcIrqPolicy::enabled);

#ifdef VICTORIOS_BMC_VACUITY_PROBE
#if defined(CPROVER)
    __CPROVER_assert(0, "VANGUARD_VACUITY_PROBE");
#else
    __ESBMC_assert(0, "VANGUARD_VACUITY_PROBE");
#endif
#endif

    return 0;
}
