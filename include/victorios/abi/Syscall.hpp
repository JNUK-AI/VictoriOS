#pragma once

#include <stddef.h>
#include <stdint.h>

/// @brief Fast x86_64 syscall/sysret Application Binary Interface (ABI) definitions and validators.
namespace victorios::abi {

/// @brief Exclusive upper canonical virtual address bound for Ring-3 user space.
inline constexpr uint64_t kUserCanonicalLimit = 0x0000800000000000ULL;

/// @brief `VmProtect` extension flag sealing `PT_GNU_RELRO` pages permanently read-only.
inline constexpr uint64_t kVmProtSealRelro = 0x8ULL;

/// @brief ABI signal number for bus errors (`SIGBUS`).
inline constexpr int32_t kAbiSigBus = 7;

/// @brief ABI signal number for invalid memory accesses (`SIGSEGV`).
inline constexpr int32_t kAbiSigSegv = 11;

/// @brief Maximum supplementary group identifiers tracked in IPC credentials (`NGROUPS_MAX`).
inline constexpr uint32_t kMaxSuppGroups = 16U;

/// @brief Sentinel capability slot index representing no capability transfer.
inline constexpr uint32_t kInvalidCapSlot = 0xFFFFFFFFU;

/// @brief Number of inline 64-bit payload registers carried inside one `IpcMessage`.
inline constexpr size_t kIpcRegisterCount = 4U;

/// @brief Empty tag base identifying a thread root capability table without coupling `sched` to `ipc`.
/// @satisfies VICTORIOS-CXXABI-001-01
struct CNodeTag {};

/// @brief Register-carried synchronous Inter-Process Communication (IPC) payload.
/// @satisfies VICTORIOS-CXXABI-001-01
struct IpcMessage {
    /// @brief Operation tag or protocol opcode defined by user servers.
    uint64_t label { 0ULL };
    /// @brief Kernel-stamped capability badge identifying the sending client.
    uint64_t badge { 0ULL };
    /// @brief Inline 64-bit message argument or return registers.
    uint64_t regs[kIpcRegisterCount] {};
    /// @brief Kernel-stamped thread identifier of the sending thread.
    uint64_t senderTid { 0ULL };
    /// @brief Kernel-stamped thread-group identifier of the sending process.
    uint64_t senderTgid { 0ULL };
    /// @brief Optional source capability slot in the sender CNode to delegate.
    uint32_t transferCapSlot { kInvalidCapSlot };
    /// @brief Destination capability slot in the receiver CNode when delegating a handle.
    uint32_t recvCapSlot { kInvalidCapSlot };
};

/// @brief Kernel timer tick rate in hertz, shared by the kernel and `libc` tick conversions.
inline constexpr uint64_t kTimerHz = 100ULL;

/// @brief Default `RLIMIT_AS` limit in bytes (`70.37 TB` user virtual arena).
/// @satisfies VICTORIOS-CXXABI-001-01
inline constexpr uint64_t kDefaultRlimitAs = 70368744177664ULL;

/// @brief Maximum single anonymous `VmMap` request size in bytes (`70.37 TB` user arena).
/// @satisfies VICTORIOS-CXXABI-001-01
inline constexpr uint64_t kMaxVmMapBytes = 70368744177664ULL;

/// @brief Nanoseconds per kernel timer tick (`1e9 / kTimerHz`).
inline constexpr uint64_t kNsPerTick = 1000000000ULL / kTimerHz;

/// @brief Microseconds per kernel timer tick.
inline constexpr uint64_t kUsPerTick = 1000000ULL / kTimerHz;

/// @brief Model-Specific Register (MSR) address for IA32_EFER.
inline constexpr uint32_t kMsrEfer = 0xC0000080U;

/// @brief System Call Extensions (SCE) enable bit inside IA32_EFER (bit 0).
inline constexpr uint64_t kEferSceBit = 1ULL << 0U;

/// @brief No-Execute Enable (NXE) bit inside IA32_EFER (bit 11).
inline constexpr uint64_t kEferNxeBit = 1ULL << 11U;

/// @brief MSR address for IA32_STAR holding kernel and sysret segment selectors.
inline constexpr uint32_t kMsrStar = 0xC0000081U;

/// @brief MSR address for IA32_LSTAR holding the 64-bit syscall entry address.
inline constexpr uint32_t kMsrLstar = 0xC0000082U;

/// @brief MSR address for IA32_FMASK clearing RFLAGS bits on syscall entry.
inline constexpr uint32_t kMsrFmask = 0xC0000084U;

/// @brief `RFLAGS` mask clearing `TF`, `IF`, `DF`, `IOPL`, `NT`, and `AC` on `syscall` entry.
inline constexpr uint64_t kFmaskValue = 0x0000000000047700ULL;

/// @brief Safe Ring-3 `RFLAGS` mask stripping `TF`, `NT`, `IOPL`, `RF`, `VM`, and `AC`.
inline constexpr uint64_t kUserRflagsMask = 0x0000000000200CD5ULL;

/// @brief Mandatory Ring-3 `RFLAGS` bits forcing `IF` and reserved bit 1 on return.
inline constexpr uint64_t kUserRflagsForced = 0x0000000000000202ULL;

/// @brief Model-Specific Register (MSR) address for `IA32_FS_BASE` user Thread-Local Storage (`TLS`).
inline constexpr uint32_t kMsrFsBase = 0xC0000100U;

/// @brief MSR address for IA32_GS_BASE.
inline constexpr uint32_t kMsrGsBase = 0xC0000101U;

/// @brief MSR address for IA32_KERNEL_GS_BASE swapped by Swap GS Base (SWAPGS).
inline constexpr uint32_t kMsrKernelGsBase = 0xC0000102U;

/// @brief Maximum byte length accepted by kSysWriteDebug in one call.
inline constexpr uint64_t kMaxDebugWriteBytes = 4096ULL;

/// @brief Maximum byte length accepted by `ExecImage` for a Ring-3 executable (`256 MB`).
/// @satisfies VICTORIOS-CXXABI-001-01
inline constexpr uint64_t kMaxExecImageBytes = 268435456ULL;

/// @brief Static `.bss` fallback staging buffer size for `ExecImage` (`4 MB`).
/// @satisfies VICTORIOS-CXXABI-001-01
inline constexpr uint64_t kFallbackExecImageBytes = 4194304ULL;

/// @brief Negative errno return value when an operation is not permitted (`-EPERM`).
inline constexpr int64_t kErrPerm = -1LL;

/// @brief Negative errno return value when a file or path does not exist (`-ENOENT`).
inline constexpr int64_t kErrNoEnt = -2LL;

/// @brief Negative errno return value when a target process identifier does not exist (`-ESRCH`).
inline constexpr int64_t kErrSrch = -3LL;

/// @brief Negative errno return value when a blocking operation is interrupted (`-EINTR`).
inline constexpr int64_t kErrIntr = -4LL;

/// @brief Negative errno return value for a hardware or stream input/output error (`-EIO`).
inline constexpr int64_t kErrIo = -5LL;

/// @brief Negative errno return value for invalid executable format (`-ENOEXEC`).
inline constexpr int64_t kErrNoExec = -8LL;

/// @brief Negative errno return value for unknown or invalid capability handles (`-EBADF`).
inline constexpr int64_t kErrBadCap = -9LL;

/// @brief Negative errno return value when no matching child process exists (`-ECHILD`).
inline constexpr int64_t kErrChild = -10LL;

/// @brief Negative errno return value when a non-blocking operation lacks data (`-EAGAIN`).
inline constexpr int64_t kErrAgain = -11LL;

/// @brief Negative errno return value when kernel or server tables lack capacity (`-ENOMEM`).
inline constexpr int64_t kErrNoMem = -12LL;

/// @brief Negative errno return value for insufficient capability rights (`-EACCES`).
inline constexpr int64_t kErrPermission = -13LL;

/// @brief Negative errno return value for invalid user pointers (`-EFAULT`).
inline constexpr int64_t kErrFault = -14LL;

/// @brief Negative errno return value when an Endpoint queue is full or busy (`-EBUSY`).
inline constexpr int64_t kErrBusy = -16LL;

/// @brief Negative errno return value when a file or directory already exists (`-EEXIST`).
inline constexpr int64_t kErrExist = -17LL;

/// @brief Negative errno return value for a cross-device link or rename (`-EXDEV`).
inline constexpr int64_t kErrXDev = -18LL;

/// @brief Negative errno return value when a requested device does not exist (`-ENODEV`).
inline constexpr int64_t kErrNoDev = -19LL;

/// @brief Negative errno return value when a non-directory path acts as a parent directory (`-ENOTDIR`).
inline constexpr int64_t kErrNotDir = -20LL;

/// @brief Negative errno return value when a file operation targets a directory (`-EISDIR`).
inline constexpr int64_t kErrIsDir = -21LL;

/// @brief Negative errno return value for invalid system call arguments (`-EINVAL`).
inline constexpr int64_t kErrInvalidArg = -22LL;

/// @brief Negative errno return value when an `ioctl` targets a non-terminal descriptor (`-ENOTTY`).
inline constexpr int64_t kErrNotTty = -25LL;

/// @brief Negative errno return value when seeking on a pipe (`-ESPIPE`).
inline constexpr int64_t kErrSPipe = -29LL;

/// @brief Negative errno return value when writing to a pipe with zero readers (`-EPIPE`).
inline constexpr int64_t kErrPipe = -32LL;

/// @brief Negative errno return value when a numeric result exceeds its output buffer (`-ERANGE`).
inline constexpr int64_t kErrRange = -34LL;

/// @brief Negative errno return value when a blocking lock would deadlock (`-EDEADLK`).
inline constexpr int64_t kErrDeadlk = -35LL;

/// @brief Negative errno return value when a path exceeds server limits (`-ENAMETOOLONG`).
inline constexpr int64_t kErrNameTooLong = -36LL;

/// @brief Negative errno return value for unknown system call numbers (`-ENOSYS`).
inline constexpr int64_t kErrNoSys = -38LL;

/// @brief Negative errno return value when removing a non-empty directory (`-ENOTEMPTY`).
inline constexpr int64_t kErrNotEmpty = -39LL;

/// @brief Negative errno return value when too many symbolic link hops occur (`-ELOOP`).
inline constexpr int64_t kErrLoop = -40LL;

/// @brief Negative errno return value when no matching message exists (`-ENOMSG`).
inline constexpr int64_t kErrNoMsg = -42LL;

/// @brief Negative errno return value when an Inter-Process Communication (IPC) identifier is gone (`-EIDRM`).
inline constexpr int64_t kErrIdRm = -43LL;

/// @brief Negative errno return value when a process exceeds open file limits (`-EMFILE`).
inline constexpr int64_t kErrMFile = -24LL;

/// @brief Negative errno return value when storage capacity is exhausted (`-ENOSPC`).
inline constexpr int64_t kErrNoSpc = -28LL;

/// @brief Negative errno return value when a descriptor is not a socket (`-ENOTSOCK`).
inline constexpr int64_t kErrNotSock = -88LL;

/// @brief Negative errno return value when a datagram socket lacks a destination (`-EDESTADDRREQ`).
inline constexpr int64_t kErrDestAddrReq = -89LL;

/// @brief Negative errno return value when a message exceeds buffer bounds (`-EMSGSIZE`).
inline constexpr int64_t kErrMsgSize = -90LL;

/// @brief Negative errno return value when a socket option is unsupported (`-ENOPROTOOPT`).
inline constexpr int64_t kErrNoProtoOpt = -92LL;

/// @brief Negative errno return value when a protocol is unsupported (`-EPROTONOSUPPORT`).
inline constexpr int64_t kErrProtoNoSupport = -93LL;

/// @brief Negative errno return value when a socket operation is unsupported (`-EOPNOTSUPP`).
inline constexpr int64_t kErrOpNotSupp = -95LL;

/// @brief Negative errno return value when an address family is unsupported (`-EAFNOSUPPORT`).
inline constexpr int64_t kErrAfNoSupport = -97LL;

/// @brief Negative errno return value when a socket address is already bound (`-EADDRINUSE`).
inline constexpr int64_t kErrAddrInUse = -98LL;

/// @brief Negative errno return value when a requested local address is unavailable (`-EADDRNOTAVAIL`).
inline constexpr int64_t kErrAddrNotAvail = -99LL;

/// @brief Negative errno return value when the network path is unreachable (`-ENETUNREACH`).
inline constexpr int64_t kErrNetUnreach = -101LL;

/// @brief Negative errno return value when a peer resets the connection (`-ECONNRESET`).
inline constexpr int64_t kErrConnReset = -104LL;

/// @brief Negative errno return value when a socket is already connected (`-EISCONN`).
inline constexpr int64_t kErrIsConn = -106LL;

/// @brief Negative errno return value when a socket is not connected (`-ENOTCONN`).
inline constexpr int64_t kErrNotConn = -107LL;

/// @brief Negative errno return value when a blocking wait exceeds its deadline (`-ETIMEDOUT`).
inline constexpr int64_t kErrTimedOut = -110LL;

/// @brief Negative errno return value when a target socket refuses connection (`-ECONNREFUSED`).
inline constexpr int64_t kErrConnRefused = -111LL;

/// @brief Negative errno return value when an operation is already underway (`-EALREADY`).
inline constexpr int64_t kErrAlready = -114LL;

/// @brief Negative errno return value when a non-blocking connect is in progress (`-EINPROGRESS`).
inline constexpr int64_t kErrInProgress = -115LL;

/// @brief System call numbers implemented across Milestones 3 through 5.
/// @satisfies VICTORIOS-CXXABI-001-01
enum class SyscallNumber : uint64_t {
    /// @brief Write a canonical Ring-3 string buffer to the kernel debug console.
    WriteDebug = 1ULL,
    /// @brief Yield the remainder of the current thread time slice.
    Yield = 2ULL,
    /// @brief Return the numeric thread identifier of the calling thread.
    GetTid = 3ULL,
    /// @brief Stop the calling Ring-3 thread and record an exit status code.
    Exit = 4ULL,
    /// @brief Send a synchronous message through an Endpoint capability slot.
    IpcSend = 5ULL,
    /// @brief Receive a synchronous message from an Endpoint capability slot.
    IpcReceive = 6ULL,
    /// @brief Send a synchronous request and block waiting for an Endpoint reply.
    IpcCall = 7ULL,
    /// @brief Reply to the waiting caller thread of the last received Endpoint request.
    IpcReply = 8ULL,
    /// @brief Derive a capability slot inside the caller CNode with attenuated rights.
    CapMint = 9ULL,
    /// @brief Map a shared physical MemoryFrame capability into user space.
    MapFrame = 10ULL,
    /// @brief Unmap a shared physical MemoryFrame page from user space.
    UnmapFrame = 11ULL,
    /// @brief Spawn a new Ring-3 child thread sharing the caller address space and CNode.
    ProcSpawn = 12ULL,
    /// @brief Map anonymous `RW+NX` or `RX` pages in the caller Ring-3 memory space.
    VmMap = 13ULL,
    /// @brief Unmap anonymous Ring-3 pages previously allocated by `VmMap`.
    VmUnmap = 14ULL,
    /// @brief Program `IA32_FS_BASE` for the calling Ring-3 thread (`TLS`).
    SetFsBase = 15ULL,
    /// @brief Clone the caller Ring-3 address space, `CNode`, and register state into a child thread.
    ForkProcess = 16ULL,
    /// @brief Replace the caller Ring-3 address space with an ELF64 image and System V stack.
    ExecImage = 17ULL,
    /// @brief Wait for a child thread identifier to exit and collect its status code.
    WaitTid = 18ULL,
    /// @brief Read the monotonic microkernel timer tick counter.
    GetTicks = 19ULL,
    /// @brief Read buffered ASCII input bytes from Communication Port 1 (`COM1`).
    ReadConsole = 20ULL,
    /// @brief Stop an active child or peer user thread by thread identifier.
    KillTid = 21ULL,
    /// @brief Query the mapped byte size of a `MemoryFrame` capability slot.
    QueryFrameSize = 22ULL,
    /// @brief Block the calling thread until a user futex word changes or timeout expires.
    FutexWait = 23ULL,
    /// @brief Wake up to N threads waiting on a user futex address.
    FutexWake = 24ULL,
    /// @brief Inspect or install a POSIX signal action handler for a process.
    SigAction = 25ULL,
    /// @brief Inspect or update the calling thread blocked signal mask.
    SigProcMask = 26ULL,
    /// @brief Restore Ring-3 register context and signal mask after a signal handler returns.
    SigReturn = 27ULL,
    /// @brief Query or install an alternate Ring-3 signal stack.
    SigAltStack = 28ULL,
    /// @brief Replace signal mask atomically and sleep until an unblocked signal arrives.
    SigSuspend = 29ULL,
    /// @brief Query pending blocked signals for the calling thread and process.
    SigPending = 30ULL,
    /// @brief Wait up to a timeout for one of the requested signals and dequeue its info.
    SigTimedWait = 31ULL,
    /// @brief Queue a POSIX signal and payload value to a target thread or process.
    SigQueue = 32ULL,
    /// @brief Arm or cancel the per-process interval timer (`ITIMER_REAL`).
    SetItimer = 33ULL,
    /// @brief Query remaining ticks and interval for the per-process interval timer.
    GetItimer = 34ULL,
    /// @brief Stop only the calling Ring-3 thread without terminating sibling threads.
    ThreadExit = 35ULL,
    /// @brief Query the physical base address of a `MemoryFrame` capability slot.
    QueryFramePhys = 36ULL,
    /// @brief Perform capability-bounded x86 `IO` port byte read or write.
    PortIo = 37ULL,
    /// @brief Query or update the kernel wall-clock offset (`CLOCK_REALTIME`).
    WallClock = 38ULL,
    /// @brief Block or poll for a hardware Interrupt Request (`IRQ`) edge on a `CapabilityKind::Irq` slot.
    IrqWait = 39ULL,
    /// @brief Re-enable delivery of a masked `IOAPIC` interrupt pin after device acknowledgment.
    IrqAck = 40ULL,
    /// @brief Update protection flags on Ring-3 `mmap` pages (`VmProtect`).
    VmProtect = 41ULL,
    /// @brief Map capability-backed frames as shared Ring-3 pages (`VmMapShared`).
    VmMapShared = 42ULL,
    /// @brief Register a file-backed Virtual Memory Area with its file byte size for bus error past end of file
    /// (`VmSetFileVma`).
    VmSetFileVma = 50ULL,
    /// @brief Report total and free physical memory bytes into a caller `uint64_t[2]` buffer (`MemInfo`).
    MemInfo = 51ULL,
    /// @brief Set the calling process `RLIMIT_AS` enforced by `VmMap`/`VmMapShared` (`SetRlimitAs`).
    SetRlimitAs = 52ULL,
    /// @brief Set the calling process `RLIMIT_MEMLOCK` enforced by `VmMap`/`VmMapShared` when `MCL_FUTURE` is active
    /// (`SetRlimitMemlock`).
    SetRlimitMemlock = 53ULL,
    /// @brief Set or clear the calling process `MCL_FUTURE` lock-all-future-mappings flag (`SetMlockFuture`).
    SetMlockFuture = 54ULL,
    /// @brief Deprecated physical-address translation syscall; Ring-3 callers receive `kErrPermission`.
    QueryVirtPhys = 43ULL,
    /// @brief Set POSIX scheduling policy and priority for a thread (`tid == 0` targets the caller thread group).
    SchedSetPolicy = 44ULL,
    /// @brief Query POSIX scheduling policy and priority of a thread (`tid == 0` targets the caller).
    SchedGetPolicy = 45ULL,
    /// @brief Fill a caller-supplied Ring-3 buffer (at most 256 bytes) with random bytes.
    GetEntropy = 55ULL,
    /// @brief Retain caller-mapped pages and register a shared `MemoryFrame` capability (`VmCreateSharedCap`).
    VmCreateSharedCap = 56ULL,
    /// @brief Revoke a caller `CNode` slot and destroy owner-backed shared regions (`CapRevoke`).
    CapRevoke = 57ULL,
    /// @brief Atomically reply to the current IPC caller and receive the next request on an Endpoint.
    IpcReplyRecv = 58ULL,
    /// @brief Register-only synchronous call without user-buffer copies or capability grants.
    IpcCallFast = 59ULL,
    /// @brief Register-only atomic reply-and-receive without user-buffer copies or capability grants.
    IpcReplyRecvFast = 60ULL,
    /// @brief Copy software `EDAC` telemetry counters into a caller `EdacTelemetry` buffer (`EdacInfo`).
    EdacInfo = 61ULL,
    /// @brief Copy `(V, K, S)` redundancy telemetry counters into a caller `RedundancyTelemetry` buffer.
    RedundancyInfo = 62ULL,
    /// @brief Refresh the calling replica's kernel redundancy heartbeat and return recommended idle wait ticks.
    RedundancyHeartbeat = 63ULL,
    /// @brief Narrow the calling thread's irrevocable `pledge` promise mask and capability-rights ceiling.
    Pledge = 64ULL
};

/// @brief Read-only software `EDAC` telemetry snapshot returned by `SyscallNumber::EdacInfo`.
/// @satisfies VICTORIOS-EDAC-003-02
struct EdacTelemetry {
    /// @brief Total corrected single-bit or replica errors observed since boot.
    uint64_t totalCe { 0ULL };
    /// @brief Total uncorrectable errors detected since boot.
    uint64_t totalUe { 0ULL };
    /// @brief Total live physical frame migrations triggered by error thresholds.
    uint64_t migratedFrames { 0ULL };
    /// @brief Total physical 4 kB frames permanently quarantined.
    uint64_t quarantinedFrames { 0ULL };
    /// @brief Total page checks completed by the bounded background scrubber.
    uint64_t scrubbedPages { 0ULL };
    /// @brief Total active user pages tracked by the `EDAC` page tracker.
    uint64_t trackedPages { 0ULL };
    /// @brief Total free frames screened during boot `DRAM` pattern testing.
    uint64_t bootScreenedFrames { 0ULL };
    /// @brief Total frames failing boot `DRAM` pattern screening.
    uint64_t bootBadFrames { 0ULL };
    /// @brief Total `strict_trap` single-step re-seal events completed.
    uint64_t strictTrapSteps { 0ULL };
    /// @brief Encoded bitfield describing enabled build flags and per-domain profiles.
    uint64_t activeFlags { 0ULL };
};

static_assert(sizeof(EdacTelemetry) == 80U, "EdacTelemetry must be 80 bytes");

/// @brief Read-only `(V, K, S)` redundancy telemetry snapshot returned by `SyscallNumber::RedundancyInfo`.
/// @satisfies VICTORIOS-REDUND-003-02
struct RedundancyTelemetry {
    /// @brief Total configured redundancy groups.
    uint64_t groupCount { 0ULL };
    /// @brief Total active primary or voting replicas currently attached.
    uint64_t activeReplicas { 0ULL };
    /// @brief Total hot-standby shadow replicas currently armed with closed output gates.
    uint64_t standbyReplicas { 0ULL };
    /// @brief Total voting rounds committed after achieving quorum.
    uint64_t votedCommits { 0ULL };
    /// @brief Total voting rounds failing to reach quorum.
    uint64_t quorumFailures { 0ULL };
    /// @brief Total replica payload divergences detected across voting rounds.
    uint64_t divergences { 0ULL };
    /// @brief Total standby promotions triggered by replica faults.
    uint64_t failovers { 0ULL };
    /// @brief Total cutovers initiated by uncorrectable `EDAC` memory errors.
    uint64_t edacUeCutovers { 0ULL };
    /// @brief Total safe transitions into Simplex fallback mode.
    uint64_t simplexFallbacks { 0ULL };
    /// @brief Encoded bitfield describing enabled build flags and per-group modes.
    uint64_t activeFlags { 0ULL };
};

static_assert(sizeof(RedundancyTelemetry) == 80U, "RedundancyTelemetry must be 80 bytes");

/// @brief Per-CPU scratch block referenced through GS after SWAPGS.
/// @satisfies VICTORIOS-CXXABI-001-01
struct PerCpuData {
    /// @brief Ring-0 kernel stack pointer loaded at %gs:0 on syscall entry.
    uint64_t kernelRsp { 0ULL };
    /// @brief Scratch slot storing user RSP at %gs:8 during syscall entry.
    uint64_t userRspScratch { 0ULL };
    /// @brief Logical CPU index stored at %gs:16 for fast kernel lookup.
    uint64_t cpuId { 0ULL };
};

static_assert(offsetof(PerCpuData, kernelRsp) == 0U, "PerCpuData::kernelRsp must be at offset 0");
static_assert(offsetof(PerCpuData, userRspScratch) == 8U, "PerCpuData::userRspScratch must be at offset 8");
static_assert(offsetof(PerCpuData, cpuId) == 16U, "PerCpuData::cpuId must be at offset 16");

/// @brief Saved register and argument frame pushed by Syscall.S for syscallDispatch.
/// @satisfies VICTORIOS-ABI-001-01
struct [[gnu::packed]] SyscallFrame {
    /// @brief Saved callee register R15.
    uint64_t r15;
    /// @brief Saved callee register R14.
    uint64_t r14;
    /// @brief Saved callee register R13.
    uint64_t r13;
    /// @brief Saved callee register R12.
    uint64_t r12;
    /// @brief Saved callee register RBX.
    uint64_t rbx;
    /// @brief Saved callee register RBP.
    uint64_t rbp;
    /// @brief System call argument 0 from RDI.
    uint64_t arg0;
    /// @brief System call argument 1 from RSI.
    uint64_t arg1;
    /// @brief System call argument 2 from RDX.
    uint64_t arg2;
    /// @brief System call argument 3 from R10.
    uint64_t arg3;
    /// @brief System call argument 4 from R8.
    uint64_t arg4;
    /// @brief System call argument 5 from R9.
    uint64_t arg5;
    /// @brief System call number from RAX.
    uint64_t syscallNumber;
    /// @brief Ring-3 return instruction pointer saved in RCX by syscall.
    uint64_t userRip;
    /// @brief Ring-3 processor flags saved in R11 by syscall.
    uint64_t userRflags;
    /// @brief Ring-3 stack pointer saved before the kernel stack switch.
    uint64_t userRsp;
};

static_assert(sizeof(SyscallFrame) == 128U, "SyscallFrame must be 128 bytes");

/// @brief Encode the IA32_STAR MSR value from kernel CS and sysret base selectors.
/// @param kernelCs Ring-0 code selector placed in bits [47:32].
/// @param sysretBase Selector base placed in bits [63:48] (user SS = base+8, CS = base+16).
/// @return Encoded 64-bit IA32_STAR MSR value.
/// @satisfies VICTORIOS-CXXABI-001-01
constexpr uint64_t encodeStarMsr(uint16_t kernelCs, uint16_t sysretBase) noexcept
{
    return (static_cast<uint64_t>(sysretBase) << 48U) | (static_cast<uint64_t>(kernelCs) << 32U);
}

/// @brief Check whether addr lies strictly inside lower-half canonical user space.
/// @param addr Virtual byte address to validate.
/// @return True when addr is non-zero and below kUserCanonicalLimit.
/// @satisfies VICTORIOS-SEC-MEM-002
constexpr bool isCanonicalUserAddress(uint64_t addr) noexcept
{
    return (addr != 0ULL) && (addr < kUserCanonicalLimit);
}

/// @brief Validate that a Ring-3 memory buffer lies inside canonical user space within maxBytes.
/// @param base Virtual base address of the user buffer.
/// @param length Byte count of the user buffer.
/// @param maxBytes Inclusive maximum allowed buffer length in bytes.
/// @return True when non-null, positive, within maxBytes, and free of overflow into kernel space.
/// @satisfies VICTORIOS-SEC-MEM-002
constexpr bool isValidUserRange(uint64_t base, uint64_t length, uint64_t maxBytes) noexcept
{
    if ((base == 0ULL) || (length == 0ULL) || (length > maxBytes))
        return false;
    if (base >= kUserCanonicalLimit)
        return false;
    return length <= (kUserCanonicalLimit - base);
}

/// @brief Validate that a Ring-3 memory buffer lies entirely within canonical user space.
/// @param base Virtual base address of the user buffer.
/// @param length Byte count of the user buffer.
/// @return True when non-null, within kMaxDebugWriteBytes, and free of overflow into kernel space.
/// @satisfies VICTORIOS-SEC-MEM-002
constexpr bool isValidUserBuffer(uint64_t base, uint64_t length) noexcept
{
    return isValidUserRange(base, length, kMaxDebugWriteBytes);
}

} // namespace victorios::abi
