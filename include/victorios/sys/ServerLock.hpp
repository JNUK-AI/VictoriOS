#pragma once

#include <stdint.h>

/// @brief Freestanding Ring-3 synchronisation primitives for multi-worker servers.
namespace victorios::sys {

/// @brief Bounded pause-loop spin count before falling back to a futex wait.
inline constexpr uint32_t kServerLockSpinLimit = 64U;

/// @brief Writer active flag bit inside `UserRwLock` state word (bit 30).
inline constexpr uint32_t kRwWriterBit = 0x40000000U;

/// @brief Waiter present flag bit inside `UserRwLock` state word (bit 31).
inline constexpr uint32_t kRwWaiterBit = 0x80000000U;

/// @brief Reader count mask inside `UserRwLock` state word (bits 0..29).
inline constexpr uint32_t kRwReaderMask = 0x3FFFFFFFU;

/// @brief Default no-op futex policy used for single-threaded tests and spin-only proofs.
/// @satisfies VICTORIOS-SMP-009
struct NullFutexPolicy {
    /// @brief No-op wait stub.
    /// @param word Ignored futex word pointer.
    /// @param expected Ignored expected value.
    static void wait(const volatile uint32_t* word, uint32_t expected) noexcept
    {
        (void)word;
        (void)expected;
    }

