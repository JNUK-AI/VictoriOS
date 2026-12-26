#pragma once

#include "victorios/abi/Syscall.hpp"
#include "victorios/ipc/Endpoint.hpp"
#include "victorios/ipc/ServiceProtocol.hpp"
#include "victorios/libc/ThreadAtExit.hpp"

#include <stddef.h>
#include <stdint.h>

/// @brief Freestanding C runtime (`CRT`), Thread-Local Storage (`TLS`), and Inter-Process Communication (`IPC`)
/// primitives.
namespace victorios::libc {

/// @brief Well-known capability slot holding the `posix.elf` server endpoint.
inline constexpr uint32_t kPosixEpCapSlot = 1U;

/// @brief Well-known capability slot holding the client `SharedIpcBuffer` frame.
inline constexpr uint32_t kClientFrameCapSlot = 2U;

/// @brief Maximum number of exit handlers tracked by `AtExitRegistry`.
inline constexpr size_t kAtExitCapacity = 64U;

/// @brief Signal number delivered when writing to a pipe with no readers (`SIGPIPE`).
inline constexpr uint64_t kSigPipeNumber = 13ULL;

/// @brief `EFAULT` positive error number returned for invalid user pointers.
inline constexpr int kErrFaultPositive = 14;

/// @brief Thread Control Block (`TCB`) pointed to by `IA32_FS_BASE` for Variant 2 `TLS`.
/// @satisfies VICTORIOS-CXXABI-002-02
struct ThreadControlBlock {
    /// @brief Self-pointer at offset zero required by `x86_64` `%fs:0` addressing.
    ThreadControlBlock* self { nullptr };
    /// @brief Per-thread `errno` storage slot.
    int errNo { 0 };
    /// @brief Kernel thread identifier (`TID`) assigned to this thread.
    uint64_t tid { 0ULL };
    /// @brief Base virtual address of an allocated thread stack.
    void* stackBase { nullptr };
    /// @brief Byte size of an allocated thread stack.
    size_t stackSize { 0U };
    /// @brief Stack-protector canary slot reserved at `%fs:0x28`.
    uint64_t stackGuard { 0ULL };
    /// @brief Non-zero flag indicating a detached thread.
    int detached { 0 };
    /// @brief Return pointer passed to `pthread_exit` for joinable threads.
    void* exitValue { nullptr };
    /// @brief Futex synchronisation word used by thread join waiters.
    int joinFutex { 0 };
    /// @brief Futex synchronisation word set to `1` once `tid` is published.
    int tidReady { 0 };
    /// @brief Non-zero flag set after `pthread_join` reaps this thread.
    int joined { 0 };
    /// @brief Top of the per-thread cancellation cleanup handler stack.
    void* cleanupTop { nullptr };
    /// @brief Non-zero flag when `libc` allocated `stackBase` via `VmMap`.
    int stackOwned { 0 };
    /// @brief Thread cancellation enable state (`0` = enabled, `1` = disabled).
    int cancelState { 0 };
    /// @brief Thread cancellation type (`0` = deferred, `1` = asynchronous).
    int cancelType { 0 };
    /// @brief Pending cancellation request flag.
    int cancelPending { 0 };
    /// @brief Per-thread Thread-Specific Data (`TSD`) value slots.
    void* tsd[64] {};
    /// @brief Active thread-local `locale_t` pointer, or `nullptr` for global locale.
    void* threadLocale { nullptr };
    /// @brief Per-thread resolver error number (`h_errno`).
    int hErrNo { 0 };
    /// @brief Dynamic thread vector (`DTV`) array pointer for lazy `TLS` slots.
    void* dtv { nullptr };
    /// @brief Number of `DtvEntry` slots allocated in `dtv`.
    size_t dtvCapacity { 0U };
    /// @brief Base pointer of allocated static `TLS` plus `TCB` block, or `nullptr`.
    void* tlsAllocBase { nullptr };
    /// @brief Byte size of `tlsAllocBase` when mapped via `VmMap`.
    size_t tlsAllocSize { 0U };
    /// @brief Non-zero when `tlsAllocBase` was mapped via `VmMap` instead of `aligned_alloc`.
    int tlsAllocMapped { 0 };
    /// @brief Base virtual address of full stack mapping including guard pages.
    void* stackAllocBase { nullptr };
    /// @brief Total mapped byte length of `stackAllocBase` including guard pages.
    size_t stackAllocSize { 0U };
    /// @brief Per-thread `LIFO` destructor registry preserving fixed `%fs:0` and `%fs:0x28` offsets.
    /// @satisfies VICTORIOS-CXXABI-002-02
    ThreadAtExitRegistry tlsAtExit {};
};

static_assert(offsetof(ThreadControlBlock, self) == 0U, "TCB self pointer must sit at offset 0");
static_assert(offsetof(ThreadControlBlock, stackGuard) == 0x28U, "TCB stackGuard must sit at %fs:0x28");

/// @brief Auxiliary vector key-value pair placed on the initial System V stack.
/// @satisfies VICTORIOS-CXXABI-002-02
struct AuxVectorEntry {
    /// @brief Auxiliary entry tag (`AT_*`).
    uint64_t type { 0ULL };
    /// @brief Auxiliary entry integer or pointer payload.
    uint64_t value { 0ULL };
};

/// @brief Parsed initial System V `AMD64` startup stack frame.
/// @satisfies VICTORIOS-CXXABI-002-02
struct StartupStackInfo {
    /// @brief Argument count (`argc`).
    int argc { 0 };
    /// @brief Null-terminated argument vector (`argv`).
    char** argv { nullptr };
    /// @brief Null-terminated environment vector (`envp`).
    char** envp { nullptr };
    /// @brief Pointer to the auxiliary vector array following `envp`.
    const AuxVectorEntry* auxv { nullptr };

