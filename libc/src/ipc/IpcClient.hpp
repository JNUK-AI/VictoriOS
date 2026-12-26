#pragma once

#include "victorios/elf/TlsOps.hpp"
#include "victorios/libc/Runtime.hpp"

#include <stddef.h>
#include <stdint.h>

/// @brief Internal runtime helpers backing the public C and POSIX interfaces.
namespace victorios::libc::detail {

/// @brief Concrete `x86_64` system-call transport using `syscall` instructions.
/// @satisfies POSIX-2024-C17-001-110
class X8664SyscallTransport {
public:
    /// @brief Execute a three-argument `x86_64` `syscall` instruction.
    /// @param num Kernel system call number.
    /// @param a0 First argument passed in `RDI`.
    /// @param a1 Second argument passed in `RSI`.
    /// @param a2 Third argument passed in `RDX`.
    /// @return Signed 64-bit return value from `RAX`.
    int64_t syscall3(uint64_t num, uint64_t a0, uint64_t a1, uint64_t a2) noexcept;

    /// @brief Execute a four-argument `x86_64` `syscall` instruction.
    /// @param num Kernel system call number.
    /// @param a0 First argument passed in `RDI`.
    /// @param a1 Second argument passed in `RSI`.
    /// @param a2 Third argument passed in `RDX`.
    /// @param a3 Fourth argument passed in `R10`.
    /// @return Signed 64-bit return value from `RAX`.
    int64_t syscall4(uint64_t num, uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3) noexcept;

    /// @brief Execute a register-only `IpcCallFast` without user-buffer copies.
    /// @param capSlot Caller capability slot index.
    /// @param label Operation opcode label.
    /// @param r0 Register argument 0.
    /// @param r1 Register argument 1.
    /// @param r2 Register argument 2.
    /// @param r3 Register argument 3.
    /// @param rep Output `IpcMessage` populated from reply registers.
    /// @return Zero on delivery, or negative kernel errno.
    int64_t ipcCallFast(uint32_t capSlot, uint64_t label, uint64_t r0, uint64_t r1, uint64_t r2, uint64_t r3,
        victorios::ipc::IpcMessage& rep) noexcept;

    /// @brief Return the fixed Ring-3 `SharedIpcBuffer` page pointer.
    /// @return Pointer mapped at `kClientPosixBufAddr`.
    victorios::ipc::SharedIpcBuffer* sharedBuffer() noexcept;
};

/// @brief Reentrant spin-yield guard serialising access to `SharedIpcBuffer`.
/// @satisfies POSIX-2024-C17-001-110
class IpcLockGuard {
public:
    /// @brief Acquire the client `SharedIpcBuffer` lock for the calling thread.
    IpcLockGuard() noexcept;

    /// @brief Release one recursion level of the client `SharedIpcBuffer` lock.
    ~IpcLockGuard() noexcept;

    /// @brief Deleted copy constructor preventing lock duplication.
    IpcLockGuard(const IpcLockGuard&) = delete;

