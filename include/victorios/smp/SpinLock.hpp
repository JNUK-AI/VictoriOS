#pragma once

#include "victorios/types/Freestanding.hpp"

#include <stddef.h>
#include <stdint.h>

/// @brief Symmetric Multiprocessing (`SMP`) synchronisation and shootdown primitives.
namespace victorios::smp {

/// @brief Global kernel lock hierarchy levels preventing deadlock across CPU cores.
enum class LockLevel : uint8_t {
    /// @brief Level 1 lock protecting process tables.
    L1_ProcessTable = 1U,
    /// @brief Level 2 lock protecting address spaces and page tables.
    L2_AddressSpace = 2U,
    /// @brief Level 3 lock protecting synchronous IPC endpoints and futex queues.
    L3_EndpointAndFutex = 3U,
    /// @brief Level 4 lock protecting scheduler run queues.
    L4_Scheduler = 4U,
    /// @brief Level 5 lock protecting the dynamic kernel heap.
    L5_KernelHeap = 5U,
    /// @brief Level 6 lock protecting the physical frame allocator.
    L6_PhysicalAllocator = 6U,
    /// @brief Level 7 lock protecting low-level hardware IO registers.
    L7_HardwareIo = 7U
};

/// @brief Return the bitmask bit representing a single lock hierarchy level.
/// @param level Lock hierarchy level in `L1..L7`.
/// @return Bitmask with bit `(level - 1)` set.
constexpr uint32_t lockLevelBit(LockLevel level) noexcept
{
    const uint8_t raw = static_cast<uint8_t>(level);
    if ((raw < 1U) || (raw > 7U))
        return 0U;
    return 1U << static_cast<uint32_t>(raw - 1U);
}

/// @brief Check whether acquiring `target` preserves strict ascending lock order.
/// @param heldMask Bitmask of lock levels currently held by this CPU.
/// @param target Candidate lock level to acquire next.
/// @return True when no held lock has level greater than or equal to `target`.
constexpr bool canAcquireLockLevel(uint32_t heldMask, LockLevel target) noexcept
{
    const uint8_t raw = static_cast<uint8_t>(target);
    if ((raw < 1U) || (raw > 7U))
        return false;
    return (heldMask >> static_cast<uint32_t>(raw - 1U)) == 0U;
}

/// @brief Policy concept for saving, disabling, and restoring CPU interrupt flags.
template <typename T>
concept IrqStatePolicy = requires(uint64_t savedFlags) {
    { T::saveAndDisable() } -> victorios::types::SameAs<uint64_t>;
    { T::restore(savedFlags) } -> victorios::types::SameAs<void>;
};

/// @brief Host-testable no-op interrupt state policy returning zero flags.
struct NullIrqPolicy {
    /// @brief Return zero without modifying hardware interrupt state.
    /// @return Dummy saved flags value zero.
    static uint64_t saveAndDisable() noexcept
    {
        return 0ULL;
    }