    /// @brief Search `auxv` for an entry matching `type`.
    /// @param type Auxiliary vector tag to locate.
    /// @param outValue Output integer receiving the matched auxiliary value.
    /// @return True when `type` is present before the `AT_NULL` terminator.
    bool findAuxv(uint64_t type, uint64_t& outValue) const noexcept
    {
        if (auxv == nullptr)
            return false;
        for (size_t i = 0U; auxv[i].type != 0ULL; ++i) {
            if (auxv[i].type == type) {
                outValue = auxv[i].value;
                return true;
            }
        }
        return false;
    }
};

/// @brief Parse `argc`, `argv`, `envp`, and `auxv` from the raw startup stack pointer.
/// @param rawStack Stack pointer at `_start` entry.
/// @return Populated `StartupStackInfo` structure.
/// @satisfies VICTORIOS-CXXABI-002-02
inline StartupStackInfo parseStartupStack(const uintptr_t* rawStack) noexcept
{
    StartupStackInfo info {};
    if (rawStack == nullptr)
        return info;
    const int64_t rawArgc = static_cast<int64_t>(rawStack[0]);
    if (rawArgc < 0LL)
        return info;
    info.argc  = static_cast<int>(rawArgc);
    info.argv  = __builtin_bit_cast(char**, &rawStack[1]);
    size_t idx = 1U + static_cast<size_t>(rawArgc);
    if (rawStack[idx] == 0U)
        ++idx;
    info.envp = __builtin_bit_cast(char**, &rawStack[idx]);
    while (rawStack[idx] != 0U)
        ++idx;
    ++idx;
    info.auxv = static_cast<const AuxVectorEntry*>(static_cast<const void*>(&rawStack[idx]));
    return info;
}

/// @brief Registered exit callback entry supporting simple `atexit` and `__cxa_atexit` handlers.
/// @satisfies VICTORIOS-CXXABI-002-02
struct AtExitEntry {
    /// @brief Zero-argument handler registered through `atexit`.
    void (*simpleFunc)(void) { nullptr };
    /// @brief Parameterized handler registered through `__cxa_atexit`.
    void (*cxaFunc)(void*) { nullptr };
    /// @brief Opaque argument forwarded to `cxaFunc`.
    void* arg { nullptr };
    /// @brief Shared object handle associated with `__cxa_atexit`.
    void* dsoHandle { nullptr };
};

/// @brief Fixed-capacity Last-In First-Out (`LIFO`) registry for process exit handlers.
/// @satisfies VICTORIOS-CXXABI-002-02
class AtExitRegistry {
public:
    /// @brief Register a zero-argument `atexit` handler.
    /// @param fn Callback function pointer.
    /// @return True when stored, or false when null or full.
    bool registerSimple(void (*fn)(void)) noexcept
    {
        if ((fn == nullptr) || (count_ >= kAtExitCapacity))
            return false;
        entries_[count_] = AtExitEntry { fn, nullptr, nullptr, nullptr };
        ++count_;
        return true;
    }

