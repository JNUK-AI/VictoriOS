#include "victorios/hal/LocalApic.hpp"
#include "victorios/mm/Zeroize.hpp"
#include "victorios/smp/SpinLock.hpp"
#include "victorios/smp/TlbShootdown.hpp"

#include <gtest/gtest.h>

namespace {

struct MockIrqPolicy {
    static inline bool irqEnabled { true };
    static inline uint32_t saveCalls { 0U };
    static inline uint32_t restoreCalls { 0U };

    static uint64_t saveAndDisable() noexcept
    {
        ++saveCalls;
        const uint64_t saved = irqEnabled ? 0x200ULL : 0ULL;
        irqEnabled           = false;
        return saved;
    }

    static void restore(uint64_t savedFlags) noexcept
    {
        ++restoreCalls;
        irqEnabled = (savedFlags & 0x200ULL) != 0ULL;
    }

    static void reset() noexcept
    {
        irqEnabled   = true;
        saveCalls    = 0U;
        restoreCalls = 0U;
    }
};

struct MockLapicMmio {
    [[maybe_unused]] static inline uint32_t lastOffset { 0U };
    static inline uint32_t regs[256] {};

    static uint32_t read32(uintptr_t base, uint32_t offset) noexcept
    {
        (void)base;
        return regs[offset / 4U];
    }

    static void write32(uintptr_t base, uint32_t offset, uint32_t value) noexcept
    {
        (void)base;
        lastOffset        = offset;
        regs[offset / 4U] = value;
    }

    static void reset() noexcept
    {
        lastOffset = 0U;
        for (uint32_t& r : regs)
            r = 0U;
    }
};

} // namespace

TEST(SmpPrimitivesTest, LockHierarchyAndTicketSpinLocks)
{
    using victorios::smp::canAcquireLockLevel;
    using victorios::smp::IrqSpinLock;
    using victorios::smp::LockLevel;
    using victorios::smp::lockLevelBit;
    using victorios::smp::NullIrqPolicy;
    using victorios::smp::ScopedLockGuard;
    using victorios::smp::SpinLock;

    EXPECT_EQ(lockLevelBit(LockLevel::L1_ProcessTable), 1U << 0U);
    EXPECT_EQ(lockLevelBit(LockLevel::L2b_TlbShootdown), 1U << 2U);
    EXPECT_EQ(lockLevelBit(LockLevel::L7_HardwareIo), 1U << 7U);
    EXPECT_EQ(lockLevelBit(static_cast<LockLevel>(0U)), 0U);
    EXPECT_EQ(lockLevelBit(static_cast<LockLevel>(9U)), 0U);

    EXPECT_TRUE(canAcquireLockLevel(0U, LockLevel::L1_ProcessTable));
    EXPECT_TRUE(canAcquireLockLevel(lockLevelBit(LockLevel::L1_ProcessTable), LockLevel::L2_AddressSpace));
    EXPECT_TRUE(canAcquireLockLevel(lockLevelBit(LockLevel::L2_AddressSpace), LockLevel::L2b_TlbShootdown));
    EXPECT_FALSE(canAcquireLockLevel(lockLevelBit(LockLevel::L2b_TlbShootdown), LockLevel::L2_AddressSpace));
    EXPECT_FALSE(canAcquireLockLevel(lockLevelBit(LockLevel::L2_AddressSpace), LockLevel::L2_AddressSpace));
    EXPECT_FALSE(canAcquireLockLevel(lockLevelBit(LockLevel::L3_EndpointAndFutex), LockLevel::L1_ProcessTable));
    EXPECT_FALSE(canAcquireLockLevel(0U, static_cast<LockLevel>(0U)));
    EXPECT_FALSE(canAcquireLockLevel(0U, static_cast<LockLevel>(9U)));

    SpinLock<LockLevel::L1_ProcessTable> spin;
    EXPECT_EQ(spin.level(), LockLevel::L1_ProcessTable);
    EXPECT_FALSE(spin.isLocked());
    EXPECT_TRUE(spin.tryLock());
    EXPECT_TRUE(spin.isLocked());
    EXPECT_FALSE(spin.tryLock());
    spin.unlock();
    EXPECT_FALSE(spin.isLocked());

    {
        ScopedLockGuard<SpinLock<LockLevel::L1_ProcessTable>> guard(spin);
        EXPECT_TRUE(spin.isLocked());
    }
    EXPECT_FALSE(spin.isLocked());

    NullIrqPolicy::restore(NullIrqPolicy::saveAndDisable());

    MockIrqPolicy::reset();
    IrqSpinLock<LockLevel::L4_Scheduler, MockIrqPolicy> irqLock;
    EXPECT_EQ(irqLock.level(), LockLevel::L4_Scheduler);
    EXPECT_FALSE(irqLock.isLocked());
    EXPECT_TRUE(irqLock.tryLock());
    EXPECT_TRUE(irqLock.isLocked());
    EXPECT_FALSE(MockIrqPolicy::irqEnabled);
    EXPECT_FALSE(irqLock.tryLock());
    EXPECT_EQ(MockIrqPolicy::restoreCalls, 1U);
    irqLock.unlock();
    EXPECT_FALSE(irqLock.isLocked());
    EXPECT_TRUE(MockIrqPolicy::irqEnabled);

    {
        ScopedLockGuard<IrqSpinLock<LockLevel::L4_Scheduler, MockIrqPolicy>> guard(irqLock);
        EXPECT_TRUE(irqLock.isLocked());
        EXPECT_FALSE(MockIrqPolicy::irqEnabled);
    }
    EXPECT_FALSE(irqLock.isLocked());
    EXPECT_TRUE(MockIrqPolicy::irqEnabled);
}

