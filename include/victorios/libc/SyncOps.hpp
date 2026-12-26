#pragma once

#include <stddef.h>
#include <stdint.h>

/// @brief Freestanding synchronisation primitives for `pthread` and `semaphore`.
namespace victorios::libc {

/// @brief Default non-recursive mutex type constant.
inline constexpr int kMutexNormal = 0;

/// @brief Recursive mutex type allowing nested locks by the same owner.
inline constexpr int kMutexRecursive = 1;

/// @brief Error-checking mutex type returning `kErrDeadLk` or `kErrPerm` on misuse.
inline constexpr int kMutexErrorCheck = 2;

/// @brief Return code given to one designated thread at a barrier release.
inline constexpr int kBarrierSerialThread = -1;

/// @brief Positive `EPERM` error constant for unauthorised unlock operations.
inline constexpr int kSyncErrPerm = 1;

/// @brief Positive `EAGAIN` error constant for non-blocking contention.
inline constexpr int kSyncErrAgain = 11;

/// @brief Positive `EBUSY` error constant for already-locked primitives.
inline constexpr int kSyncErrBusy = 16;

/// @brief Positive `EINTR` error constant for waits interrupted by a signal.
inline constexpr int kSyncErrIntr = 4;

/// @brief Positive `EINVAL` error constant for invalid synchronisation arguments.
inline constexpr int kSyncErrInval = 22;

/// @brief Positive `EDEADLK` error constant for recursive error-check lock attempts.
inline constexpr int kSyncErrDeadLk = 35;

/// @brief Positive `ETIMEDOUT` error constant for expired timed waits.
inline constexpr int kSyncErrTimedOut = 110;

/// @brief Positive `EOWNERDEAD` error constant for robust mutexes whose owner died.
inline constexpr int kSyncErrOwnerDead = 130;

/// @brief Positive `ENOTRECOVERABLE` error constant for unrecovered robust mutexes.
inline constexpr int kSyncErrNotRecoverable = 131;

/// @brief Stalled (non-robust) mutex attribute constant.
inline constexpr int kMutexStalled = 0;

/// @brief Robust mutex attribute constant surviving owner death.
inline constexpr int kMutexRobust = 1;

/// @brief Check whether `clockId` is valid for `POSIX.1-2024` `*clockwait`/`*clocklock` APIs.
/// @param clockId Clock identifier (`0` for `CLOCK_REALTIME`, `1` for `CLOCK_MONOTONIC`).
/// @return True when `clockId` is `0` or `1`.
/// @satisfies POSIX-2024-SYNC-001-01
constexpr bool isValidSyncClockId(int clockId) noexcept
{
    return (clockId == 0) || (clockId == 1);
}

/// @brief Concept describing a futex wait and wake backend for synchronisation primitives.
template <typename TOps>
concept FutexOps = requires(TOps ops, int* addr, int val, uint64_t ticks) {
    { ops.wait(addr, val, ticks) };
    { ops.wake(addr, val) };
};

/// @brief Futex-backed mutual exclusion lock supporting normal, recursive, and error-checking modes.
/// @satisfies POSIX-2024-SYNC-001-01
struct MutexState {
    /// @brief Atomic lock state (`0` unlocked, `1` locked uncontended, `2` locked contended).
    int state { 0 };
    /// @brief Mutex behaviour mode (`kMutexNormal`, `kMutexRecursive`, `kMutexErrorCheck`).
    int type { kMutexNormal };
    /// @brief Thread identifier of the current lock owner, or `0` when unlocked.
    uint64_t owner { 0ULL };
    /// @brief Nested lock depth for `kMutexRecursive` mutexes.
    uint32_t recursion { 0U };
    /// @brief Robust attribute (`kMutexStalled` or `kMutexRobust`).
    int robust { kMutexStalled };
    /// @brief Robust owner state (`0` consistent, `1` owner-dead, `2` unrecoverable).
    int ownerDead { 0 };

