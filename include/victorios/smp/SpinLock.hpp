#pragma once

#include "victorios/types/Freestanding.hpp"

#include <stddef.h>
#include <stdint.h>

#if !defined(DOXYGEN)
#if defined(__clang__) && defined(__has_attribute) && !defined(__ESBMC__) && !defined(CPROVER)
#define VICTORIOS_MUTEX_CAPABILITY __attribute__((capability("mutex")))
#define VICTORIOS_SCOPED_CAPABILITY __attribute__((scoped_lockable))
// misra-cpp23-exempt: MISRA-M23-007 (constexpr-cpp23) - Clang thread-safety attribute macro
#define VICTORIOS_GUARDED_BY(x) __attribute__((guarded_by(x)))
// misra-cpp23-exempt: MISRA-M23-007 (constexpr-cpp23) - Clang thread-safety attribute macro
#define VICTORIOS_REQUIRES(...) __attribute__((requires_capability(__VA_ARGS__)))
// misra-cpp23-exempt: MISRA-M23-007 (constexpr-cpp23) - Clang thread-safety attribute macro
#define VICTORIOS_ACQUIRE(...) __attribute__((acquire_capability(__VA_ARGS__)))
// misra-cpp23-exempt: MISRA-M23-007 (constexpr-cpp23) - Clang thread-safety attribute macro
#define VICTORIOS_TRY_ACQUIRE(...) __attribute__((try_acquire_capability(__VA_ARGS__)))
// misra-cpp23-exempt: MISRA-M23-007 (constexpr-cpp23) - Clang thread-safety attribute macro
#define VICTORIOS_RELEASE(...) __attribute__((release_capability(__VA_ARGS__)))
#define VICTORIOS_NO_THREAD_SAFETY_ANALYSIS __attribute__((no_thread_safety_analysis))
#else
#define VICTORIOS_MUTEX_CAPABILITY
#define VICTORIOS_SCOPED_CAPABILITY
// misra-cpp23-exempt: MISRA-M23-007 (constexpr-cpp23) - Clang thread-safety attribute macro
#define VICTORIOS_GUARDED_BY(x)
// misra-cpp23-exempt: MISRA-M23-007 (constexpr-cpp23) - Clang thread-safety attribute macro
#define VICTORIOS_REQUIRES(...)
// misra-cpp23-exempt: MISRA-M23-007 (constexpr-cpp23) - Clang thread-safety attribute macro
#define VICTORIOS_ACQUIRE(...)
// misra-cpp23-exempt: MISRA-M23-007 (constexpr-cpp23) - Clang thread-safety attribute macro
#define VICTORIOS_TRY_ACQUIRE(...)
// misra-cpp23-exempt: MISRA-M23-007 (constexpr-cpp23) - Clang thread-safety attribute macro
#define VICTORIOS_RELEASE(...)
#define VICTORIOS_NO_THREAD_SAFETY_ANALYSIS
#endif
#endif