TEST(SmpPrimitivesTest, TlbShootdownStateTransitionsAndValidation)
{
    victorios::smp::TlbShootdownState state;
    EXPECT_FALSE(state.isComplete());
    EXPECT_FALSE(state.acknowledge(1U));
    EXPECT_FALSE(state.finish());

    EXPECT_FALSE(state.begin(16U, 0xFU, 0x1000ULL, 0x2000ULL, 1ULL));
    EXPECT_FALSE(state.begin(0U, 0xFU, 0x1000ULL, 0x2001ULL, 1ULL));
    EXPECT_FALSE(state.begin(0U, 0xFU, 0x1000ULL, 0x2000ULL, 0ULL));

    EXPECT_TRUE(state.begin(0U, 0xFU, 0x4000ULL, 0x200000ULL, 2ULL));
    EXPECT_FALSE(state.begin(1U, 0xFU, 0x4000ULL, 0x200000ULL, 2ULL));
    EXPECT_EQ(state.pendingMask, 0xEU);
    EXPECT_FALSE(state.isComplete());
    EXPECT_FALSE(state.acknowledge(0U));
    EXPECT_FALSE(state.acknowledge(16U));
    EXPECT_FALSE(state.finish());

    EXPECT_TRUE(state.acknowledge(1U));
    EXPECT_FALSE(state.acknowledge(1U));
    EXPECT_TRUE(state.acknowledge(2U));
    EXPECT_TRUE(state.acknowledge(3U));
    EXPECT_TRUE(state.isComplete());
    EXPECT_TRUE(state.finish());
    EXPECT_FALSE(state.active);
    EXPECT_EQ(state.pendingMask, 0U);

    // Timeout recovery via abort() clears stuck state and permits fresh shootdowns.
    uint64_t vaOut = 0ULL;
    EXPECT_FALSE(state.targetVa(vaOut));
    EXPECT_FALSE(state.abort());
    EXPECT_TRUE(state.begin(0U, 0xFU, 0x4000ULL, 0x8000ULL, 1ULL));
    EXPECT_TRUE(state.targetVa(vaOut));
    EXPECT_EQ(vaOut, 0x8000ULL);
    EXPECT_TRUE(state.acknowledge(1U));
    EXPECT_FALSE(state.finish());
    EXPECT_TRUE(state.abort());
    EXPECT_FALSE(state.active);
    EXPECT_EQ(state.pendingMask, 0U);
    EXPECT_TRUE(state.begin(2U, 0xFU, 0x4000ULL, 0x9000ULL, 1ULL));
    EXPECT_TRUE(state.acknowledge(0U));
    EXPECT_TRUE(state.acknowledge(1U));
    EXPECT_TRUE(state.acknowledge(3U));
    EXPECT_TRUE(state.finish());
}

