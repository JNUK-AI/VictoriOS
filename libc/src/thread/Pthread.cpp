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

extern "C" {

/// @brief Assembly thread startup entry stub defined in `thread_entry.S`.
void __victorios_thread_entry(void);

} // extern "C"

/// @brief Global stack-protector canary mirrored into new thread control blocks.
extern "C" uint64_t __stack_chk_guard;

/// @brief Install the internal cancellation signal handler once per process.
static void ensureCancelSignalInstalled() noexcept;

namespace {

static_assert(sizeof(pthread_mutex_t) == sizeof(victorios::libc::MutexState), "pthread_mutex_t layout mismatch");
static_assert(sizeof(pthread_rwlock_t) == sizeof(victorios::libc::RwLockState), "pthread_rwlock_t layout mismatch");
static_assert(sizeof(pthread_barrier_t) == sizeof(victorios::libc::BarrierState), "pthread_barrier_t layout mismatch");
static_assert(sizeof(pthread_spinlock_t) == sizeof(victorios::libc::SpinState), "pthread_spinlock_t layout mismatch");
static_assert(sizeof(pthread_once_t) == sizeof(victorios::libc::OnceState), "pthread_once_t layout mismatch");
static_assert(sizeof(sem_t) >= sizeof(victorios::libc::SemState) + sizeof(int) + sizeof(void*),
    "sem_t layout mismatch");

/// @brief Named-semaphore wait routed through `posix.elf` (defined in Mq.cpp).
/// @param namedId Semaphore index in `posix.elf`.
/// @param nonblock True for `sem_trywait` semantics.
/// @return Zero on success, or negative errno.
extern "C" int64_t namedSemWait(int namedId, bool nonblock);
/// @brief Named-semaphore post routed through `posix.elf` (defined in Mq.cpp).
/// @param namedId Semaphore index in `posix.elf`.
/// @return Zero on success, or negative errno.
extern "C" int64_t namedSemPost(int namedId);
/// @brief Named-semaphore value query routed through `posix.elf` (defined in Mq.cpp).
/// @param namedId Semaphore index in `posix.elf`.
/// @param out Output value.
/// @return Zero on success, or negative errno.
extern "C" int64_t namedSemGetValue(int namedId, int& out);

/// @brief Default user thread stack byte size (`256 kB`).
constexpr size_t kDefaultThreadStackSize = 0x40000U;

/// @brief Initial capacity of the deferred detached-thread cleanup queue.
constexpr size_t kReclaimCapacity = 32U;

/// @brief Maximum registered `pthread_atfork` handler triplets.
constexpr size_t kAtForkCapacity = 16U;

/// @brief Kernel futex adapter satisfying `victorios::libc::FutexOps`.
struct KernelFutexOps {
    /// @brief Block calling thread when `*addr == expected` until woken or `timeoutTicks` elapses.
    /// @param addr Futex word pointer.
    /// @param expected Expected futex word value.
    /// @param timeoutTicks Relative timer ticks, or `0` for unbounded wait.
    /// @return Zero on wake/mismatch, `kSyncErrTimedOut` on timeout, or `kSyncErrIntr` on a signal.
    int wait(int* addr, int expected, uint64_t timeoutTicks) noexcept
    {
        auto& transport = victorios::libc::detail::syscallTransport();
        const uint64_t kernelTicks = (timeoutTicks == 0ULL) ? ~0ULL : timeoutTicks;
        const int64_t rc = transport.syscall3(static_cast<uint64_t>(victorios::abi::SyscallNumber::FutexWait),
            reinterpret_cast<uint64_t>(addr), static_cast<uint64_t>(static_cast<int64_t>(expected)), kernelTicks);
        if (timeoutTicks != 0ULL && rc == victorios::abi::kErrTimedOut)
            return victorios::libc::kSyncErrTimedOut;
        if (rc == victorios::abi::kErrIntr)
            return victorios::libc::kSyncErrIntr;
        return 0;
    }

    /// @brief Wake up to `count` threads waiting on `addr`.
    /// @param addr Futex word pointer.
    /// @param count Maximum waiter count to wake.
    /// @return Number of woken threads, or negative error code.
    int wake(int* addr, int count) noexcept
    {
        auto& transport = victorios::libc::detail::syscallTransport();
        return static_cast<int>(transport.syscall3(static_cast<uint64_t>(victorios::abi::SyscallNumber::FutexWake),
            reinterpret_cast<uint64_t>(addr), static_cast<uint64_t>(static_cast<int64_t>(count)), 0ULL));
    }
};

/// @brief Global `KernelFutexOps` instance.
KernelFutexOps g_futexOps { };

/// @brief Count of live unnamed semaphores, capped at `SEM_NSEMS_MAX`.
volatile int g_liveSemCount = 0;

/// @brief Active live thread count in this process.
int g_activeThreads = 1;

/// @brief Spinlock protecting `TSD` key metadata and deferred stack reclamation.
victorios::libc::SpinState g_threadMetaLock { };

/// @brief Maximum registered robust mutexes tracked for owner-death marking.
constexpr size_t kRobustMutexCapacity = 64U;

/// @brief Registry of robust mutexes so `pthread_exit` can mark owner-dead ones.
victorios::libc::MutexState* g_robustMutexes[kRobustMutexCapacity] { };

/// @brief Count of registered robust mutexes.
size_t g_robustMutexCount { 0U };

/// @brief Maximum cached default-sized thread stacks retained for reuse.
constexpr size_t kMaxCachedThreadStacks = 2U;

/// @brief Total mapped byte size of one default-sized thread stack plus guard page.
constexpr size_t kDefaultThreadStackAllocSize = kDefaultThreadStackSize + 4096U;

/// @brief Cached default-sized thread stack allocations with `PROT_NONE` guard pages intact.
void* g_cachedThreadStacks[kMaxCachedThreadStacks] { };

/// @brief Count of cached thread stack pointers currently stored in `g_cachedThreadStacks`.
size_t g_cachedThreadStackCount { 0U };

/// @brief Register a robust mutex for owner-death tracking.
/// @param m Mutex state to register.
void registerRobustMutex(victorios::libc::MutexState* m) noexcept
{
    g_threadMetaLock.lock();
    for (size_t i = 0U; i < g_robustMutexCount; ++i) {
        if (g_robustMutexes[i] == m) {
            g_threadMetaLock.unlock();
            return;
        }
    }
    if (g_robustMutexCount < kRobustMutexCapacity)
        g_robustMutexes[g_robustMutexCount++] = m;
    g_threadMetaLock.unlock();
}

/// @brief Remove a robust mutex from the owner-death tracking registry.
/// @param m Mutex state to unregister.
void unregisterRobustMutex(victorios::libc::MutexState* m) noexcept
{
    g_threadMetaLock.lock();
    for (size_t i = 0U; i < g_robustMutexCount; ++i) {
        if (g_robustMutexes[i] == m) {
            g_robustMutexes[i] = g_robustMutexes[--g_robustMutexCount];
            g_robustMutexes[g_robustMutexCount] = nullptr;
            break;
        }
    }
    g_threadMetaLock.unlock();
}

/// @brief Mark every robust mutex owned by `tid` as owner-dead.
/// @param tid Exiting thread identifier.
void markRobustOwnerDead(uint64_t tid) noexcept
{
    g_threadMetaLock.lock();
    for (size_t i = 0U; i < g_robustMutexCount; ++i) {
        auto* m = g_robustMutexes[i];
        if (m != nullptr && __atomic_load_n(&m->owner, __ATOMIC_ACQUIRE) == tid)
            m->markOwnerDead(g_futexOps);
    }
    g_threadMetaLock.unlock();
}

/// @brief Per-key allocation flags (`1` when allocated).
uint8_t g_tsdUsed[PTHREAD_KEYS_MAX] { };

/// @brief Per-key destructor callbacks invoked at thread exit.
void (*g_tsdDestructors[PTHREAD_KEYS_MAX])(void*) { };

/// @brief Growable queue of exited detached `ThreadControlBlock` pointers pending cleanup.
victorios::libc::ThreadControlBlock** g_reclaimQueue = nullptr;

/// @brief Number of queued detached `ThreadControlBlock` pointers.
size_t g_reclaimCount = 0U;

/// @brief Allocated capacity of `g_reclaimQueue`.
size_t g_reclaimCapacity = 0U;

/// @brief Enqueue a detached thread for deferred cleanup, growing the queue as needed.
/// @param tcb Exited detached thread control block.
void enqueueReclaim(victorios::libc::ThreadControlBlock* tcb) noexcept
{
    if (g_reclaimCount >= g_reclaimCapacity) {
        const size_t newCap = g_reclaimCapacity == 0U ? kReclaimCapacity : g_reclaimCapacity * 2U;
        auto** grown = static_cast<victorios::libc::ThreadControlBlock**>(
            realloc(g_reclaimQueue, newCap * sizeof(void*)));
        if (grown == nullptr)
            return; // keep the entry unqueued only if memory is truly exhausted
        g_reclaimQueue = grown;
        g_reclaimCapacity = newCap;
    }
    g_reclaimQueue[g_reclaimCount++] = tcb;
}

/// @brief Spinlock protecting `pthread_atfork` callback table.
victorios::libc::SpinState g_atForkLock { };

/// @brief Registered `pthread_atfork` triplet entry.
struct AtForkEntry {
    /// @brief Pre-fork prepare callback.
    void (*prepare)(void) { nullptr };
    /// @brief Post-fork parent callback.
    void (*parent)(void) { nullptr };
    /// @brief Post-fork child callback.
    void (*child)(void) { nullptr };
};

/// @brief Registered `pthread_atfork` handlers table.
AtForkEntry g_atForkTable[kAtForkCapacity] { };

/// @brief Number of active `pthread_atfork` entries.
size_t g_atForkCount = 0U;

/// @brief Return calling thread `ThreadControlBlock` pointer via `%fs:0`.
/// @return Active `ThreadControlBlock` pointer.
victorios::libc::ThreadControlBlock* currentTcb() noexcept
{
    victorios::libc::ThreadControlBlock* tcb = nullptr;
    asm volatile("mov %%fs:0, %0" : "=r"(tcb));
    return tcb != nullptr ? tcb : &victorios::libc::detail::mainTcb();
}

/// @brief Return calling thread kernel `TID`.
/// @return Positive thread identifier.
uint64_t currentTid() noexcept
{
    auto* tcb = currentTcb();
    if (tcb->tid != 0ULL)
        return tcb->tid;
    auto& transport = victorios::libc::detail::syscallTransport();
    const int64_t tid = transport.syscall3(static_cast<uint64_t>(victorios::abi::SyscallNumber::GetTid), 0ULL, 0ULL, 0ULL);
    return tid > 0LL ? static_cast<uint64_t>(tid) : 1ULL;
}

/// @brief Reclaim exited detached thread stacks and `TCB` allocations.
void reclaimDetachedThreads() noexcept
{
    // Drain the whole queue; it is growable, so no exited thread is leaked.
    g_threadMetaLock.lock();
    const size_t count = g_reclaimCount;
    victorios::libc::ThreadControlBlock** toFree = g_reclaimQueue;
    g_reclaimQueue = nullptr;
    g_reclaimCount = 0U;
    g_reclaimCapacity = 0U;
    g_threadMetaLock.unlock();

    auto& transport = victorios::libc::detail::syscallTransport();
    for (size_t i = 0U; i < count; ++i) {
        auto* tcb = toFree[i];
        if (tcb == nullptr)
            continue;
        if (tcb->tid != 0ULL
            && transport.syscall3(static_cast<uint64_t>(victorios::abi::SyscallNumber::KillTid),
                   tcb->tid, 0ULL, 0ULL)
                == 0LL) {
            g_threadMetaLock.lock();
            enqueueReclaim(tcb);
            g_threadMetaLock.unlock();
            continue;
        }
        void* mapBase = tcb->stackAllocBase != nullptr ? tcb->stackAllocBase : tcb->stackBase;
        const size_t mapSize = tcb->stackAllocSize != 0U ? tcb->stackAllocSize : tcb->stackSize;
        if (tcb->stackOwned != 0 && mapBase != nullptr && mapSize > 0U) {
            bool cached = false;
            if (mapSize == kDefaultThreadStackAllocSize && tcb->stackSize == kDefaultThreadStackSize) {
                g_threadMetaLock.lock();
                if (g_cachedThreadStackCount < kMaxCachedThreadStacks) {
                    g_cachedThreadStacks[g_cachedThreadStackCount++] = mapBase;
                    cached = true;
                }
                g_threadMetaLock.unlock();
            }
            if (!cached) {
                (void)transport.syscall3(static_cast<uint64_t>(victorios::abi::SyscallNumber::VmUnmap),
                    reinterpret_cast<uint64_t>(mapBase), static_cast<uint64_t>(mapSize), 0ULL);
            }
        }
        victorios::libc::detail::freeThreadTcb(tcb);
    }
    free(toFree);
}

/// @brief Convert absolute `abstime` on `clockId` into relative 10-millisecond ticks.
/// @param clockId Clock identifier (`CLOCK_REALTIME` or `CLOCK_MONOTONIC`).
/// @param abstime Absolute deadline pointer.
/// @param outTicks Output tick count (`>= 1`).
/// @param alreadyExpired Output flag set true when deadline already passed.
/// @return True when `abstime` is valid.
bool absTimeToTicks(clockid_t clockId, const struct timespec* abstime, uint64_t& outTicks,
    bool& alreadyExpired) noexcept
{
    alreadyExpired = false;
    outTicks = 0ULL;
    if (abstime == nullptr || abstime->tv_sec < 0 || abstime->tv_nsec < 0 || abstime->tv_nsec >= 1000000000L)
        return false;
    struct timespec now { };
    if (clock_gettime(clockId, &now) != 0)
        return false;
    const int64_t secDiff = static_cast<int64_t>(abstime->tv_sec) - static_cast<int64_t>(now.tv_sec);
    const int64_t nsecDiff = static_cast<int64_t>(abstime->tv_nsec) - static_cast<int64_t>(now.tv_nsec);
    const int64_t totalNs = secDiff * 1000000000LL + nsecDiff;
    if (totalNs <= 0LL) {
        alreadyExpired = true;
        return true;
    }
    const uint64_t ticks = static_cast<uint64_t>((totalNs + static_cast<int64_t>(victorios::abi::kNsPerTick) - 1LL)
        / static_cast<int64_t>(victorios::abi::kNsPerTick));
    outTicks = ticks > 0ULL ? ticks : 1ULL;
    return true;
}

/// @brief Run `TSD` destructors for `tcb` up to `PTHREAD_DESTRUCTOR_ITERATIONS`.
/// @param tcb Exiting thread control block.
void runTsdDestructors(victorios::libc::ThreadControlBlock* tcb) noexcept
{
    for (int pass = 0; pass < PTHREAD_DESTRUCTOR_ITERATIONS; ++pass) {
        bool anyCalled = false;
        for (size_t k = 0U; k < PTHREAD_KEYS_MAX; ++k) {
            void* val = tcb->tsd[k];
            if (val == nullptr)
                continue;
            void (*dtor)(void*) = nullptr;
            g_threadMetaLock.lock();
            if (g_tsdUsed[k] != 0U)
                dtor = g_tsdDestructors[k];
            g_threadMetaLock.unlock();
            tcb->tsd[k] = nullptr;
            if (dtor != nullptr) {
                dtor(val);
                anyCalled = true;
            }
        }
        if (!anyCalled)
            break;
    }
}

/// @brief Return mutable `MutexState` view of `mutex`.
/// @param mutex Public `pthread_mutex_t` pointer.
/// @return Reference to `MutexState`.
victorios::libc::MutexState& asMutex(pthread_mutex_t* mutex) noexcept
{
    return *reinterpret_cast<victorios::libc::MutexState*>(mutex);
}

/// @brief Return mutable `RwLockState` view of `rwlock`.
/// @param rwlock Public `pthread_rwlock_t` pointer.
/// @return Reference to `RwLockState`.
victorios::libc::RwLockState& asRwLock(pthread_rwlock_t* rwlock) noexcept
{
    return *reinterpret_cast<victorios::libc::RwLockState*>(rwlock);
}

/// @brief Return mutable `BarrierState` view of `barrier`.
/// @param barrier Public `pthread_barrier_t` pointer.
/// @return Reference to `BarrierState`.
victorios::libc::BarrierState& asBarrier(pthread_barrier_t* barrier) noexcept
{
    return *reinterpret_cast<victorios::libc::BarrierState*>(barrier);
}

/// @brief Return mutable `SpinState` view of `lock`.
/// @param lock Public `pthread_spinlock_t` pointer.
/// @return Reference to `SpinState`.
victorios::libc::SpinState& asSpin(pthread_spinlock_t* lock) noexcept
{
    return *reinterpret_cast<victorios::libc::SpinState*>(lock);
}

/// @brief Return mutable `OnceState` view of `once`.
/// @param once Public `pthread_once_t` pointer.
/// @return Reference to `OnceState`.
victorios::libc::OnceState& asOnce(pthread_once_t* once) noexcept
{
    return *reinterpret_cast<victorios::libc::OnceState*>(once);
}

/// @brief Return mutable `SemState` view of `sem`.
/// @param sem Public `sem_t` pointer.
/// @return Reference to `SemState`.
victorios::libc::SemState& asSem(sem_t* sem) noexcept
{
    return *reinterpret_cast<victorios::libc::SemState*>(sem);
}

} // namespace