    /// @brief Ignore saved flags without modifying hardware interrupt state.
    /// @param savedFlags Unused flags value.
    static void restore(uint64_t savedFlags) noexcept
    {
        (void)savedFlags;
    }
};

static_assert(IrqStatePolicy<NullIrqPolicy>, "NullIrqPolicy must satisfy IrqStatePolicy");

/// @brief Fair ticket spinlock tagged with a compile-time global lock hierarchy level.
/// @tparam Level Lock hierarchy level from `LockLevel`.
template <LockLevel Level> class SpinLock {
public:
    /// @brief Construct an unlocked ticket spinlock.
    constexpr SpinLock() noexcept = default;

    /// @brief Disable copy construction for synchronisation primitives.
    // misra-cpp23-exempt: MISRA-M23-014 (constexpr-cpp23) - copy constructor of class template cannot be explicit
    SpinLock(const SpinLock&) = delete;
    /// @brief Disable copy assignment for synchronisation primitives.
    SpinLock& operator=(const SpinLock&) = delete;

    /// @brief Acquire the ticket spinlock in strict First-In-First-Out (`FIFO`) arrival order.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates m_nextTicket via atomic builtin
    void lock() noexcept
    {
        const uint32_t myTicket = __atomic_fetch_add(&m_nextTicket, 1U, __ATOMIC_RELAXED);
        while (__atomic_load_n(&m_servingTicket, __ATOMIC_ACQUIRE) != myTicket) {
#if defined(__x86_64__)
            __asm__ volatile("pause" ::: "memory");
#endif
        }
    }

    /// @brief Attempt to acquire the spinlock without blocking.
    /// @return True when the lock moved from unlocked to held.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates m_nextTicket via atomic builtin
    bool tryLock() noexcept
    {
        uint32_t serving  = __atomic_load_n(&m_servingTicket, __ATOMIC_ACQUIRE);
        uint32_t expected = serving;
        return __atomic_compare_exchange_n(
            &m_nextTicket, &expected, serving + 1U, false, __ATOMIC_ACQUIRE, __ATOMIC_RELAXED);
    }

    /// @brief Release the ticket spinlock and advance to the next waiting ticket.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates m_servingTicket via atomic builtin
    void unlock() noexcept
    {
        const uint32_t next = __atomic_load_n(&m_servingTicket, __ATOMIC_RELAXED) + 1U;
        __atomic_store_n(&m_servingTicket, next, __ATOMIC_RELEASE);
    }

    /// @brief Query whether any CPU currently holds this spinlock.
    /// @return True when next ticket differs from serving ticket.
    bool isLocked() const noexcept
    {
        return __atomic_load_n(&m_nextTicket, __ATOMIC_ACQUIRE) != __atomic_load_n(&m_servingTicket, __ATOMIC_ACQUIRE);
    }

    /// @brief Return the compile-time lock hierarchy level of this spinlock.
    /// @return Associated `LockLevel` value.
    static constexpr LockLevel level() noexcept
    {
        return Level;
    }

private:
    /// @brief Monotonic ticket counter assigned to arriving acquirers.
    uint32_t m_nextTicket { 0U };
    /// @brief Ticket number currently authorised to hold the lock.
    uint32_t m_servingTicket { 0U };
};

/// @brief Interrupt-safe ticket spinlock disabling local interrupts while held.
/// @tparam Level Lock hierarchy level from `LockLevel`.
/// @tparam IrqPolicy Interrupt save/restore backend satisfying `IrqStatePolicy`.
template <LockLevel Level, IrqStatePolicy IrqPolicy = NullIrqPolicy> class IrqSpinLock {
public:
    /// @brief Construct an unlocked interrupt-safe ticket spinlock.
    constexpr IrqSpinLock() noexcept = default;

    /// @brief Disable copy construction for interrupt-safe spinlocks.
    // misra-cpp23-exempt: MISRA-M23-014 (constexpr-cpp23) - copy constructor of class template cannot be explicit
    IrqSpinLock(const IrqSpinLock&) = delete;
    /// @brief Disable copy assignment for interrupt-safe spinlocks.
    IrqSpinLock& operator=(const IrqSpinLock&) = delete;

    /// @brief Disable local interrupts and acquire the underlying ticket spinlock.
    void lock() noexcept
    {
        const uint64_t flags = IrqPolicy::saveAndDisable();
        m_lock.lock();
        m_savedIrqFlags = flags;
    }

    /// @brief Disable local interrupts and attempt one non-blocking acquisition.
    /// @return True when acquired; restores interrupts immediately on failure.
    bool tryLock() noexcept
    {
        const uint64_t flags = IrqPolicy::saveAndDisable();
        if (m_lock.tryLock()) {
            m_savedIrqFlags = flags;
            return true;
        }
        IrqPolicy::restore(flags);
        return false;
    }

    /// @brief Release the ticket spinlock and restore the saved interrupt state.
    void unlock() noexcept
    {
        const uint64_t flags = m_savedIrqFlags;
        m_savedIrqFlags      = 0ULL;
        m_lock.unlock();
        IrqPolicy::restore(flags);
    }

    /// @brief Query whether any CPU currently holds this interrupt-safe spinlock.
    /// @return True when the underlying spinlock is held.
    bool isLocked() const noexcept
    {
        return m_lock.isLocked();
    }

    /// @brief Return the compile-time lock hierarchy level of this spinlock.
    /// @return Associated `LockLevel` value.
    static constexpr LockLevel level() noexcept
    {
        return Level;
    }

private:
    /// @brief Underlying ticket spinlock providing mutual exclusion across cores.
    SpinLock<Level> m_lock { };
    /// @brief Saved interrupt flags restored upon `unlock()`.
    uint64_t m_savedIrqFlags { 0ULL };
};

/// @brief Non-copyable Resource Acquisition Is Initialisation (`RAII`) scope guard.
/// @tparam Lock Lock type exposing `lock()` and `unlock()`.
// misra-cpp23-exempt: MISRA-M23-018 (constexpr-cpp23) - class template declares all five special members
template <typename Lock> class ScopedLockGuard {
public:
    /// @brief Acquire `lock` immediately on scope entry.
    /// @param lock Reference to the spinlock managed by this guard.
    explicit ScopedLockGuard(Lock& lock) noexcept
        : m_lock(lock)
    {
        m_lock.lock();
    }

    /// @brief Release the managed lock on scope exit.
    ~ScopedLockGuard() noexcept
    {
        m_lock.unlock();
    }

    /// @brief Disable copy construction for RAII lock guards.
    // misra-cpp23-exempt: MISRA-M23-014 (constexpr-cpp23) - copy constructor of class template cannot be explicit
    ScopedLockGuard(const ScopedLockGuard&) = delete;
    /// @brief Disable copy assignment for RAII lock guards.
    ScopedLockGuard& operator=(const ScopedLockGuard&) = delete;
    /// @brief Disable move construction for RAII lock guards.
    // misra-cpp23-exempt: MISRA-M23-014 (constexpr-cpp23) - move constructor of class template cannot be explicit
    ScopedLockGuard(ScopedLockGuard&&) = delete;
    /// @brief Disable move assignment for RAII lock guards.
    ScopedLockGuard& operator=(ScopedLockGuard&&) = delete;

private:
    /// @brief Reference to the acquired spinlock.
    Lock& m_lock;
};

} // namespace victorios::smp