TEST(SmpPrimitivesTest, ZeroizeBytesPagesAndFxState)
{
    uint8_t buf[16];
    for (uint8_t& b : buf)
        b = 0xAAU;
    victorios::mm::zeroizeBytes(nullptr, 16U);
    victorios::mm::zeroizeBytes(buf, 0U);
    EXPECT_EQ(buf[0], 0xAAU);
    victorios::mm::zeroizeBytes(buf, sizeof(buf));
    for (uint8_t b : buf)
        EXPECT_EQ(b, 0U);

    alignas(16) uint8_t page[4096];
    page[0]    = 0x5AU;
    page[2048] = 0x33U;
    page[4095] = 0xA5U;
    victorios::mm::zeroizePage4K(nullptr);
    victorios::mm::zeroizePage4K(page);
    EXPECT_EQ(page[0], 0U);
    EXPECT_EQ(page[2048], 0U);
    EXPECT_EQ(page[4095], 0U);

    alignas(16) uint8_t unalignedBuf[4100];
    unalignedBuf[1]    = 0x77U;
    unalignedBuf[4096] = 0x88U;
    victorios::mm::zeroizePage4K(unalignedBuf + 1);
    EXPECT_EQ(unalignedBuf[1], 0U);
    EXPECT_EQ(unalignedBuf[4096], 0U);

    uint8_t fx[victorios::mm::kFxsaveSize];
    for (uint8_t& b : fx)
        b = 0xFFU;
    victorios::mm::zeroizeFxState(fx);
    EXPECT_EQ(fx[0], 0x7FU);
    EXPECT_EQ(fx[1], 0x03U);
    EXPECT_EQ(fx[24], 0x80U);
    EXPECT_EQ(fx[25], 0x1FU);
    EXPECT_EQ(fx[26], 0x00U);
    EXPECT_EQ(fx[27], 0x00U);
    EXPECT_EQ(fx[2], 0U);
    EXPECT_EQ(fx[511], 0U);
}

TEST(SmpPrimitivesTest, LocalApicSendsInitSipiAndFixedIpi)
{
    MockLapicMmio::reset();
    victorios::hal::LocalApic<MockLapicMmio> lapic(0U);

    lapic.sendInitIpi(3U);
    EXPECT_EQ(MockLapicMmio::regs[victorios::hal::kLapicRegIcrHigh / 4U], 3U << 24U);
    EXPECT_EQ(MockLapicMmio::regs[victorios::hal::kLapicRegIcrLow / 4U],
        victorios::hal::kLapicIcrDeliveryInit | victorios::hal::kLapicIcrLevelAssert
            | victorios::hal::kLapicIcrTriggerLevel);

    lapic.sendStartupIpi(2U, 0x08U);
    EXPECT_EQ(MockLapicMmio::regs[victorios::hal::kLapicRegIcrHigh / 4U], 2U << 24U);
    EXPECT_EQ(
        MockLapicMmio::regs[victorios::hal::kLapicRegIcrLow / 4U], victorios::hal::kLapicIcrDeliveryStartup | 0x08U);

    lapic.sendFixedIpi(1U, 0xF0U);
    EXPECT_EQ(MockLapicMmio::regs[victorios::hal::kLapicRegIcrHigh / 4U], 1U << 24U);
    EXPECT_EQ(MockLapicMmio::regs[victorios::hal::kLapicRegIcrLow / 4U], 0xF0U);
    EXPECT_FALSE(lapic.isIpiPending());

    MockLapicMmio::regs[victorios::hal::kLapicRegIcrLow / 4U] = victorios::hal::kLapicIcrDeliveryPending;
    EXPECT_TRUE(lapic.isIpiPending());
}

TEST(SmpPrimitivesTest, TlbShootdownStateExposesTargetRange)
{
    victorios::smp::TlbShootdownState state;
    uint64_t va    = 0ULL;
    uint64_t pages = 0ULL;
    uint64_t cr3   = 0ULL;
    EXPECT_FALSE(state.targetRange(va, pages, cr3));

    ASSERT_TRUE(state.begin(0U, 0xEU, 0x123000ULL, 0x400000ULL, 16ULL));
    ASSERT_TRUE(state.targetRange(va, pages, cr3));
    EXPECT_EQ(va, 0x400000ULL);
    EXPECT_EQ(pages, 16ULL);
    EXPECT_EQ(cr3, 0x123000ULL);

    EXPECT_TRUE(state.acknowledge(1U));
    EXPECT_TRUE(state.acknowledge(2U));
    EXPECT_TRUE(state.acknowledge(3U));
    EXPECT_TRUE(state.finish());
    EXPECT_FALSE(state.targetRange(va, pages, cr3));

    ASSERT_TRUE(state.begin(1U, 0xFU, 0x456000ULL, 0x800000ULL, 4ULL));
    ASSERT_TRUE(state.targetRange(va, pages, cr3));
    EXPECT_EQ(va, 0x800000ULL);
    EXPECT_EQ(pages, 4ULL);
    EXPECT_EQ(cr3, 0x456000ULL);
    EXPECT_TRUE(state.abort());
    EXPECT_FALSE(state.targetRange(va, pages, cr3));
}

