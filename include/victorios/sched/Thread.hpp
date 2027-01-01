#pragma once

#include "victorios/abi/Syscall.hpp"

#include <stddef.h>
#include <stdint.h>

/// @brief Thread control structures and preemptive scheduling primitives.
namespace victorios::sched {

/// @brief Maximum concurrent threads tracked by the scheduler.
inline constexpr size_t kMaxThreads = 256U;

/// @brief Sentinel thread identifier representing an unassigned thread slot.
inline constexpr uint64_t kInvalidTid = 0ULL;

/// @brief Lifecycle execution state of a kernel or Ring-3 thread.
/// @satisfies VICTORIOS-SMP-006
enum class ThreadState : uint8_t {
    /// @brief Slot does not hold an active thread.
    Unused = 0U,
    /// @brief Thread is runnable and awaits CPU scheduling.
    Ready = 1U,
    /// @brief Thread is actively executing on the CPU.
    Running = 2U,
    /// @brief Thread waits for an external wake event.
    Blocked = 3U,
    /// @brief Thread finished execution and holds an exit status.
    Exited = 4U
};

/// @brief Thread Control Block (TCB) storing register context and address space metadata.
/// @satisfies VICTORIOS-SMP-006
struct ThreadControlBlock {
    /// @brief Unique non-zero thread identifier.
    uint64_t tid { kInvalidTid };
    /// @brief Current execution state inside the scheduler.
    ThreadState state { ThreadState::Unused };
    /// @brief True when this thread executes Ring-3 user code.
    bool isUser { false };
    /// @brief True for privileged Ring-3 system servers immune to user signals and lazy FPU.
    bool isProtectedServer { false };
    /// @brief True for hardware-IRQ or bootstrap servers pinned strictly to `CPU 0`.
    bool pinToBsp { false };
    /// @brief Hardware Process-Context Identifier (`PCID`, `0` when unassigned).
    uint16_t pcid { 0U };
    /// @brief Preferred logical CPU index for per-CPU run-queue routing.
    uint32_t affinityCpu { 0U };
    /// @brief Non-zero while this thread is actively executing on a logical CPU stack.
    uint8_t onCpu { 0U };
    /// @brief True when this thread is a dedicated per-CPU idle thread.
    bool isCpuIdle { false };
    /// @brief Saved kernel stack pointer for switchContext.
    uint64_t savedRsp { 0ULL };
    /// @brief Top of the dedicated Ring-0 kernel stack for interrupts and syscalls.
    uint64_t kernelStackTop { 0ULL };
    /// @brief Physical address of the active Page Map Level 4 (PML4) root table.
    uint64_t pml4Physical { 0ULL };
    /// @brief Initial Ring-3 instruction pointer for user threads.
    uint64_t userEntry { 0ULL };
    /// @brief Initial Ring-3 stack pointer for user threads.
    uint64_t userStackTop { 0ULL };
    /// @brief Number of scheduler ticks dispatched to this thread.
    uint64_t ticksRun { 0ULL };
    /// @brief POSIX scheduling policy (`SCHED_OTHER = 0`, `SCHED_FIFO = 1`, `SCHED_RR = 2`).
    int32_t schedPolicy { 0 };
    /// @brief POSIX scheduling priority in `[0, 99]`; only non-zero for `SCHED_FIFO`/`SCHED_RR`.
    int32_t schedPriority { 0 };
    /// @brief Exit status recorded when the thread exits.
    int64_t exitCode { 0LL };
    /// @brief Root capability table owned by this thread.
    victorios::abi::CNodeTag* rootCNode { nullptr };
    /// @brief Pointer to an outgoing Inter-Process Communication (IPC) message buffered while blocked on an Endpoint.
    const victorios::abi::IpcMessage* pendingSend { nullptr };
    /// @brief Pointer to a destination buffer awaiting an incoming IPC message or reply.
    victorios::abi::IpcMessage* pendingIpc { nullptr };
    /// @brief Immutable sender badge buffered while blocked in a send queue.
    uint64_t pendingSendBadge { 0ULL };
    /// @brief True when a queued sender holds capability grant permission.
    bool pendingSendCanGrant { false };
    /// @brief True when a caller thread is blocked awaiting a synchronous Endpoint reply.
    bool waitingForReply { false };
    /// @brief Thread identifier of the blocked caller expecting a reply from this thread.
    uint64_t replyTargetTid { kInvalidTid };
    /// @brief Cached pointer to the blocked caller paired with `replyTargetTid` for `O(1)` reply.
    ThreadControlBlock* replyTargetPtr { nullptr };
    /// @brief Monotonic sequence counter incremented when a synchronous IPC call binds `replyTargetTid`.
    uint64_t inflightSeq { 0ULL };
    /// @brief Thread identifier of the server expected to reply to this blocked caller.
    uint64_t awaitedServerTid { kInvalidTid };
    /// @brief True when the server exited while this caller was waiting for an IPC reply.
    bool ipcPeerExited { false };
    /// @brief Cached slot index inside `Scheduler::m_threads` for `O(1)` lookup on `CPU 0`.
    size_t schedIndex { 0U };
    /// @brief Logical `CPU` index holding live un-flushed `FPU`/`SSE` state, or `-1` when saved.
    int8_t fpuOwnerCpu { static_cast<signed char>(-1) };
    /// @brief User `IA32_FS_BASE` pointer restored on context switch for Thread-Local Storage (`TLS`).
    uint64_t fsBase { 0ULL };
    /// @brief Next monotonic virtual address handed out by `VmMap` when hint address is zero.
    uint64_t nextMmapAddr { 0x0000200000000000ULL };
    /// @brief Parent thread identifier recorded on `ForkProcess` for `WaitTid`.
    uint64_t parentTid { kInvalidTid };
    /// @brief Process leader thread identifier shared across threads in one address space.
    uint64_t tgid { kInvalidTid };
    /// @brief Physical address of the private per-client shared IPC frame assigned to this thread.
    uint64_t ipcFramePhys { 0ULL };
    /// @brief Ring-0 saved `SyscallFrame` address restored on a forked child's first return.
    uint64_t forkFrameAddr { 0ULL };
    /// @brief Physical word address waited on inside `FutexWait`.
    uint64_t futexKey { 0ULL };
    /// @brief Monotonic sequence number recorded when entering `FutexWait`.
    uint64_t futexEnqueueSeq { 0ULL };
    /// @brief Kernel timer tick deadline for timed waits (`0` means no timeout).
    uint64_t sleepDeadlineTick { 0ULL };
    /// @brief Bitmask of POSIX signals blocked on this thread (`bit = sig - 1`).
    uint64_t sigMask { 0ULL };
    /// @brief Bitmask of thread-directed pending POSIX signals (`bit = sig - 1`).
    uint64_t sigPending { 0ULL };
    /// @brief Saved signal mask restored after `SigSuspend` delivers a signal handler.
    uint64_t sigSuspendSavedMask { 0ULL };
    /// @brief Bitmask of signals awaited inside `SigTimedWait`.
    uint64_t sigWaitSet { 0ULL };
    /// @brief Base virtual address of the thread alternate signal stack.
    uint64_t altStackBase { 0ULL };
    /// @brief Byte size of the thread alternate signal stack.
    uint64_t altStackSize { 0ULL };
    /// @brief Index into the kernel per-process signal action table pool.
    uint32_t signalTableIdx { 0U };
    /// @brief Count of periodic timer ticks spent executing Ring-3 user code.
    uint64_t userTicks { 0ULL };
    /// @brief Count of periodic timer ticks spent executing Ring-0 kernel code.
    uint64_t sysTicks { 0ULL };
    /// @brief Alternate signal stack flags (`SS_ONSTACK = 1`, `SS_DISABLE = 2`).
    uint32_t altStackFlags { 2U };
    /// @brief Nesting depth of signal handlers currently running on the alternate stack.
    uint32_t altStackDepth { 0U };
    /// @brief Pool slot index `[0..31]` identifying this user process inside `posix.elf`.
    uint32_t clientSlot { 0U };
    /// @brief Virtual Memory Area table for file-backed mappings (bus error past end of file).
    /// @satisfies VICTORIOS-SMP-006
    struct VmaEntry {
        /// @brief Base virtual address of the mapping.
        uint64_t virtStart { 0ULL };
        /// @brief Byte length of the mapping.
        uint64_t length { 0ULL };
        /// @brief Mapped file byte size (for bus error past end of file).
        uint64_t fileSize { 0ULL };
        /// @brief True when this is a file-backed mapping.
        bool fileBacked { false };
    };
    /// @brief Fixed-capacity Virtual Memory Area table (64 entries per process).
    VmaEntry vmas[64] {};
    /// @brief Global System Interrupt (`GSI`) number awaited while `waitingIrq` is true.
    uint32_t waitingIrqGsi { 0U };
    /// @brief True once a parent collected this exited thread via `WaitTid`.
    bool reaped { false };
    /// @brief True when this thread sleeps inside `IrqWait`.
    bool waitingIrq { false };
    /// @brief True when this thread was spawned as a peer thread via `ProcSpawn`.
    bool isSpawnedWorker { false };
    /// @brief True when a blocked `FutexWait` or `SigTimedWait` expired by timer deadline.
    bool wakeTimedOut { false };
    /// @brief True when a blocked `FutexWait` or `SigSuspend` woke due to a signal.
    bool wakeInterrupted { false };
    /// @brief Absolute `CLOCK_REALTIME` deadline in nanoseconds for `FutexWait`, or `0`.
    uint64_t absRealDeadlineNs { 0ULL };
    /// @brief True when `ClockSettime` woke this thread to re-evaluate its absolute wait.
    bool wakeReeval { false };
    /// @brief True while this thread sleeps inside `SigSuspend`.
    bool inSigSuspend { false };
    /// @brief True while this thread sleeps inside `SigTimedWait`.
    bool waitingSigWait { false };
    /// @brief True while this thread sleeps inside `WaitTid` awaiting a child exit.
    bool waitingForChild { false };
    /// @brief Target child thread identifier awaited inside `WaitTid`, or `0` for any child.
    uint64_t waitTargetTid { kInvalidTid };
    /// @brief True while this thread is stopped by `SIGSTOP`/`SIGTSTP`/`SIGTTIN`/`SIGTTOU`.
    bool stoppedBySignal { false };
    /// @brief True once `fxState` contains saved `x87`/`SSE` floating-point registers.
    bool hasFxState { false };
    /// @brief True when `posix.elf` armed a digest-verified privileged `ExecImage`.
    bool pendingSecureExec { false };
    /// @brief True after `ExecImage` matched `expectedExecDigest`.
    bool execVerified { false };
    /// @brief Expected `SHA-256` digest for the next armed `ExecImage`.
    uint8_t expectedExecDigest[32] {};
    /// @brief Active irrevocable pledge promise bitmask (`0x3FF` before narrowing).
    uint32_t pledgeAllowedMask { 0x3FFU };
    /// @brief Active irrevocable capability-rights transfer ceiling.
    uint32_t pledgeCapRightsCeiling { 0xFFFFFFFFU };
    /// @brief True once `SyscallNumber::Pledge` locked this thread against widening.
    bool pledgeLocked { false };
    /// @brief Per-thread `EDAC` `strict_trap` tracker slot indices awaiting `#DB` re-seal.
    uint32_t edacStepSlots[8] {};
    /// @brief Per-thread `EDAC` `strict_trap` virtual addresses awaiting `#DB` re-seal.
    uint64_t edacStepVirts[8] {};
    /// @brief Active entry count inside `edacStepSlots` and `edacStepVirts`.
    uint8_t edacStepCount { 0U };
    /// @brief True when user `RFLAGS.TF` was already set before opening the step window.
    bool edacStepUserHadTf { false };
    /// @brief 512-byte `FXSAVE` / `FXRSTOR` state area aligned to 16 bytes.
    alignas(16) uint8_t fxState[512] {};
};

/// @brief Build an initial 7-qword switchContext stack frame for a new kernel thread.
/// @param stackTop Exclusive top byte address of the allocated kernel stack.
/// @param trampolineAddr Entry address of kernelThreadTrampoline.
/// @param entryAddr Kernel thread C++ entry function pointer.
/// @param arg Single 64-bit argument passed to entryAddr in RDI.
/// @return Resulting savedRsp value for ThreadControlBlock::savedRsp, or zero on invalid input.
/// @satisfies VICTORIOS-SMP-006
inline uint64_t prepareKernelThreadStack(
    uint64_t stackTop, uint64_t trampolineAddr, uint64_t entryAddr, uint64_t arg) noexcept
{
    if ((stackTop < 64ULL) || (trampolineAddr == 0ULL) || (entryAddr == 0ULL))
        return 0ULL;

    const uint64_t alignedTop = stackTop & ~0xFULL;
    uint64_t* frame           = __builtin_bit_cast(uint64_t*, static_cast<uintptr_t>(alignedTop - 56ULL));
    // switchContext pops r15, r14, r13, r12, rbx, rbp and returns to trampolineAddr.
    frame[0] = 0ULL; // r15
    frame[1] = 0ULL; // r14
    frame[2] = arg; // r13 -> trampoline moves to RDI
    frame[3] = entryAddr; // r12 -> trampoline calls *r12
    frame[4] = 0ULL; // rbx
    frame[5] = 0ULL; // rbp
    frame[6] = trampolineAddr; // return RIP for switchContext
    return alignedTop - 56ULL;
}

} // namespace victorios::sched
