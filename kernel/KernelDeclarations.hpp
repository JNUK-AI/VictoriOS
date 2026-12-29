#pragma once

#include "KernelInternal.hpp"

/// @brief Cross-unit kernel type definitions and function declarations.
namespace victorios::kernel {

/// @brief Parameters required to initialise a Ring-3 boot module thread.
/// @satisfies VICTORIOS-SMP-001-10
struct UserModuleInitSpec {
    /// @brief Unique non-zero thread identifier.
    uint64_t tid { 0ULL };
    /// @brief Physical base of the higher-half kernel Page Map Level 4 (PML4) table.
    uint64_t kernelPml4 { 0ULL };
    /// @brief BootModule describing the ELF64 binary in memory.
    const victorios::boot::BootModule* mod { nullptr };
    /// @brief Root capability node owned by this thread.
    victorios::ipc::CNode* cnode { nullptr };
    /// @brief Exclusive upper address of the Ring-0 kernel stack.
    uint64_t kernelStackTop { 0ULL };
};

/// @brief Saved general-purpose and control registers for signal frame construction.
/// @satisfies VICTORIOS-SMP-001-10
struct SignalSavedRegs {
    /// @brief Saved RAX register.
    uint64_t rax { 0ULL };
    /// @brief Saved RBX register.
    uint64_t rbx { 0ULL };
    /// @brief Saved RCX register.
    uint64_t rcx { 0ULL };
    /// @brief Saved RDX register.
    uint64_t rdx { 0ULL };
    /// @brief Saved RSI register.
    uint64_t rsi { 0ULL };
    /// @brief Saved RDI register.
    uint64_t rdi { 0ULL };
    /// @brief Saved RBP register.
    uint64_t rbp { 0ULL };
    /// @brief Saved R8 register.
    uint64_t r8 { 0ULL };
    /// @brief Saved R9 register.
    uint64_t r9 { 0ULL };
    /// @brief Saved R10 register.
    uint64_t r10 { 0ULL };
    /// @brief Saved R11 register.
    uint64_t r11 { 0ULL };
    /// @brief Saved R12 register.
    uint64_t r12 { 0ULL };
    /// @brief Saved R13 register.
    uint64_t r13 { 0ULL };
    /// @brief Saved R14 register.
    uint64_t r14 { 0ULL };
    /// @brief Saved R15 register.
    uint64_t r15 { 0ULL };
    /// @brief Saved RIP instruction pointer.
    uint64_t rip { 0ULL };
    /// @brief Saved RFLAGS processor flags.
    uint64_t rflags { 0ULL };
    /// @brief Saved RSP user stack pointer.
    uint64_t rsp { 0ULL };
};

/// @brief Output addresses written when constructing a Ring-3 signal frame.
/// @satisfies VICTORIOS-SMP-001-10
struct SignalFrameOut {
    /// @brief Ring-3 address of the signal frame base.
    uint64_t frameAddr { 0ULL };
    /// @brief Ring-3 address of the `siginfo_t` structure.
    uint64_t infoAddr { 0ULL };
    /// @brief Ring-3 address of the `ucontext_t` structure.
    uint64_t uctxAddr { 0ULL };
};

/// @brief Configuration bundle for launching a Milestone 6 (`M6`) server and program pass.
/// @satisfies VICTORIOS-SMP-001-10
struct M6ProgramConfig {
    /// @brief Driver server boot module.
    const victorios::boot::BootModule* drvMod { nullptr };
    /// @brief Block server boot module.
    const victorios::boot::BootModule* blkMod { nullptr };
    /// @brief Virtual File System (`VFS`) server boot module.
    const victorios::boot::BootModule* vfsMod { nullptr };
    /// @brief Network server boot module.
    const victorios::boot::BootModule* netMod { nullptr };
    /// @brief POSIX server boot module.
    const victorios::boot::BootModule* posixMod { nullptr };
    /// @brief Init supervisor boot module.
    const victorios::boot::BootModule* initMod { nullptr };
    /// @brief ObjectTable frame identifier for the ramdisk module.
    uint64_t ramdiskFrameId { 0ULL };
    /// @brief ELF64 image span of the initial program to execute.
    victorios::types::Span<const uint8_t> elfSpan {};
    /// @brief Initial `argv` string views.
    victorios::types::Span<const victorios::types::StringView> argv {};
    /// @brief Initial `envp` string views.
    victorios::types::Span<const victorios::types::StringView> envp {};
};

// ---------------------------------------------------------------------------
// KernelIrq.cpp: clocks, console, entropy, halt, and interrupt dispatch
// ---------------------------------------------------------------------------

/// @brief Read current `CLOCK_REALTIME` seconds and nanoseconds from ticks and wall-clock offset.
/// @param outSec Output seconds since `1970-01-01T00:00:00Z`.
/// @param outNsec Output nanoseconds within the second (`0..999999999`).
void readKernelRealtime(int64_t& outSec, int64_t& outNsec) noexcept;

/// @brief Publish current monotonic and wall-clock time to the shared read-only `vDSO` page.
/// @param ticks Monotonic kernel timer tick snapshot.
void publishVdsoClockUnlocked(uint64_t ticks) noexcept;

/// @brief Lock `wallClockLock` and publish `vDSO` clock state safely.
/// @param ticks Monotonic kernel timer tick snapshot.
void publishVdsoClock(uint64_t ticks) noexcept;

/// @brief Update the kernel `CLOCK_REALTIME` offset relative to current monotonic ticks.
/// @param targetSec Non-negative Coordinated Universal Time (`UTC`) seconds.
/// @param targetNsec Nanoseconds within the second (`0..999999999`).
void setKernelRealtime(int64_t targetSec, int64_t targetNsec) noexcept;

/// @brief Poll canonical line input into `consoleLineBuf` and report end-of-file when `Ctrl-D` arrives.
/// @param outEof Output true when `Ctrl-D` ends input on an empty line.
void pollCanonicalConsoleInput(bool& outEof) noexcept;

/// @brief Print an unsigned 32-bit integer in decimal to `COM1`.
/// @param value Decimal value to print.
void writeDecimalU32(uint32_t value) noexcept;

/// @brief Halt the CPU forever with interrupts disabled.
[[noreturn]] void haltForever() noexcept;

/// @brief Write the QEMU isa-debug-exit status code and halt the machine.
/// @param exitCode Byte code to write to kQemuDebugExitPort.
[[noreturn]] void shutdownWithExitCode(uint8_t exitCode) noexcept;

/// @brief Read one 64-bit random word using `CPUID`-verified `RDSEED` or `RDRAND`.
/// @param out Output random 64-bit value.
/// @return True when hardware supplied a valid random word.
bool readHardwareRandom64(uint64_t& out) noexcept;

/// @brief Read the current `RDTSC` timestamp counter value.
/// @return 64-bit timestamp counter reading.
uint64_t readTsc64() noexcept;

/// @brief Fold interrupt arrival timestamp jitter into `irqJitterAccum` without locks.
void mixInterruptJitter() noexcept;

/// @brief Seed the global kernel `ChaCha20` `CSPRNG` from `BootInfo`, hardware randomness, and jitter.
/// @param bootInfo Optional validated bootloader handoff structure.
void seedKernelEntropy(const victorios::boot::BootInfo* bootInfo) noexcept;

/// @brief Fill `dst[0..len)` from the kernel `ChaCha20` `CSPRNG` under `entropyLock`.
/// @param dst Destination kernel buffer.
/// @param len Byte length (`<= kMaxGetEntropyBytes`).
/// @return True when random bytes were generated cleanly.
bool kernelRandomBytes(uint8_t* dst, size_t len) noexcept;

/// @brief Return one 64-bit random integer from the kernel `ChaCha20` `CSPRNG`.
/// @return Fresh 64-bit random value.
uint64_t kernelRandomU64() noexcept;

/// @brief Compute a page-aligned randomized anonymous `mmap` or position-independent base address.
/// @return Randomized virtual base inside `[kUserMmapBase, kUserMmapBase + 64 GB)`.
uint64_t randomizeMmapBase() noexcept;

/// @brief Compute a page-aligned randomized Ring-3 stack top inside the demand-growth window.
/// @return Randomized exclusive upper stack address.
uint64_t randomizeUserStackTop() noexcept;

// ---------------------------------------------------------------------------
// KernelSmp.cpp: MSR, CR3/PCID, CPU security, FPU, TLB shootdowns, AP bring-up
// ---------------------------------------------------------------------------

/// @brief Read a 64-bit Model-Specific Register (MSR).
/// @param msr 32-bit MSR address.
/// @return 64-bit MSR value.
uint64_t readMsr(uint32_t msr) noexcept;

/// @brief Write a 64-bit value to a Model-Specific Register (MSR).
/// @param msr 32-bit MSR address.
/// @param value 64-bit value to write.
void writeMsr(uint32_t msr, uint64_t value) noexcept;

/// @brief Clear cached `PCID` mappings matching `pml4` (or all when `pml4` is zero or kernel).
/// @param pml4 Physical root PML4 address invalidated, or zero for all entries.
void invalidatePcidCache(uint64_t pml4) noexcept;

/// @brief Load `CR3` (with `PCID` `NOFLUSH` when valid) and publish the active root.
/// @param targetPml4 Physical base address of the target PML4 table.
/// @param pcid Optional 12-bit hardware `PCID` (`0` when unassigned).
/// @param forceFlush True to force a `TLB` flush even when `PCID` already matches `targetPml4`.
void loadCr3AndTrack(uint64_t targetPml4, uint16_t pcid = 0U, bool forceFlush = true) noexcept;

/// @brief Write `IA32_FS_BASE` only when it differs from the per-CPU cached value.
/// @param fsBase Canonical lower-half `FS` base value to load.
void writeFsBaseIfNeeded(uint64_t fsBase) noexcept;

/// @brief Load CR3 when the target PML4 differs from the currently active page table root.
/// @param targetPml4 Physical base address of the target PML4 table.
/// @param pcid Optional 12-bit hardware `PCID` (`0` when unassigned).
void switchAddressSpaceIfNeeded(uint64_t targetPml4, uint16_t pcid = 0U) noexcept;

/// @brief Enable `CR0.WP`, `EFER.NXE`, `CR4.SMEP`, `CR4.SMAP`, and `CR4.UMIP` when supported.
void enableCpuSecurityFeatures() noexcept;

/// @brief Enable `x87` and `SSE2` in `CR0`/`CR4`, restricting `XCR0` to `0x3`.
void enableSse2() noexcept;

/// @brief Set `CR0.TS` so any unexpected `FPU`/`SSE` instruction traps `#NM`.
void setCr0Ts() noexcept;

/// @brief Clear `CR0.TS` enabling `FPU`/`SSE` register access.
void clearCr0Ts() noexcept;

/// @brief Clear any per-CPU lazy `FPU` ownership pointer referencing `thread`.
/// @param thread Thread control block exiting or being reclaimed.
void discardFpuOwnerIfMatching(victorios::sched::ThreadControlBlock* thread) noexcept;

/// @brief Activate or lazily defer hardware `FPU`/`SSE` ownership for `next`.
/// @param cpuId Current logical CPU index.
/// @param next Incoming thread scheduled on `cpuId`.
void activateFpuForThread(uint32_t cpuId, victorios::sched::ThreadControlBlock* next) noexcept;

/// @brief Invalidate a page range (or full `CR3`) locally and across matching peer CPUs.
/// @param targetCr3 Physical `CR3` owning modified mappings, or zero for all CPUs.
/// @param virtualStart Canonical virtual start address, or zero for a full `TLB` flush.
/// @param pageCount Positive count of contiguous 4 kB pages to invalidate.
void broadcastTlbShootdownRange(uint64_t targetCr3, uint64_t virtualStart, uint64_t pageCount) noexcept;

/// @brief Invalidate one page (or full `CR3` when zero) locally and across all online `AP` cores.
/// @param virtualAddress Canonical virtual page address, or zero for a full `TLB` flush.
void broadcastTlbShootdown(uint64_t virtualAddress) noexcept;

/// @brief Wait approximately `iterations` pause cycles for `AP` startup delays.
/// @param iterations Bounded pause loop count.
void spinDelay(uint64_t iterations) noexcept;

/// @brief Send a reschedule `IPI` to all online Application Processors (`AP`).
void kickAllAps() noexcept;

/// @brief Send a reschedule `IPI` to an idle CPU best suited to run `target`.
/// @param target Optional newly runnable thread (`nullptr` wakes any idle peer CPU).
void kickIdleCpuForThread(const victorios::sched::ThreadControlBlock* target) noexcept;

/// @brief Send a reschedule `IPI` to any idle peer CPU when `AP` scheduling is active.
void kickIdleApIfNeeded() noexcept;

/// @brief Discover and boot enabled Application Processors (`AP`) from `ACPI` `MADT`.
/// @param mapper Kernel page table mapper.
/// @param pageBackend Active physical page backend.
/// @param madtInfo Parsed `ACPI` `MADT` table.
/// @param runSelfTests True to execute boot-time `SMP` shootdown and lock contention tests.
void bringUpSmpProcessors(victorios::mm::PageTableMapper<KernelPageBackend>& mapper, KernelPageBackend& pageBackend,
    const victorios::hal::MadtInfo& madtInfo, bool runSelfTests) noexcept;

// ---------------------------------------------------------------------------
// KernelMm.cpp: user-copy, address-space lifecycle, VM syscalls, page faults
// ---------------------------------------------------------------------------

/// @brief Map the permanent read-only `vDSO` clock page into `userPml4Phys`.
/// @param userSpace Active `UserAddressSpace` helper.
/// @param userPml4Phys Physical root `PML4` address of the target user process.
/// @return True when mapped read-only with user and no-execute flags.
bool mapVdsoIntoUserSpace(
    victorios::mm::UserAddressSpace<KernelPageBackend>& userSpace, uint64_t userPml4Phys) noexcept;

/// @brief Copy `len` bytes from Ring-3 address `uSrc` into kernel buffer `kDst`.
/// @param kDst Non-null kernel destination pointer.
/// @param uSrc Canonical Ring-3 source virtual address.
/// @param len Byte length to copy.
/// @return True when all bytes copied cleanly without faulting.
bool copyFromUser(void* kDst, uint64_t uSrc, size_t len) noexcept;

/// @brief Copy `len` bytes from kernel buffer `kSrc` into Ring-3 address `uDst`.
/// @param uDst Canonical Ring-3 destination virtual address.
/// @param kSrc Non-null kernel source pointer.
/// @param len Byte length to copy.
/// @return True when all bytes copied cleanly without faulting.
bool copyToUser(uint64_t uDst, const void* kSrc, size_t len) noexcept;

/// @brief Copy one trivially copyable value from Ring 3 into kernel memory.
/// @tparam T Object type copied from user memory.
/// @param out Destination object in kernel memory.
/// @param uSrc Canonical Ring-3 source virtual address.
/// @return True when the entire object copied cleanly.
/// @satisfies VICTORIOS-SMP-001-10
template <typename T> inline bool copyFromUserObj(T& out, uint64_t uSrc) noexcept
{
    return copyFromUser(&out, uSrc, sizeof(T));
}

/// @brief Copy one trivially copyable value from kernel memory into Ring 3.
/// @tparam T Object type copied to user memory.
/// @param uDst Canonical Ring-3 destination virtual address.
/// @param val Source object in kernel memory.
/// @return True when the entire object copied cleanly.
/// @satisfies VICTORIOS-SMP-001-10
template <typename T> inline bool copyToUserObj(uint64_t uDst, const T& val) noexcept
{
    return copyToUser(uDst, &val, sizeof(T));
}

/// @brief Copy a bounded null-terminated string from Ring 3 into kernel buffer `kDst`.
/// @param uSrc Canonical Ring-3 starting address of the C string.
/// @param kDst Destination kernel buffer receiving the null-terminated string.
/// @param kCap Capacity of `kDst` in bytes (must be positive).
/// @param outLen Output length excluding the trailing null terminator.
/// @return True when copied without faulting.
bool copyUserCString(uint64_t uSrc, char* kDst, size_t kCap, size_t& outLen) noexcept;

/// @brief Safely load one aligned 32-bit word from Ring 3 with `#PF` fixup.
/// @param uAddr Canonical Ring-3 address.
/// @param outVal Destination 32-bit value in kernel memory.
/// @return True when loaded cleanly without faulting.
bool loadUserU32(uint64_t uAddr, uint32_t& outVal) noexcept;

/// @brief Queue a user `PML4` for deferred reclamation (caller holds `signalLock`).
/// @param pml4 Physical root `PML4` address to enqueue.
void enqueueDestroyPml4Unlocked(uint64_t pml4) noexcept;

/// @brief Queue a user `PML4` for deferred reclamation under `signalLock`.
/// @param pml4 Physical root `PML4` address to enqueue.
void enqueueDestroyPml4(uint64_t pml4) noexcept;

/// @brief Reclaim deferred user address spaces no longer referenced by any active thread.
void reclaimPendingAddressSpaces() noexcept;

/// @brief Verify that `[addr, addr + size)` is user-mapped (and optionally writable) in `pml4Phys`.
/// @param pml4Phys Physical root `PML4` address.
/// @param addr Starting Ring-3 virtual address.
/// @param size Byte length of the range.
/// @param requireWrite True to require writable mappings.
/// @return True when every page in the range satisfies the mapping permissions.
bool checkUserMapped(uint64_t pml4Phys, uint64_t addr, size_t size, bool requireWrite) noexcept;

/// @brief Break any `CoW` read-only pages in `[addr, addr + size)` before kernel writes.
/// @param pml4Phys Physical root `PML4` address.
/// @param addr Starting Ring-3 virtual address.
/// @param size Byte length of the range.
/// @return True when every page is mapped writable after resolution.
bool ensureUserPagesWritable(uint64_t pml4Phys, uint64_t addr, size_t size) noexcept;

/// @brief Dispatch virtual memory, frame mapping, and resource-limit syscalls.
/// @param cur Active thread issuing the syscall.
/// @param frame Saved syscall register frame.
/// @param outRet Output signed return value.
/// @return True when the syscall number was handled by the memory subsystem.
bool dispatchMmSyscall(
    victorios::sched::ThreadControlBlock* cur, const victorios::abi::SyscallFrame* frame, int64_t& outRet) noexcept;

/// @brief Resolve a `#PF` exception including `userCopy` fixups, `CoW`, and stack demand paging.
/// @param frame Saved interrupt frame for the `#PF`.
/// @return True when handled cleanly, or false when fatal.
bool handlePageFaultInterrupt(victorios::arch::x86_64::InterruptFrame* frame) noexcept;

/// @brief Locate a usable physical memory region for early PMM metadata arrays.
/// @param bootInfo Validated boot handoff descriptor.
/// @param requiredBytes Minimum byte size required.
/// @param excludeBase Physical base of an already-claimed metadata region, or zero.
/// @param excludeLen Byte length of the excluded region.
/// @return 4 kB-aligned physical address, or zero when unavailable.
uint64_t findUsableMetadataRegion(const victorios::boot::BootInfo* bootInfo, uint64_t requiredBytes,
    uint64_t excludeBase, uint64_t excludeLen) noexcept;

/// @brief Unmap all 4 kB guard pages beneath static kernel and `IST` stacks.
/// @param mapper Kernel page table mapper.
void unmapKernelStackGuards(victorios::mm::PageTableMapper<KernelPageBackend>& mapper) noexcept;

// ---------------------------------------------------------------------------
// KernelSched.cpp: context switch, thread entries, signals, and reaping
// ---------------------------------------------------------------------------

/// @brief Release the outgoing thread's `onCpu` flag once safely off its kernel stack.
void finishContextSwitch() noexcept;

/// @brief Switch TSS rsp0, per-CPU stack, CR3, GS/FS base, lazy `FPU`, and CPU context with `IF=0`.
/// @param prev Outgoing thread receiving the saved stack pointer.
/// @param next Incoming thread selected by the scheduler.
void switchToThreadPreDisabled(
    victorios::sched::ThreadControlBlock* prev, victorios::sched::ThreadControlBlock* next) noexcept;

/// @brief Switch TSS rsp0, per-CPU stack, CR3, GS/FS base, lazy `FPU`, and CPU context.
/// @param prev Outgoing thread receiving the saved stack pointer.
/// @param next Incoming thread selected by the scheduler.
void switchToThread(victorios::sched::ThreadControlBlock* prev, victorios::sched::ThreadControlBlock* next) noexcept;

/// @brief Yield to the next runnable thread after blocking inside a system call.
/// @param cur Blocked thread yielding execution inside syscallDispatch.
/// @param voluntaryYield True when triggered by a voluntary `sched_yield`.
void switchAfterIpcBlock(victorios::sched::ThreadControlBlock* cur, bool voluntaryYield = false) noexcept;

/// @brief Ring-0 bootstrap wrapper preparing MSRs and `sysretq` state for a forked child thread.
/// @param threadPtr Numeric pointer to the forked ThreadControlBlock.
/// @return Never returns; enters Ring 3 through forkReturnSysret().
int64_t forkChildEntry(uint64_t threadPtr) noexcept;

/// @brief Preemptive worker thread routine counting kRequiredWorkerIterations yields.
/// @param workerId Worker identifier (0 for thread A, 1 for thread B).
/// @return Zero exit status on completion.
int64_t workerThreadEntry(uint64_t workerId) noexcept;

/// @brief Ring-0 bootstrap wrapper that prepares GS MSRs and enters Ring 3 via iretq.
/// @param threadPtr Numeric pointer to the ThreadControlBlock entering Ring 3.
/// @return Never returns normally; Ring-3 threads exit via kSysExit.
int64_t userThreadEntry(uint64_t threadPtr) noexcept;

/// @brief Release any dynamic `forkSlotUsed` entry matching `tid` (caller holds `signalLock`).
/// @param tid Exited child thread identifier.
void releaseForkSlotByTidUnlocked(uint64_t tid) noexcept;

/// @brief Release any dynamic `forkSlotUsed` entry matching `tid` under `signalLock`.
/// @param tid Exited child thread identifier.
void releaseForkSlotByTid(uint64_t tid) noexcept;

/// @brief Allocate and initialise a fresh per-process signal table (caller holds `signalLock`).
/// @return Signal table index, or `UINT32_MAX` when exhausted.
uint32_t allocateSignalTableUnlocked() noexcept;

/// @brief Allocate and initialise a fresh per-process signal table under `signalLock`.
/// @return Signal table index, or `UINT32_MAX` when exhausted.
uint32_t allocateSignalTable() noexcept;

/// @brief Wake a parent thread blocked in `WaitTid` for `childTid` (caller holds `schedLock`).
/// @param parentTid Parent thread identifier.
/// @param childTid Exiting child thread identifier.
/// @return Pointer to woken parent thread, or nullptr.
victorios::sched::ThreadControlBlock* wakeWaitingParentUnlocked(uint64_t parentTid, uint64_t childTid) noexcept;

/// @brief Sum user and total CPU ticks across all threads sharing `signalTableIdx`.
/// @param signalTableIdx Target process signal table index.
/// @param userOut Output accumulated user ticks.
/// @param totalOut Output accumulated total ticks.
void sumCpuTicksForSignalTable(uint32_t signalTableIdx, uint64_t& userOut, uint64_t& totalOut) noexcept;

/// @brief Check whether `cur` has an unmasked pending signal that interrupts blocking syscalls.
/// @param cur Active thread control block.
/// @return True when an interrupting signal is pending.
bool hasInterruptingPending(const victorios::sched::ThreadControlBlock* cur) noexcept;

/// @brief Deliver `SIGCHLD` to the parent process of `cur` when applicable.
/// @param cur Exiting or stopped child thread.
/// @param cldCode POSIX `si_code` value such as `CLD_EXITED` or `CLD_KILLED`.
void notifyParentSigchld(const victorios::sched::ThreadControlBlock* cur, int32_t cldCode) noexcept;

/// @brief Wake blocked threads belonging to `signalTableIdx` when signal `sig` becomes pending.
/// @param signalTableIdx Target process signal table index.
/// @param sig Signal number.
void wakeThreadsForSignal(uint32_t signalTableIdx, int32_t sig) noexcept;

/// @brief Stop all threads sharing `cur`'s thread group with `exitCode`.
/// @param cur Initiating thread.
/// @param exitCode Process exit status.
void terminateThreadGroup(victorios::sched::ThreadControlBlock* cur, int64_t exitCode) noexcept;

/// @brief Construct a Ring-3 signal handler frame on the target stack.
/// @param cur Target thread receiving the signal.
/// @param sigInfo Pending signal information.
/// @param act Signal action configuration.
/// @param regs Saved register snapshot to preserve across the signal handler.
/// @param out Output Ring-3 addresses for frame, siginfo, and ucontext.
/// @return True when the signal frame was written cleanly.
bool setupUserSignalFrame(victorios::sched::ThreadControlBlock* cur, const victorios::sys::PendingSigInfo& sigInfo,
    const victorios::sys::KernelSigAction& act, const SignalSavedRegs& regs, SignalFrameOut& out) noexcept;

/// @brief Deliver any pending unmasked signal when returning from a syscall.
/// @param cur Active user thread.
/// @param frame Saved syscall register frame.
/// @param ioRax In/out syscall return value in `RAX`.
void deliverPendingSignalFromSyscall(
    victorios::sched::ThreadControlBlock* cur, victorios::abi::SyscallFrame* frame, int64_t& ioRax) noexcept;

/// @brief Deliver any pending unmasked signal when returning from an interrupt.
/// @param cur Active user thread.
/// @param frame Saved interrupt frame.
void deliverPendingSignalFromInterrupt(
    victorios::sched::ThreadControlBlock* cur, victorios::arch::x86_64::InterruptFrame* frame) noexcept;

/// @brief Dispatch POSIX signal and interval-timer syscalls.
/// @param cur Active thread issuing the syscall.
/// @param frame Saved syscall register frame.
/// @param outRet Output signed return value.
/// @return True when the syscall number was handled by the signal subsystem.
bool dispatchSignalSyscall(
    victorios::sched::ThreadControlBlock* cur, const victorios::abi::SyscallFrame* frame, int64_t& outRet) noexcept;

// ---------------------------------------------------------------------------
// KernelIpc.cpp: endpoint resolution, IPC syscalls, capabilities, and futex
// ---------------------------------------------------------------------------

/// @brief Translate an Endpoint result code to a signed system call errno return value.
/// @param res Status returned by Endpoint::send, receive, call, or reply.
/// @return Signed errno value matching Syscall.hpp conventions.
/// @satisfies VICTORIOS-SMP-001-10
constexpr int64_t mapIpcError(victorios::ipc::IpcResult res) noexcept
{
    switch (res) {
    case victorios::ipc::IpcResult::Delivered:
    case victorios::ipc::IpcResult::Blocked:
        return 0LL;
    case victorios::ipc::IpcResult::PermissionDenied:
        return victorios::abi::kErrPermission;
    case victorios::ipc::IpcResult::QueueFull:
        return victorios::abi::kErrBusy;
    default:
        return victorios::abi::kErrInvalidArg;
    }
}

/// @brief Look up an Endpoint capability inside the current thread CNode.
/// @param cur Current ThreadControlBlock issuing the IPC system call.
/// @param capSlot Capability slot index inside cur->rootCNode.
/// @param requiredRights Permission bitmask required by the requested operation.
/// @param outErr Signed errno returned to Ring 3 when lookup or rights check fails.
/// @return Valid Capability pointer on success, or nullptr on error.
const victorios::ipc::Capability* resolveEndpointCap(const victorios::sched::ThreadControlBlock* cur, uint64_t capSlot,
    uint32_t requiredRights, int64_t& outErr) noexcept;

/// @brief Look up, validate, and copy a capability via seqlock with `cnodeLock` fallback.
/// @param rootCNode Target capability table pointer.
/// @param capSlot Raw 64-bit capability slot index.
/// @param expectedKind Expected capability object kind.
/// @param requiredRights Bitmask of required capability rights.
/// @param outCap Output capability snapshot copied safely.
/// @return Zero on success, or negative kernel errno (`kErrBadCap` or `kErrPermission`).
int64_t resolveCapabilityCopy(const victorios::ipc::CNode* rootCNode, uint64_t capSlot,
    victorios::ipc::CapabilityKind expectedKind, uint32_t requiredRights, victorios::ipc::Capability& outCap) noexcept;

/// @brief Handle `SyscallNumber::IpcCallFast` with local interrupts already masked (`IF=0`).
/// @param cur Active caller thread.
/// @param frame Saved syscall register frame updated with reply registers.
/// @return Zero on success, or negative kernel errno.
int64_t handleIpcCallFastPreDisabled(
    victorios::sched::ThreadControlBlock* cur, victorios::abi::SyscallFrame* frame) noexcept;

/// @brief Handle `SyscallNumber::IpcReplyRecvFast` with local interrupts already masked (`IF=0`).
/// @param cur Active server thread.
/// @param frame Saved syscall register frame updated with received request registers.
/// @return Zero on success, or negative kernel errno.
int64_t handleIpcReplyRecvFastPreDisabled(
    victorios::sched::ThreadControlBlock* cur, victorios::abi::SyscallFrame* frame) noexcept;

/// @brief Dispatch IPC, capability, and futex system calls.
/// @param cur Active thread issuing the syscall.
/// @param frame Saved syscall register frame.
/// @param outRet Output signed return value.
/// @return True when the syscall number was handled by the IPC subsystem.
bool dispatchIpcSyscall(
    victorios::sched::ThreadControlBlock* cur, victorios::abi::SyscallFrame* frame, int64_t& outRet) noexcept;

// ---------------------------------------------------------------------------
// KernelExec.cpp: ELF loading, exec, fork, clone, spawn, and M6 launch
// ---------------------------------------------------------------------------

/// @brief Choose a randomised position-independent executable (`PIE`) load bias for `ET_DYN` images, or zero for
/// `ET_EXEC`.
/// @param elfSpan Raw ELF64 image bytes.
/// @param outBias Output page-aligned load bias.
/// @return True when the ELF64 header type was parsed cleanly.
bool computeInitialImageLoadBias(victorios::types::Span<const uint8_t> elfSpan, uint64_t& outBias) noexcept;

/// @brief Prepare a ThreadControlBlock for an ELF64 module loaded into a fresh Ring-3 space.
/// @param thread Target ThreadControlBlock to initialise.
/// @param userSpace Address space helper wrapping KernelPageBackend.
/// @param spec Module, capability, and stack configuration.
/// @return True when ELF64 loading, stack mapping, and TCB preparation succeeded.
bool initUserModuleThread(victorios::sched::ThreadControlBlock& thread,
    victorios::mm::UserAddressSpace<KernelPageBackend>& userSpace, const UserModuleInitSpec& spec) noexcept;

/// @brief Resolve a ramdisk path to its embedded ELF64 byte span inside `ramdiskTarSpan`.
/// @param rawPath Requested executable path.
/// @param outSpan Output byte span when found.
/// @return True when a matching tar entry was found.
bool resolveTarElfSpan(victorios::types::StringView rawPath, victorios::types::Span<const uint8_t>& outSpan) noexcept;

/// @brief Check whether `cur` is the privileged `drv.elf` server thread.
/// @param cur Thread control block to inspect.
/// @return True when `cur` is the driver server.
bool isDrvServerThread(const victorios::sched::ThreadControlBlock* cur) noexcept;

/// @brief Check whether `cur` is the privileged `posix.elf` server thread.
/// @param cur Thread control block to inspect.
/// @return True when `cur` is the POSIX server.
bool isPosixServerThread(const victorios::sched::ThreadControlBlock* cur) noexcept;

/// @brief Execute `SyscallNumber::ExecImage` replacing the current process image.
/// @param cur Active thread invoking `ExecImage`.
/// @param frame Saved syscall register frame.
/// @return Zero on success, or negative kernel errno.
int64_t handleExecImage(victorios::sched::ThreadControlBlock* cur, victorios::abi::SyscallFrame* frame) noexcept;

/// @brief Execute `SyscallNumber::ForkProcess` cloning the current user process via `CoW`.
/// @param cur Active thread invoking `ForkProcess`.
/// @param frame Saved syscall register frame.
/// @return Child thread identifier in parent, or negative kernel errno.
int64_t handleForkProcess(
    victorios::sched::ThreadControlBlock* cur, const victorios::abi::SyscallFrame* frame) noexcept;

/// @brief Execute `SyscallNumber::ProcSpawn` creating a new Ring-3 child thread.
/// @param cur Active thread invoking `ProcSpawn`.
/// @param frame Saved syscall register frame.
/// @return New thread identifier on success, or negative kernel errno.
int64_t handleProcSpawn(victorios::sched::ThreadControlBlock* cur, const victorios::abi::SyscallFrame* frame) noexcept;

/// @brief Launch the Milestone 6 (`M6`) server ensemble and execute the configured program.
/// @param pageBackend Active physical page backend.
/// @param userSpace Active `UserAddressSpace` helper.
/// @param cfg Boot module, ramdisk, and initial command-line configuration.
/// @return True when the launched program completed cleanly.
bool runM6Program(KernelPageBackend& pageBackend, victorios::mm::UserAddressSpace<KernelPageBackend>& userSpace,
    const M6ProgramConfig& cfg) noexcept;

/// @brief Snapshot of target thread attributes captured under `schedLock` for `KillTid`.
/// @satisfies VICTORIOS-SMP-001-10
struct KillTargetSnapshot {
    /// @brief Pointer to target thread control block.
    victorios::sched::ThreadControlBlock* thread { nullptr };
    /// @brief Target thread identifier.
    uint64_t tid { 0ULL };
    /// @brief Target parent thread identifier.
    uint64_t parentTid { 0ULL };
    /// @brief Target signal table index.
    uint32_t sigIdx { static_cast<uint32_t>(kMaxSignalTables) };
    /// @brief True when the target thread has already exited.
    bool exited { false };
    /// @brief True when the target thread is a dynamic `ProcSpawn` worker.
    bool isSpawned { false };
    /// @brief True when the target thread is a protected Ring-3 system server.
    bool isSystemServer { false };
    /// @brief Recorded exit status when exited.
    int64_t exitCode { 0LL };
};
/// @brief Log fatal boot diagnostic and shut down QEMU with failure code.
/// @param msg Null-terminated diagnostic line.
[[noreturn]] void failBoot(const char* msg) noexcept;
/// @brief Run Milestone 3 preemptive scheduler self-test.
void runM3PreemptSelfTest() noexcept;
/// @brief Run Milestone 3 Ring-3 transition self-test.
/// @param userSpace User address-space builder.
void runM3Ring3SelfTest(victorios::mm::UserAddressSpace<KernelPageBackend>& userSpace) noexcept;
/// @brief Run Milestone 4 initial server capability self-test.
/// @param userSpace User address-space builder.
/// @param initMod Init server boot module.
/// @param clientMod Client test boot module.
void runM4SelfTest(victorios::mm::UserAddressSpace<KernelPageBackend>& userSpace,
    const victorios::boot::BootModule* initMod, const victorios::boot::BootModule* clientMod) noexcept;
/// @brief Probe PCI network/storage devices and initialise `IOMMU` domains.
/// @param bootInfo Firmware boot info table.
/// @param mapper Active kernel page-table mapper.
/// @param pageBackend Frame backend allocator.
void probeHardwareAndIommu(const victorios::boot::BootInfo* bootInfo,
    victorios::mm::PageTableMapper<KernelPageBackend>& mapper, KernelPageBackend& pageBackend) noexcept;
/// @brief Execute post-`SMP` bring-up stages and launch Ring-3 servers.
/// @param bootInfo Firmware boot info table.
/// @param mapper Active kernel page-table mapper.
/// @param pageBackend Frame backend allocator.
/// @param tarSpan Boot ramdisk archive span.
/// @param skipBootSelfTests True to skip Milestone boot self-tests.
void runPostSmpBootStages(const victorios::boot::BootInfo* bootInfo,
    victorios::mm::PageTableMapper<KernelPageBackend>& mapper, KernelPageBackend& pageBackend,
    victorios::types::Span<const uint8_t> tarSpan, bool skipBootSelfTests) noexcept;
/// @brief Dispatch capability revocation and futex syscalls.
/// @param cur Active calling thread.
/// @param frame Active syscall register frame.
/// @param outRet Output syscall return value.
/// @return True when handled.
bool dispatchCapAndFutexSyscall(
    victorios::sched::ThreadControlBlock* cur, const victorios::abi::SyscallFrame* frame, int64_t& outRet) noexcept;
/// @brief Reserve an aligned virtual mapping range under `signalLock`.
/// @param cur Active calling thread.
/// @param alignedBytes Page-aligned byte length.
/// @param virtBase Output virtual base address.
/// @return Zero on success, or negative errno.
int64_t reserveUserMappingRange(
    victorios::sched::ThreadControlBlock* cur, uint64_t alignedBytes, uint64_t& virtBase) noexcept;
/// @brief Associate a user virtual address range with file-backed metadata.
/// @param cur Active calling thread.
/// @param frame Active syscall register frame.
/// @return Zero on success, or negative errno.
int64_t handleVmSetFileVma(
    victorios::sched::ThreadControlBlock* cur, const victorios::abi::SyscallFrame* frame) noexcept;
/// @brief Toggle `mlockall(MCL_FUTURE)` on the calling thread group.
/// @param cur Active calling thread.
/// @param frame Active syscall register frame.
/// @return Zero on success, or negative errno.
int64_t handleSetMlockFuture(
    const victorios::sched::ThreadControlBlock* cur, const victorios::abi::SyscallFrame* frame) noexcept;
/// @brief Return physical memory usage statistics.
/// @param cur Active calling thread.
/// @param frame Active syscall register frame.
/// @return Zero on success, or negative errno.
int64_t handleMemInfo(
    const victorios::sched::ThreadControlBlock* cur, const victorios::abi::SyscallFrame* frame) noexcept;
/// @brief Map a shared frame capability into the caller address space.
/// @param cur Active calling thread.
/// @param frame Active syscall register frame.
/// @return Zero on success, or negative errno.
int64_t handleMapFrame(
    const victorios::sched::ThreadControlBlock* cur, const victorios::abi::SyscallFrame* frame) noexcept;
/// @brief Unmap a previously mapped frame capability.
/// @param cur Active calling thread.
/// @param frame Active syscall register frame.
/// @return Zero on success, or negative errno.
int64_t handleUnmapFrame(
    const victorios::sched::ThreadControlBlock* cur, const victorios::abi::SyscallFrame* frame) noexcept;
/// @brief Map a shared memory region capability into user space.
/// @param cur Active calling thread.
/// @param frame Active syscall register frame.
/// @return Virtual base address, or negative errno.
int64_t handleVmMapShared(
    victorios::sched::ThreadControlBlock* cur, const victorios::abi::SyscallFrame* frame) noexcept;
/// @brief Initialise the dynamic `256 MB` shared-region frame pool with a `4 MB` static fallback.
/// @param pmm Initialised `PhysicalAllocator`.
/// @param pageBackend Active physical page backend translating physical addresses into `HHDM`.
void initSharedRegionPool(victorios::mm::PhysicalAllocator& pmm, KernelPageBackend& pageBackend) noexcept;
/// @brief Create a shared memory region capability from user pages.
/// @param cur Active calling thread.
/// @param frame Active syscall register frame.
/// @return Zero on success, or negative errno.
int64_t handleVmCreateSharedCap(
    victorios::sched::ThreadControlBlock* cur, const victorios::abi::SyscallFrame* frame) noexcept;
/// @brief Snapshot target thread identity and credentials for signal delivery.
/// @param cur Active calling thread.
/// @param frame Active syscall register frame.
/// @param procDirected True for process-directed signals.
/// @param outSnap Output snapshot record.
/// @return True when target exists.
bool snapshotKillTarget(victorios::sched::ThreadControlBlock* cur, const victorios::abi::SyscallFrame* frame,
    bool procDirected, KillTargetSnapshot& outSnap) noexcept;
/// @brief Enqueue one signal directly onto a target thread or process group.
/// @param target Target thread control block.
/// @param expectedTid Expected thread identifier.
/// @param sigIdx Target signal table slot index.
/// @param sig Signal number.
/// @param senderPid Sender process identifier.
void enqueueTgkillSignal(victorios::sched::ThreadControlBlock* target, uint64_t expectedTid, uint32_t sigIdx,
    int32_t sig, int32_t senderPid) noexcept;
/// @brief Temporarily replace signal mask and sleep until a signal arrives.
/// @param cur Active calling thread.
/// @param frame Active syscall register frame.
/// @return Negative `EINTR`, or error code.
int64_t handleSigSuspend(victorios::sched::ThreadControlBlock* cur, const victorios::abi::SyscallFrame* frame) noexcept;
/// @brief Dispatch auxiliary signal syscalls (`sigpending`, `sigtimedwait`, `sigqueue`, timers).
/// @param cur Active calling thread.
/// @param frame Active syscall register frame.
/// @param outRet Output syscall return value.
/// @return True when handled.
bool dispatchSignalAuxSyscall(
    victorios::sched::ThreadControlBlock* cur, const victorios::abi::SyscallFrame* frame, int64_t& outRet) noexcept;
/// @brief Stop only the calling thread.
/// @param cur Active calling thread.
/// @param code Exit status code.
[[noreturn]] void handleThreadExit(victorios::sched::ThreadControlBlock* cur, int64_t code) noexcept;
/// @brief Stop the calling thread's process group.
/// @param cur Active calling thread.
/// @param code Exit status code.
[[noreturn]] void handleProcessExit(victorios::sched::ThreadControlBlock* cur, int64_t code) noexcept;
/// @brief Dispatch console, port-I/O, clock, interrupt, entropy, and scheduling-policy syscalls.
/// @param cur Active calling thread.
/// @param frame Active syscall register frame.
/// @param outRet Output syscall return value.
/// @return True when handled.
bool dispatchDeviceAndSchedSyscall(
    victorios::sched::ThreadControlBlock* cur, const victorios::abi::SyscallFrame* frame, int64_t& outRet) noexcept;

// ---------------------------------------------------------------------------
// KernelEdac.cpp: configurable software RAM EDAC runtime
// ---------------------------------------------------------------------------

/// @brief Initialise permanent quarantine storage, parse `/etc/edac.conf`, and screen free `DRAM` frames.
/// @param bootInfo Validated boot descriptor.
/// @param tarSpan Read-only view of `ramdisk.tar`.
/// @param pmm Active physical frame allocator.
/// @param pageBackend Active physical page backend.
void initEdacSubsystem(const victorios::boot::BootInfo* bootInfo, victorios::types::Span<const uint8_t> tarSpan,
    victorios::mm::PhysicalAllocator& pmm, KernelPageBackend& pageBackend) noexcept;

/// @brief Run the bounded boot-time software `EDAC` fault-injection self-test.
/// @param pageBackend Active physical page backend.
void runEdacBootSelfTest(KernelPageBackend& pageBackend) noexcept;

/// @brief Register eligible user pages of `pml4Phys` under the resolved domain or program policy.
/// @param pml4Phys Target user `PML4` physical address.
/// @param domain Default domain classification (`Servers` or `Userspace`).
/// @param programPath Optional executable path checked for per-program overrides.
void edacRegisterUserPages(
    uint64_t pml4Phys, victorios::mm::EdacDomain domain, victorios::types::StringView programPath) noexcept;

/// @brief Attempt to verify, heal, and unseal an `EDAC`-sealed page on `#PF`.
/// @param cur Active faulting thread.
/// @param frame Saved interrupt frame for the `#PF`.
/// @param cr2 Faulting virtual address from `CR2`.
/// @return True when handled as an `EDAC` fault.
bool tryResolveEdacPageFault(
    victorios::sched::ThreadControlBlock* cur, victorios::arch::x86_64::InterruptFrame* frame, uint64_t cr2) noexcept;

/// @brief Re-encode and re-seal `strict_trap` pages on single-step `#DB` (vector 1).
/// @param frame Saved interrupt frame for `#DB`.
/// @return True when handled for an active `EDAC` step window.
bool handleEdacDebugStep(victorios::arch::x86_64::InterruptFrame* frame) noexcept;

/// @brief Execute one bounded background `EDAC` scrub pass inside the timer interrupt.
void edacScrubTick() noexcept;

/// @brief Migrate frames flagged by `EDAC` error thresholds and permanently quarantine degraded frames.
void edacDrainPendingMigrations() noexcept;

/// @brief Unregister a single unmapped virtual page from the `EDAC` tracker.
/// @param pml4Phys Owning `PML4` physical address.
/// @param pageVirt 4 kB-aligned unmapped virtual page address.
void edacUnregisterPage(uint64_t pml4Phys, uint64_t pageVirt) noexcept;

/// @brief Unregister every tracked page belonging to an exiting `PML4` address space.
/// @param pml4Phys Exiting `PML4` physical address.
void edacUnregisterAddressSpace(uint64_t pml4Phys) noexcept;

/// @brief Copy live `EdacTelemetry` counters into the Ring-3 buffer requested by `SyscallNumber::EdacInfo`.
/// @param cur Active calling thread.
/// @param frame Active syscall register frame.
/// @return Zero on success, or negative kernel errno.
int64_t handleEdacInfo(
    const victorios::sched::ThreadControlBlock* cur, const victorios::abi::SyscallFrame* frame) noexcept;

/// @brief Parse `/etc/redundancy.conf` from ramdisk and register configured `(V, K, S)` groups.
/// @param tarSpan Read-only view of `ramdisk.tar`.
void initRedundancySubsystem(victorios::types::Span<const uint8_t> tarSpan) noexcept;

/// @brief Verify Active-Standby, Lockstep, `TMR` voting, and Simplex fallback on scratch state.
void runRedundancyBootSelfTest() noexcept;

/// @brief Trigger immediate cutover for any redundancy replica owning `pml4Phys` after `EDAC` `UE`.
/// @param pml4Phys Physical `PML4` address experiencing an uncorrectable `EDAC` fault.
void redundancyNotifyEdacUe(uint64_t pml4Phys) noexcept;

/// @brief Perform non-blocking heartbeat expiry checks inside the bootstrap timer interrupt.
/// @param nowTick Current monotonic scheduler tick.
void redundancyHeartbeatTick(uint64_t nowTick) noexcept;

/// @brief Copy live `RedundancyTelemetry` counters to Ring-3 for `SyscallNumber::RedundancyInfo`.
/// @param cur Active calling thread.
/// @param frame Active syscall register frame.
/// @return Zero on success, or negative kernel errno.
int64_t handleRedundancyInfo(
    const victorios::sched::ThreadControlBlock* cur, const victorios::abi::SyscallFrame* frame) noexcept;

/// @brief Execute the gated live fault-injection suite verifying `EDAC` migration, quarantine, and cutover.
/// @param pageBackend Active physical page backend.
/// @param userSpace Active user address-space helper.
void runLiveReliabilityFaultInjection(
    KernelPageBackend& pageBackend, victorios::mm::UserAddressSpace<KernelPageBackend>& userSpace) noexcept;

} // namespace victorios::kernel