    /// @brief Reset mutex state with `mutexType` and robust attribute.
    /// @param mutexType Desired mutex type constant.
    /// @param robustAttr Robust attribute (`kMutexStalled` or `kMutexRobust`).
    /// @return Zero on success, or `kSyncErrInval` when `mutexType` is invalid.
    int init(int mutexType, int robustAttr = kMutexStalled) noexcept
    {
        if ((mutexType != kMutexNormal) && (mutexType != kMutexRecursive) && (mutexType != kMutexErrorCheck))
            return kSyncErrInval;
        if ((robustAttr != kMutexStalled) && (robustAttr != kMutexRobust))
            return kSyncErrInval;
        __atomic_store_n(&state, 0, __ATOMIC_RELAXED);
        type      = mutexType;
        owner     = 0ULL;
        recursion = 0U;
        robust    = robustAttr;
        ownerDead = 0;
        return 0;
    }

    /// @brief Complete a successful acquisition, applying robust `EOWNERDEAD` semantics.
    /// @param selfTid Calling thread identifier.
    /// @return Zero normally, `kSyncErrOwnerDead` on dead-owner takeover, or `kSyncErrNotRecoverable`.
    int acquireOwnership(uint64_t selfTid) noexcept
    {
        if (robust == kMutexRobust) {
            const int od = __atomic_load_n(&ownerDead, __ATOMIC_ACQUIRE);
            if (od == 2) {
                recursion = 0U;
                __atomic_store_n(&owner, 0ULL, __ATOMIC_RELAXED);
                __atomic_store_n(&state, 0, __ATOMIC_RELEASE);
                return kSyncErrNotRecoverable;
            }
            __atomic_store_n(&owner, selfTid, __ATOMIC_RELAXED);
            recursion = 1U;
            if (od == 1)
                return kSyncErrOwnerDead;
            return 0;
        }
        __atomic_store_n(&owner, selfTid, __ATOMIC_RELAXED);
        recursion = 1U;
        return 0;
    }

    /// @brief Attempt to acquire the mutex without blocking.
    /// @param selfTid Calling thread identifier.
    /// @return Zero on acquisition, `kSyncErrOwnerDead`, `kSyncErrNotRecoverable`, `kSyncErrBusy`, or `kSyncErrAgain`.
    int tryLock(uint64_t selfTid) noexcept
    {
        if ((robust == kMutexRobust) && (__atomic_load_n(&ownerDead, __ATOMIC_ACQUIRE) == 2))
            return kSyncErrNotRecoverable;
        const uint64_t curOwner = __atomic_load_n(&owner, __ATOMIC_RELAXED);
        if ((selfTid != 0ULL) && (curOwner == selfTid)) {
            if (type == kMutexRecursive) {
                if (recursion == 0xFFFFFFFFU)
                    return kSyncErrAgain;
                ++recursion;
                return 0;
            }
        }
        int expected = 0;
        if (__atomic_compare_exchange_n(&state, &expected, 1, false, __ATOMIC_ACQUIRE, __ATOMIC_RELAXED))
            return acquireOwnership(selfTid);
        return kSyncErrBusy;
    }

    /// @brief Mark a dead-owner robust mutex consistent again.
    /// @param selfTid Calling thread identifier; must be the current owner.
    /// @return Zero on success, or `kSyncErrPerm` when the caller does not own the mutex.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates state via atomic builtin
    int consistent(uint64_t selfTid) noexcept
    {
        if ((robust != kMutexRobust) || (__atomic_load_n(&ownerDead, __ATOMIC_ACQUIRE) != 1)
            || (__atomic_load_n(&owner, __ATOMIC_ACQUIRE) != selfTid))
            return kSyncErrPerm;
        __atomic_store_n(&ownerDead, 0, __ATOMIC_RELEASE);
        return 0;
    }

    /// @brief Mark this robust mutex as owner-dead (called when the owner thread exits).
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates state via atomic builtin
    void markOwnerDead() noexcept
    {
        if (robust == kMutexRobust) {
            __atomic_store_n(&ownerDead, 1, __ATOMIC_RELEASE);
            __atomic_store_n(&owner, 0ULL, __ATOMIC_RELEASE);
            __atomic_store_n(&state, 0, __ATOMIC_RELEASE);
        }
    }

    /// @brief Mark this robust mutex as owner-dead and wake one blocked waiter.
    /// @tparam TFutex Backend satisfying `FutexOps`.
    /// @param ops Futex wait and wake backend.
    template <FutexOps TFutex> void markOwnerDead(TFutex& ops) noexcept
    {
        if (robust == kMutexRobust) {
            markOwnerDead();
            (void)ops.wake(&state, 1);
        }
    }

