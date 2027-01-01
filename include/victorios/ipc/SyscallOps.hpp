#pragma once

#include "victorios/abi/Syscall.hpp"
#include "victorios/ipc/CNode.hpp"
#include "victorios/ipc/Capability.hpp"
#include "victorios/sched/Scheduler.hpp"
#include "victorios/sched/Thread.hpp"

#include <stddef.h>
#include <stdint.h>

/// @brief Pure kernel IPC, capability, futex, and scheduling syscall state transitions.
namespace victorios::ipc {

/// @brief Nanoseconds per second used for absolute realtime timeout conversions.
inline constexpr uint64_t kNsPerSecond = 1000000000ULL;

/// @brief Maximum badge encoded losslessly inside fast-IPC reply-receive registers.
/// @satisfies VICTORIOS-IPC-002-03
inline constexpr uint64_t kMaxFastIpcBadge = 0xFFFFFFFFULL;

/// @brief Add a relative scheduler tick delta to `base` without 64-bit wrap-around.
/// @satisfies VICTORIOS-IPC-002-03
/// @param base Current monotonic tick counter.
/// @param delta Relative tick timeout delta.
/// @return Saturated sum capped at `UINT64_MAX`.
constexpr uint64_t saturatingAddTicks(uint64_t base, uint64_t delta) noexcept
{
    return (delta > (UINT64_MAX - base)) ? UINT64_MAX : (base + delta);
}

/// @brief Outcome of a `CapRevoke` slot operation including optional shared-region cleanup.
/// @satisfies VICTORIOS-IPC-002-01
struct CapRevokeOutcome {
    /// @brief Signed syscall status (`0` on success, or `kErrBadCap`).
    int64_t status { 0LL };
    /// @brief True when the kernel must destroy an owner-backed `MemoryFrame` shared region.
    bool destroySharedRegion { false };
    /// @brief Object identifier of the revoked capability.
    uint64_t sharedObjectId { 0ULL };
};

/// @brief Validate a 64-bit capability slot index, kind, and required rights without 32-bit truncation.
/// @satisfies `VICTORIOS-IPC-002-01`
/// @param rootCNode Caller root `CNode` pointer.
/// @param capSlot Raw 64-bit capability slot index from user space.
/// @param expectedKind Expected capability object kind.
/// @param requiredRights Bitmask of rights required on the capability.
/// @param outErr Output error code (`0`, `kErrBadCap`, or `kErrPermission`).
/// @return Validated capability pointer, or `nullptr` on error.
constexpr const Capability* resolveCapability(const CNode* rootCNode, uint64_t capSlot, CapabilityKind expectedKind,
    uint32_t requiredRights, int64_t& outErr) noexcept
{
    if ((rootCNode == nullptr) || (capSlot >= kCNodeSlots)) {
        outErr = victorios::abi::kErrBadCap;
        return nullptr;
    }
    const Capability* cap = rootCNode->lookup(static_cast<uint32_t>(capSlot));
    if ((cap == nullptr) || (cap->kind != expectedKind)) {
        outErr = victorios::abi::kErrBadCap;
        return nullptr;
    }
    if (!cap->hasRights(requiredRights)) {
        outErr = victorios::abi::kErrPermission;
        return nullptr;
    }
    outErr = 0LL;
    return cap;
}

/// @brief Validate a capability snapshot against an expected object kind and required rights bitmask.
/// @satisfies `VICTORIOS-IPC-002-01`
/// @param cap Capability value snapshot read from a `CNode`.
/// @param expectedKind Expected capability object kind.
/// @param requiredRights Bitmask of rights required on the capability.
/// @return Zero on success, `kErrBadCap`, or `kErrPermission`.
constexpr int64_t validateCapabilitySnapshot(
    const Capability& cap, CapabilityKind expectedKind, uint32_t requiredRights) noexcept
{
    if (!cap.isValid() || (cap.kind != expectedKind))
        return victorios::abi::kErrBadCap;
    if (!cap.hasRights(requiredRights))
        return victorios::abi::kErrPermission;
    return 0LL;
}

/// @brief Expected object kind and required permission mask for capability lookup.
/// @satisfies VICTORIOS-IPC-002-01
struct CapabilityRequirement {
    /// @brief Expected capability object kind.
    CapabilityKind expectedKind { CapabilityKind::Null };
    /// @brief Bitmask of rights required on the capability.
    uint32_t requiredRights { 0U };
};

/// @brief Attempt a lock-free seqlock capability lookup and rights validation.
/// @satisfies `VICTORIOS-IPC-002-01`
/// @param rootCNode Caller root `CNode` pointer.
/// @param capSlot Raw 64-bit capability slot index from user space.
/// @param req Expected object kind and required rights bitmask.
/// @param outCap Output validated capability snapshot on success.
/// @param outErr Output error code (`0`, `kErrBadCap`, or `kErrPermission`).
/// @return True when resolved without contention, or false when caller must fall back to `cnodeLock`.
inline bool tryResolveCapabilitySnapshot(
    const CNode* rootCNode, uint64_t capSlot, CapabilityRequirement req, Capability& outCap, int64_t& outErr) noexcept
{
    if ((rootCNode == nullptr) || (capSlot >= kCNodeSlots)) {
        outCap.reset();
        outErr = victorios::abi::kErrBadCap;
        return true;
    }
    Capability snap {};
    if (!rootCNode->tryReadSlotSnapshot(static_cast<uint32_t>(capSlot), snap))
        return false;
    outErr = validateCapabilitySnapshot(snap, req.expectedKind, req.requiredRights);
    if (outErr == 0LL) {
        outCap.copyFrom(snap);
    } else {
        outCap.reset();
    }
    return true;
}

/// @brief Mint a derived capability with bounds-checked 64-bit source and destination slot indices.
/// @satisfies `VICTORIOS-IPC-002-01`
/// @param rootCNode Caller root `CNode` pointer.
/// @param srcSlot Raw 64-bit source capability slot index.
/// @param dstSlot Raw 64-bit destination capability slot index.
/// @param rightsMask Bitmask restricting permissions in the minted capability.
/// @param badge Optional initial sender badge when the source badge is zero.
/// @return Zero on success, `kErrBadCap`, or `kErrInvalidArg`.
// misra-cpp23-exempt: MISRA-M23-020 (constexpr-cpp23) - mutates CNode seqlock via atomic builtin
inline int64_t mintCapabilitySlot(
    CNode* rootCNode, uint64_t srcSlot, uint64_t dstSlot, uint32_t rightsMask, uint64_t badge) noexcept
{
    if (rootCNode == nullptr)
        return victorios::abi::kErrBadCap;
    if ((srcSlot >= kCNodeSlots) || (dstSlot >= kCNodeSlots) || (badge > kMaxFastIpcBadge))
        return victorios::abi::kErrInvalidArg;
    return rootCNode->mint(
               static_cast<uint32_t>(dstSlot), *rootCNode, static_cast<uint32_t>(srcSlot), rightsMask, badge)
        ? 0LL
        : victorios::abi::kErrInvalidArg;
}

/// @brief Revoke a bounds-checked capability slot and report whether the kernel must destroy an owner-backed shared
/// region.
/// @satisfies `VICTORIOS-IPC-002-01`
/// @param rootCNode Caller root `CNode` pointer.
/// @param capSlot Raw 64-bit capability slot index to revoke.
/// @return Revoke status and shared-region destruction metadata.
// misra-cpp23-exempt: MISRA-M23-020 (constexpr-cpp23) - mutates CNode seqlock via atomic builtin
inline CapRevokeOutcome revokeCapabilitySlot(CNode* rootCNode, uint64_t capSlot) noexcept
{
    if ((rootCNode == nullptr) || (capSlot >= kCNodeSlots))
        return CapRevokeOutcome { victorios::abi::kErrBadCap, false, 0ULL };
    const uint32_t slot   = static_cast<uint32_t>(capSlot);
    const Capability* cap = rootCNode->lookup(slot);
    if (cap == nullptr)
        return CapRevokeOutcome { victorios::abi::kErrBadCap, false, 0ULL };
    const Capability oldCap = *cap;
    (void)rootCNode->revoke(slot);
    const bool isSharedObj   = oldCap.objectId >= 0x10000000ULL;
    const bool legacyOwner   = oldCap.hasRights(kRightGrant) && (oldCap.badge == 0ULL);
    const bool destroyShared = (oldCap.kind == CapabilityKind::MemoryFrame) && (isSharedObj || legacyOwner);
    return CapRevokeOutcome { 0LL, destroyShared, oldCap.objectId };
}

/// @brief Pack a register-only fast-path `IpcMessage` from `frame` with capability grants disabled.
/// @satisfies `VICTORIOS-IPC-002-01`
/// @param frame Saved syscall register frame holding label and four inline registers.
/// @return Packed `IpcMessage` with invalid capability transfer slots.
constexpr IpcMessage packFastIpcMessage(const victorios::abi::SyscallFrame& frame) noexcept
{
    IpcMessage msg {};
    msg.label           = frame.arg1;
    msg.regs[0]         = frame.arg2;
    msg.regs[1]         = frame.arg3;
    msg.regs[2]         = frame.arg4;
    msg.regs[3]         = frame.arg5;
    msg.transferCapSlot = kInvalidCapSlot;
    msg.recvCapSlot     = kInvalidCapSlot;
    return msg;
}

/// @brief Unpack a fast-path `IpcCallFast` reply into `frame` output registers.
/// @satisfies `VICTORIOS-IPC-002-01`
/// @param reply Completed reply message from the server.
/// @param frame Saved syscall register frame updated in place.
constexpr void unpackFastCallReply(const IpcMessage& reply, victorios::abi::SyscallFrame& frame) noexcept
{
    frame.arg1 = reply.label;
    frame.arg2 = reply.regs[0];
    frame.arg3 = reply.regs[1];
    frame.arg4 = reply.regs[2];
    frame.arg5 = reply.regs[3];
}

/// @brief Unpack a fast-path `IpcReplyRecvFast` received request into `frame` output registers.
/// @satisfies `VICTORIOS-IPC-002-02`
/// @param msg Received request message.
/// @param frame Saved syscall register frame updated in place.
constexpr void unpackFastReplyRecvRequest(const IpcMessage& msg, victorios::abi::SyscallFrame& frame) noexcept
{
    frame.arg0 = (msg.badge << 32U) | (msg.label & 0xFFFFFFFFULL);
    frame.arg1 = (msg.senderTgid << 32U) | (msg.senderTid & 0xFFFFFFFFULL);
    frame.arg2 = msg.regs[0];
    frame.arg3 = msg.regs[1];
    frame.arg4 = msg.regs[2];
    frame.arg5 = msg.regs[3];
}

/// @brief Validate an `IoPort` capability, port range, direction flag, and read/write right.
/// @satisfies `VICTORIOS-IPC-002-02`
/// @param rootCNode Caller root `CNode` pointer.
/// @param capSlot Raw 64-bit capability slot index.
/// @param rawPort Raw 64-bit x86 `IO` port number.
/// @param isWrite Direction flag (`0` for read, `1` for write).
/// @param outPort Output validated 16-bit port number.
/// @return Zero on success, `kErrBadCap`, `kErrInvalidArg`, or `kErrPermission`.
constexpr int64_t validatePortIoCap(
    const CNode* rootCNode, uint64_t capSlot, uint64_t rawPort, uint64_t isWrite, uint16_t& outPort) noexcept
{
    outPort               = 0U;
    int64_t capErr        = victorios::abi::kErrBadCap;
    const Capability* cap = resolveCapability(rootCNode, capSlot, CapabilityKind::IoPort, 0U, capErr);
    if (cap == nullptr)
        return capErr;
    if ((rawPort > 0xFFFFULL) || ((isWrite != 0ULL) && (isWrite != 1ULL)))
        return victorios::abi::kErrInvalidArg;
    const uint16_t port = static_cast<uint16_t>(rawPort);
    if (!ioPortRangeContains(cap->objectId, port))
        return victorios::abi::kErrPermission;
    const uint32_t requiredRight = (isWrite == 0ULL) ? kRightRead : kRightWrite;
    if (!cap->hasRights(requiredRight))
        return victorios::abi::kErrPermission;
    outPort = port;
    return 0LL;
}

/// @brief Validate an `Irq` capability and decode its bounded Global System Interrupt (`GSI`) number.
/// @satisfies `VICTORIOS-IPC-002-02`
/// @param rootCNode Caller root `CNode` pointer.
/// @param capSlot Raw 64-bit capability slot index.
/// @param requiredRight Required capability right (`kRightRead` or `kRightWrite`).
/// @param maxIrqs Exclusive upper bound on valid `GSI` numbers.
/// @param outGsi Output decoded `GSI` number.
/// @return Zero on success, `kErrBadCap`, `kErrPermission`, or `kErrInvalidArg`.
constexpr int64_t validateIrqCapGsi(
    const CNode* rootCNode, uint64_t capSlot, uint32_t requiredRight, uint32_t maxIrqs, uint32_t& outGsi) noexcept
{
    outGsi                = 0U;
    int64_t capErr        = victorios::abi::kErrBadCap;
    const Capability* cap = resolveCapability(rootCNode, capSlot, CapabilityKind::Irq, requiredRight, capErr);
    if (cap == nullptr)
        return capErr;
    outGsi = decodeIrqGsi(cap->objectId);
    return outGsi < maxIrqs ? 0LL : victorios::abi::kErrInvalidArg;
}

/// @brief Compute remaining positive monotonic ticks until `absRealNs` without 64-bit overflow.
/// @satisfies `VICTORIOS-IPC-002-02`
/// @param absRealNs Target absolute `CLOCK_REALTIME` deadline in nanoseconds.
/// @param rtSec Current `CLOCK_REALTIME` seconds.
/// @param rtNsec Current `CLOCK_REALTIME` nanoseconds (`0..999999999`).
/// @return Positive tick count (`>= 1`).
constexpr uint64_t computeAbsRealRemainingTicks(uint64_t absRealNs, int64_t rtSec, int64_t rtNsec) noexcept
{
    const uint64_t secU = rtSec > 0LL ? static_cast<uint64_t>(rtSec) : 0ULL;
    const uint64_t nsecU
        = ((rtNsec > 0LL) && (static_cast<uint64_t>(rtNsec) < kNsPerSecond)) ? static_cast<uint64_t>(rtNsec) : 0ULL;
    if (secU > (UINT64_MAX - nsecU) / kNsPerSecond)
        return 1ULL;
    const uint64_t rtNowNs = secU * kNsPerSecond + nsecU;
    if (absRealNs <= rtNowNs)
        return 1ULL;
    const uint64_t remNs = absRealNs - rtNowNs;
    const uint64_t whole = remNs / victorios::abi::kNsPerTick;
    const uint64_t extra = (remNs % victorios::abi::kNsPerTick) != 0ULL ? 1ULL : 0ULL;
    return whole + extra;
}

/// @brief Select the highest-priority blocked futex waiter on `phys`, breaking ties by First-In, First-Out (`FIFO`)
/// sequence.
/// @satisfies `VICTORIOS-IPC-002-02`
/// @param scheduler Active scheduler containing thread control blocks.
/// @param phys Physical futex key address.
/// @return Highest-priority blocked waiter pointer, or `nullptr` when none wait on `phys`.
inline victorios::sched::ThreadControlBlock* selectBestFutexWaiter(
    victorios::sched::Scheduler& scheduler, uint64_t phys) noexcept
{
    victorios::sched::ThreadControlBlock* best = nullptr;
    int32_t bestPrio                           = -1;
    const size_t count                         = scheduler.threadCount();
    for (size_t i = 0U; i < count; ++i) {
        victorios::sched::ThreadControlBlock* t = scheduler.threadAt(i);
        if ((t == nullptr) || (t->state != victorios::sched::ThreadState::Blocked) || (t->futexKey != phys))
            continue;
        const int32_t p = t->schedPriority;
        if ((best == nullptr) || (p > bestPrio) || ((p == bestPrio) && (t->futexEnqueueSeq < best->futexEnqueueSeq))) {
            best     = t;
            bestPrio = p;
        }
    }
    return best;
}

/// @brief Select the next runnable thread after an IPC block, preferring direct handoff to `woken`.
/// @satisfies `VICTORIOS-IPC-002-02`
/// @param scheduler Active scheduler instance.
/// @param cpuId Executing logical `CPU` index.
/// @param cur Outgoing blocked thread.
/// @param woken Optional peer thread woken by the IPC rendezvous.
/// @param outHandedOff Output flag set true when direct handoff succeeded.
/// @return Selected next thread pointer.
inline victorios::sched::ThreadControlBlock* selectHandoffNext(victorios::sched::Scheduler& scheduler, uint32_t cpuId,
    victorios::sched::ThreadControlBlock* cur, victorios::sched::ThreadControlBlock* woken, bool& outHandedOff) noexcept
{
    outHandedOff = false;
    if ((woken != nullptr) && scheduler.directHandoff(cpuId, cur, woken)) {
        outHandedOff = true;
        return woken;
    }
    if (woken != nullptr)
        (void)scheduler.wakeThreadDirect(woken);
    return scheduler.scheduleNextForCpu(cpuId, false, woken);
}

/// @brief Validate `SchedSetPolicy` policy, priority range, and real-time authorisation.
/// @satisfies `VICTORIOS-IPC-002-02`
/// @param policy Requested scheduling policy identifier.
/// @param prio Requested scheduling priority.
/// @param isPosixServer True when the caller is the authoritative `posix.elf` server.
/// @return Zero on success, `kErrInvalidArg`, or `kErrPerm`.
constexpr int64_t validateSchedSetPolicyArgs(int32_t policy, int32_t prio, bool isPosixServer) noexcept
{
    const bool validPolicy = (policy == victorios::sched::kSchedOther) || (policy == victorios::sched::kSchedFifo)
        || (policy == victorios::sched::kSchedRr) || (policy == victorios::sched::kSchedSporadic);
    if (!validPolicy || (prio < 0) || (prio > victorios::sched::kSchedPriorityMax))
        return victorios::abi::kErrInvalidArg;
    if ((policy != victorios::sched::kSchedOther) && !isPosixServer)
        return victorios::abi::kErrPerm;
    return 0LL;
}

} // namespace victorios::ipc
