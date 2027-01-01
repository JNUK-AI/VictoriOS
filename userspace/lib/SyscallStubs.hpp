#pragma once

#include "victorios/abi/Syscall.hpp"
#include "victorios/ipc/Endpoint.hpp"

#include <stddef.h>
#include <stdint.h>

/// @brief Ring-3 freestanding system call stubs and runtime helpers for userspace servers.
namespace victorios::user {

/// @brief Execute a 3-argument Ring-3 syscall instruction using System V AMD64 ABI registers.
/// @param number System call number passed in RAX.
/// @param arg0 First argument passed in RDI.
/// @param arg1 Second argument passed in RSI.
/// @param arg2 Third argument passed in RDX.
/// @return Signed 64-bit return code from the microkernel in RAX.
/// @satisfies VICTORIOS-ABI-001-03
inline int64_t rawSyscall3(uint64_t number, uint64_t arg0, uint64_t arg1, uint64_t arg2) noexcept
{
    int64_t result                      = static_cast<int64_t>(number);
    uint64_t rdiVal                     = arg0;
    uint64_t rsiVal                     = arg1;
    uint64_t rdxVal                     = arg2;
    register uint64_t r10Val asm("r10") = 0ULL;
    asm volatile("syscall"
        : "+a"(result), "+D"(rdiVal), "+S"(rsiVal), "+d"(rdxVal), "+r"(r10Val)
        :
        : "rcx", "r8", "r9", "r11", "memory");
    return result;
}

/// @brief Execute a 4-argument Ring-3 syscall instruction using R10 for arg3.
/// @param number System call number passed in RAX.
/// @param arg0 First argument passed in RDI.
/// @param arg1 Second argument passed in RSI.
/// @param arg2 Third argument passed in RDX.
/// @param arg3 Fourth argument passed in R10.
/// @return Signed 64-bit return code from the microkernel in RAX.
/// @satisfies VICTORIOS-ABI-001-03
inline int64_t rawSyscall4(uint64_t number, uint64_t arg0, uint64_t arg1, uint64_t arg2, uint64_t arg3) noexcept
{
    int64_t result                      = static_cast<int64_t>(number);
    uint64_t rdiVal                     = arg0;
    uint64_t rsiVal                     = arg1;
    uint64_t rdxVal                     = arg2;
    register uint64_t r10Val asm("r10") = arg3;
    asm volatile("syscall"
        : "+a"(result), "+D"(rdiVal), "+S"(rsiVal), "+d"(rdxVal), "+r"(r10Val)
        :
        : "rcx", "r8", "r9", "r11", "memory");
    return result;
}

/// @brief Write a null-terminated text buffer to the microkernel debug console.
/// @param text Null-terminated ASCII string literal or buffer.
/// @param length Exact byte length to write excluding null terminator.
/// @return Byte count written on success, or a negative errno code.
/// @satisfies VICTORIOS-ABI-001-03
inline int64_t sysWriteDebug(const char* text, size_t length) noexcept
{
    return rawSyscall3(static_cast<uint64_t>(victorios::abi::SyscallNumber::WriteDebug),
        __builtin_bit_cast(uint64_t, text), static_cast<uint64_t>(length), 0ULL);
}

/// @brief Yield execution from the calling Ring-3 thread.
/// @return Zero on success, or a negative errno code.
/// @satisfies VICTORIOS-ABI-001-03
inline int64_t sysYield() noexcept
{
    return rawSyscall3(static_cast<uint64_t>(victorios::abi::SyscallNumber::Yield), 0ULL, 0ULL, 0ULL);
}

/// @brief Query the numeric thread identifier of the calling Ring-3 thread.
/// @return Positive thread identifier, or a negative errno code.
/// @satisfies VICTORIOS-ABI-001-03
inline int64_t sysGetTid() noexcept
{
    return rawSyscall3(static_cast<uint64_t>(victorios::abi::SyscallNumber::GetTid), 0ULL, 0ULL, 0ULL);
}

/// @brief Stop execution of the calling Ring-3 thread with an exit status code.
/// @param exitCode Signed exit code recorded in ThreadControlBlock::exitCode.
/// @satisfies VICTORIOS-ABI-001-03
[[noreturn]] inline void sysExit(int64_t exitCode) noexcept
{
    // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best-effort IPC or syscall status ignored
    (void)rawSyscall3(
        static_cast<uint64_t>(victorios::abi::SyscallNumber::Exit), static_cast<uint64_t>(exitCode), 0ULL, 0ULL);
    for (;;) {}
}

/// @brief Send a synchronous Inter-Process Communication (IPC) message through an Endpoint slot.
/// @param capSlot Caller CNode slot index holding an Endpoint write capability.
/// @param msg Valid pointer to the outgoing IpcMessage payload.
/// @return Zero on delivery, or a negative errno code.
/// @satisfies VICTORIOS-ABI-001-03
inline int64_t sysIpcSend(uint32_t capSlot, const victorios::ipc::IpcMessage* msg) noexcept
{
    return rawSyscall3(static_cast<uint64_t>(victorios::abi::SyscallNumber::IpcSend), static_cast<uint64_t>(capSlot),
        __builtin_bit_cast(uint64_t, msg), 0ULL);
}

/// @brief Receive a synchronous IPC message from an Endpoint capability slot.
/// @param capSlot Caller CNode slot index holding an Endpoint read capability.
/// @param outMsg Valid pointer receiving the delivered IpcMessage payload.
/// @return Zero on delivery, or a negative errno code.
/// @satisfies VICTORIOS-ABI-001-03
inline int64_t sysIpcReceive(uint32_t capSlot, victorios::ipc::IpcMessage* outMsg) noexcept
{
    return rawSyscall3(static_cast<uint64_t>(victorios::abi::SyscallNumber::IpcReceive), static_cast<uint64_t>(capSlot),
        __builtin_bit_cast(uint64_t, outMsg), 0ULL);
}

/// @brief Send a synchronous request and wait for a server reply on an Endpoint slot.
/// @param capSlot Caller CNode slot index holding an Endpoint write capability.
/// @param reqMsg Valid pointer to the outgoing request payload.
/// @param replyOut Valid pointer receiving the server reply payload.
/// @return Zero when the reply arrives, or a negative errno code.
/// @satisfies VICTORIOS-ABI-001-03
inline int64_t sysIpcCall(
    uint32_t capSlot, const victorios::ipc::IpcMessage* reqMsg, victorios::ipc::IpcMessage* replyOut) noexcept
{
    return rawSyscall3(static_cast<uint64_t>(victorios::abi::SyscallNumber::IpcCall), static_cast<uint64_t>(capSlot),
        __builtin_bit_cast(uint64_t, reqMsg), __builtin_bit_cast(uint64_t, replyOut));
}

/// @brief Reply to the blocked caller waiting on the last received Endpoint request.
/// @param replyMsg Valid pointer to the outgoing reply payload.
/// @return Zero when delivered, or a negative errno code.
/// @satisfies VICTORIOS-ABI-001-03
inline int64_t sysIpcReply(const victorios::ipc::IpcMessage* replyMsg) noexcept
{
    return rawSyscall3(static_cast<uint64_t>(victorios::abi::SyscallNumber::IpcReply),
        __builtin_bit_cast(uint64_t, replyMsg), 0ULL, 0ULL);
}

/// @brief Reply to the current caller and receive the next message on an Endpoint slot.
/// @param capSlot Caller CNode slot index holding an Endpoint read capability.
/// @param replyMsg Valid pointer to the outgoing reply payload.
/// @param outMsg Valid pointer receiving the next delivered IpcMessage payload.
/// @return Zero on delivery, or a negative errno code.
/// @satisfies VICTORIOS-ABI-001-15
inline int64_t sysIpcReplyRecv(
    uint32_t capSlot, const victorios::ipc::IpcMessage* replyMsg, victorios::ipc::IpcMessage* outMsg) noexcept
{
    return rawSyscall3(static_cast<uint64_t>(victorios::abi::SyscallNumber::IpcReplyRecv),
        static_cast<uint64_t>(capSlot), __builtin_bit_cast(uint64_t, replyMsg), __builtin_bit_cast(uint64_t, outMsg));
}

/// @brief Execute a register-only synchronous `IPC` call without user-buffer copies.
/// @param capSlot Caller `CNode` slot index holding an Endpoint write capability.
/// @param reqMsg Outgoing payload (falls back to `sysIpcCall` when transferring capabilities).
/// @param replyOut Destination payload filled from returned registers.
/// @return Zero when the reply arrives, or a negative errno code.
/// @satisfies VICTORIOS-ABI-001-15
inline int64_t sysIpcCallFast(
    uint32_t capSlot, const victorios::ipc::IpcMessage* reqMsg, victorios::ipc::IpcMessage* replyOut) noexcept
{
    if ((reqMsg == nullptr) || (replyOut == nullptr))
        return victorios::abi::kErrFault;
    if (reqMsg->transferCapSlot != victorios::ipc::kInvalidCapSlot)
        return sysIpcCall(capSlot, reqMsg, replyOut);
    int64_t result                      = static_cast<int64_t>(victorios::abi::SyscallNumber::IpcCallFast);
    uint64_t rdiVal                     = static_cast<uint64_t>(capSlot);
    uint64_t rsiVal                     = reqMsg->label;
    uint64_t rdxVal                     = reqMsg->regs[0];
    register uint64_t r10Val asm("r10") = reqMsg->regs[1];
    register uint64_t r8Val asm("r8")   = reqMsg->regs[2];
    register uint64_t r9Val asm("r9")   = reqMsg->regs[3];
    asm volatile("syscall"
        : "+a"(result), "+D"(rdiVal), "+S"(rsiVal), "+d"(rdxVal), "+r"(r10Val), "+r"(r8Val), "+r"(r9Val)
        :
        : "rcx", "r11", "memory");
    if (result == 0LL) {
        replyOut->label           = rsiVal;
        replyOut->badge           = 0ULL;
        replyOut->regs[0]         = rdxVal;
        replyOut->regs[1]         = r10Val;
        replyOut->regs[2]         = r8Val;
        replyOut->regs[3]         = r9Val;
        replyOut->senderTid       = 0ULL;
        replyOut->senderTgid      = 0ULL;
        replyOut->transferCapSlot = victorios::ipc::kInvalidCapSlot;
        replyOut->recvCapSlot     = victorios::ipc::kInvalidCapSlot;
    }
    return result;
}

/// @brief Execute a register-only atomic reply-and-receive without user-buffer copies.
/// @param capSlot Caller `CNode` slot index holding an Endpoint read capability.
/// @param replyMsg Outgoing reply payload (falls back when transferring capabilities).
/// @param outMsg Destination payload unpacked from returned registers.
/// @param timeoutTicks Optional receive deadline in scheduler ticks (`0` blocks indefinitely).
/// @return Zero on delivery, or a negative errno code.
/// @satisfies VICTORIOS-ABI-001-15
inline int64_t sysIpcReplyRecvFast(uint32_t capSlot, const victorios::ipc::IpcMessage* replyMsg,
    victorios::ipc::IpcMessage* outMsg, uint64_t timeoutTicks = 0ULL) noexcept
{
    if ((replyMsg == nullptr) || (outMsg == nullptr))
        return victorios::abi::kErrFault;
    if (replyMsg->transferCapSlot != victorios::ipc::kInvalidCapSlot) {
        if (timeoutTicks != 0ULL)
            return victorios::abi::kErrInvalidArg;
        return sysIpcReplyRecv(capSlot, replyMsg, outMsg);
    }
    const uint64_t clampedTicks         = (timeoutTicks > 0xFFFFFFFFULL) ? 0xFFFFFFFFULL : timeoutTicks;
    int64_t result                      = static_cast<int64_t>(victorios::abi::SyscallNumber::IpcReplyRecvFast);
    uint64_t rdiVal                     = static_cast<uint64_t>(capSlot) | (clampedTicks << 32U);
    uint64_t rsiVal                     = replyMsg->label;
    uint64_t rdxVal                     = replyMsg->regs[0];
    register uint64_t r10Val asm("r10") = replyMsg->regs[1];
    register uint64_t r8Val asm("r8")   = replyMsg->regs[2];
    register uint64_t r9Val asm("r9")   = replyMsg->regs[3];
    asm volatile("syscall"
        : "+a"(result), "+D"(rdiVal), "+S"(rsiVal), "+d"(rdxVal), "+r"(r10Val), "+r"(r8Val), "+r"(r9Val)
        :
        : "rcx", "r11", "memory");
    if (result == 0LL) {
        outMsg->label           = rdiVal & 0xFFFFFFFFULL;
        outMsg->badge           = rdiVal >> 32U;
        outMsg->senderTid       = rsiVal & 0xFFFFFFFFULL;
        outMsg->senderTgid      = rsiVal >> 32U;
        outMsg->regs[0]         = rdxVal;
        outMsg->regs[1]         = r10Val;
        outMsg->regs[2]         = r8Val;
        outMsg->regs[3]         = r9Val;
        outMsg->transferCapSlot = victorios::ipc::kInvalidCapSlot;
        outMsg->recvCapSlot     = victorios::ipc::kInvalidCapSlot;
    }
    return result;
}

/// @brief Derive a capability slot inside the caller CNode with attenuated permissions.
/// @param srcSlot Existing source capability slot inside the caller CNode.
/// @param dstSlot Unoccupied destination slot inside the caller CNode.
/// @param rightsMask Bitmask restricting permissions in the new capability.
/// @param badge Optional sender badge applied when the source capability has badge zero.
/// @return Zero on success, or a negative errno code.
/// @satisfies VICTORIOS-ABI-001-15
inline int64_t sysCapMint(uint32_t srcSlot, uint32_t dstSlot, uint32_t rightsMask, uint64_t badge) noexcept
{
    return rawSyscall4(static_cast<uint64_t>(victorios::abi::SyscallNumber::CapMint), static_cast<uint64_t>(srcSlot),
        static_cast<uint64_t>(dstSlot), static_cast<uint64_t>(rightsMask), badge);
}

/// @brief Map a 4 kB shared MemoryFrame capability into user space.
/// @param capSlot Caller CNode slot index holding a MemoryFrame capability.
/// @param virtAddr 4 kB-aligned target virtual address in the shared buffer window.
/// @param writable Non-zero to map writable, or zero for read-only access.
/// @return Zero on success, or a negative errno code.
/// @satisfies VICTORIOS-ABI-001-15
inline int64_t sysMapFrame(uint32_t capSlot, uint64_t virtAddr, bool writable) noexcept
{
    return rawSyscall3(static_cast<uint64_t>(victorios::abi::SyscallNumber::MapFrame), static_cast<uint64_t>(capSlot),
        virtAddr, writable ? 1ULL : 0ULL);
}

/// @brief Unmap a shared MemoryFrame page from caller virtual space.
/// @param virtAddr 4 kB-aligned shared buffer virtual address to unmap.
/// @return Zero on success, or a negative errno code.
/// @satisfies VICTORIOS-ABI-001-15
inline int64_t sysUnmapFrame(uint64_t virtAddr) noexcept
{
    return rawSyscall3(static_cast<uint64_t>(victorios::abi::SyscallNumber::UnmapFrame), virtAddr, 0ULL, 0ULL);
}

/// @brief Spawn a new Ring-3 child thread sharing caller address space and CNode.
/// @param entryAddr Canonical Ring-3 entry instruction address.
/// @param userStackTop Canonical 16-byte-offset Ring-3 stack pointer for the child thread.
/// @return Positive thread identifier on success, or a negative errno code.
/// @satisfies VICTORIOS-ABI-001-15
inline int64_t sysProcSpawn(uint64_t entryAddr, uint64_t userStackTop) noexcept
{
    return rawSyscall3(static_cast<uint64_t>(victorios::abi::SyscallNumber::ProcSpawn), entryAddr, userStackTop, 0ULL);
}

/// @brief Spawn a peer server worker pinned to `targetCpu` (for unpinned protected servers).
/// @param entryAddr Canonical Ring-3 entry instruction address.
/// @param userStackTop Canonical 16-byte-offset Ring-3 stack pointer.
/// @param fsBase Optional `IA32_FS_BASE` pointer (`0` when unused).
/// @param targetCpu Logical `CPU` index hosting the spawned worker.
/// @return Positive thread identifier on success, or a negative errno code.
/// @satisfies VICTORIOS-ABI-001-15
inline int64_t sysProcSpawnPinned(
    uint64_t entryAddr, uint64_t userStackTop, uint64_t fsBase, uint32_t targetCpu) noexcept
{
    return rawSyscall4(static_cast<uint64_t>(victorios::abi::SyscallNumber::ProcSpawn), entryAddr, userStackTop, fsBase,
        static_cast<uint64_t>(targetCpu));
}

/// @brief Map zeroed anonymous Ring-3 pages with Write-XOR-Execute permissions.
/// @param virtHint Desired page-aligned virtual address or zero for kernel placement.
/// @param sizeBytes Byte length rounded upward to 4 kB pages.
/// @param prot Bitmask (`1 = R`, `2 = W`, `4 = X`).
/// @return Mapped virtual base address on success, or a negative errno code.
/// @satisfies VICTORIOS-ABI-001-15
inline int64_t sysVmMap(uint64_t virtHint, uint64_t sizeBytes, uint64_t prot) noexcept
{
    return rawSyscall3(static_cast<uint64_t>(victorios::abi::SyscallNumber::VmMap), virtHint, sizeBytes, prot);
}

/// @brief Unmap anonymous Ring-3 pages previously mapped via sysVmMap().
/// @param virtAddr Page-aligned starting virtual address.
/// @param sizeBytes Byte length rounded upward to 4 kB pages.
/// @return Zero on success, or a negative errno code.
/// @satisfies VICTORIOS-ABI-001-15
inline int64_t sysVmUnmap(uint64_t virtAddr, uint64_t sizeBytes) noexcept
{
    return rawSyscall3(static_cast<uint64_t>(victorios::abi::SyscallNumber::VmUnmap), virtAddr, sizeBytes, 0ULL);
}

/// @brief Update protection flags on Ring-3 `mmap` pages.
/// @param virtAddr Page-aligned starting virtual address.
/// @param sizeBytes Byte length rounded upward to 4 kB pages.
/// @param prot Bitmask (`1 = R`, `2 = W`, `4 = X`, `0 = PROT_NONE`).
/// @return Zero on success, or a negative errno code.
/// @satisfies VICTORIOS-ABI-001-16
inline int64_t sysVmProtect(uint64_t virtAddr, uint64_t sizeBytes, uint64_t prot) noexcept
{
    return rawSyscall3(static_cast<uint64_t>(victorios::abi::SyscallNumber::VmProtect), virtAddr, sizeBytes, prot);
}

/// @brief Map capability-backed frames as shared `MAP_SHARED` Ring-3 pages.
/// @param virtHint Desired page-aligned virtual address or zero for kernel placement.
/// @param capSlot Caller `CNode` slot holding a `MemoryFrame` capability.
/// @param sizeBytes Byte length rounded upward to 4 kB pages.
/// @param protAndOffset Protection bits in `[2:0]` and page offset in `[63:32]`.
/// @return Mapped virtual base address on success, or a negative errno code.
/// @satisfies VICTORIOS-ABI-001-16
inline int64_t sysVmMapShared(
    uint64_t virtHint, uint32_t capSlot, uint64_t sizeBytes, uint64_t protAndOffset = 3ULL) noexcept
{
    return rawSyscall4(static_cast<uint64_t>(victorios::abi::SyscallNumber::VmMapShared), virtHint,
        static_cast<uint64_t>(capSlot), sizeBytes, protAndOffset);
}

/// @brief Retain caller-mapped pages and register a shared `MemoryFrame` capability.
/// @param virtBase Page-aligned virtual address inside the caller `mmap` window.
/// @param pageCount Positive number of contiguous virtual pages to retain.
/// @param dstCapSlot Empty caller `CNode` slot receiving the owner capability.
/// @return Zero on success, or a negative errno code.
/// @satisfies VICTORIOS-ABI-001-16
inline int64_t sysVmCreateSharedCap(uint64_t virtBase, uint64_t pageCount, uint32_t dstCapSlot) noexcept
{
    return rawSyscall3(static_cast<uint64_t>(victorios::abi::SyscallNumber::VmCreateSharedCap), virtBase, pageCount,
        static_cast<uint64_t>(dstCapSlot));
}

/// @brief Revoke a caller `CNode` slot and destroy owner-backed shared regions.
/// @param capSlot Caller `CNode` slot index to revoke.
/// @return Zero on success, or a negative errno code.
/// @satisfies VICTORIOS-ABI-001-16
inline int64_t sysCapRevoke(uint32_t capSlot) noexcept
{
    return rawSyscall3(
        static_cast<uint64_t>(victorios::abi::SyscallNumber::CapRevoke), static_cast<uint64_t>(capSlot), 0ULL, 0ULL);
}

/// @brief Deprecated physical-address query; Ring-3 callers receive `kErrPermission`.
/// @param virtAddr Ignored virtual address argument.
/// @return Negative errno code (`kErrPermission`).
/// @satisfies VICTORIOS-ABI-001-16
inline int64_t sysQueryVirtPhys(uint64_t virtAddr) noexcept
{
    return rawSyscall3(static_cast<uint64_t>(victorios::abi::SyscallNumber::QueryVirtPhys), virtAddr, 0ULL, 0ULL);
}

/// @brief Set user Thread-Local Storage (`TLS`) base in `IA32_FS_BASE`.
/// @param fsBase Canonical lower-half virtual pointer stored in `IA32_FS_BASE`.
/// @return Zero on success, or a negative errno code.
/// @satisfies VICTORIOS-ABI-001-16
inline int64_t sysSetFsBase(uint64_t fsBase) noexcept
{
    return rawSyscall3(static_cast<uint64_t>(victorios::abi::SyscallNumber::SetFsBase), fsBase, 0ULL, 0ULL);
}

/// @brief Clone the calling process into a new isolated Ring-3 child bound to poolSlot.
/// @param poolSlot Pre-allocated client IPC pool slot in `[1..15]`.
/// @return Child thread identifier in parent, zero in child, or negative errno on failure.
/// @satisfies VICTORIOS-ABI-001-16
inline int64_t sysForkProcess(uint32_t poolSlot) noexcept
{
    return rawSyscall3(
        static_cast<uint64_t>(victorios::abi::SyscallNumber::ForkProcess), static_cast<uint64_t>(poolSlot), 0ULL, 0ULL);
}

/// @brief Replace the current Ring-3 address space with an ELF64 executable image.
/// @param elfData Canonical pointer to the ELF64 binary bytes in user memory.
/// @param elfBytes Exact byte length of elfData.
/// @param argv Null-terminated array of argument string pointers.
/// @param envp Null-terminated array of environment string pointers.
/// @return Does not return on success; negative errno on failure.
/// @satisfies VICTORIOS-ABI-001-16
inline int64_t sysExecImage(
    const void* elfData, size_t elfBytes, const char* const* argv, const char* const* envp) noexcept
{
    return rawSyscall4(static_cast<uint64_t>(victorios::abi::SyscallNumber::ExecImage),
        __builtin_bit_cast(uint64_t, elfData), static_cast<uint64_t>(elfBytes), __builtin_bit_cast(uint64_t, argv),
        __builtin_bit_cast(uint64_t, envp));
}

/// @brief Wait for a child kernel thread to exit and optionally read its exit status.
/// @param targetTid Specific child thread identifier, or zero for any child.
/// @param outStatus Optional output pointer receiving child exit status.
/// @param flags Wait flags (`1 = WNOHANG`).
/// @return Reaped child thread identifier, zero when `WNOHANG` sees no exit, or negative errno.
/// @satisfies VICTORIOS-ABI-001-16
inline int64_t sysWaitTid(uint64_t targetTid, int64_t* outStatus, uint64_t flags) noexcept
{
    return rawSyscall3(static_cast<uint64_t>(victorios::abi::SyscallNumber::WaitTid), targetTid,
        __builtin_bit_cast(uint64_t, outStatus), flags);
}

/// @brief Read the monotonic microkernel Local Advanced Programmable Interrupt Controller (`LAPIC`) timer tick counter.
/// @return Current tick count since boot.
/// @satisfies VICTORIOS-ABI-001-16
inline int64_t sysGetTicks() noexcept
{
    return rawSyscall3(static_cast<uint64_t>(victorios::abi::SyscallNumber::GetTicks), 0ULL, 0ULL, 0ULL);
}

/// @brief Query read-only software `EDAC` telemetry counters from the microkernel.
/// @param out Destination `EdacTelemetry` buffer pointer.
/// @return Zero on success, or negative kernel errno.
/// @satisfies VICTORIOS-EDAC-003-02
inline int64_t sysEdacInfo(victorios::abi::EdacTelemetry* out) noexcept
{
    return rawSyscall3(
        static_cast<uint64_t>(victorios::abi::SyscallNumber::EdacInfo), __builtin_bit_cast(uint64_t, out), 0ULL, 0ULL);
}

/// @brief Query quarantined bad physical 4 kB frame addresses from the microkernel.
/// @param out Destination array of 64-bit physical frame addresses.
/// @param maxCount Maximum number of addresses to copy into `out`.
/// @return Count of copied addresses on success, or negative kernel errno.
/// @satisfies VICTORIOS-EDAC-004-04
inline int64_t sysEdacBadFrames(uint64_t* out, uint64_t maxCount) noexcept
{
    return rawSyscall3(static_cast<uint64_t>(victorios::abi::SyscallNumber::EdacInfo),
        __builtin_bit_cast(uint64_t, out), 1ULL, maxCount);
}

/// @brief Receive a synchronous IPC message with an optional timeout in scheduler ticks.
/// @param capSlot Caller CNode slot index holding an Endpoint read capability.
/// @param outMsg Valid pointer receiving the delivered IpcMessage payload.
/// @param timeoutTicks Receive deadline in ticks (`0` blocks indefinitely).
/// @return Zero on delivery, `kErrTimedOut` on expiry, or a negative errno code.
/// @satisfies VICTORIOS-REDUND-003-02
inline int64_t sysIpcReceiveTimeout(
    uint32_t capSlot, victorios::ipc::IpcMessage* outMsg, uint64_t timeoutTicks) noexcept
{
    return rawSyscall3(static_cast<uint64_t>(victorios::abi::SyscallNumber::IpcReceive), static_cast<uint64_t>(capSlot),
        __builtin_bit_cast(uint64_t, outMsg), timeoutTicks);
}

/// @brief Query read-only `(V, K, S)` redundancy telemetry counters from the microkernel.
/// @param out Destination `RedundancyTelemetry` buffer pointer.
/// @return Zero on success, or negative kernel errno.
/// @satisfies VICTORIOS-REDUND-003-02
inline int64_t sysRedundancyInfo(victorios::abi::RedundancyTelemetry* out) noexcept
{
    return rawSyscall3(static_cast<uint64_t>(victorios::abi::SyscallNumber::RedundancyInfo),
        __builtin_bit_cast(uint64_t, out), 0ULL, 0ULL);
}

/// @brief Refresh the calling replica's kernel redundancy heartbeat and return recommended idle wait ticks.
/// @return Recommended idle receive timeout in ticks, `0` when unmanaged, or negative errno.
/// @satisfies VICTORIOS-REDUND-003-02
inline int64_t sysRedundancyHeartbeat() noexcept
{
    return rawSyscall3(static_cast<uint64_t>(victorios::abi::SyscallNumber::RedundancyHeartbeat), 0ULL, 0ULL, 0ULL);
}

/// @brief Read available ASCII input bytes from Communication Port 1 (`COM1`).
/// @param dst Canonical user buffer receiving input bytes.
/// @param cap Maximum byte count to read.
/// @return Bytes read (`0` when idle), or a negative errno code.
/// @satisfies VICTORIOS-ABI-001-17
inline int64_t sysReadConsole(char* dst, size_t cap) noexcept
{
    return rawSyscall3(static_cast<uint64_t>(victorios::abi::SyscallNumber::ReadConsole),
        __builtin_bit_cast(uint64_t, dst), static_cast<uint64_t>(cap), 0ULL);
}

/// @brief Stop a child or peer user thread with a POSIX signal code.
/// @param targetTid Target thread identifier.
/// @param sig Signal number stored in exit status.
/// @return Zero on success, or negative errno on error.
/// @satisfies VICTORIOS-ABI-001-17
inline int64_t sysKillTid(uint64_t targetTid, uint32_t sig) noexcept
{
    return rawSyscall3(
        static_cast<uint64_t>(victorios::abi::SyscallNumber::KillTid), targetTid, static_cast<uint64_t>(sig), 0ULL);
}

/// @brief Queue a signal with siginfo code and pid to a target thread.
/// @param targetTid Target thread identifier.
/// @param sig Signal number.
/// @param code Signal info code (si_code).
/// @param pid Sender process identifier (si_pid).
/// @return Zero on success, or negative errno on error.
/// @satisfies VICTORIOS-ABI-001-17
inline int64_t sysSigQueue(uint64_t targetTid, uint32_t sig, int32_t code, uint32_t pid) noexcept
{
    const uint64_t packed = (static_cast<uint64_t>(static_cast<uint32_t>(code)) << 32U) | static_cast<uint64_t>(pid);
    return rawSyscall3(
        static_cast<uint64_t>(victorios::abi::SyscallNumber::SigQueue), targetTid, static_cast<uint64_t>(sig), packed);
}

/// @brief Queue a signal with siginfo code, pid, and payload to a target thread.
/// @param targetTid Target thread identifier.
/// @param sig Signal number.
/// @param code Signal info code (si_code).
/// @param pid Sender process identifier (si_pid).
/// @param value Queued signal payload (`si_value`).
/// @return Zero on success, or negative errno on error.
/// @satisfies VICTORIOS-ABI-001-17
inline int64_t sysSigQueueVal(uint64_t targetTid, uint32_t sig, int32_t code, uint32_t pid, uint64_t value) noexcept
{
    const uint64_t packed = (static_cast<uint64_t>(static_cast<uint32_t>(code)) << 32U) | static_cast<uint64_t>(pid);
    return rawSyscall4(static_cast<uint64_t>(victorios::abi::SyscallNumber::SigQueue), targetTid,
        static_cast<uint64_t>(sig), value, packed);
}

/// @brief Query the mapped byte size of a `MemoryFrame` capability slot.
/// @param capSlot Caller CNode slot index holding a MemoryFrame capability.
/// @return Mapped byte length on success, or negative errno on error.
/// @satisfies VICTORIOS-ABI-001-17
inline int64_t sysQueryFrameSize(uint32_t capSlot) noexcept
{
    return rawSyscall3(static_cast<uint64_t>(victorios::abi::SyscallNumber::QueryFrameSize),
        static_cast<uint64_t>(capSlot), 0ULL, 0ULL);
}

/// @brief Query the physical base address of a writable `MemoryFrame` capability slot.
/// @param capSlot Caller `CNode` slot index holding a writable `MemoryFrame` capability.
/// @return Physical base address on success, or negative errno on error.
/// @satisfies VICTORIOS-ABI-001-17
inline int64_t sysQueryFramePhys(uint32_t capSlot) noexcept
{
    return rawSyscall3(static_cast<uint64_t>(victorios::abi::SyscallNumber::QueryFramePhys),
        static_cast<uint64_t>(capSlot), 0ULL, 0ULL);
}

/// @brief Block the calling thread until `*uaddr != expected` or timeout expires.
/// @param uaddr Canonical 4-byte aligned Ring-3 futex word address.
/// @param expected Expected 32-bit value before blocking.
/// @param timeoutTicks Relative tick timeout, or zero for unbounded wait.
/// @return Zero on wake, `-EAGAIN` on mismatch, `-ETIMEDOUT`, or `-EINTR`.
/// @satisfies VICTORIOS-ABI-001-17
inline int64_t sysFutexWait(const volatile uint32_t* uaddr, uint32_t expected, uint64_t timeoutTicks) noexcept
{
    return rawSyscall3(static_cast<uint64_t>(victorios::abi::SyscallNumber::FutexWait),
        __builtin_bit_cast(uint64_t, uaddr), static_cast<uint64_t>(expected), timeoutTicks);
}

/// @brief Wake up to `maxWake` threads blocked on `uaddr`.
/// @param uaddr Canonical 4-byte aligned Ring-3 futex word address.
/// @param maxWake Maximum number of waiters to wake.
/// @return Number of woken threads, or negative errno on invalid pointer.
/// @satisfies VICTORIOS-ABI-001-17
inline int64_t sysFutexWake(const volatile uint32_t* uaddr, uint64_t maxWake) noexcept
{
    return rawSyscall3(static_cast<uint64_t>(victorios::abi::SyscallNumber::FutexWake),
        __builtin_bit_cast(uint64_t, uaddr), maxWake, 0ULL);
}

/// @brief Futex policy forwarding `ServerLock.hpp` contention paths to kernel futex syscalls.
/// @satisfies VICTORIOS-ABI-001-17
struct ServerFutexPolicy {
    /// @brief Block the calling server worker while `*word == expected`.
    /// @param word Futex word pointer.
    /// @param expected Expected value before blocking.
    static void wait(volatile uint32_t* word, uint32_t expected) noexcept
    {
        // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best-effort notification or hardware register write
        (void)sysFutexWait(word, expected, 0ULL);
    }

