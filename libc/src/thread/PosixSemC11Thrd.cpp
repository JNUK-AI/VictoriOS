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
/// @satisfies POSIX-2024-SYNC-001-07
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
/// @brief Return the active thread control block pointer. @return Result.
victorios::libc::ThreadControlBlock* currentTcb() noexcept;
/// @brief Convert an absolute deadline to relative kernel timer ticks. @param clockId Input. @param abstime Input.
/// @param outTicks Input. @param alreadyExpired Input. @return Result.
bool absTimeToTicks(
    clockid_t clockId, const struct timespec* abstime, uint64_t& outTicks, bool& alreadyExpired) noexcept;
/// @brief Register a robust mutex for owner-death tracking. @param m Input.
void registerRobustMutex(victorios::libc::MutexState* m) noexcept;
/// @brief Remove a robust mutex from owner-death tracking.
void unregisterRobustMutex(victorios::libc::MutexState* m) noexcept;
/// @brief Install the internal cancellation signal handler once per process.
void ensureCancelSignalInstalled() noexcept;
/// @brief Reset thread metadata tables inside a forked child process.
void resetThreadMetaAfterFork() noexcept;
/// @brief Pop one cached default-sized thread stack, or return null. @return Result.
void* popCachedThreadStack() noexcept;

/// @brief Reinterpret a pthread mutex pointer as internal state reference. @param m Input. @return Result.
/// @satisfies POSIX-2024-SYNC-001-07
inline victorios::libc::MutexState& asMutex(pthread_mutex_t* m) noexcept
{
    return *__builtin_bit_cast(victorios::libc::MutexState*, m);
}
/// @brief Reinterpret a pthread condition variable pointer as internal state reference. @param c Input. @return Result.
/// @satisfies POSIX-2024-SYNC-001-07
inline victorios::libc::CondState& asCond(pthread_cond_t* c) noexcept
{
    return *__builtin_bit_cast(victorios::libc::CondState*, c);
}
/// @brief Reinterpret a pthread read-write lock pointer as internal state reference. @param r Input. @return Result.
/// @satisfies POSIX-2024-SYNC-001-07
inline victorios::libc::RwLockState& asRwLock(pthread_rwlock_t* r) noexcept
{
    return *__builtin_bit_cast(victorios::libc::RwLockState*, r);
}
/// @brief Reinterpret a pthread barrier pointer as internal state reference. @param b Input. @return Result.
/// @satisfies POSIX-2024-SYNC-001-07
inline victorios::libc::BarrierState& asBarrier(pthread_barrier_t* b) noexcept
{
    return *__builtin_bit_cast(victorios::libc::BarrierState*, b);
}
/// @brief Reinterpret a pthread spinlock pointer as internal state reference. @param s Input. @return Result.
/// @satisfies POSIX-2024-SYNC-001-07
inline victorios::libc::SpinState& asSpin(pthread_spinlock_t* s) noexcept
{
    return *__builtin_bit_cast(victorios::libc::SpinState*, s);
}
/// @brief Reinterpret a pthread once-control pointer as internal state reference. @param o Input. @return Result.
/// @satisfies POSIX-2024-SYNC-001-07
inline victorios::libc::OnceState& asOnce(pthread_once_t* o) noexcept
{
    return *__builtin_bit_cast(victorios::libc::OnceState*, o);
}
/// @brief Reinterpret a POSIX semaphore pointer as internal state reference. @param s Input. @return Result.
/// @satisfies POSIX-2024-SYNC-001-07
inline victorios::libc::SemState& asSem(sem_t* s) noexcept
{
    return *__builtin_bit_cast(victorios::libc::SemState*, s);
}

} // namespace victorios::libc::thread_internal
#pragma GCC visibility pop

