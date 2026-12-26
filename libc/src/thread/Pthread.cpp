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
/// @brief Assembly thread startup entry stub.
/// @satisfies VICTORIOS-CXXABI-002-04
void __victorios_thread_entry(void);
} // extern "C"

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
/// @brief Reset thread metadata tables inside a forked child process.
void resetThreadMetaAfterFork() noexcept;
/// @brief Reset thread metadata tables inside a forked child process.
void resetThreadMetaAfterFork() noexcept;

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
/// @satisfies VICTORIOS-CXXABI-002-04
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

namespace {
using namespace victorios::libc::thread_internal;
static_assert(sizeof(pthread_mutex_t) == sizeof(victorios::libc::MutexState), "pthread_mutex_t layout mismatch");
static_assert(sizeof(pthread_rwlock_t) == sizeof(victorios::libc::RwLockState), "pthread_rwlock_t layout mismatch");
static_assert(sizeof(pthread_barrier_t) == sizeof(victorios::libc::BarrierState), "pthread_barrier_t layout mismatch");
static_assert(sizeof(pthread_spinlock_t) == sizeof(victorios::libc::SpinState), "pthread_spinlock_t layout mismatch");
static_assert(sizeof(pthread_once_t) == sizeof(victorios::libc::OnceState), "pthread_once_t layout mismatch");
static_assert(
    sizeof(sem_t) >= sizeof(victorios::libc::SemState) + sizeof(int) + sizeof(void*), "sem_t layout mismatch");

/// @brief Initial capacity of the deferred detached-thread cleanup queue.
constexpr size_t kReclaimCapacity = 32U;

/// @brief Active live thread count in this process.
int g_activeThreads = 1;

/// @brief Spinlock protecting `TSD` key metadata and deferred stack reclamation.
victorios::libc::SpinState g_threadMetaLock {};

/// @brief Maximum registered robust mutexes tracked for owner-death marking.
constexpr size_t kRobustMutexCapacity = 64U;

/// @brief Registry of robust mutexes so `pthread_exit` can mark owner-dead ones.
victorios::libc::MutexState* g_robustMutexes[kRobustMutexCapacity] {};

/// @brief Count of registered robust mutexes.
size_t g_robustMutexCount { 0U };

/// @brief Maximum cached default-sized thread stacks retained for reuse.
constexpr size_t kMaxCachedThreadStacks = 2U;

/// @brief Cached default-sized thread stack allocations with `PROT_NONE` guard pages intact.
void* g_cachedThreadStacks[kMaxCachedThreadStacks] {};

/// @brief Count of cached thread stack pointers currently stored in `g_cachedThreadStacks`.
size_t g_cachedThreadStackCount { 0U };

/// @brief Mark every robust mutex owned by `tid` as owner-dead. @param tid Input.
/// @satisfies VICTORIOS-CXXABI-002-04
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
uint8_t g_tsdUsed[PTHREAD_KEYS_MAX] {};

/// @brief Per-key destructor callbacks invoked at thread exit.
void (*g_tsdDestructors[PTHREAD_KEYS_MAX])(void*) {};

/// @brief Growable queue of exited detached `ThreadControlBlock` pointers pending cleanup.
victorios::libc::ThreadControlBlock** g_reclaimQueue = nullptr;

/// @brief Number of queued detached `ThreadControlBlock` pointers.
size_t g_reclaimCount = 0U;

/// @brief Allocated capacity of `g_reclaimQueue`.
size_t g_reclaimCapacity = 0U;

/// @brief Enqueue a detached thread for deferred cleanup, growing the queue as needed. @param tcb Input.
/// @satisfies VICTORIOS-CXXABI-002-04
void enqueueReclaim(victorios::libc::ThreadControlBlock* tcb) noexcept
{
    if (g_reclaimCount >= g_reclaimCapacity) {
        const size_t newCap = g_reclaimCapacity == 0U ? kReclaimCapacity : g_reclaimCapacity * 2U;
        // misra-cpp23-exempt: MISRA-M23-004 (std-byteswap-unreachable) - POSIX C library implementation
        void* rawGrown = realloc(g_reclaimQueue, newCap * sizeof(void*));
        auto** grown   = static_cast<victorios::libc::ThreadControlBlock**>(rawGrown);
        if (grown == nullptr)
            return; // keep the entry unqueued only if memory is truly exhausted
        g_reclaimQueue    = grown;
        g_reclaimCapacity = newCap;
    }
    g_reclaimQueue[g_reclaimCount++] = tcb;
}

/// @brief Release or cache an exited thread's owned stack mapping. @param tcb Input.
/// @satisfies VICTORIOS-CXXABI-002-04
void releaseThreadStack(victorios::libc::ThreadControlBlock* tcb) noexcept
{
    void* mapBase        = tcb->stackAllocBase != nullptr ? tcb->stackAllocBase : tcb->stackBase;
    const size_t mapSize = tcb->stackAllocSize != 0U ? tcb->stackAllocSize : tcb->stackSize;
    if (tcb->stackOwned == 0 || mapBase == nullptr || mapSize == 0U)
        return;
    if (mapSize == kDefaultThreadStackAllocSize && tcb->stackSize == kDefaultThreadStackSize) {
        g_threadMetaLock.lock();
        if (g_cachedThreadStackCount < kMaxCachedThreadStacks) {
            g_cachedThreadStacks[g_cachedThreadStackCount++] = mapBase;
            g_threadMetaLock.unlock();
            return;
        }
        g_threadMetaLock.unlock();
    }
    (void)victorios::libc::detail::syscallTransport().syscall3(
        static_cast<uint64_t>(victorios::abi::SyscallNumber::VmUnmap), __builtin_bit_cast(uint64_t, mapBase),
        static_cast<uint64_t>(mapSize), 0ULL);
}

/// @brief Reclaim exited detached thread stacks and `TCB` allocations.
/// @satisfies VICTORIOS-CXXABI-002-04
void reclaimDetachedThreads() noexcept
{
    g_threadMetaLock.lock();
    const size_t count                           = g_reclaimCount;
    victorios::libc::ThreadControlBlock** toFree = g_reclaimQueue;
    g_reclaimQueue                               = nullptr;
    g_reclaimCount                               = 0U;
    g_reclaimCapacity                            = 0U;
    g_threadMetaLock.unlock();

    auto& transport = victorios::libc::detail::syscallTransport();
    for (size_t i = 0U; i < count; ++i) {
        auto* tcb = toFree[i];
        if (tcb == nullptr)
            continue;
        if (tcb->tid != 0ULL
            && transport.syscall3(static_cast<uint64_t>(victorios::abi::SyscallNumber::KillTid), tcb->tid, 0ULL, 0ULL)
                == 0LL) {
            g_threadMetaLock.lock();
            enqueueReclaim(tcb);
            g_threadMetaLock.unlock();
            continue;
        }
        releaseThreadStack(tcb);
        victorios::libc::detail::freeThreadTcb(tcb);
    }
    // misra-cpp23-exempt: MISRA-M23-004 (std-byteswap-unreachable) - POSIX C library implementation
    free(toFree);
}

/// @brief Run `TSD` destructors for `tcb` up to `PTHREAD_DESTRUCTOR_ITERATIONS`. @param tcb Input.
/// @satisfies VICTORIOS-CXXABI-002-04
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

/// @brief Flush all cached thread stacks to recover address space under `RLIMIT_AS`. @return Result.
/// @satisfies VICTORIOS-CXXABI-002-04
size_t flushCachedThreadStacks() noexcept
{
    void* toUnmap[kMaxCachedThreadStacks] {};
    size_t unmapCount = 0U;
    g_threadMetaLock.lock();
    while (g_cachedThreadStackCount > 0U) {
        toUnmap[unmapCount++]                          = g_cachedThreadStacks[--g_cachedThreadStackCount];
        g_cachedThreadStacks[g_cachedThreadStackCount] = nullptr;
    }
    g_threadMetaLock.unlock();
    auto& transport = victorios::libc::detail::syscallTransport();
    for (size_t i = 0U; i < unmapCount; ++i) {
        if (toUnmap[i] != nullptr) {
            (void)transport.syscall3(static_cast<uint64_t>(victorios::abi::SyscallNumber::VmUnmap),
                __builtin_bit_cast(uint64_t, toUnmap[i]), static_cast<uint64_t>(kDefaultThreadStackAllocSize), 0ULL);
        }
    }
    return unmapCount;
}

/// @brief Allocate or reuse a stack plus optional guard page for `spec`. @param spec Input. @return Result.
/// @satisfies VICTORIOS-CXXABI-002-04
bool allocateThreadStack(ThreadCreateSpec& spec) noexcept
{
    if (spec.stackBase != nullptr)
        return true;
    const size_t totalAlloc = spec.stackSize + spec.guardSize;
    if (spec.stackSize == kDefaultThreadStackSize && spec.guardSize == 4096U) {
        if (void* cachedBase = popCachedThreadStack(); cachedBase != nullptr) {
            spec.stackAllocBase = cachedBase;
            spec.stackAllocSize = totalAlloc;
            spec.stackBase      = static_cast<uint8_t*>(cachedBase) + spec.guardSize;
            return true;
        }
    }
    auto& transport = victorios::libc::detail::syscallTransport();
    int64_t mapped  = transport.syscall3(
        static_cast<uint64_t>(victorios::abi::SyscallNumber::VmMap), 0ULL, static_cast<uint64_t>(totalAlloc), 3ULL);
    if (mapped < 0LL && flushCachedThreadStacks() > 0U) {
        mapped = transport.syscall3(
            static_cast<uint64_t>(victorios::abi::SyscallNumber::VmMap), 0ULL, static_cast<uint64_t>(totalAlloc), 3ULL);
    }
    if (mapped < 0LL)
        return false;
    if (spec.guardSize > 0U) {
        const int64_t protRc = transport.syscall3(static_cast<uint64_t>(victorios::abi::SyscallNumber::VmProtect),
            static_cast<uint64_t>(mapped), static_cast<uint64_t>(spec.guardSize), 0ULL);
        if (protRc < 0LL) {
            (void)transport.syscall3(static_cast<uint64_t>(victorios::abi::SyscallNumber::VmUnmap),
                static_cast<uint64_t>(mapped), static_cast<uint64_t>(totalAlloc), 0ULL);
            return false;
        }
    }
    spec.stackAllocBase = __builtin_bit_cast(void*, static_cast<uintptr_t>(mapped));
    spec.stackAllocSize = totalAlloc;
    spec.stackBase      = __builtin_bit_cast(void*, static_cast<uintptr_t>(mapped) + spec.guardSize);
    return true;
}

} // namespace

