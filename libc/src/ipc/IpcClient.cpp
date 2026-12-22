#include "IpcClient.hpp"

#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <unistd.h>

namespace victorios::libc::detail {

namespace {

    /// @brief Kernel thread identifier currently owning the `SharedIpcBuffer` lock.
    uint32_t g_ipcLockOwner = 0U;

    /// @brief Number of threads waiting on `g_ipcLockOwner`.
    uint32_t g_ipcLockWaiters = 0U;

    /// @brief Cached process identifier returned by `getpid` without locking.
    int32_t g_cachedPid = 0;

    /// @brief Reentrant lock depth held by `g_ipcLockOwner`.
    uint32_t g_ipcLockDepth = 0U;

    /// @brief Global `x86_64` system-call transport instance.
    X8664SyscallTransport g_transport { };

    /// @brief Global `IpcClient` instance bound to `g_transport`.
    victorios::libc::IpcClient<X8664SyscallTransport> g_ipcClient(g_transport);

} // namespace

/// @brief Execute a three-argument `x86_64` `syscall` instruction.
/// @param num Kernel system call number.
/// @param a0 First argument passed in `RDI`.
/// @param a1 Second argument passed in `RSI`.
/// @param a2 Third argument passed in `RDX`.
/// @return Signed 64-bit return value from `RAX`.
int64_t X8664SyscallTransport::syscall3(uint64_t num, uint64_t a0, uint64_t a1, uint64_t a2) noexcept
{
    int64_t res = static_cast<int64_t>(num);
    uint64_t rdi = a0;
    uint64_t rsi = a1;
    uint64_t rdx = a2;
    asm volatile("syscall"
        : "+a"(res), "+D"(rdi), "+S"(rsi), "+d"(rdx)
        :
        : "rcx", "r8", "r9", "r10", "r11", "memory");
    return res;
}

/// @brief Execute a four-argument `x86_64` `syscall` instruction.
/// @param num Kernel system call number.
/// @param a0 First argument passed in `RDI`.
/// @param a1 Second argument passed in `RSI`.
/// @param a2 Third argument passed in `RDX`.
/// @param a3 Fourth argument passed in `R10`.
/// @return Signed 64-bit return value from `RAX`.
int64_t X8664SyscallTransport::syscall4(uint64_t num, uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3) noexcept
{
    int64_t res = static_cast<int64_t>(num);
    uint64_t rdi = a0;
    uint64_t rsi = a1;
    uint64_t rdx = a2;
    register uint64_t r10 asm("r10") = a3;
    asm volatile("syscall"
        : "+a"(res), "+D"(rdi), "+S"(rsi), "+d"(rdx), "+r"(r10)
        :
        : "rcx", "r8", "r9", "r11", "memory");
    return res;
}

/// @brief Return the fixed Ring-3 `SharedIpcBuffer` page pointer.
/// @return Pointer mapped at `kClientPosixBufAddr`.
victorios::ipc::SharedIpcBuffer* X8664SyscallTransport::sharedBuffer() noexcept
{
    return reinterpret_cast<victorios::ipc::SharedIpcBuffer*>(static_cast<uintptr_t>(victorios::ipc::kClientPosixBufAddr));
}

IpcLockGuard::IpcLockGuard() noexcept
{
    const int64_t tidRaw = g_transport.syscall3(
        static_cast<uint64_t>(victorios::abi::SyscallNumber::GetTid), 0ULL, 0ULL, 0ULL);
    const uint32_t myTid = tidRaw > 0LL ? static_cast<uint32_t>(tidRaw) : 1U;
    if (__atomic_load_n(&g_ipcLockOwner, __ATOMIC_RELAXED) == myTid) {
        g_ipcLockDepth = g_ipcLockDepth + 1U;
        return;
    }
    const uint64_t blockAll = ~0x0000000180000000ULL & ~((1ULL << 8) | (1ULL << 18));
    if (g_transport.syscall3(static_cast<uint64_t>(victorios::abi::SyscallNumber::SigProcMask),
            0ULL, reinterpret_cast<uint64_t>(&blockAll),
            reinterpret_cast<uint64_t>(&savedSigMask_))
        == 0LL) {
        hasSavedMask_ = true;
    }
    for (;;) {
        if (__atomic_load_n(&g_ipcLockOwner, __ATOMIC_RELAXED) == myTid) {
            g_ipcLockDepth = g_ipcLockDepth + 1U;
            return;
        }
        uint32_t expected = 0U;
        if (__atomic_compare_exchange_n(&g_ipcLockOwner, &expected, myTid, false,
                __ATOMIC_SEQ_CST, __ATOMIC_RELAXED)) {
            g_ipcLockDepth = 1U;
            return;
        }
        __atomic_fetch_add(&g_ipcLockWaiters, 1U, __ATOMIC_SEQ_CST);
        (void)g_transport.syscall3(
            static_cast<uint64_t>(victorios::abi::SyscallNumber::FutexWait),
            reinterpret_cast<uint64_t>(&g_ipcLockOwner), static_cast<uint64_t>(expected), ~0ULL);
        __atomic_fetch_sub(&g_ipcLockWaiters, 1U, __ATOMIC_SEQ_CST);
    }
}

IpcLockGuard::~IpcLockGuard() noexcept
{
    if (g_ipcLockDepth > 0U) {
        g_ipcLockDepth = g_ipcLockDepth - 1U;
        if (g_ipcLockDepth == 0U) {
            __atomic_store_n(&g_ipcLockOwner, 0U, __ATOMIC_SEQ_CST);
            if (__atomic_load_n(&g_ipcLockWaiters, __ATOMIC_SEQ_CST) > 0U) {
                (void)g_transport.syscall3(
                    static_cast<uint64_t>(victorios::abi::SyscallNumber::FutexWake),
                    reinterpret_cast<uint64_t>(&g_ipcLockOwner), 1ULL, 0ULL);
            }
        }
    }
    if (hasSavedMask_) {
        (void)g_transport.syscall3(
            static_cast<uint64_t>(victorios::abi::SyscallNumber::SigProcMask), 2ULL,
            reinterpret_cast<uint64_t>(&savedSigMask_), 0ULL);
    }
}

/// @brief Reset the client `SharedIpcBuffer` lock after `fork` in the child process.
void resetIpcLock() noexcept
{
    g_ipcLockDepth = 0U;
    __atomic_store_n(&g_ipcLockWaiters, 0U, __ATOMIC_RELEASE);
    __atomic_store_n(&g_ipcLockOwner, 0U, __ATOMIC_RELEASE);
    __atomic_store_n(&g_cachedPid, 0, __ATOMIC_RELEASE);
}

/// @brief Return the process-wide `X8664SyscallTransport` singleton.
/// @return Reference to the global transport instance.
X8664SyscallTransport& syscallTransport() noexcept
{
    return g_transport;
}

/// @brief Return the process-wide `IpcClient` singleton.
/// @return Reference to the global `IpcClient` instance.
victorios::libc::IpcClient<X8664SyscallTransport>& ipcClient() noexcept
{
    return g_ipcClient;
}

} // namespace victorios::libc::detail