TEST(SmpPrimitivesTest, TlbShootdownGenerationIgnoresStaleAcknowledgements)
{
    victorios::smp::TlbShootdownState state;
    uint64_t va    = 0ULL;
    uint64_t pages = 0ULL;
    uint64_t cr3   = 0ULL;
    uint64_t gen1  = 0ULL;

    ASSERT_TRUE(state.begin(0U, 0x6U, 0x100000ULL, 0x200000ULL, 2ULL));
    ASSERT_TRUE(state.targetRangeGen(va, pages, cr3, gen1));
    EXPECT_GT(gen1, 0ULL);
    EXPECT_FALSE(state.acknowledgeGen(1U, gen1 + 1ULL));
    EXPECT_FALSE(state.isComplete());
    EXPECT_TRUE(state.acknowledgeGen(1U, gen1));
    EXPECT_TRUE(state.acknowledgeGen(2U, gen1));
    EXPECT_TRUE(state.finish());

    uint64_t gen2 = 0ULL;
    ASSERT_TRUE(state.begin(0U, 0x2U, 0x100000ULL, 0x300000ULL, 1ULL));
    ASSERT_TRUE(state.targetRangeGen(va, pages, cr3, gen2));
    EXPECT_GT(gen2, gen1);
    EXPECT_FALSE(state.acknowledgeGen(1U, gen1));
    EXPECT_FALSE(state.isComplete());
    EXPECT_TRUE(state.acknowledgeGen(1U, gen2));
    EXPECT_TRUE(state.finish());
}

TEST(SmpPrimitivesTest, PreDisabledAndOptionalIrqSpinLockGuardsSkipFlagSaves)
{
    using victorios::smp::IrqSpinLock;
    using victorios::smp::LockLevel;
    using victorios::smp::OptionalPreDisabledLockGuard;
    using victorios::smp::ScopedPreDisabledLockGuard;

    MockIrqPolicy::reset();
    IrqSpinLock<LockLevel::L3_EndpointAndFutex, MockIrqPolicy> lock;

    lock.lockPreDisabled();
    EXPECT_TRUE(lock.isLocked());
    EXPECT_EQ(MockIrqPolicy::saveCalls, 0U);
    lock.unlockPreDisabled();
    EXPECT_FALSE(lock.isLocked());
    EXPECT_EQ(MockIrqPolicy::restoreCalls, 0U);

    {
        ScopedPreDisabledLockGuard<IrqSpinLock<LockLevel::L3_EndpointAndFutex, MockIrqPolicy>> guard(lock);
        EXPECT_TRUE(lock.isLocked());
        EXPECT_EQ(MockIrqPolicy::saveCalls, 0U);
    }
    EXPECT_FALSE(lock.isLocked());
    EXPECT_EQ(MockIrqPolicy::restoreCalls, 0U);

    {
        OptionalPreDisabledLockGuard<IrqSpinLock<LockLevel::L3_EndpointAndFutex, MockIrqPolicy>> skip(lock, false);
        EXPECT_FALSE(lock.isLocked());
    }
    EXPECT_FALSE(lock.isLocked());

    {
        OptionalPreDisabledLockGuard<IrqSpinLock<LockLevel::L3_EndpointAndFutex, MockIrqPolicy>> take(lock, true);
        EXPECT_TRUE(lock.isLocked());
        EXPECT_EQ(MockIrqPolicy::saveCalls, 0U);
    }
    EXPECT_FALSE(lock.isLocked());
    EXPECT_EQ(MockIrqPolicy::restoreCalls, 0U);
}

TEST(SmpPrimitivesTest, ThreadSafetyAnnotationsWorkWithScopedGuards)
{
    using victorios::smp::IrqSpinLock;
    using victorios::smp::LockLevel;
    using victorios::smp::ScopedLockGuard;
    using victorios::smp::ScopedPreDisabledLockGuard;

    struct GuardedState {
        IrqSpinLock<LockLevel::L4_Scheduler, MockIrqPolicy> lock {};
        uint64_t counter VICTORIOS_GUARDED_BY(lock) { 0ULL };

        void incrementLocked() noexcept VICTORIOS_REQUIRES(lock)
        {
            ++counter;
        }
    };

    MockIrqPolicy::reset();
    GuardedState state {};
    {
        ScopedLockGuard guard(state.lock);
        state.incrementLocked();
    }
    {
        ScopedPreDisabledLockGuard guard(state.lock);
        state.incrementLocked();
    }
    {
        ScopedLockGuard guard(state.lock);
        EXPECT_EQ(state.counter, 2ULL);
    }
}