    /// @brief Test whether a robust mutex is in an unrecoverable state.
    /// @return True when the mutex is unrecoverable.
    bool isNotRecoverable() const noexcept
    {
        return (robust == kMutexRobust) && (__atomic_load_n(&ownerDead, __ATOMIC_ACQUIRE) == 2);
    }

    /// @brief Handle re-entrant acquisition when the calling thread already owns the mutex.
    /// @param selfTid Calling thread identifier.
    /// @param outRc Output result code when handled.
    /// @return True when the lock call completes immediately.
    bool trySelfOwnedLock(uint64_t selfTid, int& outRc) noexcept
    {
        if ((selfTid == 0ULL) || (__atomic_load_n(&owner, __ATOMIC_RELAXED) != selfTid))
            return false;
        if (type == kMutexRecursive) {
            if (recursion == 0xFFFFFFFFU) {
                outRc = kSyncErrAgain;
                return true;
            }
            ++recursion;
            outRc = 0;
            return true;
        }
        if (type == kMutexErrorCheck) {
            outRc = kSyncErrDeadLk;
            return true;
        }
        return false;
    }

    /// @brief Acquire the mutex, blocking on futex wait until `timeoutTicks` expires (`0` = unbounded).
    /// @tparam TFutex Backend satisfying `FutexOps`.
    /// @param selfTid Calling thread identifier.
    /// @param timeoutTicks Relative tick limit, or `0` for infinite wait.
    /// @param ops Futex wait and wake backend.
    /// @return Zero on success, `kSyncErrDeadLk`, or `kSyncErrTimedOut`.
    template <FutexOps TFutex> int timedLock(uint64_t selfTid, uint64_t timeoutTicks, TFutex& ops) noexcept
    {
        if (isNotRecoverable())
            return kSyncErrNotRecoverable;
        int selfRc = 0;
        if (trySelfOwnedLock(selfTid, selfRc))
            return selfRc;

        int expected = 0;
        if (__atomic_compare_exchange_n(&state, &expected, 1, false, __ATOMIC_ACQUIRE, __ATOMIC_RELAXED))
            return acquireOwnership(selfTid);

        for (;;) {
            if (isNotRecoverable())
                return kSyncErrNotRecoverable;
            const int old = __atomic_exchange_n(&state, 2, __ATOMIC_ACQUIRE);
            if (old == 0)
                return acquireOwnership(selfTid);
            const int waitRc = static_cast<int>(ops.wait(&state, 2, timeoutTicks));
            if (waitRc == kSyncErrTimedOut) {
                int retry = 0;
                if (__atomic_compare_exchange_n(&state, &retry, 1, false, __ATOMIC_ACQUIRE, __ATOMIC_RELAXED))
                    return acquireOwnership(selfTid);
                return kSyncErrTimedOut;
            }
        }
    }

    /// @brief Acquire the mutex with an unbounded wait.
    /// @tparam TFutex Backend satisfying `FutexOps`.
    /// @param selfTid Calling thread identifier.
    /// @param ops Futex wait and wake backend.
    /// @return Zero on success, or `kSyncErrDeadLk` for error-check self-relock.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates state via member call, reference, or local pointer
    template <FutexOps TFutex> int lock(uint64_t selfTid, TFutex& ops) noexcept
    {
        return timedLock(selfTid, 0ULL, ops);
    }

    /// @brief Release the mutex and wake one waiting thread when contended.
    /// @tparam TFutex Backend satisfying `FutexOps`.
    /// @param selfTid Calling thread identifier.
    /// @param ops Futex wait and wake backend.
    /// @return Zero on success, or `kSyncErrPerm` when caller does not own the mutex.
    template <FutexOps TFutex> int unlock(uint64_t selfTid, TFutex& ops) noexcept
    {
        const uint64_t curOwner = __atomic_load_n(&owner, __ATOMIC_RELAXED);
        if (type != kMutexNormal) {
            if ((curOwner == 0ULL) || ((selfTid != 0ULL) && (curOwner != selfTid)))
                return kSyncErrPerm;
        }
        if ((type == kMutexRecursive) && (recursion > 1U)) {
            --recursion;
            return 0;
        }
        if ((robust == kMutexRobust) && (__atomic_load_n(&ownerDead, __ATOMIC_ACQUIRE) == 1)) {
            __atomic_store_n(&ownerDead, 2, __ATOMIC_RELEASE);
            recursion = 0U;
            __atomic_store_n(&owner, 0ULL, __ATOMIC_RELAXED);
            __atomic_store_n(&state, 0, __ATOMIC_RELEASE);
            (void)ops.wake(&state, 0x7FFFFFFF);
            return 0;
        }
        recursion = 0U;
        __atomic_store_n(&owner, 0ULL, __ATOMIC_RELAXED);
        if (__atomic_fetch_sub(&state, 1, __ATOMIC_RELEASE) != 1) {
            __atomic_store_n(&state, 0, __ATOMIC_RELEASE);
            (void)ops.wake(&state, 1);
        }
        return 0;
    }
};

/// @brief Futex-backed condition variable using monotonic sequence numbers.
/// @satisfies POSIX-2024-SYNC-001-01
struct CondState {
    /// @brief Monotonic wakeup generation counter.
    int seq { 0 };

