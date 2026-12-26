#include "../ipc/IpcClient.hpp"
#include "victorios/libc/SignalOps.hpp"
#include "victorios/libc/SyncOps.hpp"
#include "victorios/sys/SignalState.hpp"

#include <errno.h>
#include <limits.h>
#include <pthread.h>
#include <sched.h>
#include <semaphore.h>
#include <signal.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

/// @brief Global stack-protector canary mirrored into new thread control blocks.
extern "C" uint64_t __stack_chk_guard;

#pragma GCC visibility push(hidden)
/// @brief Internal thread runtime helpers shared across pthread translation units.
namespace victorios::libc::thread_internal {

/// @brief Default user thread stack byte size.
inline constexpr size_t kDefaultThreadStackSize = 0x40000U;
/// @brief Total mapped byte size of one default-sized stack plus guard page.
inline constexpr size_t kDefaultThreadStackAllocSize = kDefaultThreadStackSize + 4096U;

/// @brief Kernel futex wait and wake adapter.
struct KernelFutexOps {
    /// @brief Block calling thread when futex word matches expected value. @param addr Input. @param expected Input.
    /// @param timeoutTicks Input. @return Result.
    int wait(int* addr, int expected, uint64_t timeoutTicks) noexcept;
    /// @brief Wake waiting threads on a futex word. @param addr Input. @param count Input. @return Result.
    int wake(int* addr, int count) noexcept;
};

/// @brief Global kernel futex adapter instance.
extern KernelFutexOps g_futexOps;
/// @brief Return the calling thread identifier.
uint64_t currentTid() noexcept;
/// @brief Return the active thread control block pointer.
victorios::libc::ThreadControlBlock* currentTcb() noexcept;
/// @brief Convert an absolute deadline to relative kernel timer ticks.
bool absTimeToTicks(
    clockid_t clockId, const struct timespec* abstime, uint64_t& outTicks, bool& alreadyExpired) noexcept;
/// @brief Register a robust mutex for owner-death tracking.
void registerRobustMutex(victorios::libc::MutexState* m) noexcept;
/// @brief Remove a robust mutex from owner-death tracking.
void unregisterRobustMutex(victorios::libc::MutexState* m) noexcept;
/// @brief Install the internal cancellation signal handler once per process.
void ensureCancelSignalInstalled() noexcept;
/// @brief Pop one cached default-sized thread stack, or return null.
void* popCachedThreadStack() noexcept;

/// @brief Reinterpret a pthread mutex pointer as internal state reference.
inline victorios::libc::MutexState& asMutex(pthread_mutex_t* m) noexcept
{
    return *__builtin_bit_cast(victorios::libc::MutexState*, m);
}
/// @brief Reinterpret a pthread condition variable pointer as internal state reference.
inline victorios::libc::CondState& asCond(pthread_cond_t* c) noexcept
{
    return *__builtin_bit_cast(victorios::libc::CondState*, c);
}
/// @brief Reinterpret a pthread read-write lock pointer as internal state reference.
inline victorios::libc::RwLockState& asRwLock(pthread_rwlock_t* r) noexcept
{
    return *__builtin_bit_cast(victorios::libc::RwLockState*, r);
}
/// @brief Reinterpret a pthread barrier pointer as internal state reference.
inline victorios::libc::BarrierState& asBarrier(pthread_barrier_t* b) noexcept
{
    return *__builtin_bit_cast(victorios::libc::BarrierState*, b);
}
/// @brief Reinterpret a pthread spinlock pointer as internal state reference.
inline victorios::libc::SpinState& asSpin(pthread_spinlock_t* s) noexcept
{
    return *__builtin_bit_cast(victorios::libc::SpinState*, s);
}
/// @brief Reinterpret a pthread once-control pointer as internal state reference.
inline victorios::libc::OnceState& asOnce(pthread_once_t* o) noexcept
{
    return *__builtin_bit_cast(victorios::libc::OnceState*, o);
}
/// @brief Reinterpret a POSIX semaphore pointer as internal state reference.
inline victorios::libc::SemState& asSem(sem_t* s) noexcept
{
    return *__builtin_bit_cast(victorios::libc::SemState*, s);
}

/// @brief Parsed thread creation attributes for `pthread_create`.
struct ThreadCreateSpec {
    /// @brief Detach state (`PTHREAD_CREATE_JOINABLE` or `PTHREAD_CREATE_DETACHED`).
    int detachState { PTHREAD_CREATE_JOINABLE };
    /// @brief Usable stack byte size.
    size_t stackSize { kDefaultThreadStackSize };
    /// @brief Guard page byte size.
    size_t guardSize { 4096U };
    /// @brief Usable stack base pointer.
    void* stackBase { nullptr };
    /// @brief Underlying allocation base including guard page.
    void* stackAllocBase { nullptr };
    /// @brief Underlying allocation size in bytes.
    size_t stackAllocSize { 0U };
    /// @brief Non-zero when libc owns and must unmap the stack.
    int stackOwned { 1 };
    /// @brief Non-zero when explicit scheduling parameters apply.
    int explicitSched { 0 };
    /// @brief Explicit scheduling policy.
    int attrPolicy { SCHED_OTHER };
    /// @brief Explicit scheduling priority.
    int attrPriority { 0 };
};

/// @brief Parse thread creation attributes into a creation specification.
int parseThreadCreateAttr(const pthread_attr_t* attr, ThreadCreateSpec& spec) noexcept;
/// @brief Populate initial control block and stack frame for a new thread.
void** initNewThreadFrame(victorios::libc::ThreadControlBlock* tcb, const ThreadCreateSpec& spec,
    void* (*startRoutine)(void*), void* arg) noexcept;
/// @brief Apply explicit scheduling policy and priority to a new thread.
void applyThreadExplicitSched(uint64_t tid, const ThreadCreateSpec& spec) noexcept;

} // namespace victorios::libc::thread_internal
#pragma GCC visibility pop