#pragma GCC visibility push(hidden)
/// @brief Internal thread runtime helper definitions.
namespace victorios::libc::thread_internal {

/// @brief Block calling thread when futex word matches expected value.
int KernelFutexOps::wait(int* addr, int expected, uint64_t timeoutTicks) noexcept
{
    auto& transport            = victorios::libc::detail::syscallTransport();
    const uint64_t kernelTicks = (timeoutTicks == 0ULL) ? ~0ULL : timeoutTicks;
    const int64_t rc           = transport.syscall3(static_cast<uint64_t>(victorios::abi::SyscallNumber::FutexWait),
        __builtin_bit_cast(uint64_t, addr), static_cast<uint64_t>(static_cast<int64_t>(expected)), kernelTicks);
    if (timeoutTicks != 0ULL && rc == victorios::abi::kErrTimedOut)
        return victorios::libc::kSyncErrTimedOut;
    if (rc == victorios::abi::kErrIntr)
        return victorios::libc::kSyncErrIntr;
    return 0;
}

/// @brief Wake waiting threads on a futex word.
int KernelFutexOps::wake(int* addr, int count) noexcept
{
    auto& transport = victorios::libc::detail::syscallTransport();
    return static_cast<int>(transport.syscall3(static_cast<uint64_t>(victorios::abi::SyscallNumber::FutexWake),
        __builtin_bit_cast(uint64_t, addr), static_cast<uint64_t>(static_cast<int64_t>(count)), 0ULL));
}

/// @brief Global kernel futex adapter instance.
KernelFutexOps g_futexOps {};

/// @brief Return the active thread control block pointer.
/// @satisfies POSIX-2024-SYNC-001-04
victorios::libc::ThreadControlBlock* currentTcb() noexcept
{
    victorios::libc::ThreadControlBlock* tcb = nullptr;
    asm volatile("mov %%fs:0, %0" : "=r"(tcb));
    return tcb;
}

/// @brief Reset thread metadata tables inside a forked child process.
/// @satisfies POSIX-2024-SYNC-001-04
void resetThreadMetaAfterFork() noexcept
{
    __atomic_store_n(&g_activeThreads, 1, __ATOMIC_RELEASE);
    g_threadMetaLock.init();
    // The child inherits no other threads; drop the parent's pending reclaim queue.
    // misra-cpp23-exempt: MISRA-M23-004 (std-byteswap-unreachable) - POSIX C library implementation
    free(g_reclaimQueue);
    g_reclaimQueue    = nullptr;
    g_reclaimCount    = 0U;
    g_reclaimCapacity = 0U;

    auto& transport = victorios::libc::detail::syscallTransport();
    for (size_t i = 0U; i < g_cachedThreadStackCount; ++i) {
        if (g_cachedThreadStacks[i] != nullptr) {
            (void)transport.syscall3(static_cast<uint64_t>(victorios::abi::SyscallNumber::VmUnmap),
                __builtin_bit_cast(uint64_t, g_cachedThreadStacks[i]),
                static_cast<uint64_t>(kDefaultThreadStackAllocSize), 0ULL);
            g_cachedThreadStacks[i] = nullptr;
        }
    }
    g_cachedThreadStackCount = 0U;
    const int64_t tid
        = transport.syscall3(static_cast<uint64_t>(victorios::abi::SyscallNumber::GetTid), 0ULL, 0ULL, 0ULL);
    const uint64_t newTid                       = tid > 0LL ? static_cast<uint64_t>(tid) : 1ULL;
    victorios::libc::detail::mainTcb().tid      = newTid;
    victorios::libc::detail::mainTcb().tidReady = 1;
    auto* self                                  = currentTcb();
    if (self != nullptr) {
        self->tid      = newTid;
        self->tidReady = 1;
    }
}

/// @brief Convert an absolute deadline to relative kernel timer ticks.
/// @satisfies POSIX-2024-SYNC-001-04
bool absTimeToTicks(
    clockid_t clockId, const struct timespec* abstime, uint64_t& outTicks, bool& alreadyExpired) noexcept
{
    alreadyExpired = false;
    outTicks       = 0ULL;
    if (abstime == nullptr || abstime->tv_sec < 0 || abstime->tv_nsec < 0 || abstime->tv_nsec >= 1000000000L)
        return false;
    struct timespec now {};
    if (clock_gettime(clockId, &now) != 0)
        return false;
    const int64_t secDiff  = static_cast<int64_t>(abstime->tv_sec) - static_cast<int64_t>(now.tv_sec);
    const int64_t nsecDiff = static_cast<int64_t>(abstime->tv_nsec) - static_cast<int64_t>(now.tv_nsec);
    const int64_t totalNs  = secDiff * 1000000000LL + nsecDiff;
    if (totalNs <= 0LL) {
        alreadyExpired = true;
        return true;
    }
    const uint64_t ticks = static_cast<uint64_t>((totalNs + static_cast<int64_t>(victorios::abi::kNsPerTick) - 1LL)
        / static_cast<int64_t>(victorios::abi::kNsPerTick));
    outTicks             = ticks > 0ULL ? ticks : 1ULL;
    return true;
}

/// @brief Pop one cached default-sized thread stack, or return null.
/// @satisfies POSIX-2024-SYNC-001-04
void* popCachedThreadStack() noexcept
{
    g_threadMetaLock.lock();
    void* base = nullptr;
    if (g_cachedThreadStackCount > 0U) {
        base                                           = g_cachedThreadStacks[--g_cachedThreadStackCount];
        g_cachedThreadStacks[g_cachedThreadStackCount] = nullptr;
    }
    g_threadMetaLock.unlock();
    return base;
}

/// @brief Register a robust mutex for owner-death tracking.
/// @satisfies POSIX-2024-SYNC-001-04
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

/// @brief Remove a robust mutex from the owner-death tracking registry. @param m Input.
/// @satisfies POSIX-2024-SYNC-001-04
void unregisterRobustMutex(victorios::libc::MutexState* m) noexcept
{
    g_threadMetaLock.lock();
    for (size_t i = 0U; i < g_robustMutexCount; ++i) {
        if (g_robustMutexes[i] == m) {
            g_robustMutexes[i]                  = g_robustMutexes[--g_robustMutexCount];
            g_robustMutexes[g_robustMutexCount] = nullptr;
            break;
        }
    }
    g_threadMetaLock.unlock();
}

/// @brief Return calling thread kernel `TID`. @return Result.
/// @satisfies POSIX-2024-SYNC-001-04
uint64_t currentTid() noexcept
{
    auto* tcb = currentTcb();
    if (tcb->tid != 0ULL)
        return tcb->tid;
    auto& transport = victorios::libc::detail::syscallTransport();
    const int64_t tid
        = transport.syscall3(static_cast<uint64_t>(victorios::abi::SyscallNumber::GetTid), 0ULL, 0ULL, 0ULL);
    return tid > 0LL ? static_cast<uint64_t>(tid) : 1ULL;
}

/// @brief Thread startup trampoline invoked by `thread_entry.S`.
} // namespace victorios::libc::thread_internal
#pragma GCC visibility pop