    /// @brief Reset the condition variable sequence counter.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates state via atomic builtin
    void init() noexcept
    {
        __atomic_store_n(&seq, 0, __ATOMIC_RELAXED);
    }

    /// @brief Atomically release `mtx`, wait on `seq`, and reacquire `mtx`.
    /// @tparam TFutex Backend satisfying `FutexOps`.
    /// @param mtx Associated mutex held by the caller.
    /// @param selfTid Calling thread identifier.
    /// @param ops Futex wait and wake backend.
    /// @param timeoutTicks Relative tick timeout, or `0` for unbounded wait.
    /// @return Zero on wakeup, or `kSyncErrTimedOut` when timeout expires.
    template <FutexOps TFutex>
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates state via atomic builtin
    int wait(MutexState& mtx, uint64_t selfTid, TFutex& ops, uint64_t timeoutTicks = 0ULL) noexcept
    {
        const int observed = __atomic_load_n(&seq, __ATOMIC_ACQUIRE);
        const int unlockRc = mtx.unlock(selfTid, ops);
        if (unlockRc != 0)
            return unlockRc;
        const int waitRc = static_cast<int>(ops.wait(&seq, observed, timeoutTicks));
        (void)mtx.lock(selfTid, ops);
        if ((waitRc == kSyncErrTimedOut) && (__atomic_load_n(&seq, __ATOMIC_ACQUIRE) == observed))
            return kSyncErrTimedOut;
        return 0;
    }

    /// @brief Wake one thread waiting on the condition variable.
    /// @tparam TFutex Backend satisfying `FutexOps`.
    /// @param ops Futex wait and wake backend.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates state via atomic builtin
    void signal(FutexOps auto& ops) noexcept
    {
        __atomic_fetch_add(&seq, 1, __ATOMIC_RELEASE);
        (void)ops.wake(&seq, 1);
    }

    /// @brief Wake all threads waiting on the condition variable.
    /// @tparam TFutex Backend satisfying `FutexOps`.
    /// @param ops Futex wait and wake backend.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates state via atomic builtin
    void broadcast(FutexOps auto& ops) noexcept
    {
        __atomic_fetch_add(&seq, 1, __ATOMIC_RELEASE);
        (void)ops.wake(&seq, 0x7FFFFFFF);
    }
};

/// @brief One-time initialisation control block for `pthread_once`.
/// @satisfies POSIX-2024-SYNC-001-01
struct OnceState {
    /// @brief Initialisation state (`0` uninitialized, `1` running, `2` complete).
    int state { 0 };

    /// @brief Execute `initRoutine` once across concurrent callers.
    /// @tparam TFutex Backend satisfying `FutexOps`.
    /// @param initRoutine Zero-argument initialisation callback.
    /// @param ops Futex wait and wake backend.
    /// @return Zero on success, or `kSyncErrInval` when `initRoutine` is null.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates state via atomic builtin
    template <FutexOps TFutex> int callOnce(void (*initRoutine)(void), TFutex& ops) noexcept
    {
        if (initRoutine == nullptr)
            return kSyncErrInval;
        if (__atomic_load_n(&state, __ATOMIC_ACQUIRE) == 2)
            return 0;
        int expected = 0;
        if (__atomic_compare_exchange_n(&state, &expected, 1, false, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
            initRoutine();
            __atomic_store_n(&state, 2, __ATOMIC_RELEASE);
            (void)ops.wake(&state, 0x7FFFFFFF);
            return 0;
        }
        while (__atomic_load_n(&state, __ATOMIC_ACQUIRE) == 1)
            (void)ops.wait(&state, 1, 0ULL);
        return 0;
    }
};

/// @brief Futex-backed shared-reader / exclusive-writer lock.
/// @satisfies POSIX-2024-SYNC-001-01
struct RwLockState {
    /// @brief Lock state (`0` free, positive reader count, `-1` active writer).
    int state { 0 };
    /// @brief Thread identifier of the active writer, or `0`.
    uint64_t writerOwner { 0ULL };
    /// @brief Futex notification counter incremented on unlock.
    int waitWord { 0 };

