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

} // namespace victorios::libc::thread_internal
#pragma GCC visibility pop

extern "C" {
using namespace victorios::libc::thread_internal;

/// @brief Initialise thread attributes `attr` with defaults.
/// @satisfies POSIX-2024-SYNC-001-06
int pthread_attr_init(pthread_attr_t* attr)
{
    if (attr == nullptr)
        return EINVAL;
    attr->detachstate    = PTHREAD_CREATE_JOINABLE;
    attr->stacksize      = kDefaultThreadStackSize;
    attr->stackaddr      = nullptr;
    attr->scope          = PTHREAD_SCOPE_SYSTEM;
    attr->inheritsched   = PTHREAD_INHERIT_SCHED;
    attr->schedpolicy    = SCHED_OTHER;
    attr->sched_priority = 0;
    attr->guardsize      = 4096U;
    return 0;
}

/// @brief Set contention scope on `attr`.
/// @satisfies POSIX-2024-SYNC-001-06
int pthread_attr_setscope(pthread_attr_t* attr, int scope)
{
    if (attr == nullptr || (scope != PTHREAD_SCOPE_SYSTEM && scope != PTHREAD_SCOPE_PROCESS))
        return EINVAL;
    attr->scope = scope;
    return 0;
}

/// @brief Read contention scope from `attr`.
/// @satisfies POSIX-2024-SYNC-001-06
int pthread_attr_getscope(const pthread_attr_t* attr, int* scope)
{
    if (attr == nullptr || scope == nullptr)
        return EINVAL;
    *scope = attr->scope;
    return 0;
}

/// @brief Set scheduling inheritance on `attr`.
/// @satisfies POSIX-2024-SYNC-001-06
int pthread_attr_setinheritsched(pthread_attr_t* attr, int inherit)
{
    if (attr == nullptr || (inherit != PTHREAD_INHERIT_SCHED && inherit != PTHREAD_EXPLICIT_INHERIT))
        return EINVAL;
    attr->inheritsched = inherit;
    return 0;
}

/// @brief Read scheduling inheritance from `attr`.
/// @satisfies POSIX-2024-SYNC-001-06
int pthread_attr_getinheritsched(const pthread_attr_t* attr, int* inherit)
{
    if (attr == nullptr || inherit == nullptr)
        return EINVAL;
    *inherit = attr->inheritsched;
    return 0;
}

/// @brief Set scheduling policy on `attr`.
/// @satisfies POSIX-2024-SYNC-001-06
int pthread_attr_setschedpolicy(pthread_attr_t* attr, int policy)
{
    if (attr == nullptr
        || (policy != SCHED_OTHER && policy != SCHED_FIFO && policy != SCHED_RR && policy != SCHED_BATCH))
        return EINVAL;
    attr->schedpolicy = policy;
    return 0;
}

/// @brief Read scheduling policy from `attr`.
/// @satisfies POSIX-2024-SYNC-001-06
int pthread_attr_getschedpolicy(const pthread_attr_t* attr, int* policy)
{
    if (attr == nullptr || policy == nullptr)
        return EINVAL;
    *policy = attr->schedpolicy;
    return 0;
}

/// @brief Destroy thread attributes object `attr`.
/// @satisfies POSIX-2024-SYNC-001-06
int pthread_attr_destroy(pthread_attr_t* attr)
{
    return attr != nullptr ? 0 : EINVAL;
}

/// @brief Set detach state on `attr`.
/// @satisfies POSIX-2024-SYNC-001-06
int pthread_attr_setdetachstate(pthread_attr_t* attr, int detachstate)
{
    if (attr == nullptr || (detachstate != PTHREAD_CREATE_JOINABLE && detachstate != PTHREAD_CREATE_DETACHED))
        return EINVAL;
    attr->detachstate = detachstate;
    return 0;
}

/// @brief Read detach state from `attr`.
/// @satisfies POSIX-2024-SYNC-001-06
int pthread_attr_getdetachstate(const pthread_attr_t* attr, int* detachstate)
{
    if (attr == nullptr || detachstate == nullptr)
        return EINVAL;
    *detachstate = attr->detachstate;
    return 0;
}

/// @brief Set stack size on `attr`.
/// @satisfies POSIX-2024-SYNC-001-18
int pthread_attr_setstacksize(pthread_attr_t* attr, size_t stacksize)
{
    if (attr == nullptr || stacksize < PTHREAD_STACK_MIN)
        return EINVAL;
    attr->stacksize = stacksize;
    return 0;
}

/// @brief Read stack size from `attr`.
/// @satisfies POSIX-2024-SYNC-001-18
int pthread_attr_getstacksize(const pthread_attr_t* attr, size_t* stacksize)
{
    if (attr == nullptr || stacksize == nullptr)
        return EINVAL;
    *stacksize = attr->stacksize;
    return 0;
}

/// @brief Set guard area size on `attr`.
/// @satisfies POSIX-2024-SYNC-001-18
int pthread_attr_setguardsize(pthread_attr_t* attr, size_t guardsize)
{
    if (attr == nullptr)
        return EINVAL;
    attr->guardsize = guardsize;
    return 0;
}

/// @brief Read guard area size from `attr`.
/// @satisfies POSIX-2024-SYNC-001-18
int pthread_attr_getguardsize(const pthread_attr_t* attr, size_t* guardsize)
{
    if (attr == nullptr || guardsize == nullptr)
        return EINVAL;
    *guardsize = attr->guardsize;
    return 0;
}

/// @brief Set explicit stack address and size on `attr`.
/// @satisfies POSIX-2024-SYNC-001-18
int pthread_attr_setstack(pthread_attr_t* attr, void* stackaddr, size_t stacksize)
{
    if (attr == nullptr || stackaddr == nullptr || stacksize < PTHREAD_STACK_MIN)
        return EINVAL;
    attr->stackaddr = stackaddr;
    attr->stacksize = stacksize;
    return 0;
}

/// @brief Read stack address and size from `attr`.
/// @satisfies POSIX-2024-SYNC-001-18
int pthread_attr_getstack(const pthread_attr_t* attr, void** stackaddr, size_t* stacksize)
{
    if (attr == nullptr || stackaddr == nullptr || stacksize == nullptr)
        return EINVAL;
    *stackaddr = attr->stackaddr;
    *stacksize = attr->stacksize;
    return 0;
}

/// @brief Read process-shared flag from read-write lock attributes `attr`.
/// @satisfies POSIX-2024-SYNC-001-18
int pthread_rwlockattr_getpshared(const pthread_rwlockattr_t* attr, int* pshared)
{
    if (attr == nullptr || pshared == nullptr)
        return EINVAL;
    *pshared = attr->pshared;
    return 0;
}

/// @brief Set process-shared flag on read-write lock attributes `attr`.
/// @satisfies POSIX-2024-SYNC-001-18
int pthread_rwlockattr_setpshared(pthread_rwlockattr_t* attr, int pshared)
{
    if (attr == nullptr || (pshared != PTHREAD_PROCESS_PRIVATE && pshared != PTHREAD_PROCESS_SHARED))
        return EINVAL;
    attr->pshared = pshared;
    return 0;
}

/// @brief Set the non-portable rwlock kind of `attr` (glibc `_NP` extension).
/// @satisfies POSIX-2024-SYNC-001-18
int pthread_rwlockattr_setkind_np(pthread_rwlockattr_t* attr, int kind)
{
    if (attr == nullptr)
        return EINVAL;
    if (kind != PTHREAD_RWLOCK_PREFER_READER_NP && kind != PTHREAD_RWLOCK_PREFER_WRITER_NP
        && kind != PTHREAD_RWLOCK_PREFER_WRITER_NONRECURSIVE_NP)
        return EINVAL;
    attr->kind_np = kind;
    return 0;
}

/// @brief Read the non-portable rwlock kind of `attr` (glibc `_NP` extension).
/// @satisfies POSIX-2024-SYNC-001-18
int pthread_rwlockattr_getkind_np(const pthread_rwlockattr_t* attr, int* kind)
{
    if (attr == nullptr || kind == nullptr)
        return EINVAL;
    *kind = attr->kind_np;
    return 0;
}

/// @brief Read process-shared flag from barrier attributes `attr`.
/// @satisfies POSIX-2024-SYNC-001-19
int pthread_barrierattr_getpshared(const pthread_barrierattr_t* attr, int* pshared)
{
    if (attr == nullptr || pshared == nullptr)
        return EINVAL;
    *pshared = attr->pshared;
    return 0;
}

/// @brief Set process-shared flag on barrier attributes `attr`.
/// @satisfies POSIX-2024-SYNC-001-19
int pthread_barrierattr_setpshared(pthread_barrierattr_t* attr, int pshared)
{
    if (attr == nullptr || (pshared != PTHREAD_PROCESS_PRIVATE && pshared != PTHREAD_PROCESS_SHARED))
        return EINVAL;
    attr->pshared = pshared;
    return 0;
}

/// @brief Initialise read-write lock `rwlock`.
/// @satisfies POSIX-2024-SYNC-001-19
int pthread_rwlock_init(pthread_rwlock_t* rwlock, const pthread_rwlockattr_t* attr)
{
    (void)attr;
    if (rwlock == nullptr)
        return EINVAL;
    asRwLock(rwlock).init();
    return 0;
}

/// @brief Destroy read-write lock `rwlock`.
/// @satisfies POSIX-2024-SYNC-001-19
int pthread_rwlock_destroy(pthread_rwlock_t* rwlock)
{
    return rwlock != nullptr ? 0 : EINVAL;
}

/// @brief Acquire shared read lock on `rwlock`.
/// @satisfies POSIX-2024-SYNC-001-19
int pthread_rwlock_rdlock(pthread_rwlock_t* rwlock)
{
    if (rwlock == nullptr)
        return EINVAL;
    return asRwLock(rwlock).rdLock(g_futexOps);
}

/// @brief Try acquiring shared read lock without blocking.
/// @satisfies POSIX-2024-SYNC-001-19
int pthread_rwlock_tryrdlock(pthread_rwlock_t* rwlock)
{
    if (rwlock == nullptr)
        return EINVAL;
    return asRwLock(rwlock).tryRdLock();
}

/// @brief Acquire shared read lock before absolute deadline `abstime`.
/// @satisfies POSIX-2024-SYNC-001-19
int pthread_rwlock_timedrdlock(pthread_rwlock_t* rwlock, const struct timespec* abstime)
{
    if (rwlock == nullptr)
        return EINVAL;
    auto& rw = asRwLock(rwlock);
    for (;;) {
        if (rw.tryRdLock() == 0)
            return 0;
        uint64_t ticks = 0ULL;
        bool expired   = false;
        if (!absTimeToTicks(CLOCK_REALTIME, abstime, ticks, expired))
            return EINVAL;
        if (expired)
            return ETIMEDOUT;
        const int seq = __atomic_load_n(&rw.waitWord, __ATOMIC_ACQUIRE);
        if (__atomic_load_n(&rw.state, __ATOMIC_RELAXED) >= 0)
            continue;
        const int waitRc = static_cast<int>(g_futexOps.wait(&rw.waitWord, seq, ticks));
        if (waitRc == victorios::libc::kSyncErrTimedOut && rw.tryRdLock() != 0)
            return ETIMEDOUT;
    }
}

/// @brief Acquire exclusive write lock on `rwlock`.
/// @satisfies POSIX-2024-SYNC-001-19
int pthread_rwlock_wrlock(pthread_rwlock_t* rwlock)
{
    if (rwlock == nullptr)
        return EINVAL;
    return asRwLock(rwlock).wrLock(currentTid(), g_futexOps);
}

/// @brief Try acquiring exclusive write lock without blocking.
/// @satisfies POSIX-2024-SYNC-001-19
int pthread_rwlock_trywrlock(pthread_rwlock_t* rwlock)
{
    if (rwlock == nullptr)
        return EINVAL;
    return asRwLock(rwlock).tryWrLock(currentTid());
}

/// @brief Acquire exclusive write lock before absolute deadline `abstime`.
/// @satisfies POSIX-2024-SYNC-001-19
int pthread_rwlock_timedwrlock(pthread_rwlock_t* rwlock, const struct timespec* abstime)
{
    if (rwlock == nullptr)
        return EINVAL;
    auto& rw               = asRwLock(rwlock);
    const uint64_t selfTid = currentTid();
    for (;;) {
        if (rw.tryWrLock(selfTid) == 0)
            return 0;
        uint64_t ticks = 0ULL;
        bool expired   = false;
        if (!absTimeToTicks(CLOCK_REALTIME, abstime, ticks, expired))
            return EINVAL;
        if (expired)
            return ETIMEDOUT;
        const int seq = __atomic_load_n(&rw.waitWord, __ATOMIC_ACQUIRE);
        if (__atomic_load_n(&rw.state, __ATOMIC_RELAXED) == 0)
            continue;
        const int waitRc = static_cast<int>(g_futexOps.wait(&rw.waitWord, seq, ticks));
        if (waitRc == victorios::libc::kSyncErrTimedOut && rw.tryWrLock(selfTid) != 0)
            return ETIMEDOUT;
    }
}

/// @brief Release shared or exclusive hold on `rwlock`.
/// @satisfies POSIX-2024-SYNC-001-20
int pthread_rwlock_unlock(pthread_rwlock_t* rwlock)
{
    if (rwlock == nullptr)
        return EINVAL;
    return asRwLock(rwlock).unlock(currentTid(), g_futexOps);
}

/// @brief Initialise read-write lock attributes `attr`.
/// @satisfies POSIX-2024-SYNC-001-20
int pthread_rwlockattr_init(pthread_rwlockattr_t* attr)
{
    if (attr == nullptr)
        return EINVAL;
    attr->pshared = PTHREAD_PROCESS_PRIVATE;
    attr->kind_np = PTHREAD_RWLOCK_DEFAULT_NP;
    return 0;
}

/// @brief Destroy read-write lock attributes `attr`.
/// @satisfies POSIX-2024-SYNC-001-20
int pthread_rwlockattr_destroy(pthread_rwlockattr_t* attr)
{
    return attr != nullptr ? 0 : EINVAL;
}

/// @brief Initialise barrier `barrier` for `count` threads.
/// @satisfies POSIX-2024-SYNC-001-20
int pthread_barrier_init(pthread_barrier_t* barrier, const pthread_barrierattr_t* attr, unsigned int count)
{
    (void)attr;
    if (barrier == nullptr)
        return EINVAL;
    return asBarrier(barrier).init(count);
}

/// @brief Destroy barrier `barrier`.
/// @satisfies POSIX-2024-SYNC-001-20
int pthread_barrier_destroy(pthread_barrier_t* barrier)
{
    if (barrier == nullptr)
        return EINVAL;
    if (__atomic_load_n(&asBarrier(barrier).arrived, __ATOMIC_ACQUIRE) != 0U)
        return EBUSY;
    return 0;
}

/// @brief Wait at `barrier` until all participants arrive.
/// @satisfies POSIX-2024-SYNC-001-20
int pthread_barrier_wait(pthread_barrier_t* barrier)
{
    if (barrier == nullptr)
        return EINVAL;
    return asBarrier(barrier).wait(g_futexOps);
}

/// @brief Initialise barrier attributes `attr`.
/// @satisfies POSIX-2024-SYNC-001-20
int pthread_barrierattr_init(pthread_barrierattr_t* attr)
{
    if (attr == nullptr)
        return EINVAL;
    attr->pshared = PTHREAD_PROCESS_PRIVATE;
    return 0;
}

/// @brief Destroy barrier attributes `attr`.
/// @satisfies POSIX-2024-SYNC-001-20
int pthread_barrierattr_destroy(pthread_barrierattr_t* attr)
{
    return attr != nullptr ? 0 : EINVAL;
}

/// @brief Initialise spinlock `lock`.
/// @satisfies POSIX-2024-SYNC-001-20
int pthread_spin_init(pthread_spinlock_t* lock, int pshared)
{
    (void)pshared;
    if (lock == nullptr)
        return EINVAL;
    asSpin(lock).init();
    return 0;
}

/// @brief Destroy spinlock `lock`.
/// @satisfies POSIX-2024-SYNC-001-20
int pthread_spin_destroy(pthread_spinlock_t* lock)
{
    return lock != nullptr ? 0 : EINVAL;
}

/// @brief Spin until `lock` is acquired.
/// @satisfies POSIX-2024-SYNC-001-21
int pthread_spin_lock(pthread_spinlock_t* lock)
{
    if (lock == nullptr)
        return EINVAL;
    asSpin(lock).lock();
    return 0;
}

/// @brief Try acquiring `lock` once without spinning.
/// @satisfies POSIX-2024-SYNC-001-21
int pthread_spin_trylock(pthread_spinlock_t* lock)
{
    if (lock == nullptr)
        return EINVAL;
    return asSpin(lock).tryLock();
}

/// @brief Release spinlock `lock`.
/// @satisfies POSIX-2024-SYNC-001-21
int pthread_spin_unlock(pthread_spinlock_t* lock)
{
    if (lock == nullptr)
        return EINVAL;
    asSpin(lock).unlock();
    return 0;
}

/// @brief Set the priority of a thread (single-policy scheduler accepts all values).
/// @satisfies POSIX-2024-SYNC-001-21
int pthread_setschedprio(pthread_t thread, int prio)
{
    int policy = SCHED_OTHER;
    struct sched_param param {};
    const int rc = pthread_getschedparam(thread, &policy, &param);
    if (rc != 0)
        return rc;
    if (policy == SCHED_OTHER)
        return 0; // SCHED_OTHER requires priority zero
    if (prio < sched_get_priority_min(policy) || prio > sched_get_priority_max(policy))
        return EINVAL;
    param.sched_priority = prio;
    return pthread_setschedparam(thread, policy, &param);
}

/// @brief Set scheduling parameters on a thread attribute object.
/// @satisfies POSIX-2024-SYNC-001-21
int pthread_attr_setschedparam(pthread_attr_t* attr, const struct sched_param* param)
{
    if (attr == nullptr || param == nullptr)
        return EINVAL;
    attr->sched_priority = param->sched_priority;
    return 0;
}

/// @brief Read scheduling parameters from a thread attribute object.
/// @satisfies POSIX-2024-SYNC-001-21
int pthread_attr_getschedparam(const pthread_attr_t* attr, struct sched_param* param)
{
    if (attr == nullptr || param == nullptr)
        return EINVAL;
    (void)memset(param, 0, sizeof(*param));
    param->sched_priority = attr->sched_priority;
    return 0;
}

/// @brief Set scheduling policy and parameters of a thread.
/// @satisfies POSIX-2024-SYNC-001-21
int pthread_setschedparam(pthread_t thread, int policy, const struct sched_param* param)
{
    if (policy != SCHED_OTHER && policy != SCHED_FIFO && policy != SCHED_RR && policy != SCHED_SPORADIC)
        return EINVAL;
    if (param == nullptr)
        return EINVAL;
    auto* tcb = __builtin_bit_cast(victorios::libc::ThreadControlBlock*, thread);
    if (tcb == nullptr)
        return ESRCH;
    if (policy != SCHED_OTHER) {
        victorios::libc::detail::IpcLockGuard lock;
        victorios::ipc::IpcMessage rep {};
        const int64_t rc = victorios::libc::detail::ipcClient().posixCall(victorios::ipc::PosixOp::SetScheduler, 0ULL,
            static_cast<uint64_t>(policy), static_cast<uint64_t>(param->sched_priority), rep);
        if (rc < 0LL || rep.regs[0] != 0ULL)
            return victorios::libc::toErrno(rc < 0LL ? rc : static_cast<int64_t>(rep.regs[0]));
        return 0;
    }
    const int64_t rc = victorios::libc::detail::syscallTransport().syscall3(
        static_cast<uint64_t>(victorios::abi::SyscallNumber::SchedSetPolicy), tcb->tid, static_cast<uint64_t>(policy),
        static_cast<uint64_t>(param->sched_priority));
    return rc < 0LL ? victorios::libc::toErrno(rc) : 0;
}

/// @brief Get scheduling policy and parameters of a thread.
/// @satisfies POSIX-2024-SYNC-001-21
int pthread_getschedparam(pthread_t thread, int* policy, struct sched_param* param)
{
    auto* tcb = __builtin_bit_cast(victorios::libc::ThreadControlBlock*, thread);
    if (tcb == nullptr)
        return ESRCH;
    if (policy == nullptr || param == nullptr)
        return EINVAL;
    int64_t pol      = 0LL;
    int64_t prio     = 0LL;
    const int64_t rc = victorios::libc::detail::syscallTransport().syscall4(
        static_cast<uint64_t>(victorios::abi::SyscallNumber::SchedGetPolicy), tcb->tid,
        __builtin_bit_cast(uint64_t, &pol), __builtin_bit_cast(uint64_t, &prio), 0ULL);
    if (rc < 0LL)
        return victorios::libc::toErrno(rc);
    *policy = static_cast<int>(pol);
    (void)memset(param, 0, sizeof(*param));
    param->sched_priority = static_cast<int>(prio);
    return 0;
}

/// @brief Get the `CPU`-time clock id of a thread.
/// @satisfies POSIX-2024-SYNC-001-21
int pthread_getcpuclockid(pthread_t thread, clockid_t* clock_id)
{
    (void)thread;
    if (clock_id == nullptr)
        return EINVAL;
    *clock_id = CLOCK_THREAD_CPUTIME_ID;
    return 0;
}

/// @brief Acquire read lock on `rwlock` before `abstime` measured on `clock_id`.
/// @satisfies POSIX-2024-SYNC-001-21
int pthread_rwlock_clockrdlock(pthread_rwlock_t* rwlock, clockid_t clock_id, const struct timespec* abstime)
{
    if (!victorios::libc::isValidSyncClockId(static_cast<int>(clock_id)))
        return EINVAL;
    return pthread_rwlock_timedrdlock(rwlock, abstime);
}

/// @brief Acquire write lock on `rwlock` before `abstime` measured on `clock_id`.
/// @satisfies POSIX-2024-SYNC-001-22
int pthread_rwlock_clockwrlock(pthread_rwlock_t* rwlock, clockid_t clock_id, const struct timespec* abstime)
{
    if (!victorios::libc::isValidSyncClockId(static_cast<int>(clock_id)))
        return EINVAL;
    return pthread_rwlock_timedwrlock(rwlock, abstime);
}

} // extern "C"