namespace {
/// @brief Maximum registered `pthread_atfork` handler triplets.
constexpr size_t kAtForkCapacity = 16U;

/// @brief Registered `pthread_atfork` triplet entry.
/// @satisfies POSIX-2024-SYNC-001-07
struct AtForkEntry {
    /// @brief Pre-fork prepare callback.
    void (*prepare)(void) { nullptr };
    /// @brief Post-fork parent callback.
    void (*parent)(void) { nullptr };
    /// @brief Post-fork child callback.
    void (*child)(void) { nullptr };
};

/// @brief Registered `pthread_atfork` handlers table.
AtForkEntry g_atForkTable[kAtForkCapacity] {};

/// @brief Number of active `pthread_atfork` entries.
size_t g_atForkCount = 0U;
/// @brief Spinlock guarding the registered atfork handler table.
victorios::libc::SpinState g_atForkLock {};

/// @brief Count of live unnamed semaphores capped at system maximum.
volatile int g_liveSemCount = 0;
/// @brief Named-semaphore wait routed through POSIX server. @param namedId Input. @param nonblock Input. @return
/// Result.
/// @satisfies POSIX-2024-SYNC-001-07
extern "C" int64_t namedSemWait(int namedId, bool nonblock);
/// @brief Named-semaphore post routed through POSIX server. @param namedId Input. @return Result.
/// @satisfies POSIX-2024-SYNC-001-11
extern "C" int64_t namedSemPost(int namedId);
/// @brief Named-semaphore value query routed through POSIX server. @param namedId Input. @param out Input. @return
/// Result.
/// @satisfies POSIX-2024-SYNC-001-11
extern "C" int64_t namedSemGetValue(int namedId, int& out);
} // namespace

#pragma GCC visibility push(hidden)
/// @brief Internal cancellation signal helper definition.
namespace victorios::libc::thread_internal {
/// @brief Handler for the internal cancellation signal. @param sig Input.
///       thread unwinds immediately from inside the handler.
/// @satisfies POSIX-2024-SYNC-001-11
static void cancelSignalNoop(int sig)
{
    (void)sig;
    auto* tcb = currentTcb();
    if (tcb->cancelState == PTHREAD_CANCEL_ENABLE && tcb->cancelType == PTHREAD_CANCEL_ASYNCHRONOUS
        && __atomic_load_n(&tcb->cancelPending, __ATOMIC_ACQUIRE) != 0)
        pthread_exit(PTHREAD_CANCELED);
}

/// @brief Global stack-protector canary mirrored into new thread control blocks.

/// @brief Install the internal cancellation signal handler once per process.
/// @satisfies POSIX-2024-SYNC-001-11
void ensureCancelSignalInstalled() noexcept
{
    static volatile int installed = 0;
    if (__atomic_load_n(&installed, __ATOMIC_ACQUIRE) != 0)
        return;
    struct sigaction act {};
    sigemptyset(&act.sa_mask);
    act.sa_handler = cancelSignalNoop;
    act.sa_flags   = SA_RESTART;
    (void)sigaction(victorios::sys::kSigNumCancel, &act, nullptr);
    __atomic_store_n(&installed, 1, __ATOMIC_RELEASE);
}

} // namespace victorios::libc::thread_internal
#pragma GCC visibility pop

namespace victorios::libc::detail {

/// @brief Run registered `pthread_atfork` prepare callbacks before `fork`.
/// @satisfies POSIX-2024-SYNC-001-11
void runAtForkPrepare() noexcept
{
    g_atForkLock.lock();
    for (size_t i = g_atForkCount; i > 0U; --i) {
        if (g_atForkTable[i - 1U].prepare != nullptr)
            g_atForkTable[i - 1U].prepare();
    }
    g_atForkLock.unlock();
}

/// @brief Run registered `pthread_atfork` parent callbacks after `fork`.
/// @satisfies POSIX-2024-SYNC-001-11
void runAtForkParent() noexcept
{
    g_atForkLock.lock();
    for (size_t i = 0U; i < g_atForkCount; ++i) {
        if (g_atForkTable[i].parent != nullptr)
            g_atForkTable[i].parent();
    }
    g_atForkLock.unlock();
}

/// @brief Run registered `pthread_atfork` child callbacks and reset thread count after `fork`.
/// @satisfies POSIX-2024-SYNC-001-11
void runAtForkChild() noexcept
{
    g_atForkLock.init();
    victorios::libc::thread_internal::resetThreadMetaAfterFork();
    for (size_t i = 0U; i < g_atForkCount; ++i) {
        if (g_atForkTable[i].child != nullptr)
            g_atForkTable[i].child();
    }
}

} // namespace victorios::libc::detail