namespace victorios::libc::detail {

/// @brief Run registered `pthread_atfork` prepare callbacks before `fork`.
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
void runAtForkChild() noexcept
{
    __atomic_store_n(&g_activeThreads, 1, __ATOMIC_RELEASE);
    g_threadMetaLock.init();
    g_atForkLock.init();
    // The child inherits no other threads; drop the parent's pending reclaim queue.
    free(g_reclaimQueue);
    g_reclaimQueue = nullptr;
    g_reclaimCount = 0U;
    g_reclaimCapacity = 0U;

    auto& transport = syscallTransport();
    for (size_t i = 0U; i < g_cachedThreadStackCount; ++i) {
        if (g_cachedThreadStacks[i] != nullptr) {
            (void)transport.syscall3(static_cast<uint64_t>(victorios::abi::SyscallNumber::VmUnmap),
                reinterpret_cast<uint64_t>(g_cachedThreadStacks[i]),
                static_cast<uint64_t>(kDefaultThreadStackAllocSize), 0ULL);
            g_cachedThreadStacks[i] = nullptr;
        }
    }
    g_cachedThreadStackCount = 0U;
    const int64_t tid = transport.syscall3(static_cast<uint64_t>(victorios::abi::SyscallNumber::GetTid), 0ULL, 0ULL, 0ULL);
    const uint64_t newTid = tid > 0LL ? static_cast<uint64_t>(tid) : 1ULL;
    mainTcb().tid = newTid;
    mainTcb().tidReady = 1;
    auto* self = currentTcb();
    if (self != nullptr) {
        self->tid = newTid;
        self->tidReady = 1;
    }

    for (size_t i = 0U; i < g_atForkCount; ++i) {
        if (g_atForkTable[i].child != nullptr)
            g_atForkTable[i].child();
    }
}

} // namespace victorios::libc::detail

/// @brief Thread startup trampoline invoked by `thread_entry.S`.
/// @param fn User thread start routine pointer.
/// @param arg Opaque user argument.
/// @param rawTcb Pointer to `ThreadControlBlock`.
extern "C" void __victorios_thread_trampoline(void* fn, void* arg, void* rawTcb)
{
    auto* tcb = static_cast<victorios::libc::ThreadControlBlock*>(rawTcb);
    tcb->self = tcb;

    auto& transport = victorios::libc::detail::syscallTransport();
    (void)transport.syscall3(static_cast<uint64_t>(victorios::abi::SyscallNumber::SetFsBase),
        reinterpret_cast<uint64_t>(tcb), 0ULL, 0ULL);

    while (__atomic_load_n(&tcb->tidReady, __ATOMIC_ACQUIRE) == 0)
        (void)g_futexOps.wait(&tcb->tidReady, 0, 0ULL);

    auto startFn = reinterpret_cast<void* (*)(void*)>(fn);
    void* ret = startFn(arg);
    pthread_exit(ret);
}