    /// @brief Register a parameterized `__cxa_atexit` destructor callback.
    /// @param fn Destructor callback pointer.
    /// @param arg Opaque object pointer passed to `fn`.
    /// @param dsoHandle Shared object token.
    /// @return True when stored, or false when null or full.
    bool registerCxa(void (*fn)(void*), void* arg, void* dsoHandle) noexcept
    {
        if ((fn == nullptr) || (count_ >= kAtExitCapacity))
            return false;
        entries_[count_] = AtExitEntry { nullptr, fn, arg, dsoHandle };
        ++count_;
        return true;
    }

    /// @brief Invoke all registered handlers in `LIFO` order, including re-entrant additions.
    void runAll() noexcept
    {
        while (count_ > 0U) {
            --count_;
            const AtExitEntry entry = entries_[count_];
            entries_[count_]        = AtExitEntry {};
            if (entry.simpleFunc != nullptr) {
                entry.simpleFunc();
            } else if (entry.cxaFunc != nullptr) {
                entry.cxaFunc(entry.arg);
            } else {
                // Intentionally empty slot.
            }
        }
    }

    /// @brief Return the number of pending registered exit handlers.
    /// @return Pending handler count.
    size_t count() const noexcept
    {
        return count_;
    }

    /// @brief Clear all registered exit handlers without running them.
    void reset() noexcept
    {
        for (size_t i = 0U; i < count_; ++i)
            entries_[i] = AtExitEntry {};
        count_ = 0U;
    }

private:
    /// @brief Fixed table of pending exit handlers.
    AtExitEntry entries_[kAtExitCapacity] {};
    /// @brief Active handler count.
    size_t count_ { 0U };
};

/// @brief Concept defining the low-level `syscall` and shared-buffer transport for `IpcClient`.
/// @tparam T Transport implementation type.
template <typename T>
concept SyscallTransport = requires(T transport, uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3) {
    { transport.syscall3(a0, a1, a2, a3) } -> victorios::types::SameAs<int64_t>;
    { transport.syscall4(a0, a1, a2, a3, a0) } -> victorios::types::SameAs<int64_t>;
    { transport.sharedBuffer() } -> victorios::types::SameAs<victorios::ipc::SharedIpcBuffer*>;
};

/// @brief Convert a signed kernel or server status into a non-negative `errno` code.
/// @param rc Signed return status (`< 0` for negative `errno`).
/// @return Positive `errno` on failure, or zero on success.
/// @satisfies VICTORIOS-CXXABI-002-02
constexpr int toErrno(int64_t rc) noexcept
{
    return rc < 0LL ? static_cast<int>(-rc) : 0;
}

/// @brief Initialise the primary thread `ThreadControlBlock` for `FS`-base `TLS`.
/// @param tcb Target control block instance.
/// @param tid Kernel thread identifier assigned to the main thread.
/// @satisfies VICTORIOS-CXXABI-002-02
inline void initMainTcb(ThreadControlBlock& tcb, uint64_t tid) noexcept
{
    tcb      = ThreadControlBlock {};
    tcb.self = &tcb;
    tcb.tid  = tid;
}

/// @brief High-level `IPC` and system-call client parameterized on a `SyscallTransport`.
/// @tparam Transport Concrete transport satisfying `SyscallTransport`.
/// @satisfies VICTORIOS-CXXABI-002-02
template <SyscallTransport Transport> class IpcClient {
public:
    /// @brief Construct an `IpcClient` bound to a transport instance.
    /// @param transport Reference to the underlying syscall transport.
    explicit IpcClient(Transport& transport) noexcept
        : transport_(transport)
    {
    }

    /// @brief Map the process-local client `SharedIpcBuffer` capability frame.
    /// @return Zero on success, or negative kernel `errno`.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates state via member call, reference, or local pointer
    int64_t mapClientFrame() noexcept
    {
        return transport_.syscall3(static_cast<uint64_t>(victorios::abi::SyscallNumber::MapFrame),
            static_cast<uint64_t>(kClientFrameCapSlot), victorios::ipc::kClientPosixBufAddr, 1ULL);
    }

    /// @brief Return true when `op` can delegate a `MemoryFrame` capability in its reply.
    /// @param op Operation tag (`PosixOp`).
    /// @return True for capability-returning POSIX RPCs requiring full `IpcCall`.
    static constexpr bool opMayDelegateCap(victorios::ipc::PosixOp op) noexcept
    {
        return (op == victorios::ipc::PosixOp::ShmCtl) || (op == victorios::ipc::PosixOp::ShmInfo)
            || (op == victorios::ipc::PosixOp::SemInfo) || (op == victorios::ipc::PosixOp::FileMmap)
            || (op == victorios::ipc::PosixOp::PollEpochMap) || (op == victorios::ipc::PosixOp::FbGetMapCap)
            || (op == victorios::ipc::PosixOp::MountProvider);
    }

    /// @brief Register the shared read-only wake-epoch futex word used by deferred Remote Procedure Call (`RPC`)
    /// retries.
    /// @param word Pointer to the mapped wake-epoch word, or `nullptr` to fall back to local sleep.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates state via member call, reference, or local pointer
    void setWakeWord(const volatile uint32_t* word) noexcept
    {
        __atomic_store_n(&wakeWord_, word, __ATOMIC_RELEASE);
    }

    /// @brief Send a synchronous `IPC` request to `posix.elf` and unpack its status.
    /// @param op Operation tag (`PosixOp`).
    /// @param r1 First argument placed in `regs[1]`.
    /// @param r2 Second argument placed in `regs[2]`.
    /// @param r3 Third argument placed in `regs[3]`.
    /// @param rep Output `IpcMessage` populated with reply registers.
    /// @return Signed server status (`>= 0` on success, negative `errno` on failure).
    int64_t posixCall(
        victorios::ipc::PosixOp op, uint64_t r1, uint64_t r2, uint64_t r3, victorios::ipc::IpcMessage& rep) noexcept
    {
        for (;;) {
            const int64_t status = posixCallOnce(op, r1, r2, r3, rep);
            if (status != victorios::ipc::kDeferredRpcWaitStatus)
                return status;
            const volatile uint32_t* word = __atomic_load_n(&wakeWord_, __ATOMIC_ACQUIRE);
            uint32_t fallbackWord         = 0U;
            const uint64_t waitAddr
                = word != nullptr ? __builtin_bit_cast(uint64_t, word) : __builtin_bit_cast(uint64_t, &fallbackWord);
            const uint64_t expected = word != nullptr ? static_cast<uint32_t>(rep.regs[3]) : 0ULL;
            const int64_t waitRc    = transport_.syscall3(
                static_cast<uint64_t>(victorios::abi::SyscallNumber::FutexWait), waitAddr, expected, 2ULL);
            if (waitRc == victorios::abi::kErrIntr)
                return victorios::abi::kErrIntr;
        }
    }

    /// @brief Query the kernel `TID` and register it with `posix.elf`.
    /// @return Positive `TID` on success, or negative kernel status.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates state via member call, reference, or local pointer
    int64_t registerTid() noexcept
    {
        const int64_t tid
            = transport_.syscall3(static_cast<uint64_t>(victorios::abi::SyscallNumber::GetTid), 0ULL, 0ULL, 0ULL);
        if (tid > 0LL) {
            victorios::ipc::IpcMessage rep {};
            // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best-effort IPC or syscall status ignored
            (void)posixCall(victorios::ipc::PosixOp::RegisterTid, static_cast<uint64_t>(tid), 0ULL, 0ULL, rep);
        }
        return tid;
    }

    /// @brief Program `IA32_FS_BASE` to point at `tcb` and set `tcb->self`.
    /// @param tcb Target `ThreadControlBlock` pointer.
    /// @return Zero on success, or negative `errno` on invalid pointer or kernel rejection.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates state via member call, reference, or local pointer
    int64_t setFsBase(ThreadControlBlock* tcb) noexcept
    {
        if (tcb == nullptr)
            return victorios::abi::kErrInvalidArg;
        tcb->self = tcb;
        return transport_.syscall3(static_cast<uint64_t>(victorios::abi::SyscallNumber::SetFsBase),
            __builtin_bit_cast(uint64_t, tcb), 0ULL, 0ULL);
    }

    /// @brief Copy a null-terminated path into `SharedIpcBuffer::path`.
    /// @param src Source path string, or `nullptr` to clear the path slot.
    /// @return Number of path bytes copied excluding the null terminator.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates state via member call, reference, or local pointer
    size_t copyPath(const char* src) noexcept
    {
        victorios::ipc::SharedIpcBuffer* buf = transport_.sharedBuffer();
        if (buf == nullptr)
            return 0U;
        if (src == nullptr) {
            buf->path[0] = '\0';
            return 0U;
        }
        size_t i = 0U;
        while ((i + 1U < victorios::ipc::kIpcPathMax) && (src[i] != '\0')) {
            buf->path[i] = src[i];
            ++i;
        }
        buf->path[i] = '\0';
        return i;
    }

    /// @brief Copy raw payload bytes into `SharedIpcBuffer::data`.
    /// @param src Source buffer pointer.
    /// @param len Byte count requested.
    /// @return Actual byte count copied, clamped to `kIpcDataMax`.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates state via member call, reference, or local pointer
    size_t copyData(const void* src, size_t len) noexcept
    {
        victorios::ipc::SharedIpcBuffer* buf = transport_.sharedBuffer();
        if ((buf == nullptr) || (src == nullptr) || (len == 0U))
            return 0U;
        const size_t clamped = len > victorios::ipc::kIpcDataMax ? victorios::ipc::kIpcDataMax : len;
        __builtin_memcpy(buf->data, src, clamped);
        return clamped;
    }

    /// @brief Query the numeric process identifier (`PID`) from `posix.elf`.
    /// @return Positive process identifier, defaulting to `1` on fallback.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates state via member call, reference, or local pointer
    int64_t getPid() noexcept
    {
        victorios::ipc::IpcMessage rep {};
        const int64_t rc = posixCall(victorios::ipc::PosixOp::GetPid, 0ULL, 0ULL, 0ULL, rep);
        return rc > 0LL ? rc : 1LL;
    }

    /// @brief Open or create `path` via `posix.elf` and return the new file descriptor.
    /// @param path Null-terminated target path.
    /// @param flags Open flags (`O_*`).
    /// @param mode Permission bits used when creating a file.
    /// @param outErrno Positive `errno` output populated on failure.
    /// @return Non-negative file descriptor, or `-1` on error.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates state via member call, reference, or local pointer
    int openPath(const char* path, int flags, uint32_t mode, int& outErrno) noexcept
    {
        if (path == nullptr) {
            outErrno = static_cast<int>(-victorios::abi::kErrInvalidArg);
            return -1;
        }
        const size_t pathLen = copyPath(path);
        if (pathLen == 0U) {
            outErrno = static_cast<int>(-victorios::abi::kErrNoEnt);
            return -1;
        }
        victorios::ipc::IpcMessage rep {};
        const int64_t rc = posixCall(victorios::ipc::PosixOp::Open, static_cast<uint64_t>(pathLen),
            static_cast<uint64_t>(flags), static_cast<uint64_t>(mode & 0x1FFU), rep);
        if (rc < 0LL) {
            outErrno = toErrno(rc);
            return -1;
        }
        if ((static_cast<unsigned int>(flags) & 0x80000U) != 0) {
            victorios::ipc::IpcMessage fRep {};
            // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best-effort IPC or syscall status ignored
            (void)posixCall(victorios::ipc::PosixOp::Fcntl, static_cast<uint64_t>(rc), 2ULL, 1ULL, fRep);
        }
        return static_cast<int>(rc);
    }

    /// @brief Read up to `count` bytes from file descriptor `fd` into `buf`.
    /// @param fd Open source file descriptor.
    /// @param buf Destination buffer.
    /// @param count Maximum bytes requested.
    /// @param outErrno Positive `errno` output populated on failure.
    /// @return Bytes read (`0` at end of file), or `-1` on error.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates state via member call, reference, or local pointer
    int64_t readFd(int fd, void* buf, size_t count, int& outErrno) noexcept
    {
        if (count == 0U)
            return 0LL;
        if (buf == nullptr) {
            outErrno = kErrFaultPositive;
            return -1LL;
        }
        const size_t chunk = count > victorios::ipc::kIpcDataMax ? victorios::ipc::kIpcDataMax : count;
        victorios::ipc::IpcMessage rep {};
        const int64_t rc = posixCall(victorios::ipc::PosixOp::Read, static_cast<uint64_t>(static_cast<int64_t>(fd)),
            static_cast<uint64_t>(chunk), 0ULL, rep);
        if (rc < 0LL) {
            outErrno = toErrno(rc);
            return -1LL;
        }
        victorios::ipc::SharedIpcBuffer* shared = transport_.sharedBuffer();
        if (shared == nullptr) {
            outErrno = kErrFaultPositive;
            return -1LL;
        }
        const size_t n = static_cast<size_t>(rc) < chunk ? static_cast<size_t>(rc) : chunk;
        __builtin_memcpy(buf, shared->data, n);
        return static_cast<int64_t>(n);
    }

    /// @brief Reposition the file offset of seekable descriptor `fd`.
    /// @param fd Open seekable file descriptor.
    /// @param offset Signed byte offset relative to `whence`.
    /// @param whence Seek origin (`SEEK_SET`, `SEEK_CUR`, or `SEEK_END`).
    /// @param outErrno Positive `errno` output populated on failure.
    /// @return Resulting file offset, or `-1` on error.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates state via member call, reference, or local pointer
    int64_t seekFd(int fd, int64_t offset, int whence, int& outErrno) noexcept
    {
        victorios::ipc::IpcMessage rep {};
        const int64_t rc = posixCall(victorios::ipc::PosixOp::Lseek, static_cast<uint64_t>(static_cast<int64_t>(fd)),
            static_cast<uint64_t>(offset), static_cast<uint64_t>(whence), rep);
        if (rc < 0LL) {
            outErrno = toErrno(rc);
            return -1LL;
        }
        return rc;
    }

    /// @brief Close an open file descriptor `fd`.
    /// @param fd File descriptor to close.
    /// @param outErrno Positive `errno` output populated on failure.
    /// @return Zero on success, or `-1` on error.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates state via member call, reference, or local pointer
    int closeFd(int fd, int& outErrno) noexcept
    {
        victorios::ipc::IpcMessage rep {};
        const int64_t rc = posixCall(
            victorios::ipc::PosixOp::Close, static_cast<uint64_t>(static_cast<int64_t>(fd)), 0ULL, 0ULL, rep);
        if (rc < 0LL) {
            outErrno = toErrno(rc);
            return -1;
        }
        return 0;
    }

    /// @brief Write up to `count` bytes to file descriptor `fd` over `SharedIpcBuffer`.
    /// @param fd Target open file descriptor.
    /// @param buf Source byte buffer.
    /// @param count Number of bytes to write.
    /// @param outErrno Positive `errno` output populated on failure.
    /// @return Total bytes written, or `-1` on error.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates state via member call, reference, or local pointer
    int64_t writeFd(int fd, const void* buf, size_t count, int& outErrno) noexcept
    {
        if (count == 0U)
            return 0LL;
        if (buf == nullptr) {
            outErrno = kErrFaultPositive;
            return -1LL;
        }
        const auto* src = static_cast<const uint8_t*>(buf);
        size_t total    = 0U;
        while (total < count) {
            const size_t rem = count - total;
            // Chunk by kIpcPayloadMax: the credentials tail of the shared
            // buffer is reserved, so the server consumes at most this many
            // payload bytes per Write call.
            const size_t chunk = rem > victorios::ipc::kIpcPayloadMax ? victorios::ipc::kIpcPayloadMax : rem;
            // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best effort
            (void)copyData(src + total, chunk);
            victorios::ipc::IpcMessage rep {};
            const int64_t rc = posixCall(victorios::ipc::PosixOp::Write,
                static_cast<uint64_t>(static_cast<int64_t>(fd)), static_cast<uint64_t>(chunk), 0ULL, rep);
            if (rc < 0LL) {
                if (total > 0U)
                    return static_cast<int64_t>(total);
                if (rc == victorios::abi::kErrPipe) {
                    const int64_t tid = transport_.syscall3(
                        static_cast<uint64_t>(victorios::abi::SyscallNumber::GetTid), 0ULL, 0ULL, 0ULL);
                    if (tid > 0LL) {
                        (void)transport_.syscall3(static_cast<uint64_t>(victorios::abi::SyscallNumber::KillTid),
                            static_cast<uint64_t>(tid), kSigPipeNumber, 0ULL);
                    }
                }
                outErrno = toErrno(rc);
                return -1LL;
            }
            total += static_cast<size_t>(rc);
            if (static_cast<size_t>(rc) < chunk)
                break;
        }
        return static_cast<int64_t>(total);
    }

    /// @brief Notify `posix.elf` of process exit, shut down servers when `PID == 1`, and exit the kernel.
    /// @param status Exit status code reported to the parent process.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates state via member call, reference, or local pointer
    void exitProcess(int status) noexcept
    {
        const int64_t pid = getPid();
        uint64_t cpuTicks[2] { 0ULL, 0ULL };
        (void)transport_.syscall3(static_cast<uint64_t>(victorios::abi::SyscallNumber::GetTicks),
            __builtin_bit_cast(uint64_t, &cpuTicks[0]), 0ULL, 0ULL);
        victorios::ipc::IpcMessage rep {};
        // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best-effort IPC or syscall status ignored
        (void)posixCall(victorios::ipc::PosixOp::ExitProc, static_cast<uint64_t>(static_cast<int64_t>(status)),
            cpuTicks[0], cpuTicks[1], rep);
        if (pid == 1LL)
            // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best-effort IPC or syscall status ignored
            (void)posixCall(victorios::ipc::PosixOp::Shutdown, 0ULL, 0ULL, 0ULL, rep);
        (void)transport_.syscall3(static_cast<uint64_t>(victorios::abi::SyscallNumber::Exit),
            static_cast<uint64_t>(static_cast<int64_t>(status)), 0ULL, 0ULL);
    }

private:
    /// @brief Execute one synchronous `IPC` round-trip to `posix.elf` without deferred retry.
    /// @param op Operation tag (`PosixOp`).
    /// @param r1 First argument placed in `regs[1]`.
    /// @param r2 Second argument placed in `regs[2]`.
    /// @param r3 Third argument placed in `regs[3]`.
    /// @param rep Output `IpcMessage` populated with reply registers.
    /// @return Signed server status (`>= 0` on success, negative `errno` on failure).
    int64_t posixCallOnce(
        victorios::ipc::PosixOp op, uint64_t r1, uint64_t r2, uint64_t r3, victorios::ipc::IpcMessage& rep) noexcept
    {
        if constexpr (requires {
                          transport_.ipcCallFast(
                              static_cast<uint32_t>(kPosixEpCapSlot), static_cast<uint64_t>(op), 0ULL, r1, r2, r3, rep);
                      }) {
            if (!opMayDelegateCap(op)) {
                const int64_t rc = transport_.ipcCallFast(
                    static_cast<uint32_t>(kPosixEpCapSlot), static_cast<uint64_t>(op), 0ULL, r1, r2, r3, rep);
                if (rc != 0LL)
                    return rc;
                return static_cast<int64_t>(rep.regs[0]);
            }
        }
        victorios::ipc::IpcMessage req {};
        req.label        = static_cast<uint64_t>(op);
        req.regs[0]      = 0ULL;
        req.regs[1]      = r1;
        req.regs[2]      = r2;
        req.regs[3]      = r3;
        const int64_t rc = transport_.syscall3(static_cast<uint64_t>(victorios::abi::SyscallNumber::IpcCall),
            static_cast<uint64_t>(kPosixEpCapSlot), __builtin_bit_cast(uint64_t, &req),
            __builtin_bit_cast(uint64_t, &rep));
        if (rc != 0LL)
            return rc;
        return static_cast<int64_t>(rep.regs[0]);
    }

    /// @brief Underlying system-call and shared-buffer transport.
    Transport& transport_;
    /// @brief Optional mapped shared wake-epoch futex word for deferred Remote Procedure Call (`RPC`) wakeups.
    const volatile uint32_t* wakeWord_ { nullptr };
};

} // namespace victorios::libc

/// @brief Internal C runtime initialisation helpers shared by the loader and the C runtime.
namespace victorios::libc::detail {

/// @brief Initialise early C runtime state for the calling thread and capture the startup stack.
/// @param entryStack Raw initial stack pointer at process entry.
/// @note Safe to call again after a transfer from the runtime linker.
void earlyInit(uintptr_t* entryStack) noexcept;

/// @brief Return the startup stack info captured by earlyInit.
/// @return Read-only reference to the parsed startup stack information.
const StartupStackInfo& startupInfo() noexcept;

/// @brief Return the raw initial stack pointer captured by earlyInit.
/// @return Initial stack pointer at process entry, or nullptr before earlyInit.
uintptr_t* initialStack() noexcept;

/// @brief Execute and clear all per-thread C++ destructors on the calling thread.
void drainCurrentThreadAtExit() noexcept;

/// @brief Execute per-thread C++ destructors matching `[rangeStart, rangeEnd)` on the calling thread.
/// @param rangeStart Inclusive lower virtual address of the unloading segment.
/// @param rangeEnd Exclusive upper virtual address of the unloading segment.
void drainCurrentThreadRangeAtExit(uint64_t rangeStart, uint64_t rangeEnd) noexcept;

} // namespace victorios::libc::detail