    /// @brief Wake up to `count` waiting server workers blocked on `word`.
    /// @param word Futex word pointer.
    /// @param count Maximum waiter count to wake.
    static void wake(volatile uint32_t* word, uint32_t count) noexcept
    {
        // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best-effort notification or hardware register write
        (void)sysFutexWake(word, static_cast<uint64_t>(count));
    }
};

/// @brief Exit only the calling Ring-3 thread without stopping sibling threads.
/// @param exitCode Signed thread exit code.
/// @satisfies VICTORIOS-ABI-001-17
[[noreturn]] inline void sysThreadExit(int64_t exitCode) noexcept
{
    // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best-effort IPC or syscall status ignored
    (void)rawSyscall3(
        static_cast<uint64_t>(victorios::abi::SyscallNumber::ThreadExit), static_cast<uint64_t>(exitCode), 0ULL, 0ULL);
    for (;;) {}
}

/// @brief Query the exit status of a user thread without sending a signal.
/// @param targetTid Target thread identifier.
/// @return Zero while running, `exitCode + 1` after exit, or `-ESRCH`.
/// @satisfies VICTORIOS-ABI-001-18
inline int64_t sysQueryTidExit(uint64_t targetTid) noexcept
{
    return rawSyscall3(static_cast<uint64_t>(victorios::abi::SyscallNumber::KillTid), targetTid, 0ULL, 2ULL);
}

/// @brief Query the parent thread identifier of a user process leader (`posix.elf` only).
/// @param targetTid Candidate child process leader thread identifier.
/// @return Positive parent thread identifier, or negative errno when invalid or unauthorised.
/// @satisfies VICTORIOS-ABI-001-18
inline int64_t sysQueryParentTid(uint64_t targetTid) noexcept
{
    return rawSyscall3(static_cast<uint64_t>(victorios::abi::SyscallNumber::KillTid), targetTid, 0ULL, 3ULL);
}

/// @brief Query the 64-bit `SIG_IGN` disposition mask for a target kernel thread.
/// @param kernelTid Target kernel thread identifier (`0` queries the caller).
/// @param outMask Output bitmask of signals with disposition `SIG_IGN`.
/// @return Zero on success, or negative errno on failure.
/// @satisfies VICTORIOS-ABI-001-18
inline int64_t sysQuerySigIgn(uint64_t kernelTid, uint64_t& outMask) noexcept
{
    return rawSyscall3(static_cast<uint64_t>(victorios::abi::SyscallNumber::SigAction), 0ULL, kernelTid,
        __builtin_bit_cast(uint64_t, &outMask));
}

/// @brief Read one byte from an x86 `IO` port authorised by a capability slot.
/// @param capSlot Caller `CNode` slot index holding a readable `IoPort` capability.
/// @param port 16-bit x86 `IO` port number within the capability bounds.
/// @return Non-negative byte value (`0..255`), or a negative errno code.
/// @satisfies VICTORIOS-ABI-001-18
inline int64_t sysPortReadByte(uint32_t capSlot, uint16_t port) noexcept
{
    return rawSyscall4(static_cast<uint64_t>(victorios::abi::SyscallNumber::PortIo), static_cast<uint64_t>(capSlot),
        static_cast<uint64_t>(port), 0ULL, 0ULL);
}

/// @brief Write one byte to an x86 `IO` port authorised by a capability slot.
/// @param capSlot Caller `CNode` slot index holding a writable `IoPort` capability.
/// @param port 16-bit x86 `IO` port number within the capability bounds.
/// @param value Byte value written to the target port.
/// @return Zero on success, or a negative errno code.
/// @satisfies VICTORIOS-ABI-001-18
inline int64_t sysPortWriteByte(uint32_t capSlot, uint16_t port, uint8_t value) noexcept
{
    return rawSyscall4(static_cast<uint64_t>(victorios::abi::SyscallNumber::PortIo), static_cast<uint64_t>(capSlot),
        static_cast<uint64_t>(port), 1ULL, static_cast<uint64_t>(value));
}

/// @brief Read kernel `CLOCK_REALTIME` seconds and nanoseconds since the POSIX epoch.
/// @param outSec Output wall-clock seconds.
/// @param outNsec Output nanoseconds within the second (`0..999999999`).
/// @return Zero on success, or a negative errno code.
/// @satisfies VICTORIOS-ABI-001-18
inline int64_t sysGetWallClock(int64_t& outSec, int64_t& outNsec) noexcept
{
    return rawSyscall3(static_cast<uint64_t>(victorios::abi::SyscallNumber::WallClock), 0ULL,
        __builtin_bit_cast(uint64_t, &outSec), __builtin_bit_cast(uint64_t, &outNsec));
}

/// @brief Update kernel `CLOCK_REALTIME` wall-clock seconds and nanoseconds.
/// @param sec Non-negative Coordinated Universal Time (`UTC`) epoch seconds.
/// @param nsec Nanoseconds within the second (`0..999999999`).
/// @return Zero on success, or a negative errno code.
/// @satisfies VICTORIOS-ABI-001-18
inline int64_t sysSetWallClock(int64_t sec, int64_t nsec) noexcept
{
    return rawSyscall3(static_cast<uint64_t>(victorios::abi::SyscallNumber::WallClock), 1ULL,
        static_cast<uint64_t>(sec), static_cast<uint64_t>(nsec));
}

/// @brief Block or poll for a hardware Interrupt Request (`IRQ`) on a `CapabilityKind::Irq` slot.
/// @param capSlot Caller `CNode` slot index holding a readable `Irq` capability.
/// @param timeoutTicks Relative tick timeout, or zero for unbounded wait.
/// @param flags Wait option bits (`1` requests non-blocking poll returning `-EAGAIN` when idle).
/// @return Pending interrupt count consumed (`>= 1`), or a negative errno code.
/// @satisfies VICTORIOS-ABI-001-18
inline int64_t sysIrqWait(uint32_t capSlot, uint64_t timeoutTicks, uint64_t flags) noexcept
{
    return rawSyscall3(static_cast<uint64_t>(victorios::abi::SyscallNumber::IrqWait), static_cast<uint64_t>(capSlot),
        timeoutTicks, flags);
}

/// @brief Unmask a `CapabilityKind::Irq` hardware interrupt pin after clearing device status.
/// @param capSlot Caller `CNode` slot index holding a writable `Irq` capability.
/// @return Zero on success, or a negative errno code.
/// @satisfies VICTORIOS-ABI-001-18
inline int64_t sysIrqAck(uint32_t capSlot) noexcept
{
    return rawSyscall3(
        static_cast<uint64_t>(victorios::abi::SyscallNumber::IrqAck), static_cast<uint64_t>(capSlot), 0ULL, 0ULL);
}

/// @brief Read up to `256` random bytes from the kernel `ChaCha20` `CSPRNG`.
/// @param dst Output buffer receiving random bytes.
/// @param len Byte count requested (`<= 256`).
/// @return Zero on success, or a negative errno code.
/// @satisfies VICTORIOS-ABI-001-18
inline int64_t sysGetEntropy(void* dst, size_t len) noexcept
{
    return rawSyscall3(static_cast<uint64_t>(victorios::abi::SyscallNumber::GetEntropy),
        __builtin_bit_cast(uint64_t, dst), static_cast<uint64_t>(len), 0ULL);
}

/// @brief Narrow the calling thread's `pledge` promise mask and capability rights ceiling.
/// @param promiseMask Monotonically narrowed `PledgePromise` bitmask.
/// @param capCeiling Monotonically attenuated capability rights ceiling, or `UINT64_MAX` to keep unchanged.
/// @return Zero on success, or a negative errno code.
/// @satisfies VICTORIOS-ABI-001-19
inline int64_t sysPledge(uint32_t promiseMask, uint64_t capCeiling) noexcept
{
    return rawSyscall3(static_cast<uint64_t>(victorios::abi::SyscallNumber::Pledge), static_cast<uint64_t>(promiseMask),
        capCeiling, 0ULL);
}

/// @brief Weak global stack-protector canary used by freestanding Ring-3 servers.
// misra-cpp23-exempt: MISRA-M23-015 (assume-attribute) - stack-protector ABI requires mutable guard
extern "C" __attribute__((weak)) uint64_t __stack_chk_guard = 0x595E9FBD94FDA766ULL;

/// @brief Weak stack-smashing failure handler for freestanding Ring-3 servers.
/// @satisfies VICTORIOS-ABI-001-19
extern "C" __attribute__((weak, noreturn)) void __stack_chk_fail(void)
{
    static const char kMsg[] = "[VICTORIOS] server stack smashing detected\n";
    // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best-effort notification or hardware register write
    (void)sysWriteDebug(kMsg, sizeof(kMsg) - 1U);
    sysExit(134LL);
}

/// @brief Seed `__stack_chk_guard` from `sysGetEntropy` at server entry.
/// @satisfies VICTORIOS-ABI-001-19
__attribute__((no_stack_protector)) inline void initServerStackGuard() noexcept
{
    uint64_t seed = 0ULL;
    if (sysGetEntropy(&seed, sizeof(seed)) == 0LL) {
        seed &= ~0xFFULL;
        if (seed != 0ULL)
            __stack_chk_guard = seed;
    }
}

} // namespace victorios::user