extern "C" {

/// @brief Create a new thread running `start_routine(arg)`.
/// @param thread Output thread handle.
/// @param attr Optional thread attributes, or `NULL`.
/// @param start_routine Thread entry function.
/// @param arg Opaque user argument.
/// @return Zero on success, or positive error number.
int pthread_create(pthread_t* thread, const pthread_attr_t* attr, void* (*start_routine)(void*), void* arg)
{
    if (thread == nullptr || start_routine == nullptr)
        return EINVAL;

    victorios::libc::detail::markMultiThreaded();
    ensureCancelSignalInstalled();
    reclaimDetachedThreads();

    int detachState = PTHREAD_CREATE_JOINABLE;
    size_t stackSize = kDefaultThreadStackSize;
    size_t guardSize = 4096U;
    void* stackBase = nullptr;
    void* stackAllocBase = nullptr;
    size_t stackAllocSize = 0U;
    int stackOwned = 1;
    int explicitSched = 0;
    int attrPolicy = SCHED_OTHER;
    int attrPriority = 0;

    if (attr != nullptr) {
        if (attr->detachstate != PTHREAD_CREATE_JOINABLE && attr->detachstate != PTHREAD_CREATE_DETACHED)
            return EINVAL;
        detachState = attr->detachstate;
        if (attr->stacksize != 0U) {
            if (attr->stacksize < PTHREAD_STACK_MIN)
                return EINVAL;
            stackSize = attr->stacksize;
        }
        if (attr->stackaddr != nullptr) {
            stackBase = attr->stackaddr;
            stackOwned = 0;
            guardSize = 0U;
        } else {
            if (attr->guardsize > (~static_cast<size_t>(0U) - 4095U))
                return EINVAL;
            guardSize = (attr->guardsize + 4095U) & ~static_cast<size_t>(4095U);
        }
        if (attr->inheritsched == PTHREAD_EXPLICIT_SCHED) {
            if (attr->schedpolicy != SCHED_OTHER && attr->schedpolicy != SCHED_FIFO
                && attr->schedpolicy != SCHED_RR)
                return EINVAL;
            explicitSched = 1;
            attrPolicy = attr->schedpolicy;
            attrPriority = attr->sched_priority;
        } else if (attr->inheritsched != PTHREAD_INHERIT_SCHED) {
            return EINVAL;
        }
    }

    if (stackOwned != 0) {
        if (stackSize > (~static_cast<size_t>(0U) - 4095U))
            return EINVAL;
        stackSize = (stackSize + 4095U) & ~static_cast<size_t>(4095U);
        if (stackSize > (~static_cast<size_t>(0U) - guardSize))
            return EINVAL;
    }

    auto* tcb = victorios::libc::detail::allocateThreadTcb();
    if (tcb == nullptr)
        return EAGAIN;

    auto& transport = victorios::libc::detail::syscallTransport();
    if (stackBase == nullptr) {
        const size_t totalAlloc = stackSize + guardSize;
        void* cachedBase = nullptr;
        if (stackSize == kDefaultThreadStackSize && guardSize == 4096U) {
            g_threadMetaLock.lock();
            if (g_cachedThreadStackCount > 0U) {
                cachedBase = g_cachedThreadStacks[--g_cachedThreadStackCount];
                g_cachedThreadStacks[g_cachedThreadStackCount] = nullptr;
            }
            g_threadMetaLock.unlock();
        }
        if (cachedBase != nullptr) {
            stackAllocBase = cachedBase;
            stackAllocSize = totalAlloc;
            stackBase = reinterpret_cast<void*>(reinterpret_cast<uintptr_t>(cachedBase) + guardSize);
        } else {
            int64_t mapped = transport.syscall3(static_cast<uint64_t>(victorios::abi::SyscallNumber::VmMap),
                0ULL, static_cast<uint64_t>(totalAlloc), 3ULL);
            if (mapped < 0LL) {
                // Reclaim cached stacks before failing under RLIMIT_AS pressure.
                void* toUnmap[kMaxCachedThreadStacks] { };
                size_t unmapCount = 0U;
                g_threadMetaLock.lock();
                while (g_cachedThreadStackCount > 0U) {
                    toUnmap[unmapCount++] = g_cachedThreadStacks[--g_cachedThreadStackCount];
                    g_cachedThreadStacks[g_cachedThreadStackCount] = nullptr;
                }
                g_threadMetaLock.unlock();
                for (size_t i = 0U; i < unmapCount; ++i) {
                    if (toUnmap[i] != nullptr) {
                        (void)transport.syscall3(static_cast<uint64_t>(victorios::abi::SyscallNumber::VmUnmap),
                            reinterpret_cast<uint64_t>(toUnmap[i]),
                            static_cast<uint64_t>(kDefaultThreadStackAllocSize), 0ULL);
                    }
                }
                if (unmapCount > 0U) {
                    mapped = transport.syscall3(static_cast<uint64_t>(victorios::abi::SyscallNumber::VmMap),
                        0ULL, static_cast<uint64_t>(totalAlloc), 3ULL);
                }
            }
            if (mapped < 0LL) {
                victorios::libc::detail::freeThreadTcb(tcb);
                return EAGAIN;
            }
            if (guardSize > 0U) {
                const int64_t protRc = transport.syscall3(
                    static_cast<uint64_t>(victorios::abi::SyscallNumber::VmProtect),
                    static_cast<uint64_t>(mapped), static_cast<uint64_t>(guardSize), 0ULL);
                if (protRc < 0LL) {
                    (void)transport.syscall3(static_cast<uint64_t>(victorios::abi::SyscallNumber::VmUnmap),
                        static_cast<uint64_t>(mapped), static_cast<uint64_t>(totalAlloc), 0ULL);
                    victorios::libc::detail::freeThreadTcb(tcb);
                    return EAGAIN;
                }
            }
            stackAllocBase = reinterpret_cast<void*>(static_cast<uintptr_t>(mapped));
            stackAllocSize = totalAlloc;
            stackBase = reinterpret_cast<void*>(static_cast<uintptr_t>(mapped) + guardSize);
        }
    }

    tcb->self = tcb;
    tcb->stackGuard = __stack_chk_guard;
    tcb->stackBase = stackBase;
    tcb->stackSize = stackSize;
    tcb->stackAllocBase = stackAllocBase;
    tcb->stackAllocSize = stackAllocSize;
    tcb->stackOwned = stackOwned;
    tcb->detached = (detachState == PTHREAD_CREATE_DETACHED) ? 1 : 0;
    tcb->tidReady = 0;

    uintptr_t top = reinterpret_cast<uintptr_t>(stackBase) + stackSize;
    top &= ~static_cast<uintptr_t>(0xFULL);
    auto** sp = reinterpret_cast<void**>(top);
    *--sp = tcb;
    *--sp = arg;
    *--sp = reinterpret_cast<void*>(start_routine);

    __atomic_fetch_add(&g_activeThreads, 1, __ATOMIC_ACQ_REL);
    const int64_t tid = transport.syscall3(static_cast<uint64_t>(victorios::abi::SyscallNumber::ProcSpawn),
        reinterpret_cast<uint64_t>(&__victorios_thread_entry), reinterpret_cast<uint64_t>(sp),
        reinterpret_cast<uint64_t>(tcb));
    if (tid < 0LL) {
        __atomic_fetch_sub(&g_activeThreads, 1, __ATOMIC_ACQ_REL);
        if (stackOwned != 0 && stackAllocBase != nullptr && stackAllocSize > 0U) {
            (void)transport.syscall3(static_cast<uint64_t>(victorios::abi::SyscallNumber::VmUnmap),
                reinterpret_cast<uint64_t>(stackAllocBase), static_cast<uint64_t>(stackAllocSize), 0ULL);
        }
        victorios::libc::detail::freeThreadTcb(tcb);
        return victorios::libc::toErrno(tid);
    }

    tcb->tid = static_cast<uint64_t>(tid);
    __atomic_store_n(&tcb->tidReady, 1, __ATOMIC_RELEASE);
    (void)g_futexOps.wake(&tcb->tidReady, 1);

    if (explicitSched != 0) {
        if (attrPolicy != SCHED_OTHER) {
            victorios::libc::detail::IpcLockGuard lock;
            victorios::ipc::IpcMessage rep { };
            (void)victorios::libc::detail::ipcClient().posixCall(
                victorios::ipc::PosixOp::SetScheduler, 0ULL,
                static_cast<uint64_t>(attrPolicy), static_cast<uint64_t>(attrPriority), rep);
        } else {
            (void)transport.syscall3(
                static_cast<uint64_t>(victorios::abi::SyscallNumber::SchedSetPolicy),
                tcb->tid, static_cast<uint64_t>(attrPolicy), static_cast<uint64_t>(attrPriority));
        }
    }

    *thread = reinterpret_cast<pthread_t>(tcb);
    return 0;
}

/// @brief End the calling thread with result `retval`.
/// @param retval Exit value returned to `pthread_join`.
void pthread_exit(void* retval)
{
    auto* tcb = currentTcb();
    tcb->cancelState = PTHREAD_CANCEL_DISABLE;
    __atomic_store_n(&tcb->cancelPending, 0, __ATOMIC_RELEASE);
    while (tcb->cleanupTop != nullptr)
        __victorios_cleanup_pop(1);
    runTsdDestructors(tcb);
    markRobustOwnerDead(currentTid());
    tcb->exitValue = retval;

    if (tcb != &victorios::libc::detail::mainTcb()) {
        bool wakeJoiners = false;
        g_threadMetaLock.lock();
        __atomic_store_n(&tcb->joinFutex, 1, __ATOMIC_RELEASE);
        if (__atomic_load_n(&tcb->detached, __ATOMIC_ACQUIRE) != 0)
            enqueueReclaim(tcb);
        else
            wakeJoiners = true;
        g_threadMetaLock.unlock();
        if (wakeJoiners)
            (void)g_futexOps.wake(&tcb->joinFutex, 0x7FFFFFFF);
    }

    if (__atomic_sub_fetch(&g_activeThreads, 1, __ATOMIC_ACQ_REL) <= 0)
        exit(0);

    auto& transport = victorios::libc::detail::syscallTransport();
    (void)transport.syscall3(static_cast<uint64_t>(victorios::abi::SyscallNumber::ThreadExit), 0ULL, 0ULL, 0ULL);
    for (;;) {
    }
}

/// @brief Wait for `thread` to end and store its exit value in `retval`.
/// @param thread Target thread handle.
/// @param retval Optional output pointer receiving thread exit value.
/// @return Zero on success, or positive error number.
int pthread_join(pthread_t thread, void** retval)
{
    auto* tcb = reinterpret_cast<victorios::libc::ThreadControlBlock*>(thread);
    if (tcb == nullptr)
        return EINVAL;
    if (tcb == currentTcb())
        return EDEADLK;
    if (__atomic_load_n(&tcb->detached, __ATOMIC_ACQUIRE) != 0)
        return EINVAL;
    pthread_testcancel();
    if (__atomic_exchange_n(&tcb->joined, 1, __ATOMIC_ACQ_REL) != 0)
        return ESRCH;

    while (__atomic_load_n(&tcb->joinFutex, __ATOMIC_ACQUIRE) == 0) {
        (void)g_futexOps.wait(&tcb->joinFutex, 0, 0ULL);
        auto* self = currentTcb();
        if (self->cancelState == PTHREAD_CANCEL_ENABLE
            && __atomic_load_n(&self->cancelPending, __ATOMIC_ACQUIRE) != 0) {
            __atomic_store_n(&tcb->joined, 0, __ATOMIC_RELEASE);
            pthread_testcancel();
        }
    }

    auto& transport = victorios::libc::detail::syscallTransport();
    while (tcb->tid != 0ULL
        && transport.syscall3(static_cast<uint64_t>(victorios::abi::SyscallNumber::KillTid),
               tcb->tid, 0ULL, 0ULL)
            == 0LL) {
        (void)sched_yield();
    }

    if (retval != nullptr)
        *retval = tcb->exitValue;

    if (tcb != &victorios::libc::detail::mainTcb()) {
        // Defer the free so a later detach/join on this handle sees `joined`.
        g_threadMetaLock.lock();
        enqueueReclaim(tcb);
        g_threadMetaLock.unlock();
    }
    return 0;
}

/// @brief Mark `thread` as detached so its resources reclaim automatically.
/// @param thread Target thread handle.
/// @return Zero on success, or positive error number.
int pthread_detach(pthread_t thread)
{
    auto* tcb = reinterpret_cast<victorios::libc::ThreadControlBlock*>(thread);
    if (tcb == nullptr)
        return EINVAL;
    g_threadMetaLock.lock();
    if (__atomic_load_n(&tcb->joined, __ATOMIC_ACQUIRE) != 0
        || __atomic_exchange_n(&tcb->detached, 1, __ATOMIC_ACQ_REL) != 0) {
        g_threadMetaLock.unlock();
        return EINVAL;
    }
    const bool exited = __atomic_load_n(&tcb->joinFutex, __ATOMIC_ACQUIRE) != 0;
    if (exited && tcb != &victorios::libc::detail::mainTcb())
        enqueueReclaim(tcb);
    g_threadMetaLock.unlock();
    if (exited)
        reclaimDetachedThreads();
    return 0;
}

/// @brief Return the handle of the calling thread.
/// @return Calling thread `pthread_t` handle.
pthread_t pthread_self(void)
{
    return reinterpret_cast<pthread_t>(currentTcb());
}

/// @brief Compare two thread handles for equality.
/// @param t1 First thread handle.
/// @param t2 Second thread handle.
/// @return Non-zero when equal, or `0` when different.
int pthread_equal(pthread_t t1, pthread_t t2)
{
    return t1 == t2 ? 1 : 0;
}

/// @brief Initialise thread attributes `attr` with defaults.
/// @param attr Attribute object pointer.
/// @return Zero on success, or `EINVAL`.
int pthread_attr_init(pthread_attr_t* attr)
{
    if (attr == nullptr)
        return EINVAL;
    attr->detachstate = PTHREAD_CREATE_JOINABLE;
    attr->stacksize = kDefaultThreadStackSize;
    attr->stackaddr = nullptr;
    attr->scope = PTHREAD_SCOPE_SYSTEM;
    attr->inheritsched = PTHREAD_INHERIT_SCHED;
    attr->schedpolicy = SCHED_OTHER;
    attr->sched_priority = 0;
    attr->guardsize = 4096U;
    return 0;
}

/// @brief Set contention scope on `attr`.
/// @param attr Attribute object pointer.
/// @param scope `PTHREAD_SCOPE_SYSTEM` or `PTHREAD_SCOPE_PROCESS`.
/// @return Zero on success, or `EINVAL`.
int pthread_attr_setscope(pthread_attr_t* attr, int scope)
{
    if (attr == nullptr || (scope != PTHREAD_SCOPE_SYSTEM && scope != PTHREAD_SCOPE_PROCESS))
        return EINVAL;
    attr->scope = scope;
    return 0;
}

/// @brief Read contention scope from `attr`.
/// @param attr Attribute object pointer.
/// @param scope Output scope pointer.
/// @return Zero on success, or `EINVAL`.
int pthread_attr_getscope(const pthread_attr_t* attr, int* scope)
{
    if (attr == nullptr || scope == nullptr)
        return EINVAL;
    *scope = attr->scope;
    return 0;
}

/// @brief Set scheduling inheritance on `attr`.
/// @param attr Attribute object pointer.
/// @param inherit `PTHREAD_INHERIT_SCHED` or `PTHREAD_EXPLICIT_INHERIT`.
/// @return Zero on success, or `EINVAL`.
int pthread_attr_setinheritsched(pthread_attr_t* attr, int inherit)
{
    if (attr == nullptr || (inherit != PTHREAD_INHERIT_SCHED && inherit != PTHREAD_EXPLICIT_INHERIT))
        return EINVAL;
    attr->inheritsched = inherit;
    return 0;
}

/// @brief Read scheduling inheritance from `attr`.
/// @param attr Attribute object pointer.
/// @param inherit Output inherit pointer.
/// @return Zero on success, or `EINVAL`.
int pthread_attr_getinheritsched(const pthread_attr_t* attr, int* inherit)
{
    if (attr == nullptr || inherit == nullptr)
        return EINVAL;
    *inherit = attr->inheritsched;
    return 0;
}

/// @brief Set scheduling policy on `attr`.
/// @param attr Attribute object pointer.
/// @param policy `SCHED_*` policy constant.
/// @return Zero on success, or `EINVAL`.
int pthread_attr_setschedpolicy(pthread_attr_t* attr, int policy)
{
    if (attr == nullptr
        || (policy != SCHED_OTHER && policy != SCHED_FIFO && policy != SCHED_RR && policy != SCHED_BATCH))
        return EINVAL;
    attr->schedpolicy = policy;
    return 0;
}

/// @brief Read scheduling policy from `attr`.
/// @param attr Attribute object pointer.
/// @param policy Output policy pointer.
/// @return Zero on success, or `EINVAL`.
int pthread_attr_getschedpolicy(const pthread_attr_t* attr, int* policy)
{
    if (attr == nullptr || policy == nullptr)
        return EINVAL;
    *policy = attr->schedpolicy;
    return 0;
}

/// @brief Destroy thread attributes object `attr`.
/// @param attr Attribute object pointer.
/// @return Zero on success, or `EINVAL`.
int pthread_attr_destroy(pthread_attr_t* attr)
{
    return attr != nullptr ? 0 : EINVAL;
}

/// @brief Set detach state on `attr`.
/// @param attr Attribute object pointer.
/// @param detachstate `PTHREAD_CREATE_JOINABLE` or `PTHREAD_CREATE_DETACHED`.
/// @return Zero on success, or `EINVAL`.
int pthread_attr_setdetachstate(pthread_attr_t* attr, int detachstate)
{
    if (attr == nullptr || (detachstate != PTHREAD_CREATE_JOINABLE && detachstate != PTHREAD_CREATE_DETACHED))
        return EINVAL;
    attr->detachstate = detachstate;
    return 0;
}

/// @brief Read detach state from `attr`.
/// @param attr Attribute object pointer.
/// @param detachstate Output detach state pointer.
/// @return Zero on success, or `EINVAL`.
int pthread_attr_getdetachstate(const pthread_attr_t* attr, int* detachstate)
{
    if (attr == nullptr || detachstate == nullptr)
        return EINVAL;
    *detachstate = attr->detachstate;
    return 0;
}

/// @brief Set stack size on `attr`.
/// @param attr Attribute object pointer.
/// @param stacksize Requested stack byte size.
/// @return Zero on success, or `EINVAL`.
int pthread_attr_setstacksize(pthread_attr_t* attr, size_t stacksize)
{
    if (attr == nullptr || stacksize < PTHREAD_STACK_MIN)
        return EINVAL;
    attr->stacksize = stacksize;
    return 0;
}

/// @brief Read stack size from `attr`.
/// @param attr Attribute object pointer.
/// @param stacksize Output stack byte size pointer.
/// @return Zero on success, or `EINVAL`.
int pthread_attr_getstacksize(const pthread_attr_t* attr, size_t* stacksize)
{
    if (attr == nullptr || stacksize == nullptr)
        return EINVAL;
    *stacksize = attr->stacksize;
    return 0;
}

/// @brief Set guard area size on `attr`.
/// @param attr Attribute object pointer.
/// @param guardsize Guard byte size at the stack top.
/// @return Zero on success, or `EINVAL`.
int pthread_attr_setguardsize(pthread_attr_t* attr, size_t guardsize)
{
    if (attr == nullptr)
        return EINVAL;
    attr->guardsize = guardsize;
    return 0;
}

/// @brief Read guard area size from `attr`.
/// @param attr Attribute object pointer.
/// @param guardsize Output guard byte size pointer.
/// @return Zero on success, or `EINVAL`.
int pthread_attr_getguardsize(const pthread_attr_t* attr, size_t* guardsize)
{
    if (attr == nullptr || guardsize == nullptr)
        return EINVAL;
    *guardsize = attr->guardsize;
    return 0;
}

/// @brief Set explicit stack address and size on `attr`.
/// @param attr Attribute object pointer.
/// @param stackaddr Caller-allocated stack base address.
/// @param stacksize Stack byte size.
/// @return Zero on success, or `EINVAL`.
int pthread_attr_setstack(pthread_attr_t* attr, void* stackaddr, size_t stacksize)
{
    if (attr == nullptr || stackaddr == nullptr || stacksize < PTHREAD_STACK_MIN)
        return EINVAL;
    attr->stackaddr = stackaddr;
    attr->stacksize = stacksize;
    return 0;
}

/// @brief Read stack address and size from `attr`.
/// @param attr Attribute object pointer.
/// @param stackaddr Output stack base pointer.
/// @param stacksize Output stack byte size pointer.
/// @return Zero on success, or `EINVAL`.
int pthread_attr_getstack(const pthread_attr_t* attr, void** stackaddr, size_t* stacksize)
{
    if (attr == nullptr || stackaddr == nullptr || stacksize == nullptr)
        return EINVAL;
    *stackaddr = attr->stackaddr;
    *stacksize = attr->stacksize;
    return 0;
}

/// @brief Initialise mutex `mutex` with optional attributes `attr`.
/// @param mutex Mutex object pointer.
/// @param attr Optional mutex attributes, or `NULL`.
/// @return Zero on success, or positive error number.
int pthread_mutex_init(pthread_mutex_t* mutex, const pthread_mutexattr_t* attr)
{
    if (mutex == nullptr)
        return EINVAL;
    const int type = attr != nullptr ? attr->type : PTHREAD_MUTEX_DEFAULT;
    const int robust = attr != nullptr ? attr->robust : PTHREAD_MUTEX_STALLED;
    const int rc = asMutex(mutex).init(type, robust == PTHREAD_MUTEX_ROBUST ? victorios::libc::kMutexRobust : victorios::libc::kMutexStalled);
    if (rc == 0) {
        if (robust == PTHREAD_MUTEX_ROBUST)
            registerRobustMutex(&asMutex(mutex));
        else
            unregisterRobustMutex(&asMutex(mutex));
    }
    return rc;
}

/// @brief Destroy mutex `mutex`.
/// @param mutex Mutex object pointer.
/// @return Zero on success, or `EINVAL`.
int pthread_mutex_destroy(pthread_mutex_t* mutex)
{
    if (mutex == nullptr)
        return EINVAL;
    const int st = __atomic_load_n(&mutex->state, __ATOMIC_RELAXED);
    const uint64_t own = __atomic_load_n(&mutex->owner, __ATOMIC_RELAXED);
    if (st != 0 && own != 0ULL && own != currentTid())
        return EBUSY;
    unregisterRobustMutex(&asMutex(mutex));
    return 0;
}

/// @brief Acquire `mutex`, blocking until available.
/// @param mutex Mutex object pointer.
/// @return Zero on success, or positive error number.
int pthread_mutex_lock(pthread_mutex_t* mutex)
{
    if (mutex == nullptr)
        return EINVAL;
    return asMutex(mutex).lock(currentTid(), g_futexOps);
}

/// @brief Try acquiring `mutex` without blocking.
/// @param mutex Mutex object pointer.
/// @return Zero on success, or `EBUSY`.
int pthread_mutex_trylock(pthread_mutex_t* mutex)
{
    if (mutex == nullptr)
        return EINVAL;
    return asMutex(mutex).tryLock(currentTid());
}

/// @brief Acquire `mutex` before absolute `CLOCK_REALTIME` deadline `abstime`.
/// @param mutex Mutex object pointer.
/// @param abstime Absolute timeout deadline.
/// @return Zero on success, or `ETIMEDOUT`.
int pthread_mutex_timedlock(pthread_mutex_t* mutex, const struct timespec* abstime)
{
    if (mutex == nullptr)
        return EINVAL;
    const int tryRc = asMutex(mutex).tryLock(currentTid());
    if (tryRc != EBUSY)
        return tryRc;
    uint64_t ticks = 0ULL;
    bool expired = false;
    if (!absTimeToTicks(CLOCK_REALTIME, abstime, ticks, expired))
        return EINVAL;
    if (expired)
        return ETIMEDOUT;
    return asMutex(mutex).timedLock(currentTid(), ticks, g_futexOps);
}

/// @brief Release `mutex`.
/// @param mutex Mutex object pointer.
/// @return Zero on success, or positive error number.
int pthread_mutex_unlock(pthread_mutex_t* mutex)
{
    if (mutex == nullptr)
        return EINVAL;
    return asMutex(mutex).unlock(currentTid(), g_futexOps);
}

/// @brief Initialise mutex attributes `attr`.
/// @param attr Mutex attributes pointer.
/// @return Zero on success, or `EINVAL`.
int pthread_mutexattr_init(pthread_mutexattr_t* attr)
{
    if (attr == nullptr)
        return EINVAL;
    attr->type = PTHREAD_MUTEX_DEFAULT;
    attr->pshared = PTHREAD_PROCESS_PRIVATE;
    attr->robust = PTHREAD_MUTEX_STALLED;
    attr->protocol = PTHREAD_PRIO_NONE;
    return 0;
}

/// @brief Destroy mutex attributes `attr`.
/// @param attr Mutex attributes pointer.
/// @return Zero on success, or `EINVAL`.
int pthread_mutexattr_destroy(pthread_mutexattr_t* attr)
{
    return attr != nullptr ? 0 : EINVAL;
}

/// @brief Set mutex type on `attr`.
/// @param attr Mutex attributes pointer.
/// @param type `PTHREAD_MUTEX_*` type constant.
/// @return Zero on success, or `EINVAL`.
int pthread_mutexattr_settype(pthread_mutexattr_t* attr, int type)
{
    if (attr == nullptr
        || (type != PTHREAD_MUTEX_NORMAL && type != PTHREAD_MUTEX_RECURSIVE && type != PTHREAD_MUTEX_ERRORCHECK))
        return EINVAL;
    attr->type = type;
    return 0;
}

/// @brief Set the priority protocol of a mutex attribute object.
/// @param attr Mutex attributes pointer.
/// @param protocol `PTHREAD_PRIO_*` protocol constant.
/// @return Zero on success, or `EINVAL`.
int pthread_mutexattr_setprotocol(pthread_mutexattr_t* attr, int protocol)
{
    if (attr == nullptr
        || (protocol != PTHREAD_PRIO_NONE && protocol != PTHREAD_PRIO_INHERIT && protocol != PTHREAD_PRIO_PROTECT))
        return EINVAL;
    attr->protocol = protocol;
    return 0;
}

/// @brief Get the priority protocol of a mutex attribute object.
/// @param attr Mutex attributes pointer.
/// @param protocol Output protocol pointer.
/// @return Zero on success, or `EINVAL`.
int pthread_mutexattr_getprotocol(const pthread_mutexattr_t* attr, int* protocol)
{
    if (attr == nullptr || protocol == nullptr)
        return EINVAL;
    *protocol = attr->protocol;
    return 0;
}

/// @brief Set the robust attribute of a mutex attribute object.
/// @param attr Attribute object.
/// @param robust Robust flag (`PTHREAD_MUTEX_ROBUST` or `PTHREAD_MUTEX_STALLED`).
/// @return Zero on success, or `EINVAL`.
int pthread_mutexattr_setrobust(pthread_mutexattr_t* attr, int robust)
{
    if (attr == nullptr || (robust != PTHREAD_MUTEX_ROBUST && robust != PTHREAD_MUTEX_STALLED))
        return EINVAL;
    attr->robust = robust;
    return 0;
}

/// @brief Get the robust attribute of a mutex attribute object.
/// @param attr Attribute object.
/// @param robust Output robust flag.
/// @return Zero on success, or `EINVAL`.
int pthread_mutexattr_getrobust(const pthread_mutexattr_t* attr, int* robust)
{
    if (attr == nullptr || robust == nullptr)
        return EINVAL;
    *robust = attr->robust;
    return 0;
}

/// @brief Mark a robust mutex consistent after owner death.
/// @param mutex Mutex pointer; the caller must own the mutex.
/// @return Zero on success, or `EPERM`/`EINVAL` on misuse.
int pthread_mutex_consistent(pthread_mutex_t* mutex)
{
    if (mutex == nullptr)
        return EINVAL;
    return asMutex(mutex).consistent(currentTid());
}

/// @brief Read mutex type from `attr`.
/// @param attr Mutex attributes pointer.
/// @param type Output mutex type pointer.
/// @return Zero on success, or `EINVAL`.
int pthread_mutexattr_gettype(const pthread_mutexattr_t* attr, int* type)
{
    if (attr == nullptr || type == nullptr)
        return EINVAL;
    *type = attr->type;
    return 0;
}

/// @brief Set sharing scope on `attr`.
/// @param attr Mutex attributes pointer.
/// @param pshared `PTHREAD_PROCESS_PRIVATE` or `PTHREAD_PROCESS_SHARED`.
/// @return Zero on success, or `EINVAL`.
int pthread_mutexattr_setpshared(pthread_mutexattr_t* attr, int pshared)
{
    if (attr == nullptr || (pshared != PTHREAD_PROCESS_PRIVATE && pshared != PTHREAD_PROCESS_SHARED))
        return EINVAL;
    attr->pshared = pshared;
    return 0;
}

/// @brief Read sharing scope from `attr`.
/// @param attr Mutex attributes pointer.
/// @param pshared Output scope pointer.
/// @return Zero on success, or `EINVAL`.
int pthread_mutexattr_getpshared(const pthread_mutexattr_t* attr, int* pshared)
{
    if (attr == nullptr || pshared == nullptr)
        return EINVAL;
    *pshared = attr->pshared;
    return 0;
}

/// @brief Initialise condition variable `cond` with optional `attr`.
/// @param cond Condition variable pointer.
/// @param attr Optional condition attributes, or `NULL`.
/// @return Zero on success, or `EINVAL`.
int pthread_cond_init(pthread_cond_t* cond, const pthread_condattr_t* attr)
{
    if (cond == nullptr)
        return EINVAL;
    cond->seq = 0;
    cond->clock_id = attr != nullptr ? attr->clock_id : CLOCK_REALTIME;
    return 0;
}

/// @brief Destroy condition variable `cond`.
/// @param cond Condition variable pointer.
/// @return Zero on success, or `EINVAL`.
int pthread_cond_destroy(pthread_cond_t* cond)
{
    return cond != nullptr ? 0 : EINVAL;
}

/// @brief Atomically unlock `mutex` and wait for `cond` notification.
/// @param cond Condition variable pointer.
/// @param mutex Locked mutex pointer.
/// @return Zero on success, or positive error number.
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
        if (tcb->cancelState == PTHREAD_CANCEL_ENABLE
            && __atomic_load_n(&tcb->cancelPending, __ATOMIC_ACQUIRE) != 0) {
            (void)asMutex(mutex).lock(currentTid(), g_futexOps);
            pthread_testcancel();
        }
    }
    const int lockRc = asMutex(mutex).lock(currentTid(), g_futexOps);
    if (lockRc == 0)
        pthread_testcancel();
    return lockRc;
}