/// @brief Symmetric Multiprocessing (`SMP`) synchronisation and shootdown primitives.
namespace victorios::smp {

/// @brief Global kernel lock hierarchy levels preventing deadlock across CPU cores.
/// @satisfies VICTORIOS-SMP-004
enum class LockLevel : uint8_t {
    /// @brief Level 1 lock protecting process tables.
    L1_ProcessTable = 1U,
    /// @brief Level 2 lock protecting address spaces and page tables.
    L2_AddressSpace = 2U,
    /// @brief Level 3 lock serialising cross-CPU `TLB` shootdowns after `vmLocks`.
    L2b_TlbShootdown = 3U,
    /// @brief Level 4 lock protecting synchronous IPC endpoints and futex queues.
    L3_EndpointAndFutex = 4U,
    /// @brief Level 5 lock protecting scheduler run queues.
    L4_Scheduler = 5U,
    /// @brief Level 6 lock protecting the dynamic kernel heap and `CNode` tables.
    L5_KernelHeap = 6U,
    /// @brief Level 7 lock protecting the physical frame allocator.
    L6_PhysicalAllocator = 7U,
    /// @brief Level 8 lock protecting low-level hardware IO registers.
    L7_HardwareIo = 8U
};

/// @brief Return the bitmask bit representing a single lock hierarchy level.
/// @param level Lock hierarchy level in `L1..L7` (8 distinct levels including `L2b`).
/// @return Bitmask with bit `(level - 1)` set.
/// @satisfies VICTORIOS-SMP-004
constexpr uint32_t lockLevelBit(LockLevel level) noexcept
{
    const uint8_t raw = static_cast<uint8_t>(level);
    if ((raw < 1U) || (raw > 8U))
        return 0U;
    return 1U << static_cast<uint32_t>(raw - 1U);
}

/// @brief Check whether acquiring `target` preserves strict ascending lock order.
/// @param heldMask Bitmask of lock levels currently held by this CPU.
/// @param target Candidate lock level to acquire next.
/// @return True when no held lock has level greater than or equal to `target`.
/// @satisfies VICTORIOS-SMP-004
constexpr bool canAcquireLockLevel(uint32_t heldMask, LockLevel target) noexcept
{
    const uint8_t raw = static_cast<uint8_t>(target);
    if ((raw < 1U) || (raw > 8U))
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
/// @satisfies VICTORIOS-SMP-004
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
/// @satisfies VICTORIOS-SMP-004
template <LockLevel Level> class VICTORIOS_MUTEX_CAPABILITY SpinLock {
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
    void lock() noexcept VICTORIOS_ACQUIRE()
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
    bool tryLock() noexcept VICTORIOS_TRY_ACQUIRE(true)
    {
        uint32_t serving  = __atomic_load_n(&m_servingTicket, __ATOMIC_ACQUIRE);
        uint32_t expected = serving;
        return __atomic_compare_exchange_n(
            &m_nextTicket, &expected, serving + 1U, false, __ATOMIC_ACQUIRE, __ATOMIC_RELAXED);
    }

    /// @brief Release the ticket spinlock and advance to the next waiting ticket.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates m_servingTicket via atomic builtin
    void unlock() noexcept VICTORIOS_RELEASE()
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
/// @satisfies VICTORIOS-SMP-004
template <LockLevel Level, IrqStatePolicy IrqPolicy = NullIrqPolicy> class VICTORIOS_MUTEX_CAPABILITY IrqSpinLock {
public:
    /// @brief Construct an unlocked interrupt-safe ticket spinlock.
    constexpr IrqSpinLock() noexcept = default;

    /// @brief Disable copy construction for interrupt-safe spinlocks.
    // misra-cpp23-exempt: MISRA-M23-014 (constexpr-cpp23) - copy constructor of class template cannot be explicit
    IrqSpinLock(const IrqSpinLock&) = delete;
    /// @brief Disable copy assignment for interrupt-safe spinlocks.
    IrqSpinLock& operator=(const IrqSpinLock&) = delete;

    /// @brief Disable local interrupts and acquire the underlying ticket spinlock.
    void lock() noexcept VICTORIOS_ACQUIRE() VICTORIOS_NO_THREAD_SAFETY_ANALYSIS
    {
        const uint64_t flags = IrqPolicy::saveAndDisable();
        m_lock.lock();
        m_savedIrqFlags = flags;
    }

    /// @brief Disable local interrupts and attempt one non-blocking acquisition.
    /// @return True when acquired; restores interrupts immediately on failure.
    bool tryLock() noexcept VICTORIOS_TRY_ACQUIRE(true) VICTORIOS_NO_THREAD_SAFETY_ANALYSIS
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
    void unlock() noexcept VICTORIOS_RELEASE() VICTORIOS_NO_THREAD_SAFETY_ANALYSIS
    {
        const uint64_t flags = m_savedIrqFlags;
        m_savedIrqFlags      = 0ULL;
        m_lock.unlock();
        IrqPolicy::restore(flags);
    }

    /// @brief Acquire the ticket spinlock assuming local interrupts are already masked (`IF=0`).
    void lockPreDisabled() noexcept VICTORIOS_ACQUIRE() VICTORIOS_NO_THREAD_SAFETY_ANALYSIS
    {
        m_lock.lock();
    }

    /// @brief Release the ticket spinlock without restoring interrupt flags (`IF=0` stays masked).
    void unlockPreDisabled() noexcept VICTORIOS_RELEASE() VICTORIOS_NO_THREAD_SAFETY_ANALYSIS
    {
        m_lock.unlock();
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
    SpinLock<Level> m_lock {};
    /// @brief Saved interrupt flags restored upon `unlock()`.
    uint64_t m_savedIrqFlags { 0ULL };
};

/// @brief Non-copyable Resource Acquisition Is Initialisation (`RAII`) scope guard.
/// @tparam Lock Lock type exposing `lock()` and `unlock()`.
/// @satisfies VICTORIOS-SMP-004
// misra-cpp23-exempt: MISRA-M23-018 (constexpr-cpp23) - class template declares all five special members
template <typename Lock> class VICTORIOS_SCOPED_CAPABILITY ScopedLockGuard {
public:
    /// @brief Acquire `lock` immediately on scope entry.
    /// @param lock Reference to the spinlock managed by this guard.
    explicit ScopedLockGuard(Lock& lock) noexcept VICTORIOS_ACQUIRE(lock)
        : m_lock(lock)
    {
        m_lock.lock();
    }

    /// @brief Release the managed lock on scope exit.
    ~ScopedLockGuard() noexcept VICTORIOS_RELEASE()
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

/// @brief Non-copyable `RAII` guard acquiring an `IrqSpinLock` with interrupts already masked (`IF=0`).
/// @tparam Lock Interrupt-safe lock exposing `lockPreDisabled()` and `unlockPreDisabled()`.
/// @satisfies VICTORIOS-SMP-004
// misra-cpp23-exempt: MISRA-M23-018 (constexpr-cpp23) - class template declares all five special members
template <typename Lock> class VICTORIOS_SCOPED_CAPABILITY ScopedPreDisabledLockGuard {
public:
    /// @brief Acquire `lock` immediately without saving or masking interrupt flags.
    /// @param lock Reference to the pre-disabled interrupt-safe spinlock.
    explicit ScopedPreDisabledLockGuard(Lock& lock) noexcept VICTORIOS_ACQUIRE(lock)
        : m_lock(lock)
    {
        m_lock.lockPreDisabled();
    }

    /// @brief Release the managed lock without modifying interrupt flags.
    ~ScopedPreDisabledLockGuard() noexcept VICTORIOS_RELEASE()
    {
        m_lock.unlockPreDisabled();
    }

    /// @brief Disable copy construction for RAII lock guards.
    // misra-cpp23-exempt: MISRA-M23-014 (constexpr-cpp23) - copy constructor of class template cannot be explicit
    ScopedPreDisabledLockGuard(const ScopedPreDisabledLockGuard&) = delete;
    /// @brief Disable copy assignment for RAII lock guards.
    ScopedPreDisabledLockGuard& operator=(const ScopedPreDisabledLockGuard&) = delete;
    /// @brief Disable move construction for RAII lock guards.
    // misra-cpp23-exempt: MISRA-M23-014 (constexpr-cpp23) - move constructor of class template cannot be explicit
    ScopedPreDisabledLockGuard(ScopedPreDisabledLockGuard&&) = delete;
    /// @brief Disable move assignment for RAII lock guards.
    ScopedPreDisabledLockGuard& operator=(ScopedPreDisabledLockGuard&&) = delete;

private:
    /// @brief Reference to the acquired spinlock.
    Lock& m_lock;
};

/// @brief Conditional `RAII` guard acquiring an `IrqSpinLock` under `IF=0` only when requested.
/// @tparam Lock Interrupt-safe lock exposing `lockPreDisabled()` and `unlockPreDisabled()`.
/// @satisfies VICTORIOS-SMP-004
// misra-cpp23-exempt: MISRA-M23-018 (constexpr-cpp23) - class template declares all five special members
template <typename Lock> class OptionalPreDisabledLockGuard {
public:
    /// @brief Conditionally acquire `lock` without saving or masking interrupt flags.
    /// @param lock Reference to the pre-disabled interrupt-safe spinlock.
    /// @param acquire True to acquire and later release `lock`; false for a no-op guard.
    explicit OptionalPreDisabledLockGuard(Lock& lock, bool acquire) noexcept VICTORIOS_NO_THREAD_SAFETY_ANALYSIS
        : m_lock(lock),
          m_acquired(acquire)
    {
        if (m_acquired) {
            m_lock.lockPreDisabled();
        }
    }

    /// @brief Release the managed lock on scope exit when it was acquired.
    ~OptionalPreDisabledLockGuard() noexcept VICTORIOS_NO_THREAD_SAFETY_ANALYSIS
    {
        if (m_acquired) {
            m_lock.unlockPreDisabled();
        }
    }

    /// @brief Disable copy construction for conditional RAII lock guards.
    // misra-cpp23-exempt: MISRA-M23-014 (constexpr-cpp23) - copy constructor of class template cannot be explicit
    OptionalPreDisabledLockGuard(const OptionalPreDisabledLockGuard&) = delete;
    /// @brief Disable copy assignment for conditional RAII lock guards.
    OptionalPreDisabledLockGuard& operator=(const OptionalPreDisabledLockGuard&) = delete;
    /// @brief Disable move construction for conditional RAII lock guards.
    // misra-cpp23-exempt: MISRA-M23-014 (constexpr-cpp23) - move constructor of class template cannot be explicit
    OptionalPreDisabledLockGuard(OptionalPreDisabledLockGuard&&) = delete;
    /// @brief Disable move assignment for conditional RAII lock guards.
    OptionalPreDisabledLockGuard& operator=(OptionalPreDisabledLockGuard&&) = delete;

private:
    /// @brief Reference to the conditionally acquired spinlock.
    Lock& m_lock;
    /// @brief True when this guard acquired `m_lock` and must release it.
    bool m_acquired;
};

} // namespace victorios::smp