/// @brief Thread startup trampoline invoked by assembly entry stub.
/// @satisfies POSIX-2024-SYNC-001-04
extern "C" void __victorios_thread_trampoline(void* fn, void* arg, void* rawTcb)
{
    auto* tcb = static_cast<victorios::libc::ThreadControlBlock*>(rawTcb);
    tcb->self = tcb;

    auto& transport = victorios::libc::detail::syscallTransport();
    (void)transport.syscall3(
        static_cast<uint64_t>(victorios::abi::SyscallNumber::SetFsBase), __builtin_bit_cast(uint64_t, tcb), 0ULL, 0ULL);

    while (__atomic_load_n(&tcb->tidReady, __ATOMIC_ACQUIRE) == 0)
        (void)g_futexOps.wait(&tcb->tidReady, 0, 0ULL);

    auto startFn = __builtin_bit_cast(void* (*)(void*), fn);
    void* ret    = startFn(arg);
    pthread_exit(ret);
}

extern "C" {
using namespace victorios::libc::thread_internal;

/// @brief Create a new thread running `start_routine(arg)`.
/// @satisfies POSIX-2024-SYNC-001-04
int pthread_create(pthread_t* thread, const pthread_attr_t* attr, void* (*start_routine)(void*), void* arg)
{
    if (thread == nullptr || start_routine == nullptr)
        return EINVAL;
    victorios::libc::detail::markMultiThreaded();
    ensureCancelSignalInstalled();
    reclaimDetachedThreads();

    ThreadCreateSpec spec {};
    if (const int attrRc = parseThreadCreateAttr(attr, spec); attrRc != 0)
        return attrRc;
    auto* tcb = victorios::libc::detail::allocateThreadTcb();
    if (tcb == nullptr)
        return EAGAIN;
    if (!allocateThreadStack(spec)) {
        victorios::libc::detail::freeThreadTcb(tcb);
        return EAGAIN;
    }

    void** sp = initNewThreadFrame(tcb, spec, start_routine, arg);
    __atomic_fetch_add(&g_activeThreads, 1, __ATOMIC_ACQ_REL);
    auto& transport   = victorios::libc::detail::syscallTransport();
    const int64_t tid = transport.syscall3(static_cast<uint64_t>(victorios::abi::SyscallNumber::ProcSpawn),
        __builtin_bit_cast(uint64_t, &__victorios_thread_entry), __builtin_bit_cast(uint64_t, sp),
        __builtin_bit_cast(uint64_t, tcb));
    if (tid < 0LL) {
        __atomic_fetch_sub(&g_activeThreads, 1, __ATOMIC_ACQ_REL);
        if (spec.stackOwned != 0 && spec.stackAllocBase != nullptr && spec.stackAllocSize > 0U) {
            (void)transport.syscall3(static_cast<uint64_t>(victorios::abi::SyscallNumber::VmUnmap),
                __builtin_bit_cast(uint64_t, spec.stackAllocBase), static_cast<uint64_t>(spec.stackAllocSize), 0ULL);
        }
        victorios::libc::detail::freeThreadTcb(tcb);
        return victorios::libc::toErrno(tid);
    }

    tcb->tid = static_cast<uint64_t>(tid);
    __atomic_store_n(&tcb->tidReady, 1, __ATOMIC_RELEASE);
    (void)g_futexOps.wake(&tcb->tidReady, 1);
    applyThreadExplicitSched(tcb->tid, spec);
    *thread = __builtin_bit_cast(pthread_t, tcb);
    return 0;
}

/// @brief End the calling thread with result `retval`.
/// @satisfies VICTORIOS-CXXABI-002-04
void pthread_exit(void* retval)
{
    auto* tcb        = currentTcb();
    tcb->cancelState = PTHREAD_CANCEL_DISABLE;
    __atomic_store_n(&tcb->cancelPending, 0, __ATOMIC_RELEASE);
    while (tcb->cleanupTop != nullptr)
        __victorios_cleanup_pop(1);
    tcb->tlsAtExit.runAll();
    runTsdDestructors(tcb);
    tcb->tlsAtExit.runAll();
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
    for (;;) {}
}

/// @brief Wait for `thread` to end and store its exit value in `retval`.
/// @satisfies POSIX-2024-SYNC-001-04
int pthread_join(pthread_t thread, void** retval)
{
    auto* tcb = __builtin_bit_cast(victorios::libc::ThreadControlBlock*, thread);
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
        && transport.syscall3(static_cast<uint64_t>(victorios::abi::SyscallNumber::KillTid), tcb->tid, 0ULL, 0ULL)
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
/// @satisfies POSIX-2024-SYNC-001-14
int pthread_detach(pthread_t thread)
{
    auto* tcb = __builtin_bit_cast(victorios::libc::ThreadControlBlock*, thread);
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
/// @satisfies POSIX-2024-SYNC-001-14
pthread_t pthread_self(void)
{
    return __builtin_bit_cast(pthread_t, currentTcb());
}

/// @brief Compare two thread handles for equality.
/// @satisfies POSIX-2024-SYNC-001-14
int pthread_equal(pthread_t t1, pthread_t t2)
{
    return t1 == t2 ? 1 : 0;
}

/// @brief Allocate a `TSD` key with optional destructor.
/// @satisfies POSIX-2024-SYNC-001-14
int pthread_key_create(pthread_key_t* key, void (*destructor)(void*))
{
    if (key == nullptr)
        return EINVAL;
    g_threadMetaLock.lock();
    for (size_t i = 0U; i < PTHREAD_KEYS_MAX; ++i) {
        if (g_tsdUsed[i] == 0U) {
            g_tsdUsed[i]        = 1U;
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
/// @satisfies POSIX-2024-SYNC-001-14
int pthread_key_delete(pthread_key_t key)
{
    if (key >= PTHREAD_KEYS_MAX)
        return EINVAL;
    g_threadMetaLock.lock();
    const int valid       = g_tsdUsed[key] != 0U ? 0 : EINVAL;
    g_tsdUsed[key]        = 0U;
    g_tsdDestructors[key] = nullptr;
    g_threadMetaLock.unlock();
    return valid;
}

/// @brief Read current thread value associated with `key`.
/// @satisfies POSIX-2024-SYNC-001-14
void* pthread_getspecific(pthread_key_t key)
{
    if (key >= PTHREAD_KEYS_MAX)
        return nullptr;
    return currentTcb()->tsd[key];
}

/// @brief Store `value` for `key` in the calling thread.
/// @satisfies POSIX-2024-SYNC-001-14
int pthread_setspecific(pthread_key_t key, const void* value)
{
    if (key >= PTHREAD_KEYS_MAX)
        return EINVAL;
    // misra-cpp23-exempt: MISRA-M23-003 (std-byteswap-unreachable) - POSIX C ABI
    currentTcb()->tsd[key] = const_cast<void*>(value);
    return 0;
}

} // extern "C"