/// @brief Wait on `cond` until absolute deadline `abstime`.
/// @param cond Condition variable pointer.
/// @param mutex Locked mutex pointer.
/// @param abstime Absolute timeout deadline.
/// @return Zero on wakeup, or `ETIMEDOUT`.
int pthread_cond_timedwait(pthread_cond_t* cond, pthread_mutex_t* mutex, const struct timespec* abstime)
{
    if (cond == nullptr || mutex == nullptr)
        return EINVAL;
    // Cancellation point: act on pending cancellation before releasing the
    // mutex so cleanup handlers observe it as owned (POSIX).
    pthread_testcancel();
    uint64_t ticks = 0ULL;
    bool expired = false;
    if (!absTimeToTicks(cond->clock_id, abstime, ticks, expired))
        return EINVAL;
    const int observed = __atomic_load_n(&cond->seq, __ATOMIC_ACQUIRE);
    const int unlockRc = asMutex(mutex).unlock(currentTid(), g_futexOps);
    if (unlockRc != 0)
        return unlockRc;
    int waitRc = 0;
    if (expired) {
        waitRc = ETIMEDOUT;
    } else {
        for (;;) {
            if (__atomic_load_n(&cond->seq, __ATOMIC_ACQUIRE) != observed)
                break;
            const int rc = g_futexOps.wait(&cond->seq, observed, ticks);
            if (rc == victorios::libc::kSyncErrTimedOut
                && __atomic_load_n(&cond->seq, __ATOMIC_ACQUIRE) == observed) {
                waitRc = ETIMEDOUT;
                break;
            }
            if (rc == victorios::libc::kSyncErrIntr) {
                // Cancellation or signal: re-acquire the mutex before the
                // testcancel unwind so cleanup handlers see it owned.
                auto* tcb = currentTcb();
                if (tcb->cancelState == PTHREAD_CANCEL_ENABLE
                    && __atomic_load_n(&tcb->cancelPending, __ATOMIC_ACQUIRE) != 0) {
                    (void)asMutex(mutex).lock(currentTid(), g_futexOps);
                    pthread_testcancel();
                }
            }
        }
    }
    const int lockRc = asMutex(mutex).lock(currentTid(), g_futexOps);
    if (lockRc == 0)
        pthread_testcancel();
    return waitRc != 0 ? waitRc : lockRc;
}