/// @brief Write up to `count` bytes from `buf` to file descriptor `fd`.
/// @param fd Open destination file descriptor.
/// @param buf Source byte buffer.
/// @param count Number of bytes to write.
/// @return Bytes written on success, or `-1` with `errno` set.
extern "C" ssize_t write(int fd, const void* buf, size_t count)
{
    int err = 0;
    int64_t rc = 0LL;
    auto& transport = victorios::libc::detail::syscallTransport();
    for (;;) {
        {
            victorios::libc::detail::IpcLockGuard lock;
            rc = victorios::libc::detail::ipcClient().writeFd(fd, buf, count, err);
        }
        if (rc >= 0LL || err != EAGAIN)
            break;
        if ((fcntl(fd, F_GETFL) & O_NONBLOCK) != 0)
            break;
        int waiter = 0;
        const int64_t waitRc = transport.syscall3(
            static_cast<uint64_t>(victorios::abi::SyscallNumber::FutexWait),
            reinterpret_cast<uint64_t>(&waiter), 0ULL, 1ULL);
        if (waitRc == victorios::abi::kErrIntr) {
            pthread_testcancel();
            errno = EINTR;
            return -1L;
        }
    }
    if (rc < 0LL) {
        if (err == EPIPE) {
            const int64_t tid = transport.syscall3(
                static_cast<uint64_t>(victorios::abi::SyscallNumber::GetTid), 0ULL, 0ULL, 0ULL);
            (void)transport.syscall3(static_cast<uint64_t>(victorios::abi::SyscallNumber::KillTid),
                static_cast<uint64_t>(tid > 0LL ? tid : 1LL), 13ULL, 0ULL);
        }
        errno = err;
        return -1L;
    }
    return static_cast<ssize_t>(rc);
}

/// @brief Query the numeric process identifier (`PID`) of the calling process.
/// @return Positive process identifier.
extern "C" pid_t getpid(void)
{
    const int32_t cached = __atomic_load_n(&victorios::libc::detail::g_cachedPid, __ATOMIC_ACQUIRE);
    if (cached > 0)
        return static_cast<pid_t>(cached);
    victorios::libc::detail::IpcLockGuard lock;
    const int32_t pid = static_cast<int32_t>(victorios::libc::detail::ipcClient().getPid());
    if (pid > 0)
        __atomic_store_n(&victorios::libc::detail::g_cachedPid, pid, __ATOMIC_RELEASE);
    return static_cast<pid_t>(pid);
}