#pragma GCC visibility push(hidden)
/// @brief Internal thread creation attribute and scheduling helpers.
namespace victorios::libc::thread_internal {
/// @brief Parse scheduling inheritance fields from `attr` into `spec`. @param attr Input. @param spec Input. @return
/// Result.
/// @satisfies POSIX-2024-SYNC-001-05
int parseThreadSchedAttr(const pthread_attr_t* attr, ThreadCreateSpec& spec) noexcept
{
    if (attr->inheritsched == PTHREAD_INHERIT_SCHED)
        return 0;
    if (attr->inheritsched != PTHREAD_EXPLICIT_SCHED)
        return EINVAL;
    if (attr->schedpolicy != SCHED_OTHER && attr->schedpolicy != SCHED_FIFO && attr->schedpolicy != SCHED_RR)
        return EINVAL;
    spec.explicitSched = 1;
    spec.attrPolicy    = attr->schedpolicy;
    spec.attrPriority  = attr->sched_priority;
    return 0;
}

/// @brief Validate and unpack optional `pthread_attr_t` into `spec`. @param attr Input. @param spec Input. @return
/// Result.
/// @satisfies POSIX-2024-SYNC-001-05
int parseThreadCreateAttr(const pthread_attr_t* attr, ThreadCreateSpec& spec) noexcept
{
    if (attr != nullptr) {
        if (attr->detachstate != PTHREAD_CREATE_JOINABLE && attr->detachstate != PTHREAD_CREATE_DETACHED)
            return EINVAL;
        spec.detachState = attr->detachstate;
        if (attr->stacksize != 0U) {
            if (attr->stacksize < PTHREAD_STACK_MIN)
                return EINVAL;
            spec.stackSize = attr->stacksize;
        }
        if (attr->stackaddr != nullptr) {
            spec.stackBase  = attr->stackaddr;
            spec.stackOwned = 0;
            spec.guardSize  = 0U;
        } else {
            if (attr->guardsize > (~static_cast<size_t>(0U) - 4095U))
                return EINVAL;
            spec.guardSize = (attr->guardsize + 4095U) & ~static_cast<size_t>(4095U);
        }
        if (const int schedRc = parseThreadSchedAttr(attr, spec); schedRc != 0)
            return schedRc;
    }
    if (spec.stackOwned != 0) {
        if (spec.stackSize > (~static_cast<size_t>(0U) - 4095U))
            return EINVAL;
        spec.stackSize = (spec.stackSize + 4095U) & ~static_cast<size_t>(4095U);
        if (spec.stackSize > (~static_cast<size_t>(0U) - spec.guardSize))
            return EINVAL;
    }
    return 0;
}

/// @brief Apply explicit scheduling policy to a newly spawned thread. @param tid Input. @param spec Input.
/// @satisfies POSIX-2024-SYNC-001-05
void applyThreadExplicitSched(uint64_t tid, const ThreadCreateSpec& spec) noexcept
{
    if (spec.explicitSched == 0)
        return;
    if (spec.attrPolicy != SCHED_OTHER) {
        victorios::libc::detail::IpcLockGuard lock;
        victorios::ipc::IpcMessage rep {};
        (void)victorios::libc::detail::ipcClient().posixCall(victorios::ipc::PosixOp::SetScheduler, 0ULL,
            static_cast<uint64_t>(spec.attrPolicy), static_cast<uint64_t>(spec.attrPriority), rep);
        return;
    }
    (void)victorios::libc::detail::syscallTransport().syscall3(
        static_cast<uint64_t>(victorios::abi::SyscallNumber::SchedSetPolicy), tid,
        static_cast<uint64_t>(spec.attrPolicy), static_cast<uint64_t>(spec.attrPriority));
}

/// @brief Populate a newly allocated `TCB` and prepare its initial stack frame. @param tcb Input. @param spec Input.
/// @param startRoutine Input. @param arg Input. @return Result.
/// @satisfies POSIX-2024-SYNC-001-05
void** initNewThreadFrame(victorios::libc::ThreadControlBlock* tcb, const ThreadCreateSpec& spec,
    void* (*startRoutine)(void*), void* arg) noexcept
{
    tcb->self           = tcb;
    tcb->stackGuard     = __stack_chk_guard;
    tcb->stackBase      = spec.stackBase;
    tcb->stackSize      = spec.stackSize;
    tcb->stackAllocBase = spec.stackAllocBase;
    tcb->stackAllocSize = spec.stackAllocSize;
    tcb->stackOwned     = spec.stackOwned;
    tcb->detached       = (spec.detachState == PTHREAD_CREATE_DETACHED) ? 1 : 0;
    tcb->tidReady       = 0;

    uintptr_t top = (__builtin_bit_cast(uintptr_t, spec.stackBase) + spec.stackSize) & ~static_cast<uintptr_t>(0xFULL);
    auto** sp     = __builtin_bit_cast(void**, top);
    *--sp         = tcb;
    *--sp         = arg;
    *--sp         = __builtin_bit_cast(void*, startRoutine);
    return sp;
}

} // namespace victorios::libc::thread_internal
#pragma GCC visibility pop