/// @brief Wake one thread waiting on `cond`.
/// @param cond Condition variable pointer.
/// @return Zero on success, or `EINVAL`.
int pthread_cond_signal(pthread_cond_t* cond)
{
    if (cond == nullptr)
        return EINVAL;
    __atomic_fetch_add(&cond->seq, 1, __ATOMIC_RELEASE);
    (void)g_futexOps.wake(&cond->seq, 1);
    return 0;
}

/// @brief Wake all threads waiting on `cond`.
/// @param cond Condition variable pointer.
/// @return Zero on success, or `EINVAL`.
int pthread_cond_broadcast(pthread_cond_t* cond)
{
    if (cond == nullptr)
        return EINVAL;
    __atomic_fetch_add(&cond->seq, 1, __ATOMIC_RELEASE);
    (void)g_futexOps.wake(&cond->seq, 0x7FFFFFFF);
    return 0;
}

/// @brief Read process-shared flag from condition attributes `attr`.
/// @param attr Attributes pointer.
/// @param pshared Output process-shared flag pointer.
/// @return Zero on success, or `EINVAL`.
int pthread_condattr_getpshared(const pthread_condattr_t* attr, int* pshared)
{
    if (attr == nullptr || pshared == nullptr)
        return EINVAL;
    *pshared = attr->pshared;
    return 0;
}

/// @brief Read process-shared flag from read-write lock attributes `attr`.
/// @param attr Attributes pointer.
/// @param pshared Output process-shared flag pointer.
/// @return Zero on success, or `EINVAL`.
int pthread_rwlockattr_getpshared(const pthread_rwlockattr_t* attr, int* pshared)
{
    if (attr == nullptr || pshared == nullptr)
        return EINVAL;
    *pshared = attr->pshared;
    return 0;
}

/// @brief Set process-shared flag on read-write lock attributes `attr`.
/// @param attr Attributes pointer.
/// @param pshared `PTHREAD_PROCESS_PRIVATE` or `PTHREAD_PROCESS_SHARED`.
/// @return Zero on success, or `EINVAL`.
int pthread_rwlockattr_setpshared(pthread_rwlockattr_t* attr, int pshared)
{
    if (attr == nullptr || (pshared != PTHREAD_PROCESS_PRIVATE && pshared != PTHREAD_PROCESS_SHARED))
        return EINVAL;
    attr->pshared = pshared;
    return 0;
}