    /// @brief Initialise the read-write lock to unlocked state.
    void init() noexcept
    {
        __atomic_store_n(&state, 0, __ATOMIC_RELAXED);
        writerOwner = 0ULL;
        __atomic_store_n(&waitWord, 0, __ATOMIC_RELAXED);
    }

    /// @brief Try acquiring a shared read lock without blocking.
    /// @return Zero on success, or `kSyncErrBusy` when a writer holds the lock.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates state via atomic builtin
    int tryRdLock() noexcept
    {
        for (;;) {
            int cur = __atomic_load_n(&state, __ATOMIC_RELAXED);
            if (cur < 0)
                return kSyncErrBusy;
            if (cur == 0x7FFFFFFF)
                return kSyncErrAgain;
            if (__atomic_compare_exchange_n(&state, &cur, cur + 1, false, __ATOMIC_ACQUIRE, __ATOMIC_RELAXED))
                return 0;
        }
    }

    /// @brief Acquire a shared read lock, waiting up to `timeoutTicks` (`0` = unbounded).
    /// @tparam TFutex Backend satisfying `FutexOps`.
    /// @param ops Futex wait and wake backend.
    /// @param timeoutTicks Relative tick timeout, or `0` for unbounded wait.
    /// @return Zero on success, or `kSyncErrTimedOut` on timeout.
    template <FutexOps TFutex> int rdLock(TFutex& ops, uint64_t timeoutTicks = 0ULL) noexcept
    {
        for (;;) {
            if (tryRdLock() == 0)
                return 0;
            const int seq = __atomic_load_n(&waitWord, __ATOMIC_ACQUIRE);
            if (__atomic_load_n(&state, __ATOMIC_RELAXED) >= 0)
                continue;
            const int waitRc = static_cast<int>(ops.wait(&waitWord, seq, timeoutTicks));
            if ((waitRc == kSyncErrTimedOut) && (tryRdLock() != 0))
                return kSyncErrTimedOut;
        }
    }

    /// @brief Try acquiring an exclusive write lock without blocking.
    /// @param selfTid Calling thread identifier.
    /// @return Zero on success, or `kSyncErrBusy` when readers or another writer hold the lock.
    int tryWrLock(uint64_t selfTid) noexcept
    {
        int expected = 0;
        if (__atomic_compare_exchange_n(&state, &expected, -1, false, __ATOMIC_ACQUIRE, __ATOMIC_RELAXED)) {
            writerOwner = selfTid;
            return 0;
        }
        return kSyncErrBusy;
    }

    /// @brief Acquire an exclusive write lock, waiting up to `timeoutTicks` (`0` = unbounded).
    /// @tparam TFutex Backend satisfying `FutexOps`.
    /// @param selfTid Calling thread identifier.
    /// @param ops Futex wait and wake backend.
    /// @param timeoutTicks Relative tick timeout, or `0` for unbounded wait.
    /// @return Zero on success, `kSyncErrDeadLk`, or `kSyncErrTimedOut`.
    template <FutexOps TFutex> int wrLock(uint64_t selfTid, TFutex& ops, uint64_t timeoutTicks = 0ULL) noexcept
    {
        if ((selfTid != 0ULL) && (__atomic_load_n(&state, __ATOMIC_RELAXED) == -1) && (writerOwner == selfTid))
            return kSyncErrDeadLk;
        for (;;) {
            if (tryWrLock(selfTid) == 0)
                return 0;
            const int seq = __atomic_load_n(&waitWord, __ATOMIC_ACQUIRE);
            if (__atomic_load_n(&state, __ATOMIC_RELAXED) == 0)
                continue;
            const int waitRc = static_cast<int>(ops.wait(&waitWord, seq, timeoutTicks));
            if ((waitRc == kSyncErrTimedOut) && (tryWrLock(selfTid) != 0))
                return kSyncErrTimedOut;
        }
    }