    /// @brief No-op wake stub.
    /// @param word Ignored futex word pointer.
    /// @param count Ignored maximum wake count.
    static void wake(const volatile uint32_t* word, uint32_t count) noexcept
    {
        (void)word;
        (void)count;
    }
};

/// @brief Emit one architecture pause hint inside bounded contention loops.
/// @satisfies VICTORIOS-SMP-009
inline void serverLockPause() noexcept
{
#if defined(__x86_64__) || defined(_M_X64)
    asm volatile("pause" : : : "memory");
#endif
}

/// @brief Mutual-exclusion lock combining a bounded spin loop with futex fallback.
/// @tparam FutexPolicy Policy providing static `wait(word, expected)` and `wake(word, count)`.
/// @satisfies VICTORIOS-SMP-009
template <typename FutexPolicy = NullFutexPolicy> class UserSpinMutex {
public:
    /// @brief Construct an unlocked mutex (`state = 0`).
    constexpr UserSpinMutex() noexcept = default;

    /// @brief Attempt to acquire the mutex without blocking.
    /// @return True when ownership transferred to the caller.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates m_state via atomic builtin
    bool tryLock() noexcept
    {
        uint32_t expected = 0U;
        return __atomic_compare_exchange_n(&m_state, &expected, 1U, false, __ATOMIC_ACQUIRE, __ATOMIC_RELAXED);
    }

    /// @brief Acquire the mutex using bounded spinning followed by futex wait.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates m_state via atomic builtin
    void lock() noexcept
    {
        if (tryLock())
            return;
        for (uint32_t spin = 0U; spin < kServerLockSpinLimit; ++spin) {
            if ((__atomic_load_n(&m_state, __ATOMIC_RELAXED) == 0U) && tryLock())
                return;
            serverLockPause();
        }
        while (__atomic_exchange_n(&m_state, 2U, __ATOMIC_ACQUIRE) != 0U)
            FutexPolicy::wait(&m_state, 2U);
    }

    /// @brief Release the mutex and wake one waiter when contended.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates m_state via atomic builtin
    void unlock() noexcept
    {
        const uint32_t prev = __atomic_exchange_n(&m_state, 0U, __ATOMIC_RELEASE);
        if (prev == 2U)
            FutexPolicy::wake(&m_state, 1U);
    }

    /// @brief Return raw lock state word for diagnostics and formal assertions.
    /// @return `0` when unlocked, `1` when locked, or `2` when contended.
    uint32_t state() const noexcept
    {
        return __atomic_load_n(&m_state, __ATOMIC_RELAXED);
    }

private:
    /// @brief Futex-backed lock state (`0` unlocked, `1` locked, `2` contended).
    volatile uint32_t m_state { 0U };
};

/// @brief Reader-writer lock allowing concurrent readers and exclusive writers.
/// @tparam FutexPolicy Policy providing static `wait(word, expected)` and `wake(word, count)`.
/// @satisfies VICTORIOS-SMP-009
template <typename FutexPolicy = NullFutexPolicy> class UserRwLock {
public:
    /// @brief Construct an unlocked reader-writer lock (`state = 0`).
    constexpr UserRwLock() noexcept = default;

    /// @brief Attempt to acquire a shared read lock without blocking.
    /// @return True when the reader count incremented cleanly.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates m_state via atomic builtin
    bool tryLockRead() noexcept
    {
        uint32_t cur = __atomic_load_n(&m_state, __ATOMIC_RELAXED);
        for (uint32_t attempt = 0U; attempt < kServerLockSpinLimit; ++attempt) {
            if ((cur & (kRwWriterBit | kRwWaiterBit)) != 0U)
                return false;
            if ((cur & kRwReaderMask) >= kRwReaderMask)
                return false;
            if (__atomic_compare_exchange_n(&m_state, &cur, cur + 1U, false, __ATOMIC_ACQUIRE, __ATOMIC_RELAXED)) {
                return true;
            }
        }
        return false;
    }

    /// @brief Acquire a shared read lock using bounded spinning and futex wait.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates m_state via atomic builtin
    void lockRead() noexcept
    {
        if (tryLockRead())
            return;
        for (uint32_t spin = 0U; spin < kServerLockSpinLimit; ++spin) {
            if (tryLockRead())
                return;
            serverLockPause();
        }
        for (;;) {
            uint32_t cur = __atomic_load_n(&m_state, __ATOMIC_RELAXED);
            if (((cur & kRwWriterBit) == 0U) && ((cur & kRwReaderMask) < kRwReaderMask)) {
                if ((cur & kRwWaiterBit) == 0U) {
                    if (__atomic_compare_exchange_n(
                            &m_state, &cur, cur + 1U, false, __ATOMIC_ACQUIRE, __ATOMIC_RELAXED)) {
                        return;
                    }
                    continue;
                }
                FutexPolicy::wait(&m_state, cur);
                continue;
            }
            if ((cur & kRwWaiterBit) == 0U) {
                if (__atomic_compare_exchange_n(
                        &m_state, &cur, cur | kRwWaiterBit, false, __ATOMIC_RELAXED, __ATOMIC_RELAXED)) {
                    FutexPolicy::wait(&m_state, cur | kRwWaiterBit);
                }
            } else {
                FutexPolicy::wait(&m_state, cur);
            }
        }
    }

    /// @brief Release one shared read lock and wake waiters when the last reader leaves.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates m_state via atomic builtin
    void unlockRead() noexcept
    {
        const uint32_t prev = __atomic_fetch_sub(&m_state, 1U, __ATOMIC_RELEASE);
        if (((prev & kRwReaderMask) == 1U) && ((prev & kRwWaiterBit) != 0U)) {
            uint32_t expected = kRwWaiterBit;
            if (__atomic_compare_exchange_n(&m_state, &expected, 0U, false, __ATOMIC_RELEASE, __ATOMIC_RELAXED)) {
                FutexPolicy::wake(&m_state, 0x7FFFFFFFU);
            }
        }
    }

    /// @brief Attempt to acquire an exclusive write lock without blocking.
    /// @return True when ownership transferred exclusively to the caller.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates m_state via atomic builtin
    bool tryLockWrite() noexcept
    {
        uint32_t expected = 0U;
        return __atomic_compare_exchange_n(
            &m_state, &expected, kRwWriterBit, false, __ATOMIC_ACQUIRE, __ATOMIC_RELAXED);
    }

    /// @brief Acquire an exclusive write lock using bounded spinning and futex wait.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates m_state via atomic builtin
    void lockWrite() noexcept
    {
        if (tryLockWrite())
            return;
        for (uint32_t spin = 0U; spin < kServerLockSpinLimit; ++spin) {
            if ((__atomic_load_n(&m_state, __ATOMIC_RELAXED) == 0U) && tryLockWrite())
                return;
            serverLockPause();
        }
        for (;;) {
            uint32_t cur = __atomic_load_n(&m_state, __ATOMIC_RELAXED);
            if (cur == 0U) {
                if (__atomic_compare_exchange_n(
                        &m_state, &cur, kRwWriterBit, false, __ATOMIC_ACQUIRE, __ATOMIC_RELAXED)) {
                    return;
                }
                continue;
            }
            if ((cur & kRwWaiterBit) == 0U) {
                if (__atomic_compare_exchange_n(
                        &m_state, &cur, cur | kRwWaiterBit, false, __ATOMIC_RELAXED, __ATOMIC_RELAXED)) {
                    FutexPolicy::wait(&m_state, cur | kRwWaiterBit);
                }
            } else {
                FutexPolicy::wait(&m_state, cur);
            }
        }
    }

    /// @brief Release an exclusive write lock and wake contended waiters.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates m_state via atomic builtin
    void unlockWrite() noexcept
    {
        const uint32_t prev = __atomic_exchange_n(&m_state, 0U, __ATOMIC_RELEASE);
        if ((prev & kRwWaiterBit) != 0U)
            FutexPolicy::wake(&m_state, 0x7FFFFFFFU);
    }

    /// @brief Return raw reader-writer lock state word for diagnostics and proofs.
    /// @return Packed state word containing reader count, writer bit, and waiter bit.
    uint32_t state() const noexcept
    {
        return __atomic_load_n(&m_state, __ATOMIC_RELAXED);
    }

private:
    /// @brief Packed reader count (`[29:0]`), writer bit (`30`), and waiter bit (`31`).
    volatile uint32_t m_state { 0U };
};

/// @brief Scoped RAII guard acquiring a `UserSpinMutex`.
/// @tparam FutexPolicy Futex policy parameter forwarded to `UserSpinMutex`.
/// @satisfies VICTORIOS-SMP-009
// misra-cpp23-exempt: MISRA-M23-018 (constexpr-cpp23) - class template declares all five special members
template <typename FutexPolicy = NullFutexPolicy> class ScopedSpinLock {
public:
    /// @brief Acquire `lock` on construction.
    /// @param lock Target mutex reference.
    explicit ScopedSpinLock(UserSpinMutex<FutexPolicy>& lock) noexcept
        : m_lock(lock)
    {
        m_lock.lock();
    }

    /// @brief Release the held mutex on destruction.
    ~ScopedSpinLock() noexcept
    {
        m_lock.unlock();
    }

    /// @brief Deleted copy constructor.
    // misra-cpp23-exempt: MISRA-M23-014 (constexpr-cpp23) - copy constructor of class template cannot be explicit
    ScopedSpinLock(const ScopedSpinLock&) = delete;
    /// @brief Deleted copy assignment operator.
    ScopedSpinLock& operator=(const ScopedSpinLock&) = delete;
    /// @brief Deleted move constructor.
    // misra-cpp23-exempt: MISRA-M23-014 (constexpr-cpp23) - move constructor of class template cannot be explicit
    ScopedSpinLock(ScopedSpinLock&&) = delete;
    /// @brief Deleted move assignment operator.
    ScopedSpinLock& operator=(ScopedSpinLock&&) = delete;

private:
    /// @brief Reference to the guarded mutex.
    UserSpinMutex<FutexPolicy>& m_lock;
};

/// @brief Scoped RAII guard acquiring a shared read lock on `UserRwLock`.
/// @tparam FutexPolicy Futex policy parameter forwarded to `UserRwLock`.
/// @satisfies VICTORIOS-SMP-009
// misra-cpp23-exempt: MISRA-M23-018 (constexpr-cpp23) - class template declares all five special members
template <typename FutexPolicy = NullFutexPolicy> class ScopedReadLock {
public:
    /// @brief Acquire a shared read lock on construction.
    /// @param lock Target reader-writer lock reference.
    explicit ScopedReadLock(UserRwLock<FutexPolicy>& lock) noexcept
        : m_lock(lock)
    {
        m_lock.lockRead();
    }

    /// @brief Release the shared read lock on destruction.
    ~ScopedReadLock() noexcept
    {
        m_lock.unlockRead();
    }

    /// @brief Deleted copy constructor.
    // misra-cpp23-exempt: MISRA-M23-014 (constexpr-cpp23) - copy constructor of class template cannot be explicit
    ScopedReadLock(const ScopedReadLock&) = delete;
    /// @brief Deleted copy assignment operator.
    ScopedReadLock& operator=(const ScopedReadLock&) = delete;
    /// @brief Deleted move constructor.
    // misra-cpp23-exempt: MISRA-M23-014 (constexpr-cpp23) - move constructor of class template cannot be explicit
    ScopedReadLock(ScopedReadLock&&) = delete;
    /// @brief Deleted move assignment operator.
    ScopedReadLock& operator=(ScopedReadLock&&) = delete;

private:
    /// @brief Reference to the guarded reader-writer lock.
    UserRwLock<FutexPolicy>& m_lock;
};

/// @brief Scoped RAII guard acquiring an exclusive write lock on `UserRwLock`.
/// @tparam FutexPolicy Futex policy parameter forwarded to `UserRwLock`.
/// @satisfies VICTORIOS-SMP-009
// misra-cpp23-exempt: MISRA-M23-018 (constexpr-cpp23) - class template declares all five special members
template <typename FutexPolicy = NullFutexPolicy> class ScopedWriteLock {
public:
    /// @brief Acquire an exclusive write lock on construction.
    /// @param lock Target reader-writer lock reference.
    explicit ScopedWriteLock(UserRwLock<FutexPolicy>& lock) noexcept
        : m_lock(lock)
    {
        m_lock.lockWrite();
    }

    /// @brief Release the exclusive write lock on destruction.
    ~ScopedWriteLock() noexcept
    {
        m_lock.unlockWrite();
    }

    /// @brief Deleted copy constructor.
    // misra-cpp23-exempt: MISRA-M23-014 (constexpr-cpp23) - copy constructor of class template cannot be explicit
    ScopedWriteLock(const ScopedWriteLock&) = delete;
    /// @brief Deleted copy assignment operator.
    ScopedWriteLock& operator=(const ScopedWriteLock&) = delete;
    /// @brief Deleted move constructor.
    // misra-cpp23-exempt: MISRA-M23-014 (constexpr-cpp23) - move constructor of class template cannot be explicit
    ScopedWriteLock(ScopedWriteLock&&) = delete;
    /// @brief Deleted move assignment operator.
    ScopedWriteLock& operator=(ScopedWriteLock&&) = delete;

private:
    /// @brief Reference to the guarded reader-writer lock.
    UserRwLock<FutexPolicy>& m_lock;
};

} // namespace victorios::sys