/// @brief Execute `init_routine` once using `once_control`.
namespace {
using namespace victorios::libc::thread_internal;

/// @brief Reset a once-control stuck in the running state after cancellation. @param arg Input.
/// @satisfies POSIX-2024-SYNC-001-05
void onceCancelCleanup(void* arg) noexcept
{
    auto* once   = static_cast<victorios::libc::OnceState*>(arg);
    int expected = 1;
    if (__atomic_compare_exchange_n(&once->state, &expected, 0, false, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
        (void)g_futexOps.wake(&once->state, 0x7FFFFFFF);
    }
}

} // namespace

/// @brief Execute `init_routine` exactly once for `once_control`.
extern "C" {
using namespace victorios::libc::thread_internal;

/// @brief Initialise mutex `mutex` with optional attributes `attr`.
/// @satisfies POSIX-2024-SYNC-001-05
int pthread_mutex_init(pthread_mutex_t* mutex, const pthread_mutexattr_t* attr)
{
    if (mutex == nullptr)
        return EINVAL;
    const int type   = attr != nullptr ? attr->type : PTHREAD_MUTEX_DEFAULT;
    const int robust = attr != nullptr ? attr->robust : PTHREAD_MUTEX_STALLED;
    const int rc     = asMutex(mutex).init(
        type, robust == PTHREAD_MUTEX_ROBUST ? victorios::libc::kMutexRobust : victorios::libc::kMutexStalled);
    if (rc == 0) {
        if (robust == PTHREAD_MUTEX_ROBUST)
            registerRobustMutex(&asMutex(mutex));
        else
            unregisterRobustMutex(&asMutex(mutex));
    }
    return rc;
}

/// @brief Destroy mutex `mutex`.
/// @satisfies POSIX-2024-SYNC-001-05
int pthread_mutex_destroy(pthread_mutex_t* mutex)
{
    if (mutex == nullptr)
        return EINVAL;
    const int st       = __atomic_load_n(&mutex->state, __ATOMIC_RELAXED);
    const uint64_t own = __atomic_load_n(&mutex->owner, __ATOMIC_RELAXED);
    if (st != 0 && own != 0ULL && own != currentTid())
        return EBUSY;
    unregisterRobustMutex(&asMutex(mutex));
    return 0;
}

/// @brief Acquire `mutex`, blocking until available.
/// @satisfies POSIX-2024-SYNC-001-05
int pthread_mutex_lock(pthread_mutex_t* mutex)
{
    if (mutex == nullptr)
        return EINVAL;
    return asMutex(mutex).lock(currentTid(), g_futexOps);
}

/// @brief Try acquiring `mutex` without blocking.
/// @satisfies POSIX-2024-SYNC-001-05
int pthread_mutex_trylock(pthread_mutex_t* mutex)
{
    if (mutex == nullptr)
        return EINVAL;
    return asMutex(mutex).tryLock(currentTid());
}

/// @brief Acquire `mutex` before absolute `CLOCK_REALTIME` deadline `abstime`.
/// @satisfies POSIX-2024-SYNC-001-05
int pthread_mutex_timedlock(pthread_mutex_t* mutex, const struct timespec* abstime)
{
    if (mutex == nullptr)
        return EINVAL;
    const int tryRc = asMutex(mutex).tryLock(currentTid());
    if (tryRc != EBUSY)
        return tryRc;
    uint64_t ticks = 0ULL;
    bool expired   = false;
    if (!absTimeToTicks(CLOCK_REALTIME, abstime, ticks, expired))
        return EINVAL;
    if (expired)
        return ETIMEDOUT;
    return asMutex(mutex).timedLock(currentTid(), ticks, g_futexOps);
}

/// @brief Release `mutex`.
/// @satisfies POSIX-2024-SYNC-001-15
int pthread_mutex_unlock(pthread_mutex_t* mutex)
{
    if (mutex == nullptr)
        return EINVAL;
    return asMutex(mutex).unlock(currentTid(), g_futexOps);
}

/// @brief Initialise mutex attributes `attr`.
/// @satisfies POSIX-2024-SYNC-001-15
int pthread_mutexattr_init(pthread_mutexattr_t* attr)
{
    if (attr == nullptr)
        return EINVAL;
    attr->type     = PTHREAD_MUTEX_DEFAULT;
    attr->pshared  = PTHREAD_PROCESS_PRIVATE;
    attr->robust   = PTHREAD_MUTEX_STALLED;
    attr->protocol = PTHREAD_PRIO_NONE;
    return 0;
}

/// @brief Destroy mutex attributes `attr`.
/// @satisfies POSIX-2024-SYNC-001-15
int pthread_mutexattr_destroy(pthread_mutexattr_t* attr)
{
    return attr != nullptr ? 0 : EINVAL;
}

/// @brief Set mutex type on `attr`.
/// @satisfies POSIX-2024-SYNC-001-15
int pthread_mutexattr_settype(pthread_mutexattr_t* attr, int type)
{
    if (attr == nullptr
        || (type != PTHREAD_MUTEX_NORMAL && type != PTHREAD_MUTEX_RECURSIVE && type != PTHREAD_MUTEX_ERRORCHECK))
        return EINVAL;
    attr->type = type;
    return 0;
}

/// @brief Set the priority protocol of a mutex attribute object.
/// @satisfies POSIX-2024-SYNC-001-15
int pthread_mutexattr_setprotocol(pthread_mutexattr_t* attr, int protocol)
{
    if (attr == nullptr
        || (protocol != PTHREAD_PRIO_NONE && protocol != PTHREAD_PRIO_INHERIT && protocol != PTHREAD_PRIO_PROTECT))
        return EINVAL;
    attr->protocol = protocol;
    return 0;
}

/// @brief Get the priority protocol of a mutex attribute object.
/// @satisfies POSIX-2024-SYNC-001-15
int pthread_mutexattr_getprotocol(const pthread_mutexattr_t* attr, int* protocol)
{
    if (attr == nullptr || protocol == nullptr)
        return EINVAL;
    *protocol = attr->protocol;
    return 0;
}

/// @brief Set the robust attribute of a mutex attribute object.
/// @satisfies POSIX-2024-SYNC-001-15
int pthread_mutexattr_setrobust(pthread_mutexattr_t* attr, int robust)
{
    if (attr == nullptr || (robust != PTHREAD_MUTEX_ROBUST && robust != PTHREAD_MUTEX_STALLED))
        return EINVAL;
    attr->robust = robust;
    return 0;
}

/// @brief Get the robust attribute of a mutex attribute object.
/// @satisfies POSIX-2024-SYNC-001-15
int pthread_mutexattr_getrobust(const pthread_mutexattr_t* attr, int* robust)
{
    if (attr == nullptr || robust == nullptr)
        return EINVAL;
    *robust = attr->robust;
    return 0;
}

/// @brief Mark a robust mutex consistent after owner death.
/// @satisfies POSIX-2024-SYNC-001-15
int pthread_mutex_consistent(pthread_mutex_t* mutex)
{
    if (mutex == nullptr)
        return EINVAL;
    return asMutex(mutex).consistent(currentTid());
}

/// @brief Read mutex type from `attr`.
/// @satisfies POSIX-2024-SYNC-001-15
int pthread_mutexattr_gettype(const pthread_mutexattr_t* attr, int* type)
{
    if (attr == nullptr || type == nullptr)
        return EINVAL;
    *type = attr->type;
    return 0;
}

/// @brief Set sharing scope on `attr`.
/// @satisfies POSIX-2024-SYNC-001-16
int pthread_mutexattr_setpshared(pthread_mutexattr_t* attr, int pshared)
{
    if (attr == nullptr || (pshared != PTHREAD_PROCESS_PRIVATE && pshared != PTHREAD_PROCESS_SHARED))
        return EINVAL;
    attr->pshared = pshared;
    return 0;
}

/// @brief Read sharing scope from `attr`.
/// @satisfies POSIX-2024-SYNC-001-16
int pthread_mutexattr_getpshared(const pthread_mutexattr_t* attr, int* pshared)
{
    if (attr == nullptr || pshared == nullptr)
        return EINVAL;
    *pshared = attr->pshared;
    return 0;
}

/// @brief Initialise condition variable `cond` with optional `attr`.
/// @satisfies POSIX-2024-SYNC-001-16
int pthread_cond_init(pthread_cond_t* cond, const pthread_condattr_t* attr)
{
    if (cond == nullptr)
        return EINVAL;
    cond->seq      = 0;
    cond->clock_id = attr != nullptr ? attr->clock_id : CLOCK_REALTIME;
    return 0;
}

/// @brief Destroy condition variable `cond`.
/// @satisfies POSIX-2024-SYNC-001-16
int pthread_cond_destroy(pthread_cond_t* cond)
{
    return cond != nullptr ? 0 : EINVAL;
}

/// @brief Atomically unlock `mutex` and wait for `cond` notification.
/// @satisfies POSIX-2024-SYNC-001-16
int pthread_cond_wait(pthread_cond_t* cond, pthread_mutex_t* mutex)
{
    if (cond == nullptr || mutex == nullptr)
        return EINVAL;
    // Cancellation point: if a cancellation is already pending, act before
    // releasing the mutex so cleanup handlers observe it as owned (POSIX).
    pthread_testcancel();
    const int observed = __atomic_load_n(&cond->seq, __ATOMIC_ACQUIRE);
    const int unlockRc = asMutex(mutex).unlock(currentTid(), g_futexOps);
    if (unlockRc != 0)
        return unlockRc;
    while (__atomic_load_n(&cond->seq, __ATOMIC_ACQUIRE) == observed) {
        (void)g_futexOps.wait(&cond->seq, observed, 0ULL);
        // On cancellation, re-acquire the mutex before unwinding so cleanup
        // handlers observe the mutex as owned (POSIX cond_wait semantics).
        auto* tcb = currentTcb();
        if (tcb->cancelState == PTHREAD_CANCEL_ENABLE && __atomic_load_n(&tcb->cancelPending, __ATOMIC_ACQUIRE) != 0) {
            (void)asMutex(mutex).lock(currentTid(), g_futexOps);
            pthread_testcancel();
        }
    }
    const int lockRc = asMutex(mutex).lock(currentTid(), g_futexOps);
    if (lockRc == 0)
        pthread_testcancel();
    return lockRc;
}

/// @brief Block on `cond->seq` until changed or `ticks` elapses, handling cancellation.
/// @satisfies POSIX-2024-SYNC-001-16
static int condTimedWaitLoop(pthread_cond_t* cond, pthread_mutex_t* mutex, int observed, uint64_t ticks) noexcept
{
    for (;;) {
        if (__atomic_load_n(&cond->seq, __ATOMIC_ACQUIRE) != observed)
            return 0;
        const int rc = g_futexOps.wait(&cond->seq, observed, ticks);
        if (rc == victorios::libc::kSyncErrTimedOut && __atomic_load_n(&cond->seq, __ATOMIC_ACQUIRE) == observed)
            return ETIMEDOUT;
        if (rc == victorios::libc::kSyncErrIntr) {
            auto* tcb = currentTcb();
            if (tcb->cancelState == PTHREAD_CANCEL_ENABLE
                && __atomic_load_n(&tcb->cancelPending, __ATOMIC_ACQUIRE) != 0) {
                (void)asMutex(mutex).lock(currentTid(), g_futexOps);
                pthread_testcancel();
            }
        }
    }
}

/// @brief Wait on `cond` until absolute deadline `abstime`.
/// @satisfies POSIX-2024-SYNC-001-16
int pthread_cond_timedwait(pthread_cond_t* cond, pthread_mutex_t* mutex, const struct timespec* abstime)
{
    if (cond == nullptr || mutex == nullptr)
        return EINVAL;
    pthread_testcancel();
    uint64_t ticks = 0ULL;
    bool expired   = false;
    if (!absTimeToTicks(cond->clock_id, abstime, ticks, expired))
        return EINVAL;
    const int observed = __atomic_load_n(&cond->seq, __ATOMIC_ACQUIRE);
    const int unlockRc = asMutex(mutex).unlock(currentTid(), g_futexOps);
    if (unlockRc != 0)
        return unlockRc;
    const int waitRc = expired ? ETIMEDOUT : condTimedWaitLoop(cond, mutex, observed, ticks);
    const int lockRc = asMutex(mutex).lock(currentTid(), g_futexOps);
    if (lockRc == 0)
        pthread_testcancel();
    return waitRc != 0 ? waitRc : lockRc;
}

/// @brief Wake one thread waiting on `cond`.
/// @satisfies POSIX-2024-SYNC-001-16
int pthread_cond_signal(pthread_cond_t* cond)
{
    if (cond == nullptr)
        return EINVAL;
    __atomic_fetch_add(&cond->seq, 1, __ATOMIC_RELEASE);
    (void)g_futexOps.wake(&cond->seq, 1);
    return 0;
}

/// @brief Wake all threads waiting on `cond`.
/// @satisfies POSIX-2024-SYNC-001-16
int pthread_cond_broadcast(pthread_cond_t* cond)
{
    if (cond == nullptr)
        return EINVAL;
    __atomic_fetch_add(&cond->seq, 1, __ATOMIC_RELEASE);
    (void)g_futexOps.wake(&cond->seq, 0x7FFFFFFF);
    return 0;
}

/// @brief Read process-shared flag from condition attributes `attr`.
/// @satisfies POSIX-2024-SYNC-001-16
int pthread_condattr_getpshared(const pthread_condattr_t* attr, int* pshared)
{
    if (attr == nullptr || pshared == nullptr)
        return EINVAL;
    *pshared = attr->pshared;
    return 0;
}

/// @brief Initialise condition variable attributes `attr`.
/// @satisfies POSIX-2024-SYNC-001-17
int pthread_condattr_init(pthread_condattr_t* attr)
{
    if (attr == nullptr)
        return EINVAL;
    attr->clock_id = CLOCK_REALTIME;
    attr->pshared  = PTHREAD_PROCESS_PRIVATE;
    return 0;
}

/// @brief Destroy condition variable attributes `attr`.
/// @satisfies POSIX-2024-SYNC-001-17
int pthread_condattr_destroy(pthread_condattr_t* attr)
{
    return attr != nullptr ? 0 : EINVAL;
}

/// @brief Set clock source on `attr`.
/// @satisfies POSIX-2024-SYNC-001-17
int pthread_condattr_setclock(pthread_condattr_t* attr, clockid_t clock_id)
{
    if (attr == nullptr || (clock_id != CLOCK_REALTIME && clock_id != CLOCK_MONOTONIC))
        return EINVAL;
    attr->clock_id = clock_id;
    return 0;
}

/// @brief Read clock source from `attr`.
/// @satisfies POSIX-2024-SYNC-001-17
int pthread_condattr_getclock(const pthread_condattr_t* attr, clockid_t* clock_id)
{
    if (attr == nullptr || clock_id == nullptr)
        return EINVAL;
    *clock_id = attr->clock_id;
    return 0;
}

/// @brief Set sharing scope on `attr`.
/// @satisfies POSIX-2024-SYNC-001-17
int pthread_condattr_setpshared(pthread_condattr_t* attr, int pshared)
{
    if (attr == nullptr || (pshared != PTHREAD_PROCESS_PRIVATE && pshared != PTHREAD_PROCESS_SHARED))
        return EINVAL;
    attr->pshared = pshared;
    return 0;
}

/// @brief Execute an initialisation routine exactly once.
/// @satisfies POSIX-2024-SYNC-001-17
int pthread_once(pthread_once_t* once_control, void (*init_routine)(void))
{
    if (once_control == nullptr || init_routine == nullptr)
        return EINVAL;
    auto& once = asOnce(once_control);
    for (;;) {
        if (__atomic_load_n(&once.state, __ATOMIC_ACQUIRE) == 2)
            return 0;
        int expected = 0;
        if (__atomic_compare_exchange_n(&once.state, &expected, 1, false, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
            // If this thread is cancelled during init, reset to "never called".
            pthread_cleanup_push(onceCancelCleanup, &once);
            init_routine();
            pthread_cleanup_pop(0);
            __atomic_store_n(&once.state, 2, __ATOMIC_RELEASE);
            (void)g_futexOps.wake(&once.state, 0x7FFFFFFF);
            return 0;
        }
        while (__atomic_load_n(&once.state, __ATOMIC_ACQUIRE) == 1) {
            pthread_testcancel();
            (void)g_futexOps.wait(&once.state, 1, 0ULL);
        }
    }
}

/// @brief Acquire `mutex` before `abstime` measured on `clock_id`.
/// @satisfies POSIX-2024-SYNC-001-17
int pthread_mutex_clocklock(pthread_mutex_t* mutex, clockid_t clock_id, const struct timespec* abstime)
{
    if (!victorios::libc::isValidSyncClockId(static_cast<int>(clock_id)))
        return EINVAL;
    return pthread_mutex_timedlock(mutex, abstime);
}

/// @brief Wait on `cond` before `abstime` measured on `clock_id`.
/// @satisfies POSIX-2024-SYNC-001-17
int pthread_cond_clockwait(
    pthread_cond_t* cond, pthread_mutex_t* mutex, clockid_t clock_id, const struct timespec* abstime)
{
    if (!victorios::libc::isValidSyncClockId(static_cast<int>(clock_id)))
        return EINVAL;
    return pthread_cond_timedwait(cond, mutex, abstime);
}

} // extern "C"