    /// @brief Release either a read or write lock and wake blocked waiters.
    /// @tparam TFutex Backend satisfying `FutexOps`.
    /// @param selfTid Calling thread identifier.
    /// @param ops Futex wait and wake backend.
    /// @return Zero on success, or `kSyncErrPerm` when caller does not own the lock.
    template <FutexOps TFutex> int unlock(uint64_t selfTid, TFutex& ops) noexcept
    {
        const int cur = __atomic_load_n(&state, __ATOMIC_RELAXED);
        if (cur == 0)
            return kSyncErrPerm;
        if (cur == -1) {
            // Write-locked: only the writer owner may unlock.
            if ((selfTid != 0ULL) && (writerOwner != selfTid))
                return kSyncErrPerm;
            writerOwner = 0ULL;
            __atomic_store_n(&state, 0, __ATOMIC_RELEASE);
            __atomic_fetch_add(&waitWord, 1, __ATOMIC_RELEASE);
            (void)ops.wake(&waitWord, 0x7FFFFFFF);
            return 0;
        }
        // Read-locked: any thread may release a read hold per POSIX.
        if (__atomic_fetch_sub(&state, 1, __ATOMIC_RELEASE) == 1) {
            __atomic_fetch_add(&waitWord, 1, __ATOMIC_RELEASE);
            (void)ops.wake(&waitWord, 0x7FFFFFFF);
        }
        return 0;
    }
};

/// @brief Reusable thread synchronisation barrier.
/// @satisfies POSIX-2024-SYNC-001-01
struct BarrierState {
    /// @brief Target participant thread count per generation.
    unsigned int count { 0U };
    /// @brief Number of threads currently waiting in this generation.
    unsigned int arrived { 0U };
    /// @brief Monotonic generation counter incremented upon release.
    int generation { 0 };
    /// @brief Internal spinlock word protecting `arrived` and `generation`.
    int lockWord { 0 };

    /// @brief Initialise the barrier for `targetCount` participating threads.
    /// @param targetCount Non-zero participant count.
    /// @return Zero on success, or `kSyncErrInval` when `targetCount == 0`.
    int init(unsigned int targetCount) noexcept
    {
        if (targetCount == 0U)
            return kSyncErrInval;
        count   = targetCount;
        arrived = 0U;
        __atomic_store_n(&generation, 0, __ATOMIC_RELAXED);
        __atomic_store_n(&lockWord, 0, __ATOMIC_RELAXED);
        return 0;
    }

    /// @brief Wait until `count` threads reach the barrier.
    /// @tparam TFutex Backend satisfying `FutexOps`.
    /// @param ops Futex wait and wake backend.
    /// @return `kBarrierSerialThread` for the last thread, `0` for others, or `kSyncErrInval`.
    template <FutexOps TFutex> int wait(TFutex& ops) noexcept
    {
        if (count == 0U)
            return kSyncErrInval;
        while (__atomic_exchange_n(&lockWord, 1, __ATOMIC_ACQUIRE) != 0) {}
        const int myGen = __atomic_load_n(&generation, __ATOMIC_RELAXED);
        ++arrived;
        if (arrived == count) {
            arrived = 0U;
            __atomic_store_n(&generation, myGen + 1, __ATOMIC_RELEASE);
            __atomic_store_n(&lockWord, 0, __ATOMIC_RELEASE);
            (void)ops.wake(&generation, 0x7FFFFFFF);
            return kBarrierSerialThread;
        }
        __atomic_store_n(&lockWord, 0, __ATOMIC_RELEASE);
        while (__atomic_load_n(&generation, __ATOMIC_ACQUIRE) == myGen)
            (void)ops.wait(&generation, myGen, 0ULL);
        return 0;
    }
};

/// @brief Futex-backed counting semaphore.
/// @satisfies POSIX-2024-SYNC-001-01
struct SemState {
    /// @brief Current available semaphore permit count.
    int count { 0 };
    /// @brief Non-zero number of threads sleeping on `count`.
    int waiters { 0 };

    /// @brief Initialise the semaphore with `initialValue`.
    /// @param initialValue Non-negative initial permit count.
    /// @return Zero on success, or `kSyncErrInval` when `initialValue < 0`.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates state via atomic builtin
    int init(int initialValue) noexcept
    {
        if (initialValue < 0)
            return kSyncErrInval;
        __atomic_store_n(&count, initialValue, __ATOMIC_RELAXED);
        __atomic_store_n(&waiters, 0, __ATOMIC_RELAXED);
        return 0;
    }