/// @brief Set the non-portable rwlock kind of `attr` (glibc `_NP` extension).
/// @param attr Attribute object.
/// @param kind One of the `PTHREAD_RWLOCK_*_NP` constants.
/// @return Zero on success, or `EINVAL`.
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
/// @param attr Attribute object.
/// @param kind Output kind constant.
/// @return Zero on success, or `EINVAL`.
int pthread_rwlockattr_getkind_np(const pthread_rwlockattr_t* attr, int* kind)
{
    if (attr == nullptr || kind == nullptr)
        return EINVAL;
    *kind = attr->kind_np;
    return 0;
}

/// @brief Read process-shared flag from barrier attributes `attr`.
/// @param attr Attributes pointer.
/// @param pshared Output process-shared flag pointer.
/// @return Zero on success, or `EINVAL`.
int pthread_barrierattr_getpshared(const pthread_barrierattr_t* attr, int* pshared)
{
    if (attr == nullptr || pshared == nullptr)
        return EINVAL;
    *pshared = attr->pshared;
    return 0;
}

/// @brief Set process-shared flag on barrier attributes `attr`.
/// @param attr Attributes pointer.
/// @param pshared `PTHREAD_PROCESS_PRIVATE` or `PTHREAD_PROCESS_SHARED`.
/// @return Zero on success, or `EINVAL`.
int pthread_barrierattr_setpshared(pthread_barrierattr_t* attr, int pshared)
{
    if (attr == nullptr || (pshared != PTHREAD_PROCESS_PRIVATE && pshared != PTHREAD_PROCESS_SHARED))
        return EINVAL;
    attr->pshared = pshared;
    return 0;
}

/// @brief Initialise condition variable attributes `attr`.
/// @param attr Attributes pointer.
/// @return Zero on success, or `EINVAL`.
int pthread_condattr_init(pthread_condattr_t* attr)
{
    if (attr == nullptr)
        return EINVAL;
    attr->clock_id = CLOCK_REALTIME;
    attr->pshared = PTHREAD_PROCESS_PRIVATE;
    return 0;
}

/// @brief Destroy condition variable attributes `attr`.
/// @param attr Attributes pointer.
/// @return Zero on success, or `EINVAL`.
int pthread_condattr_destroy(pthread_condattr_t* attr)
{
    return attr != nullptr ? 0 : EINVAL;
}

/// @brief Set clock source on `attr`.
/// @param attr Attributes pointer.
/// @param clock_id `CLOCK_REALTIME` or `CLOCK_MONOTONIC`.
/// @return Zero on success, or `EINVAL`.
int pthread_condattr_setclock(pthread_condattr_t* attr, clockid_t clock_id)
{
    if (attr == nullptr || (clock_id != CLOCK_REALTIME && clock_id != CLOCK_MONOTONIC))
        return EINVAL;
    attr->clock_id = clock_id;
    return 0;
}

/// @brief Read clock source from `attr`.
/// @param attr Attributes pointer.
/// @param clock_id Output clock identifier pointer.
/// @return Zero on success, or `EINVAL`.
int pthread_condattr_getclock(const pthread_condattr_t* attr, clockid_t* clock_id)
{
    if (attr == nullptr || clock_id == nullptr)
        return EINVAL;
    *clock_id = attr->clock_id;
    return 0;
}

/// @brief Set sharing scope on `attr`.
/// @param attr Attributes pointer.
/// @param pshared Sharing scope constant.
/// @return Zero on success, or `EINVAL`.
int pthread_condattr_setpshared(pthread_condattr_t* attr, int pshared)
{
    if (attr == nullptr || (pshared != PTHREAD_PROCESS_PRIVATE && pshared != PTHREAD_PROCESS_SHARED))
        return EINVAL;
    attr->pshared = pshared;
    return 0;
}

/// @brief Initialise read-write lock `rwlock`.
/// @param rwlock Read-write lock pointer.
/// @param attr Optional attributes, or `NULL`.
/// @return Zero on success, or `EINVAL`.
int pthread_rwlock_init(pthread_rwlock_t* rwlock, const pthread_rwlockattr_t* attr)
{
    (void)attr;
    if (rwlock == nullptr)
        return EINVAL;
    asRwLock(rwlock).init();
    return 0;
}

/// @brief Destroy read-write lock `rwlock`.
/// @param rwlock Read-write lock pointer.
/// @return Zero on success, or `EINVAL`.
int pthread_rwlock_destroy(pthread_rwlock_t* rwlock)
{
    return rwlock != nullptr ? 0 : EINVAL;
}

/// @brief Acquire shared read lock on `rwlock`.
/// @param rwlock Read-write lock pointer.
/// @return Zero on success, or positive error number.
int pthread_rwlock_rdlock(pthread_rwlock_t* rwlock)
{
    if (rwlock == nullptr)
        return EINVAL;
    return asRwLock(rwlock).rdLock(g_futexOps);
}

/// @brief Try acquiring shared read lock without blocking.
/// @param rwlock Read-write lock pointer.
/// @return Zero on success, or `EBUSY`.
int pthread_rwlock_tryrdlock(pthread_rwlock_t* rwlock)
{
    if (rwlock == nullptr)
        return EINVAL;
    return asRwLock(rwlock).tryRdLock();
}