extern "C" {
using namespace victorios::libc::thread_internal;

/// @brief Examine or modify the calling thread blocked signal mask.
/// @satisfies POSIX-2024-SYNC-001-11
int pthread_sigmask(int how, const sigset_t* set, sigset_t* oldset)
{
    const int saved = errno;
    const int rc    = sigprocmask(how, set, oldset);
    const int err   = rc == 0 ? 0 : errno;
    errno           = saved;
    return err;
}

/// @brief Send signal `sig` to `thread`.
/// @satisfies POSIX-2024-SYNC-001-11
int pthread_kill(pthread_t thread, int sig)
{
    auto* tcb = __builtin_bit_cast(victorios::libc::ThreadControlBlock*, thread);
    if (tcb == nullptr || sig < 0 || sig >= NSIG)
        return EINVAL;
    auto& transport  = victorios::libc::detail::syscallTransport();
    const int64_t rc = transport.syscall3(static_cast<uint64_t>(victorios::abi::SyscallNumber::KillTid), tcb->tid,
        static_cast<uint64_t>(sig), (1ULL << 32U)); // tgkill: thread-directed.
    return rc < 0LL ? victorios::libc::toErrno(rc) : 0;
}

/// @brief Cancel `thread`, waking it from a blocking call through the cancel signal.
/// @satisfies POSIX-2024-SYNC-001-11
int pthread_cancel(pthread_t thread)
{
    auto* tcb = __builtin_bit_cast(victorios::libc::ThreadControlBlock*, thread);
    if (tcb == nullptr)
        return ESRCH;
    __atomic_store_n(&tcb->cancelPending, 1, __ATOMIC_RELEASE);
    ensureCancelSignalInstalled();
    // Thread-directed cancel signal interrupts the target's futex wait with EINTR;
    // the wait loop's pthread_testcancel() then performs the cancellation.
    auto& transport = victorios::libc::detail::syscallTransport();
    (void)transport.syscall3(static_cast<uint64_t>(victorios::abi::SyscallNumber::KillTid),
        tcb->tid > 0ULL ? tcb->tid : 1ULL, static_cast<uint64_t>(victorios::sys::kSigNumCancel), (1ULL << 32U));
    return 0;
}

/// @brief Set cancellation enable state for the calling thread.
/// @satisfies POSIX-2024-SYNC-001-12
int pthread_setcancelstate(int state, int* oldstate)
{
    if (state != PTHREAD_CANCEL_ENABLE && state != PTHREAD_CANCEL_DISABLE)
        return EINVAL;
    auto* tcb = currentTcb();
    if (oldstate != nullptr)
        *oldstate = tcb->cancelState;
    tcb->cancelState = state;
    if (state == PTHREAD_CANCEL_ENABLE && tcb->cancelType == PTHREAD_CANCEL_ASYNCHRONOUS
        && __atomic_load_n(&tcb->cancelPending, __ATOMIC_ACQUIRE) != 0)
        pthread_exit(PTHREAD_CANCELED);
    return 0;
}

/// @brief Set cancellation type for the calling thread.
/// @satisfies POSIX-2024-SYNC-001-12
int pthread_setcanceltype(int type, int* oldtype)
{
    if (type != PTHREAD_CANCEL_DEFERRED && type != PTHREAD_CANCEL_ASYNCHRONOUS)
        return EINVAL;
    auto* tcb = currentTcb();
    if (oldtype != nullptr)
        *oldtype = tcb->cancelType;
    tcb->cancelType = type;
    if (type == PTHREAD_CANCEL_ASYNCHRONOUS && tcb->cancelState == PTHREAD_CANCEL_ENABLE
        && __atomic_load_n(&tcb->cancelPending, __ATOMIC_ACQUIRE) != 0)
        pthread_exit(PTHREAD_CANCELED);
    return 0;
}

/// @brief Test for a pending cancellation request on the calling thread.
/// @satisfies POSIX-2024-SYNC-001-12
void pthread_testcancel(void)
{
    auto* tcb = currentTcb();
    if (tcb->cancelState == PTHREAD_CANCEL_ENABLE && __atomic_load_n(&tcb->cancelPending, __ATOMIC_ACQUIRE) != 0)
        pthread_exit(PTHREAD_CANCELED);
}

/// @brief Initialise unnamed semaphore `sem` with initial `value`.
/// @satisfies POSIX-2024-SYNC-001-12
int sem_init(sem_t* sem, int pshared, unsigned int value)
{
    (void)pshared;
    if (sem == nullptr || value > static_cast<unsigned int>(SEM_VALUE_MAX)) {
        errno = EINVAL;
        return -1;
    }
    if (__atomic_fetch_add(&g_liveSemCount, 1, __ATOMIC_ACQ_REL) >= SEM_NSEMS_MAX) {
        __atomic_fetch_sub(&g_liveSemCount, 1, __ATOMIC_ACQ_REL);
        errno = ENOSPC;
        return -1;
    }
    sem->namedId = -1;
    const int rc = asSem(sem).init(static_cast<int>(value));
    if (rc != 0) {
        errno = rc;
        return -1;
    }
    return 0;
}

/// @brief Destroy unnamed semaphore `sem`.
/// @satisfies POSIX-2024-SYNC-001-12
int sem_destroy(sem_t* sem)
{
    if (sem == nullptr) {
        errno = EINVAL;
        return -1;
    }
    if (sem->namedId < 0)
        (void)__atomic_fetch_sub(&g_liveSemCount, 1, __ATOMIC_ACQ_REL);
    return 0;
}

/// @brief Snapshot per-signal delivery counters before a blocking semaphore wait.
/// @satisfies POSIX-2024-SYNC-001-12
static void snapshotSigCounts(uint64_t seen[65]) noexcept
{
    for (int s = 1; s <= 64; ++s)
        seen[s] = victorios::libc::sigDeliveredCounts[s];
}

/// @brief Wait on a named semaphore backed by a shared futex page.
/// @satisfies POSIX-2024-SYNC-001-12
static int semWaitSharedPage(int32_t* page) noexcept
{
    auto& transport = victorios::libc::detail::syscallTransport();
    for (;;) {
        pthread_testcancel();
        int32_t v = __atomic_load_n(page, __ATOMIC_ACQUIRE);
        while (v > 0) {
            if (__atomic_compare_exchange_n(page, &v, v - 1, false, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE))
                return 0;
        }
        uint64_t seen[65] {};
        snapshotSigCounts(seen);
        const int64_t rc = transport.syscall3(static_cast<uint64_t>(victorios::abi::SyscallNumber::FutexWait),
            __builtin_bit_cast(uint64_t, page), static_cast<uint64_t>(v), ~0ULL);
        if (rc == victorios::abi::kErrIntr) {
            pthread_testcancel();
            if (victorios::libc::sigConsumeEintrCounts(seen)) {
                errno = EINTR;
                return -1;
            }
        }
    }
}

/// @brief Wait on a named semaphore via IPC or shared page.
/// @satisfies POSIX-2024-SYNC-001-12
static int semWaitNamed(sem_t* sem) noexcept
{
    if (sem->sharedMap != nullptr)
        return semWaitSharedPage(static_cast<int32_t*>(sem->sharedMap));
    for (;;) {
        pthread_testcancel();
        const int64_t rc = namedSemWait(sem->namedId, false);
        if (rc == 0LL)
            return 0;
        if (rc != victorios::abi::kErrAgain)
            break;
        for (int spin = 0; spin < 1000; ++spin)
            (void)spin;
    }
    errno = EAGAIN;
    return -1;
}

/// @brief Decrement `sem`, blocking until a permit is available.
/// @satisfies POSIX-2024-SYNC-001-12
int sem_wait(sem_t* sem)
{
    if (sem == nullptr) {
        errno = EINVAL;
        return -1;
    }
    if (sem->namedId >= 0)
        return semWaitNamed(sem);
    for (;;) {
        pthread_testcancel();
        uint64_t seen[65] {};
        snapshotSigCounts(seen);
        const int rc = asSem(sem).wait(g_futexOps);
        if (rc == victorios::libc::kSyncErrIntr) {
            pthread_testcancel();
            if (!victorios::libc::sigConsumeEintrCounts(seen))
                continue;
            errno = EINTR;
            return -1;
        }
        if (rc != 0) {
            errno = rc;
            return -1;
        }
        pthread_testcancel();
        return 0;
    }
}

/// @brief Decrement `sem` without blocking when a permit is available.
/// @satisfies POSIX-2024-SYNC-001-12
int sem_trywait(sem_t* sem)
{
    if (sem == nullptr) {
        errno = EINVAL;
        return -1;
    }
    if (sem->namedId >= 0) {
        if (sem->sharedMap != nullptr) {
            auto* page = static_cast<int32_t*>(sem->sharedMap);
            int32_t v  = __atomic_load_n(page, __ATOMIC_ACQUIRE);
            while (v > 0) {
                if (__atomic_compare_exchange_n(page, &v, v - 1, false, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE))
                    return 0;
            }
            errno = EAGAIN;
            return -1;
        }
        const int64_t rc = namedSemWait(sem->namedId, true);
        if (rc != 0LL) {
            errno = victorios::libc::toErrno(rc);
            return -1;
        }
        return 0;
    }
    const int rc = asSem(sem).tryWait();
    if (rc != 0) {
        errno = rc;
        return -1;
    }
    return 0;
}

/// @brief Timed wait loop for a named semaphore via IPC polling.
/// @satisfies POSIX-2024-SYNC-001-13
static int semTimedWaitNamed(int namedId, const struct timespec* absTimeout) noexcept
{
    for (;;) {
        pthread_testcancel();
        const int64_t rc = namedSemWait(namedId, true);
        if (rc == 0LL)
            return 0;
        if (rc != victorios::abi::kErrAgain) {
            errno = victorios::libc::toErrno(rc);
            return -1;
        }
        if (absTimeout != nullptr) {
            struct timespec now {};
            (void)clock_gettime(CLOCK_REALTIME, &now);
            if (now.tv_sec > absTimeout->tv_sec
                || (now.tv_sec == absTimeout->tv_sec && now.tv_nsec >= absTimeout->tv_nsec)) {
                errno = ETIMEDOUT;
                return -1;
            }
        }
        for (int spin = 0; spin < 1000; ++spin)
            (void)spin;
    }
}

/// @brief Decrement `sem`, blocking until `abs_timeout` expires.
/// @satisfies POSIX-2024-SYNC-001-13
int sem_timedwait(sem_t* sem, const struct timespec* abs_timeout)
{
    if (sem == nullptr) {
        errno = EINVAL;
        return -1;
    }
    if (sem->namedId >= 0)
        return semTimedWaitNamed(sem->namedId, abs_timeout);
    pthread_testcancel();
    if (asSem(sem).tryWait() == 0) {
        pthread_testcancel();
        return 0;
    }
    for (;;) {
        pthread_testcancel();
        uint64_t ticks = 0ULL;
        bool expired   = false;
        if (!absTimeToTicks(CLOCK_REALTIME, abs_timeout, ticks, expired)) {
            errno = EINVAL;
            return -1;
        }
        if (expired) {
            errno = ETIMEDOUT;
            return -1;
        }
        uint64_t seen[65] {};
        snapshotSigCounts(seen);
        const int rc = asSem(sem).wait(g_futexOps, ticks);
        if (rc == victorios::libc::kSyncErrIntr) {
            pthread_testcancel();
            if (!victorios::libc::sigConsumeEintrCounts(seen))
                continue;
            errno = EINTR;
            return -1;
        }
        if (rc != 0) {
            errno = rc;
            return -1;
        }
        pthread_testcancel();
        return 0;
    }
}

/// @brief Increment `sem` and wake one waiting thread when present.
/// @satisfies POSIX-2024-SYNC-001-13
int sem_post(sem_t* sem)
{
    if (sem == nullptr) {
        errno = EINVAL;
        return -1;
    }
    if (sem->namedId >= 0) {
        const int64_t rc = namedSemPost(sem->namedId);
        if (rc != 0LL) {
            errno = victorios::libc::toErrno(rc);
            return -1;
        }
        return 0;
    }
    const int rc = asSem(sem).post(g_futexOps);
    if (rc != 0) {
        errno = rc;
        return -1;
    }
    return 0;
}

/// @brief Read current permit count of `sem` into `sval`.
/// @satisfies POSIX-2024-SYNC-001-13
int sem_getvalue(sem_t* sem, int* sval)
{
    if (sem == nullptr || sval == nullptr) {
        errno = EINVAL;
        return -1;
    }
    if (sem->namedId >= 0) {
        const int64_t rc = namedSemGetValue(sem->namedId, *sval);
        if (rc != 0LL) {
            errno = victorios::libc::toErrno(rc);
            return -1;
        }
        return 0;
    }
    return asSem(sem).getValue(sval);
}

/// @brief Return top cleanup handler pointer for the calling thread.
/// @satisfies POSIX-2024-SYNC-001-13
struct _pthread_cleanup_node* __victorios_cleanup_top(void)
{
    return static_cast<struct _pthread_cleanup_node*>(currentTcb()->cleanupTop);
}

/// @brief Push cleanup node `node` onto the calling thread stack.
/// @satisfies POSIX-2024-SYNC-001-13
void __victorios_cleanup_push(struct _pthread_cleanup_node* node)
{
    if (node == nullptr)
        return;
    auto* tcb       = currentTcb();
    node->next      = static_cast<struct _pthread_cleanup_node*>(tcb->cleanupTop);
    tcb->cleanupTop = node;
}

/// @brief Pop and optionally run the top cleanup node.
/// @satisfies POSIX-2024-SYNC-001-13
void __victorios_cleanup_pop(int execute)
{
    auto* tcb  = currentTcb();
    auto* node = static_cast<struct _pthread_cleanup_node*>(tcb->cleanupTop);
    if (node == nullptr)
        return;
    tcb->cleanupTop = node->next;
    if (execute != 0 && node->routine != nullptr)
        node->routine(node->arg);
}

/// @brief Decrement `sem`, blocking until `abs_timeout` on `clock_id` expires.
/// @satisfies POSIX-2024-SYNC-001-13
int sem_clockwait(sem_t* sem, clockid_t clock_id, const struct timespec* abs_timeout)
{
    if (!victorios::libc::isValidSyncClockId(static_cast<int>(clock_id))) {
        errno = EINVAL;
        return -1;
    }
    return sem_timedwait(sem, abs_timeout);
}

/// @brief Register callbacks invoked around `fork()`.
/// @satisfies POSIX-2024-SYNC-001-13
int pthread_atfork(void (*prepare)(void), void (*parent)(void), void (*child)(void))
{
    g_atForkLock.lock();
    if (g_atForkCount >= kAtForkCapacity) {
        g_atForkLock.unlock();
        return ENOMEM;
    }
    g_atForkTable[g_atForkCount++] = AtForkEntry { prepare, parent, child };
    g_atForkLock.unlock();
    return 0;
}

} // extern "C"