    /// @brief Decrement the semaphore without blocking when a permit is available.
    /// @return Zero on success, or `kSyncErrAgain` when `count == 0`.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates state via atomic builtin
    int tryWait() noexcept
    {
        for (;;) {
            int cur = __atomic_load_n(&count, __ATOMIC_RELAXED);
            if (cur <= 0)
                return kSyncErrAgain;
            if (__atomic_compare_exchange_n(&count, &cur, cur - 1, false, __ATOMIC_ACQUIRE, __ATOMIC_RELAXED))
                return 0;
        }
    }

    /// @brief Decrement the semaphore, waiting up to `timeoutTicks` (`0` = unbounded).
    /// @tparam TFutex Backend satisfying `FutexOps`.
    /// @param ops Futex wait and wake backend.
    /// @param timeoutTicks Relative tick timeout, or `0` for unbounded wait.
    /// @return Zero on success, or `kSyncErrTimedOut` on timeout.
    template <FutexOps TFutex> int wait(TFutex& ops, uint64_t timeoutTicks = 0ULL) noexcept
    {
        for (;;) {
            if (tryWait() == 0)
                return 0;
            __atomic_fetch_add(&waiters, 1, __ATOMIC_SEQ_CST);
            const int waitRc = static_cast<int>(ops.wait(&count, 0, timeoutTicks));
            __atomic_fetch_sub(&waiters, 1, __ATOMIC_SEQ_CST);
            if (waitRc == kSyncErrIntr)
                return kSyncErrIntr;
            if ((waitRc == kSyncErrTimedOut) && (tryWait() != 0))
                return kSyncErrTimedOut;
        }
    }

    /// @brief Increment the semaphore and wake one waiting thread when waiters exist.
    /// @tparam TFutex Backend satisfying `FutexOps`.
    /// @param ops Futex wait and wake backend.
    /// @return Zero on success, or `kSyncErrInval` on integer overflow.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates state via atomic builtin
    template <FutexOps TFutex> int post(TFutex& ops) noexcept
    {
        int cur = __atomic_load_n(&count, __ATOMIC_RELAXED);
        for (;;) {
            if (cur == 0x7FFFFFFF)
                return kSyncErrInval;
            if (__atomic_compare_exchange_n(&count, &cur, cur + 1, false, __ATOMIC_SEQ_CST, __ATOMIC_RELAXED))
                break;
        }
        if (__atomic_load_n(&waiters, __ATOMIC_SEQ_CST) > 0)
            (void)ops.wake(&count, 1);
        return 0;
    }

    /// @brief Read the current semaphore permit count into `outVal`.
    /// @param outVal Destination integer pointer.
    /// @return Zero on success, or `kSyncErrInval` when `outVal` is null.
    int getValue(int* outVal) const noexcept
    {
        if (outVal == nullptr)
            return kSyncErrInval;
        *outVal = __atomic_load_n(&count, __ATOMIC_RELAXED);
        return 0;
    }
};

/// @brief Lightweight atomic spinlock for short critical sections.
/// @satisfies POSIX-2024-SYNC-001-01
struct SpinState {
    /// @brief Atomic lock flag (`0` unlocked, `1` locked).
    int locked { 0 };

    /// @brief Initialise the spinlock in unlocked state.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates state via atomic builtin
    void init() noexcept
    {
        __atomic_store_n(&locked, 0, __ATOMIC_RELAXED);
    }

    /// @brief Try acquiring the spinlock once without spinning.
    /// @return Zero on acquisition, or `kSyncErrBusy` when already held.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates state via atomic builtin
    int tryLock() noexcept
    {
        int expected = 0;
        if (__atomic_compare_exchange_n(&locked, &expected, 1, false, __ATOMIC_ACQUIRE, __ATOMIC_RELAXED))
            return 0;
        return kSyncErrBusy;
    }

    /// @brief Spin until the spinlock is acquired.
    void lock() noexcept
    {
        while (tryLock() != 0) {}
    }

    /// @brief Release the spinlock.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates state via atomic builtin
    void unlock() noexcept
    {
        __atomic_store_n(&locked, 0, __ATOMIC_RELEASE);
    }
};

} // namespace victorios::libc