    /// @brief Deleted copy assignment preventing lock duplication.
    IpcLockGuard& operator=(const IpcLockGuard&) = delete;

private:
    /// @brief Signal mask saved before blocking signals across the lock hold.
    uint64_t savedSigMask_ { 0ULL };
    /// @brief True when this guard blocked signals and must restore `savedSigMask_`.
    bool hasSavedMask_ { false };
    /// @brief True when the single-threaded lock-free fast path was used.
    bool fastPath_ { false };
};

/// @brief Mark the process as multi-threaded so `IpcLockGuard` enables full atomic locking.
void markMultiThreaded() noexcept;

/// @brief Reset the client `SharedIpcBuffer` lock after `fork` in the child process.
void resetIpcLock() noexcept;

/// @brief Mark `FS.base` as initialised to a valid `ThreadControlBlock` pointer.
void markFsBaseReady() noexcept;

/// @brief Return calling thread kernel `TID`, using `%fs:0` cache when initialised.
/// @return Positive thread identifier.
uint32_t fastSelfTid() noexcept;

/// @brief Record the active count of installed custom Ring-3 signal handlers.
/// @param count Number of signals (`1..64`) with a custom handler address (`> 1`).
void setCustomSignalHandlerCount(uint32_t count) noexcept;

/// @brief Record a raw `VmMap` region in the process mapping registry for `mlock` checks.
/// @param addr Base virtual address of the mapping.
/// @param len Byte length of the mapping.
void noteLibcMapping(uint64_t addr, uint64_t len) noexcept;

/// @brief Remove a raw `VmMap` region from the process mapping registry on unmap.
/// @param addr Base virtual address being unmapped.
void unnoteLibcMapping(uint64_t addr) noexcept;

/// @brief Reset the heap allocator lock after `fork` in the child process.
void resetHeapLock() noexcept;

/// @brief Reset the `mmap` registry lock after `fork` in the child process.
void resetMapRegistryLock() noexcept;

/// @brief Reset all open `FILE` stream futex locks after `fork` in the child process.
void resetStdioLocks() noexcept;

/// @brief Run registered `pthread_atfork` prepare callbacks before `fork`.
void runAtForkPrepare() noexcept;

/// @brief Run registered `pthread_atfork` parent callbacks after `fork`.
void runAtForkParent() noexcept;

/// @brief Run registered `pthread_atfork` child callbacks and reset thread count after `fork`.
void runAtForkChild() noexcept;

/// @brief Return the process-wide `X8664SyscallTransport` singleton.
/// @return Reference to the global transport instance.
X8664SyscallTransport& syscallTransport() noexcept;

/// @brief Return the process-wide `IpcClient` singleton.
/// @return Reference to the global `IpcClient` instance.
victorios::libc::IpcClient<X8664SyscallTransport>& ipcClient() noexcept;

/// @brief Return the primary thread `ThreadControlBlock` singleton.
/// @return Reference to the main thread control block.
victorios::libc::ThreadControlBlock& mainTcb() noexcept;

/// @brief Return the process-wide `AtExitRegistry` singleton.
/// @return Reference to the exit handler registry.
victorios::libc::AtExitRegistry& atExitRegistry() noexcept;

/// @brief Record the static `PT_TLS` segment for a non-dynamic executable.
/// @param info Parsed `PT_TLS` segment info.
/// @param loadBias Runtime load bias of the executable.
void setStaticTlsSegment(const victorios::elf::TlsSegmentInfo& info, uint64_t loadBias) noexcept;

/// @brief Parameters describing static `TLS` modules for `TCB` allocation.
/// @satisfies POSIX-2024-C17-001-110
struct TlsTcbSpec {
    /// @brief Array of `PT_TLS` segment descriptors.
    const victorios::elf::TlsSegmentInfo* mods;
    /// @brief Variant 2 positive offsets below `TP` for each module.
    const uint64_t* offsets;
    /// @brief Runtime load biases for each module.
    const uint64_t* loadBiases;
    /// @brief Number of module entries.
    size_t count;
    /// @brief Total static `TLS` block size below `TP`.
    uint64_t totalSize;
    /// @brief Maximum alignment across all static modules.
    uint64_t maxAlign;
};

/// @brief Allocate and initialise a `ThreadControlBlock` with static `TLS` storage.
/// @param spec Static `TLS` layout specification.
/// @return Initialised `ThreadControlBlock` pointer, or `nullptr` on failure.
victorios::libc::ThreadControlBlock* allocateTlsTcbBlock(const TlsTcbSpec& spec) noexcept;

/// @brief Allocate a `ThreadControlBlock` and static `TLS` block for a new thread.
/// @return Initialised `ThreadControlBlock` pointer, or `nullptr` on failure.
victorios::libc::ThreadControlBlock* allocateThreadTcb() noexcept;

/// @brief Release a `ThreadControlBlock`, its `DTV` entries, and its static `TLS` block.
/// @param tcb Target thread control block pointer.
void freeThreadTcb(victorios::libc::ThreadControlBlock* tcb) noexcept;

} // namespace victorios::libc::detail