/// @brief Acquire shared read lock before absolute deadline `abstime`.
/// @param rwlock Read-write lock pointer.
/// @param abstime Absolute timeout deadline.
/// @return Zero on success, or `ETIMEDOUT`.
int pthread_rwlock_timedrdlock(pthread_rwlock_t* rwlock, const struct timespec* abstime)
{
    if (rwlock == nullptr)
        return EINVAL;
    auto& rw = asRwLock(rwlock);
    for (;;) {
        if (rw.tryRdLock() == 0)
            return 0;
        uint64_t ticks = 0ULL;
        bool expired = false;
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
/// @param rwlock Read-write lock pointer.
/// @return Zero on success, or positive error number.
int pthread_rwlock_wrlock(pthread_rwlock_t* rwlock)
{
    if (rwlock == nullptr)
        return EINVAL;
    return asRwLock(rwlock).wrLock(currentTid(), g_futexOps);
}

/// @brief Try acquiring exclusive write lock without blocking.
/// @param rwlock Read-write lock pointer.
/// @return Zero on success, or `EBUSY`.
int pthread_rwlock_trywrlock(pthread_rwlock_t* rwlock)
{
    if (rwlock == nullptr)
        return EINVAL;
    return asRwLock(rwlock).tryWrLock(currentTid());
}

/// @brief Acquire exclusive write lock before absolute deadline `abstime`.
/// @param rwlock Read-write lock pointer.
/// @param abstime Absolute timeout deadline.
/// @return Zero on success, or `ETIMEDOUT`.
int pthread_rwlock_timedwrlock(pthread_rwlock_t* rwlock, const struct timespec* abstime)
{
    if (rwlock == nullptr)
        return EINVAL;
    auto& rw = asRwLock(rwlock);
    const uint64_t selfTid = currentTid();
    for (;;) {
        if (rw.tryWrLock(selfTid) == 0)
            return 0;
        uint64_t ticks = 0ULL;
        bool expired = false;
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
/// @param rwlock Read-write lock pointer.
/// @return Zero on success, or `EPERM`.
int pthread_rwlock_unlock(pthread_rwlock_t* rwlock)
{
    if (rwlock == nullptr)
        return EINVAL;
    return asRwLock(rwlock).unlock(currentTid(), g_futexOps);
}

/// @brief Initialise read-write lock attributes `attr`.
/// @param attr Attributes pointer.
/// @return Zero on success, or `EINVAL`.
int pthread_rwlockattr_init(pthread_rwlockattr_t* attr)
{
    if (attr == nullptr)
        return EINVAL;
    attr->pshared = PTHREAD_PROCESS_PRIVATE;
    attr->kind_np = PTHREAD_RWLOCK_DEFAULT_NP;
    return 0;
}

/// @brief Destroy read-write lock attributes `attr`.
/// @param attr Attributes pointer.
/// @return Zero on success, or `EINVAL`.
int pthread_rwlockattr_destroy(pthread_rwlockattr_t* attr)
{
    return attr != nullptr ? 0 : EINVAL;
}

/// @brief Initialise barrier `barrier` for `count` threads.
/// @param barrier Barrier pointer.
/// @param attr Optional attributes, or `NULL`.
/// @param count Non-zero participant count.
/// @return Zero on success, or `EINVAL`.
int pthread_barrier_init(pthread_barrier_t* barrier, const pthread_barrierattr_t* attr, unsigned int count)
{
    (void)attr;
    if (barrier == nullptr)
        return EINVAL;
    return asBarrier(barrier).init(count);
}

/// @brief Destroy barrier `barrier`.
/// @param barrier Barrier pointer.
/// @return Zero on success, or `EINVAL`.
int pthread_barrier_destroy(pthread_barrier_t* barrier)
{
    if (barrier == nullptr)
        return EINVAL;
    if (__atomic_load_n(&asBarrier(barrier).arrived, __ATOMIC_ACQUIRE) != 0U)
        return EBUSY;
    return 0;
}

/// @brief Wait at `barrier` until all participants arrive.
/// @param barrier Barrier pointer.
/// @return `PTHREAD_BARRIER_SERIAL_THREAD` or `0` on success, or `EINVAL`.
int pthread_barrier_wait(pthread_barrier_t* barrier)
{
    if (barrier == nullptr)
        return EINVAL;
    return asBarrier(barrier).wait(g_futexOps);
}

/// @brief Initialise barrier attributes `attr`.
/// @param attr Attributes pointer.
/// @return Zero on success, or `EINVAL`.
int pthread_barrierattr_init(pthread_barrierattr_t* attr)
{
    if (attr == nullptr)
        return EINVAL;
    attr->pshared = PTHREAD_PROCESS_PRIVATE;
    return 0;
}

/// @brief Destroy barrier attributes `attr`.
/// @param attr Attributes pointer.
/// @return Zero on success, or `EINVAL`.
int pthread_barrierattr_destroy(pthread_barrierattr_t* attr)
{
    return attr != nullptr ? 0 : EINVAL;
}

/// @brief Initialise spinlock `lock`.
/// @param lock Spinlock pointer.
/// @param pshared Sharing scope constant.
/// @return Zero on success, or `EINVAL`.
int pthread_spin_init(pthread_spinlock_t* lock, int pshared)
{
    (void)pshared;
    if (lock == nullptr)
        return EINVAL;
    asSpin(lock).init();
    return 0;
}

/// @brief Destroy spinlock `lock`.
/// @param lock Spinlock pointer.
/// @return Zero on success, or `EINVAL`.
int pthread_spin_destroy(pthread_spinlock_t* lock)
{
    return lock != nullptr ? 0 : EINVAL;
}

/// @brief Spin until `lock` is acquired.
/// @param lock Spinlock pointer.
/// @return Zero on success, or `EINVAL`.
int pthread_spin_lock(pthread_spinlock_t* lock)
{
    if (lock == nullptr)
        return EINVAL;
    asSpin(lock).lock();
    return 0;
}

/// @brief Try acquiring `lock` once without spinning.
/// @param lock Spinlock pointer.
/// @return Zero on success, or `EBUSY`.
int pthread_spin_trylock(pthread_spinlock_t* lock)
{
    if (lock == nullptr)
        return EINVAL;
    return asSpin(lock).tryLock();
}

/// @brief Release spinlock `lock`.
/// @param lock Spinlock pointer.
/// @return Zero on success, or `EINVAL`.
int pthread_spin_unlock(pthread_spinlock_t* lock)
{
    if (lock == nullptr)
        return EINVAL;
    asSpin(lock).unlock();
    return 0;
}

/// @brief Execute `init_routine` once using `once_control`.
/// @param once_control Control variable pointer.
/// @param init_routine One-time initialisation callback.
/// @return Zero on success, or `EINVAL`.
namespace {

    /// @brief Reset a once-control stuck in the running state after cancellation.
    /// @param arg Pointer to the `OnceState` being initialised.
    void onceCancelCleanup(void* arg) noexcept
    {
        auto* once = static_cast<victorios::libc::OnceState*>(arg);
        int expected = 1;
        if (__atomic_compare_exchange_n(&once->state, &expected, 0, false,
                __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
            (void)g_futexOps.wake(&once->state, 0x7FFFFFFF);
        }
    }

} // namespace

/// @brief Execute `init_routine` exactly once for `once_control`.
/// @param once_control Once control object pointer.
/// @param init_routine Initialisation routine pointer.
/// @return Zero on success, or an error number.
int pthread_once(pthread_once_t* once_control, void (*init_routine)(void))
{
    if (once_control == nullptr || init_routine == nullptr)
        return EINVAL;
    auto& once = asOnce(once_control);
    for (;;) {
        if (__atomic_load_n(&once.state, __ATOMIC_ACQUIRE) == 2)
            return 0;
        int expected = 0;
        if (__atomic_compare_exchange_n(&once.state, &expected, 1, false,
                __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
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

/// @brief Allocate a `TSD` key with optional destructor.
/// @param key Output key pointer.
/// @param destructor Optional value destructor callback, or `NULL`.
/// @return Zero on success, `EAGAIN`, or `EINVAL`.
int pthread_key_create(pthread_key_t* key, void (*destructor)(void*))
{
    if (key == nullptr)
        return EINVAL;
    g_threadMetaLock.lock();
    for (size_t i = 0U; i < PTHREAD_KEYS_MAX; ++i) {
        if (g_tsdUsed[i] == 0U) {
            g_tsdUsed[i] = 1U;
            g_tsdDestructors[i] = destructor;
            g_threadMetaLock.unlock();
            *key = static_cast<pthread_key_t>(i);
            return 0;
        }
    }
    g_threadMetaLock.unlock();
    return EAGAIN;
}

/// @brief Release `TSD` key `key`.
/// @param key Key to delete.
/// @return Zero on success, or `EINVAL`.
int pthread_key_delete(pthread_key_t key)
{
    if (key >= PTHREAD_KEYS_MAX)
        return EINVAL;
    g_threadMetaLock.lock();
    const int valid = g_tsdUsed[key] != 0U ? 0 : EINVAL;
    g_tsdUsed[key] = 0U;
    g_tsdDestructors[key] = nullptr;
    g_threadMetaLock.unlock();
    return valid;
}

/// @brief Read current thread value associated with `key`.
/// @param key Target `TSD` key.
/// @return Stored pointer value, or `NULL`.
void* pthread_getspecific(pthread_key_t key)
{
    if (key >= PTHREAD_KEYS_MAX)
        return nullptr;
    return currentTcb()->tsd[key];
}

/// @brief Store `value` for `key` in the calling thread.
/// @param key Target `TSD` key.
/// @param value Pointer value to store.
/// @return Zero on success, or `EINVAL`.
int pthread_setspecific(pthread_key_t key, const void* value)
{
    if (key >= PTHREAD_KEYS_MAX)
        return EINVAL;
    currentTcb()->tsd[key] = const_cast<void*>(value);
    return 0;
}

/// @brief Register callbacks invoked around `fork()`.
/// @param prepare Callback before `fork`, or `NULL`.
/// @param parent Callback in parent after `fork`, or `NULL`.
/// @param child Callback in child after `fork`, or `NULL`.
/// @return Zero on success, or `ENOMEM`.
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

/// @brief Examine or modify the calling thread blocked signal mask.
/// @param how `SIG_BLOCK`, `SIG_UNBLOCK`, or `SIG_SETMASK`.
/// @param set New signal set, or `NULL`.
/// @param oldset Output previous signal set, or `NULL`.
/// @return Zero on success, or positive error number.
int pthread_sigmask(int how, const sigset_t* set, sigset_t* oldset)
{
    const int saved = errno;
    const int rc = sigprocmask(how, set, oldset);
    const int err = rc == 0 ? 0 : errno;
    errno = saved;
    return err;
}

/// @brief Send signal `sig` to `thread`.
/// @param thread Target thread handle.
/// @param sig Signal number (`0` to validate).
/// @return Zero on success, or positive error number.
int pthread_kill(pthread_t thread, int sig)
{
    auto* tcb = reinterpret_cast<victorios::libc::ThreadControlBlock*>(thread);
    if (tcb == nullptr || sig < 0 || sig >= NSIG)
        return EINVAL;
    auto& transport = victorios::libc::detail::syscallTransport();
    const int64_t rc = transport.syscall3(static_cast<uint64_t>(victorios::abi::SyscallNumber::KillTid),
        tcb->tid, static_cast<uint64_t>(sig), (1ULL << 32U)); // tgkill: thread-directed.
    return rc < 0LL ? victorios::libc::toErrno(rc) : 0;
}

/// @brief Handler for the internal cancellation signal.
/// @param sig Signal number (unused).
/// @note Interrupts blocking calls; with `PTHREAD_CANCEL_ASYNCHRONOUS` the
///       thread unwinds immediately from inside the handler.
static void cancelSignalNoop(int sig)
{
    (void)sig;
    auto* tcb = currentTcb();
    if (tcb->cancelState == PTHREAD_CANCEL_ENABLE
        && tcb->cancelType == PTHREAD_CANCEL_ASYNCHRONOUS
        && __atomic_load_n(&tcb->cancelPending, __ATOMIC_ACQUIRE) != 0)
        pthread_exit(PTHREAD_CANCELED);
}

/// @brief Global stack-protector canary mirrored into new thread control blocks.
extern "C" uint64_t __stack_chk_guard;

/// @brief Install the internal cancellation signal handler once per process.
static void ensureCancelSignalInstalled() noexcept
{
    static volatile int installed = 0;
    if (__atomic_load_n(&installed, __ATOMIC_ACQUIRE) != 0)
        return;
    struct sigaction act { };
    sigemptyset(&act.sa_mask);
    act.sa_handler = cancelSignalNoop;
    act.sa_flags = SA_RESTART;
    (void)sigaction(victorios::sys::kSigNumCancel, &act, nullptr);
    __atomic_store_n(&installed, 1, __ATOMIC_RELEASE);
}

/// @brief Cancel `thread`, waking it from a blocking call through the cancel signal.
/// @param thread Target thread.
/// @return Zero on success, or `ESRCH`.
int pthread_cancel(pthread_t thread)
{
    auto* tcb = reinterpret_cast<victorios::libc::ThreadControlBlock*>(thread);
    if (tcb == nullptr)
        return ESRCH;
    __atomic_store_n(&tcb->cancelPending, 1, __ATOMIC_RELEASE);
    ensureCancelSignalInstalled();
    // Thread-directed cancel signal interrupts the target's futex wait with EINTR;
    // the wait loop's pthread_testcancel() then performs the cancellation.
    auto& transport = victorios::libc::detail::syscallTransport();
    (void)transport.syscall3(static_cast<uint64_t>(victorios::abi::SyscallNumber::KillTid),
        tcb->tid > 0ULL ? tcb->tid : 1ULL, static_cast<uint64_t>(victorios::sys::kSigNumCancel),
        (1ULL << 32U));
    return 0;
}

/// @brief Set cancellation enable state for the calling thread.
/// @param state `PTHREAD_CANCEL_ENABLE` or `PTHREAD_CANCEL_DISABLE`.
/// @param oldstate Optional output previous state pointer.
/// @return Zero on success, or `EINVAL`.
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
/// @param type `PTHREAD_CANCEL_DEFERRED` or `PTHREAD_CANCEL_ASYNCHRONOUS`.
/// @param oldtype Optional output previous type pointer.
/// @return Zero on success, or `EINVAL`.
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
void pthread_testcancel(void)
{
    auto* tcb = currentTcb();
    if (tcb->cancelState == PTHREAD_CANCEL_ENABLE && __atomic_load_n(&tcb->cancelPending, __ATOMIC_ACQUIRE) != 0)
        pthread_exit(PTHREAD_CANCELED);
}

/// @brief Initialise unnamed semaphore `sem` with initial `value`.
/// @param sem Semaphore pointer.
/// @param pshared Process sharing flag (`0` for thread-shared).
/// @param value Initial non-negative permit count.
/// @return Zero on success, or `-1` with `errno = EINVAL`.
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
/// @param sem Semaphore pointer.
/// @return Zero on success, or `-1` on error.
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

/// @brief Decrement `sem`, blocking until a permit is available.
/// @param sem Semaphore pointer.
/// @return Zero on success, or `-1` on error.
int sem_wait(sem_t* sem)
{
    if (sem == nullptr) {
        errno = EINVAL;
        return -1;
    }
    if (sem->namedId >= 0) {
        if (sem->sharedMap != nullptr) {
            // Shared backing page: the value word doubles as the futex word,
            // so a signal interrupts the wait with EINTR.
            auto* page = static_cast<int32_t*>(sem->sharedMap);
            auto& transport = victorios::libc::detail::syscallTransport();
            for (;;) {
                pthread_testcancel();
                int32_t v = __atomic_load_n(page, __ATOMIC_ACQUIRE);
                while (v > 0) {
                    if (__atomic_compare_exchange_n(page, &v, v - 1, false,
                            __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE))
                        return 0;
                }
                uint64_t seen[65] { };
                for (int s = 1; s <= 64; ++s)
                    seen[s] = victorios::libc::sigDeliveredCounts[s];
                const int64_t rc = transport.syscall3(
                    static_cast<uint64_t>(victorios::abi::SyscallNumber::FutexWait),
                    reinterpret_cast<uint64_t>(page), static_cast<uint64_t>(v), ~0ULL);
                if (rc == victorios::abi::kErrIntr) {
                    pthread_testcancel();
                    if (!victorios::libc::sigConsumeEintrCounts(seen))
                        continue;
                    errno = EINTR;
                    return -1;
                }
            }
        }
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
    for (;;) {
        pthread_testcancel();
        uint64_t seen[65] { };
        for (int s = 1; s <= 64; ++s)
            seen[s] = victorios::libc::sigDeliveredCounts[s];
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
/// @param sem Semaphore pointer.
/// @return Zero on success, or `-1` with `errno = EAGAIN`.
int sem_trywait(sem_t* sem)
{
    if (sem == nullptr) {
        errno = EINVAL;
        return -1;
    }
    if (sem->namedId >= 0) {
        if (sem->sharedMap != nullptr) {
            auto* page = static_cast<int32_t*>(sem->sharedMap);
            int32_t v = __atomic_load_n(page, __ATOMIC_ACQUIRE);
            while (v > 0) {
                if (__atomic_compare_exchange_n(page, &v, v - 1, false,
                        __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE))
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

/// @brief Decrement `sem`, blocking until `abs_timeout` expires.
/// @param sem Semaphore pointer.
/// @param abs_timeout Absolute `CLOCK_REALTIME` deadline.
/// @return Zero on success, or `-1` with `errno = ETIMEDOUT`.
int sem_timedwait(sem_t* sem, const struct timespec* abs_timeout)
{
    if (sem == nullptr) {
        errno = EINVAL;
        return -1;
    }
    if (sem->namedId >= 0) {
        for (;;) {
            pthread_testcancel();
            const int64_t rc = namedSemWait(sem->namedId, true);
            if (rc == 0LL)
                return 0;
            if (rc != victorios::abi::kErrAgain) {
                errno = victorios::libc::toErrno(rc);
                return -1;
            }
            if (abs_timeout != nullptr) {
                struct timespec now { };
                (void)clock_gettime(CLOCK_REALTIME, &now);
                if (now.tv_sec > abs_timeout->tv_sec
                    || (now.tv_sec == abs_timeout->tv_sec
                        && now.tv_nsec >= abs_timeout->tv_nsec)) {
                    errno = ETIMEDOUT;
                    return -1;
                }
            }
            for (int spin = 0; spin < 1000; ++spin)
                (void)spin;
        }
    }
    pthread_testcancel();
    if (asSem(sem).tryWait() == 0) {
        pthread_testcancel();
        return 0;
    }
    for (;;) {
        pthread_testcancel();
        uint64_t ticks = 0ULL;
        bool expired = false;
        if (!absTimeToTicks(CLOCK_REALTIME, abs_timeout, ticks, expired)) {
            errno = EINVAL;
            return -1;
        }
        if (expired) {
            errno = ETIMEDOUT;
            return -1;
        }
        uint64_t seen[65] { };
        for (int s = 1; s <= 64; ++s)
            seen[s] = victorios::libc::sigDeliveredCounts[s];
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
/// @param sem Semaphore pointer.
/// @return Zero on success, or `-1` on error.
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
/// @param sem Semaphore pointer.
/// @param sval Output integer pointer.
/// @return Zero on success, or `-1` with `errno = EINVAL`.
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
/// @return Top cleanup node, or `NULL`.
struct _pthread_cleanup_node* __victorios_cleanup_top(void)
{
    return static_cast<struct _pthread_cleanup_node*>(currentTcb()->cleanupTop);
}

/// @brief Push cleanup node `node` onto the calling thread stack.
/// @param node Cleanup node pointer.
void __victorios_cleanup_push(struct _pthread_cleanup_node* node)
{
    if (node == nullptr)
        return;
    auto* tcb = currentTcb();
    node->next = static_cast<struct _pthread_cleanup_node*>(tcb->cleanupTop);
    tcb->cleanupTop = node;
}

/// @brief Pop and optionally run the top cleanup node.
/// @param execute Non-zero to run `routine(arg)` before popping.
void __victorios_cleanup_pop(int execute)
{
    auto* tcb = currentTcb();
    auto* node = static_cast<struct _pthread_cleanup_node*>(tcb->cleanupTop);
    if (node == nullptr)
        return;
    tcb->cleanupTop = node->next;
    if (execute != 0 && node->routine != nullptr)
        node->routine(node->arg);
}

/// @brief Set the priority of a thread (single-policy scheduler accepts all values).
/// @param thread Target thread.
/// @param prio New priority.
/// @return Zero on success, or an error number.
int pthread_setschedprio(pthread_t thread, int prio)
{
    int policy = SCHED_OTHER;
    struct sched_param param { };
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
/// @param attr Attribute object pointer.
/// @param param Priority parameter.
/// @return Zero on success, or an error number.
int pthread_attr_setschedparam(pthread_attr_t* attr, const struct sched_param* param)
{
    if (attr == nullptr || param == nullptr)
        return EINVAL;
    attr->sched_priority = param->sched_priority;
    return 0;
}

/// @brief Read scheduling parameters from a thread attribute object.
/// @param attr Attribute object pointer.
/// @param param Output priority parameter.
/// @return Zero on success, or an error number.
int pthread_attr_getschedparam(const pthread_attr_t* attr, struct sched_param* param)
{
    if (attr == nullptr || param == nullptr)
        return EINVAL;
    (void)memset(param, 0, sizeof(*param));
    param->sched_priority = attr->sched_priority;
    return 0;
}

/// @brief Set scheduling policy and parameters of a thread.
/// @param thread Target thread.
/// @param policy Scheduling policy (`SCHED_*`).
/// @param param Priority parameter.
/// @return Zero on success, or an error number.
int pthread_setschedparam(pthread_t thread, int policy, const struct sched_param* param)
{
    if (policy != SCHED_OTHER && policy != SCHED_FIFO && policy != SCHED_RR && policy != SCHED_SPORADIC)
        return EINVAL;
    if (param == nullptr)
        return EINVAL;
    auto* tcb = reinterpret_cast<victorios::libc::ThreadControlBlock*>(thread);
    if (tcb == nullptr)
        return ESRCH;
    if (policy != SCHED_OTHER) {
        victorios::libc::detail::IpcLockGuard lock;
        victorios::ipc::IpcMessage rep { };
        const int64_t rc = victorios::libc::detail::ipcClient().posixCall(
            victorios::ipc::PosixOp::SetScheduler, 0ULL, static_cast<uint64_t>(policy),
            static_cast<uint64_t>(param->sched_priority), rep);
        if (rc < 0LL || rep.regs[0] != 0ULL)
            return victorios::libc::toErrno(rc < 0LL ? rc : static_cast<int64_t>(rep.regs[0]));
        return 0;
    }
    const int64_t rc = victorios::libc::detail::syscallTransport().syscall3(
        static_cast<uint64_t>(victorios::abi::SyscallNumber::SchedSetPolicy), tcb->tid,
        static_cast<uint64_t>(policy), static_cast<uint64_t>(param->sched_priority));
    return rc < 0LL ? victorios::libc::toErrno(rc) : 0;
}

/// @brief Get scheduling policy and parameters of a thread.
/// @param thread Target thread.
/// @param policy Output scheduling policy.
/// @param param Output priority parameter.
/// @return Zero on success, or an error number.
int pthread_getschedparam(pthread_t thread, int* policy, struct sched_param* param)
{
    auto* tcb = reinterpret_cast<victorios::libc::ThreadControlBlock*>(thread);
    if (tcb == nullptr)
        return ESRCH;
    if (policy == nullptr || param == nullptr)
        return EINVAL;
    int64_t pol = 0LL;
    int64_t prio = 0LL;
    const int64_t rc = victorios::libc::detail::syscallTransport().syscall4(
        static_cast<uint64_t>(victorios::abi::SyscallNumber::SchedGetPolicy), tcb->tid,
        reinterpret_cast<uint64_t>(&pol), reinterpret_cast<uint64_t>(&prio), 0ULL);
    if (rc < 0LL)
        return victorios::libc::toErrno(rc);
    *policy = static_cast<int>(pol);
    (void)memset(param, 0, sizeof(*param));
    param->sched_priority = static_cast<int>(prio);
    return 0;
}

/// @brief Get the `CPU`-time clock id of a thread.
/// @param thread Target thread.
/// @param clock_id Output clock id.
/// @return Zero on success, or an error number.
int pthread_getcpuclockid(pthread_t thread, clockid_t* clock_id)
{
    (void)thread;
    if (clock_id == nullptr)
        return EINVAL;
    *clock_id = CLOCK_THREAD_CPUTIME_ID;
    return 0;
}

/// @brief Acquire `mutex` before `abstime` measured on `clock_id`.
/// @param mutex Mutex object pointer.
/// @param clock_id Clock identifier (`CLOCK_REALTIME` or `CLOCK_MONOTONIC`).
/// @param abstime Absolute timeout deadline.
/// @return Zero on success, `EINVAL`, or `ETIMEDOUT`.
int pthread_mutex_clocklock(pthread_mutex_t* mutex, clockid_t clock_id,
    const struct timespec* abstime)
{
    if (!victorios::libc::isValidSyncClockId(static_cast<int>(clock_id)))
        return EINVAL;
    return pthread_mutex_timedlock(mutex, abstime);
}

/// @brief Wait on `cond` before `abstime` measured on `clock_id`.
/// @param cond Condition variable pointer.
/// @param mutex Locked mutex pointer.
/// @param clock_id Clock identifier (`CLOCK_REALTIME` or `CLOCK_MONOTONIC`).
/// @param abstime Absolute timeout deadline.
/// @return Zero on success, `EINVAL`, or `ETIMEDOUT`.
int pthread_cond_clockwait(pthread_cond_t* cond, pthread_mutex_t* mutex,
    clockid_t clock_id, const struct timespec* abstime)
{
    if (!victorios::libc::isValidSyncClockId(static_cast<int>(clock_id)))
        return EINVAL;
    return pthread_cond_timedwait(cond, mutex, abstime);
}

/// @brief Acquire read lock on `rwlock` before `abstime` measured on `clock_id`.
/// @param rwlock Read-write lock pointer.
/// @param clock_id Clock identifier (`CLOCK_REALTIME` or `CLOCK_MONOTONIC`).
/// @param abstime Absolute timeout deadline.
/// @return Zero on success, `EINVAL`, or `ETIMEDOUT`.
int pthread_rwlock_clockrdlock(pthread_rwlock_t* rwlock, clockid_t clock_id,
    const struct timespec* abstime)
{
    if (!victorios::libc::isValidSyncClockId(static_cast<int>(clock_id)))
        return EINVAL;
    return pthread_rwlock_timedrdlock(rwlock, abstime);
}

/// @brief Acquire write lock on `rwlock` before `abstime` measured on `clock_id`.
/// @param rwlock Read-write lock pointer.
/// @param clock_id Clock identifier (`CLOCK_REALTIME` or `CLOCK_MONOTONIC`).
/// @param abstime Absolute timeout deadline.
/// @return Zero on success, `EINVAL`, or `ETIMEDOUT`.
int pthread_rwlock_clockwrlock(pthread_rwlock_t* rwlock, clockid_t clock_id,
    const struct timespec* abstime)
{
    if (!victorios::libc::isValidSyncClockId(static_cast<int>(clock_id)))
        return EINVAL;
    return pthread_rwlock_timedwrlock(rwlock, abstime);
}

/// @brief Decrement `sem`, blocking until `abs_timeout` on `clock_id` expires.
/// @param sem Semaphore pointer.
/// @param clock_id Clock identifier (`CLOCK_REALTIME` or `CLOCK_MONOTONIC`).
/// @param abs_timeout Absolute timeout deadline.
/// @return Zero on success, or `-1` with `errno` set.
int sem_clockwait(sem_t* sem, clockid_t clock_id, const struct timespec* abs_timeout)
{
    if (!victorios::libc::isValidSyncClockId(static_cast<int>(clock_id))) {
        errno = EINVAL;
        return -1;
    }
    return sem_timedwait(sem, abs_timeout);
}

} // extern "C"
