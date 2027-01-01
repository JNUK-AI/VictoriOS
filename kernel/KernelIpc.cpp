#include "KernelDeclarations.hpp"

namespace victorios::kernel {

/// @brief Look up and validate an Endpoint capability inside the current thread CNode.
/// @satisfies VICTORIOS-IPC-001-06
const victorios::ipc::Capability* resolveEndpointCap(const victorios::sched::ThreadControlBlock* cur, uint64_t capSlot,
    uint32_t requiredRights, int64_t& outErr) noexcept
{
    return victorios::ipc::resolveCapability(cur != nullptr ? victorios::ipc::asCNode(cur->rootCNode) : nullptr,
        capSlot, victorios::ipc::CapabilityKind::Endpoint, requiredRights, outErr);
}

/// @brief Look up, validate, and copy a capability via seqlock with `cnodeLock` fallback.
/// @satisfies VICTORIOS-IPC-001-06
int64_t resolveCapabilityCopy(const victorios::ipc::CNode* rootCNode, uint64_t capSlot,
    victorios::ipc::CapabilityKind expectedKind, uint32_t requiredRights, victorios::ipc::Capability& outCap) noexcept
{
    int64_t outErr = victorios::abi::kErrBadCap;
    if (victorios::ipc::tryResolveCapabilitySnapshot(rootCNode, capSlot,
            victorios::ipc::CapabilityRequirement { expectedKind, requiredRights }, outCap, outErr)) {
        return outErr;
    }
    victorios::smp::ScopedLockGuard cnodeGuard(kernelState().cnodeLock);
    const victorios::ipc::Capability* cap
        = victorios::ipc::resolveCapability(rootCNode, capSlot, expectedKind, requiredRights, outErr);
    if (cap == nullptr) {
        outCap = victorios::ipc::Capability {};
        return outErr;
    }
    outCap = *cap;
    return 0LL;
}

/// @brief Look up, validate, and copy a capability with `IF=0`, using seqlock before `cnodeLock`.
/// @param rootCNode Target capability table pointer.
/// @param capSlot Raw 64-bit capability slot index.
/// @param expectedKind Expected capability object kind.
/// @param requiredRights Bitmask of required capability rights.
/// @param outCap Output capability snapshot copied safely.
/// @return Zero on success, or negative kernel errno (`kErrBadCap` or `kErrPermission`).
/// @satisfies VICTORIOS-IPC-001-06
static int64_t resolveCapabilityCopyPreDisabled(const victorios::ipc::CNode* rootCNode, uint64_t capSlot,
    victorios::ipc::CapabilityKind expectedKind, uint32_t requiredRights, victorios::ipc::Capability& outCap) noexcept
{
    int64_t outErr = victorios::abi::kErrBadCap;
    if (victorios::ipc::tryResolveCapabilitySnapshot(rootCNode, capSlot,
            victorios::ipc::CapabilityRequirement { expectedKind, requiredRights }, outCap, outErr)) {
        return outErr;
    }
    victorios::smp::ScopedPreDisabledLockGuard cnodeGuard(kernelState().cnodeLock);
    const victorios::ipc::Capability* cap
        = victorios::ipc::resolveCapability(rootCNode, capSlot, expectedKind, requiredRights, outErr);
    if (cap == nullptr) {
        outCap = victorios::ipc::Capability {};
        return outErr;
    }
    outCap = *cap;
    return 0LL;
}

/// @brief Select the next runnable thread using direct handoff to `woken` when possible (caller holds `schedLock`).
/// @param cpuId Executing logical CPU index.
/// @param cur Outgoing blocked thread.
/// @param woken Optional thread woken by the IPC operation.
/// @param outHandedOff Output flag set true when direct handoff succeeded.
/// @return Selected next thread pointer.
/// @satisfies VICTORIOS-IPC-001-06
victorios::sched::ThreadControlBlock* selectHandoffNextUnlocked(uint32_t cpuId,
    victorios::sched::ThreadControlBlock* cur, victorios::sched::ThreadControlBlock* woken, bool& outHandedOff) noexcept
{
    return victorios::ipc::selectHandoffNext(kernelState().scheduler, cpuId, cur, woken, outHandedOff);
}

/// @brief Complete an IPC direct-handoff or peer-CPU wakeup with `IF=0` after releasing locks.
/// @param cur Outgoing thread.
/// @param woken Optional woken peer thread.
/// @param nextThread Selected next thread to switch to.
/// @param handedOff True when `nextThread` was directly handed off.
/// @satisfies VICTORIOS-IPC-001-06
void completeIpcHandoffPreDisabled(victorios::sched::ThreadControlBlock* cur,
    const victorios::sched::ThreadControlBlock* woken, victorios::sched::ThreadControlBlock* nextThread,
    bool handedOff) noexcept
{
    if (!handedOff && (woken != nullptr) && (woken != nextThread)) {
        kickIdleCpuForThread(woken);
    }
    if ((nextThread != nullptr) && (nextThread != cur)) {
        switchToThreadPreDisabled(cur, nextThread);
    }
}

/// @brief Unlink `cur` under `IF=0` on a spurious wake with pending IPC pointers.
/// @param cur Active thread returning from `switchToThreadPreDisabled`.
/// @param epIdx Endpoint index involved in the IPC operation.
/// @return True when the thread was still pending and unlinked (caller must return `kErrIntr`).
/// @satisfies VICTORIOS-IPC-001-06
bool unlinkIfSpuriousIpcWakePreDisabled(victorios::sched::ThreadControlBlock* cur, size_t epIdx) noexcept
{
    if (!cur->waitingForReply && (cur->pendingIpc == nullptr) && (cur->pendingSend == nullptr)) {
        return false;
    }
    KernelState& st = kernelState();
    victorios::smp::ScopedPreDisabledLockGuard epGuard(st.endpointLocks[epIdx]);
    victorios::smp::ScopedPreDisabledLockGuard schedGuard(st.schedLock);
    victorios::ipc::Endpoint* ep = st.objectTable.endpointAt(epIdx);
    if (ep != nullptr) {
        (void)ep->unlinkThread(cur);
    }
    cur->waitingForReply = false;
    cur->pendingIpc      = nullptr;
    cur->pendingSend     = nullptr;
    return true;
}

/// @brief Unlink `cur` if it woke spuriously while still holding stack IPC pointers.
/// @param cur Active thread returning from `switchToThread`.
/// @param epIdx Endpoint index involved in the IPC operation.
/// @return True when the thread was still pending and unlinked (caller must return `kErrIntr`).
/// @satisfies VICTORIOS-IPC-001-06
bool unlinkIfSpuriousIpcWake(victorios::sched::ThreadControlBlock* cur, size_t epIdx) noexcept
{
    if (!cur->waitingForReply && (cur->pendingIpc == nullptr) && (cur->pendingSend == nullptr)) {
        return false;
    }
    const uint64_t savedIrq = X86IrqPolicy::saveAndDisable();
    const bool unlinked     = unlinkIfSpuriousIpcWakePreDisabled(cur, epIdx);
    X86IrqPolicy::restore(savedIrq);
    return unlinked;
}

/// @brief Execute a synchronous `Endpoint::call` with `IF=0` and direct-handoff scheduling.
/// @param cur Active caller thread.
/// @param cap Validated endpoint capability snapshot.
/// @param reqCopy Request message payload.
/// @param kernelReply Output reply message payload.
/// @param allowGrant True when capability transfer is permitted.
/// @return Zero on completed reply, or negative kernel errno.
/// @satisfies VICTORIOS-IPC-001-06
int64_t executeIpcCallPreDisabled(victorios::sched::ThreadControlBlock* cur, const victorios::ipc::Capability& cap,
    const victorios::ipc::IpcMessage& reqCopy, victorios::ipc::IpcMessage& kernelReply, bool allowGrant) noexcept
{
    KernelState& st    = kernelState();
    const size_t epIdx = st.objectTable.findEndpointIndex(cap.objectId);
    if (epIdx >= victorios::ipc::kMaxEndpoints) {
        return victorios::abi::kErrBadCap;
    }
    victorios::ipc::IpcResult res                       = victorios::ipc::IpcResult::InvalidArg;
    victorios::sched::ThreadControlBlock* wokenReceiver = nullptr;
    victorios::sched::ThreadControlBlock* nextThread    = nullptr;
    bool handedOff                                      = false;
    const uint32_t cpuId                                = currentCpuId();

    const bool needsCnode = allowGrant && (reqCopy.transferCapSlot != victorios::ipc::kInvalidCapSlot);
    {
        victorios::smp::ScopedPreDisabledLockGuard epGuard(st.endpointLocks[epIdx]);
        victorios::smp::ScopedPreDisabledLockGuard schedGuard(st.schedLock);
        victorios::smp::OptionalPreDisabledLockGuard cnodeGuard(st.cnodeLock, needsCnode);
        victorios::ipc::Endpoint* ep = st.objectTable.endpointAt(epIdx);
        if (ep == nullptr) {
            return victorios::abi::kErrBadCap;
        }
        const victorios::ipc::IpcCallOptions callOpts {
            .senderBadge      = cap.badge,
            .canGrant         = allowGrant && cap.hasRights(victorios::ipc::kRightGrant),
            .callerCpuId      = cpuId,
            .deferWake        = true,
            .outWokenReceiver = &wokenReceiver,
        };
        res = ep->call(cur, reqCopy, kernelReply, callOpts, st.scheduler);
        if (res == victorios::ipc::IpcResult::Blocked) {
            nextThread = selectHandoffNextUnlocked(cpuId, cur, wokenReceiver, handedOff);
        }
    }
    if (res != victorios::ipc::IpcResult::Blocked) {
        return mapIpcError(res);
    }
    completeIpcHandoffPreDisabled(cur, wokenReceiver, nextThread, handedOff);
    if (cur->ipcPeerExited) {
        cur->ipcPeerExited = false;
        return victorios::abi::kErrPipe;
    }
    if (unlinkIfSpuriousIpcWakePreDisabled(cur, epIdx)) {
        return victorios::abi::kErrIntr;
    }
    return 0LL;
}

/// @brief Execute a synchronous `Endpoint::call` with direct-handoff scheduling.
/// @param cur Active caller thread.
/// @param cap Validated endpoint capability snapshot.
/// @param reqCopy Request message payload.
/// @param kernelReply Output reply message payload.
/// @param allowGrant True when capability transfer is permitted.
/// @return Zero on completed reply, or negative kernel errno.
/// @satisfies VICTORIOS-IPC-001-06
int64_t executeIpcCall(victorios::sched::ThreadControlBlock* cur, const victorios::ipc::Capability& cap,
    const victorios::ipc::IpcMessage& reqCopy, victorios::ipc::IpcMessage& kernelReply, bool allowGrant) noexcept
{
    if (isVotedFrontDoorEndpoint(cap.objectId)) {
        return executeVotedIpcCall(cur, cap, reqCopy, kernelReply);
    }
    if (isVotedVfsFrontDoorEndpoint(cap.objectId)) {
        return executeVotedVfsCall(cur, cap, reqCopy, kernelReply, allowGrant);
    }
    if (isVotedVfsOutboundProxyEndpoint(cap.objectId)) {
        return executeVotedVfsOutboundCall(cur, cap, reqCopy, kernelReply, allowGrant);
    }
    if (isVotedPosixFrontDoorEndpoint(cap.objectId)) {
        return executeVotedPosixCall(cur, cap, reqCopy, kernelReply, allowGrant);
    }
    if (isVotedPosixOutboundProxyEndpoint(cap.objectId)) {
        return executeVotedPosixOutboundCall(cur, cap, reqCopy, kernelReply, allowGrant);
    }
    const uint64_t savedIrq = X86IrqPolicy::saveAndDisable();
    const int64_t rc        = executeIpcCallPreDisabled(cur, cap, reqCopy, kernelReply, allowGrant);
    X86IrqPolicy::restore(savedIrq);
    return rc;
}

/// @brief Finish a blocked `Endpoint::reply`+`receive` wait and classify timeout vs. interrupt.
/// @param cur Outgoing server thread.
/// @param epIdx Endpoint index being waited on.
/// @return Zero on delivered message, `kErrTimedOut`, or `kErrIntr`.
/// @satisfies VICTORIOS-IPC-001-09
static int64_t finalizeBlockedReplyRecv(victorios::sched::ThreadControlBlock* cur, size_t epIdx) noexcept
{
    cur->sleepDeadlineTick = 0ULL;
    if (unlinkIfSpuriousIpcWakePreDisabled(cur, epIdx)) {
        const bool timedOut = cur->wakeTimedOut;
        cur->wakeTimedOut   = false;
        return timedOut ? victorios::abi::kErrTimedOut : victorios::abi::kErrIntr;
    }
    cur->wakeTimedOut = false;
    return 0LL;
}

/// @brief Execute a combined `Endpoint::reply` and `Endpoint::receive` with `IF=0` and direct handoff.
/// @param cur Active server thread.
/// @param cap Validated endpoint capability snapshot.
/// @param replyCopy Reply message payload.
/// @param kernelMsg Output next received request message.
/// @param timeoutTicks Optional receive deadline in scheduler ticks (`0` blocks indefinitely).
/// @return Zero on success, or negative kernel errno.
/// @satisfies VICTORIOS-IPC-001-06
int64_t executeIpcReplyRecvPreDisabled(victorios::sched::ThreadControlBlock* cur, const victorios::ipc::Capability& cap,
    const victorios::ipc::IpcMessage& replyCopy, victorios::ipc::IpcMessage& kernelMsg,
    uint64_t timeoutTicks = 0ULL) noexcept
{
    KernelState& st    = kernelState();
    const size_t epIdx = st.objectTable.findEndpointIndex(cap.objectId);
    if (epIdx >= victorios::ipc::kMaxEndpoints) {
        return victorios::abi::kErrBadCap;
    }
    victorios::ipc::IpcResult res                     = victorios::ipc::IpcResult::InvalidArg;
    victorios::sched::ThreadControlBlock* wokenCaller = nullptr;
    victorios::sched::ThreadControlBlock* nextThread  = nullptr;
    bool handedOff                                    = false;
    const uint32_t cpuId                              = currentCpuId();
    {
        victorios::smp::ScopedPreDisabledLockGuard epGuard(st.endpointLocks[epIdx]);
        victorios::smp::ScopedPreDisabledLockGuard schedGuard(st.schedLock);
        victorios::ipc::Endpoint* ep = st.objectTable.endpointAt(epIdx);
        if (ep == nullptr) {
            return victorios::abi::kErrBadCap;
        }
        const bool needsCnode
            = (replyCopy.transferCapSlot != victorios::ipc::kInvalidCapSlot) || ep->frontSenderHasCapGrant();
        victorios::smp::OptionalPreDisabledLockGuard cnodeGuard(st.cnodeLock, needsCnode);
        const victorios::ipc::IpcResult replyRes
            = victorios::ipc::Endpoint::reply(cur, replyCopy, st.scheduler, &wokenCaller, true);
        if ((replyRes != victorios::ipc::IpcResult::Delivered) && (replyRes != victorios::ipc::IpcResult::NoWaiter)) {
            return mapIpcError(replyRes);
        }
        res = ep->receive(cur, kernelMsg, st.scheduler);
        if (res == victorios::ipc::IpcResult::Blocked) {
            cur->wakeTimedOut      = false;
            cur->sleepDeadlineTick = timeoutTicks > 0ULL
                ? victorios::ipc::saturatingAddTicks(__atomic_load_n(&st.timerTicks, __ATOMIC_RELAXED), timeoutTicks)
                : 0ULL;
            nextThread             = selectHandoffNextUnlocked(cpuId, cur, wokenCaller, handedOff);
        } else if (wokenCaller != nullptr) {
            (void)st.scheduler.wakeThreadDirect(wokenCaller);
        }
        // else: intentionally unhandled
    }
    if (res == victorios::ipc::IpcResult::Blocked) {
        completeIpcHandoffPreDisabled(cur, wokenCaller, nextThread, handedOff);
        return finalizeBlockedReplyRecv(cur, epIdx);
    }
    if (wokenCaller != nullptr) {
        kickIdleCpuForThread(wokenCaller);
    }
    return res == victorios::ipc::IpcResult::Delivered ? 0LL : mapIpcError(res);
}

/// @brief Execute a combined `Endpoint::reply` and `Endpoint::receive` with direct handoff.
/// @param cur Active server thread.
/// @param cap Validated endpoint capability snapshot.
/// @param replyCopy Reply message payload.
/// @param kernelMsg Output next received request message.
/// @param timeoutTicks Optional receive deadline in scheduler ticks (`0` blocks indefinitely).
/// @return Zero on success, or negative kernel errno.
/// @satisfies VICTORIOS-IPC-001-08
int64_t executeIpcReplyRecv(victorios::sched::ThreadControlBlock* cur, const victorios::ipc::Capability& cap,
    const victorios::ipc::IpcMessage& replyCopy, victorios::ipc::IpcMessage& kernelMsg,
    uint64_t timeoutTicks = 0ULL) noexcept
{
    const uint64_t savedIrq = X86IrqPolicy::saveAndDisable();
    const int64_t rc        = executeIpcReplyRecvPreDisabled(cur, cap, replyCopy, kernelMsg, timeoutTicks);
    X86IrqPolicy::restore(savedIrq);
    return rc;
}

/// @brief Notify peer CPUs or switch away after an `Endpoint::send` operation.
/// @param cur Outgoing caller thread.
/// @param res Result returned by `Endpoint::send`.
/// @param nextThread Optional next thread when `res == Blocked`.
/// @satisfies VICTORIOS-IPC-001-08
void finishIpcSend(victorios::sched::ThreadControlBlock* cur, victorios::ipc::IpcResult res,
    victorios::sched::ThreadControlBlock* nextThread) noexcept
{
    KernelState& st = kernelState();
    if (res == victorios::ipc::IpcResult::Delivered) {
        kickIdleCpuForThread(nullptr);
        if ((currentCpuId() != 0U) && (__atomic_load_n(&st.apCpuIdle[0], __ATOMIC_ACQUIRE) != 0U)) {
            st.lapic.sendFixedIpi(st.cpuLapicIds[0], victorios::arch::x86_64::kVectorIpiReschedule);
        }
    }
    if ((nextThread != nullptr) && (nextThread != cur)) {
        switchToThread(cur, nextThread);
    }
}

/// @brief Handle `SyscallNumber::IpcSend`.
/// @param cur Active caller thread.
/// @param frame Saved syscall register frame.
/// @return Zero on success, or negative kernel errno.
/// @satisfies VICTORIOS-IPC-001-08
int64_t handleIpcSend(victorios::sched::ThreadControlBlock* cur, const victorios::abi::SyscallFrame* frame) noexcept
{
    victorios::ipc::Capability cap {};
    const int64_t capErr = resolveCapabilityCopy(cur != nullptr ? victorios::ipc::asCNode(cur->rootCNode) : nullptr,
        frame->arg0, victorios::ipc::CapabilityKind::Endpoint, victorios::ipc::kRightWrite, cap);
    if (capErr != 0LL) {
        return capErr;
    }
    victorios::ipc::IpcMessage msgCopy {};
    if (!victorios::abi::isValidUserBuffer(frame->arg1, sizeof(msgCopy)) || !copyFromUserObj(msgCopy, frame->arg1)) {
        return victorios::abi::kErrFault;
    }
    KernelState& st    = kernelState();
    const size_t epIdx = st.objectTable.findEndpointIndex(cap.objectId);
    if (epIdx >= victorios::ipc::kMaxEndpoints) {
        return victorios::abi::kErrBadCap;
    }
    victorios::ipc::IpcResult res                    = victorios::ipc::IpcResult::InvalidArg;
    victorios::sched::ThreadControlBlock* nextThread = nullptr;
    const uint64_t savedIrq                          = X86IrqPolicy::saveAndDisable();
    victorios::types::ScopeExit irqRestore([savedIrq]() noexcept { X86IrqPolicy::restore(savedIrq); });
    {
        victorios::smp::ScopedPreDisabledLockGuard epGuard(st.endpointLocks[epIdx]);
        victorios::smp::ScopedPreDisabledLockGuard schedGuard(st.schedLock);
        victorios::smp::OptionalPreDisabledLockGuard cnodeGuard(
            st.cnodeLock, msgCopy.transferCapSlot != victorios::ipc::kInvalidCapSlot);
        victorios::ipc::Endpoint* ep = st.objectTable.endpointAt(epIdx);
        if (ep == nullptr) {
            return victorios::abi::kErrBadCap;
        }
        const victorios::ipc::IpcSendOptions sendOpts {
            .senderBadge = cap.badge,
            .canGrant    = cap.hasRights(victorios::ipc::kRightGrant),
            .callerCpuId = currentCpuId(),
        };
        res = ep->send(cur, msgCopy, sendOpts, st.scheduler);
        if (res == victorios::ipc::IpcResult::Blocked) {
            nextThread = st.scheduler.scheduleNextForCpu(currentCpuId(), false);
        }
    }
    finishIpcSend(cur, res, nextThread);
    if ((res == victorios::ipc::IpcResult::Blocked) && unlinkIfSpuriousIpcWake(cur, epIdx)) {
        return victorios::abi::kErrIntr;
    }
    return mapIpcError(res);
}

/// @brief Perform the locked receive step and context switch when blocking.
/// @param cur Active receiver thread.
/// @param epIdx Endpoint index resolved from capability.
/// @param kernelMsg Output received message buffer.
/// @param timeoutTicks Optional receive deadline in scheduler ticks (`0` blocks indefinitely).
/// @return Receive result code or negative kernel errno status marker.
/// @satisfies VICTORIOS-IPC-001-08
victorios::ipc::IpcResult performLockedIpcReceive(victorios::sched::ThreadControlBlock* cur, size_t epIdx,
    victorios::ipc::IpcMessage& kernelMsg, uint64_t timeoutTicks) noexcept
{
    KernelState& st                                  = kernelState();
    victorios::ipc::IpcResult res                    = victorios::ipc::IpcResult::InvalidArg;
    victorios::sched::ThreadControlBlock* nextThread = nullptr;
    const uint64_t savedIrq                          = X86IrqPolicy::saveAndDisable();
    victorios::types::ScopeExit irqRestore([savedIrq]() noexcept { X86IrqPolicy::restore(savedIrq); });
    {
        victorios::smp::ScopedPreDisabledLockGuard epGuard(st.endpointLocks[epIdx]);
        victorios::smp::ScopedPreDisabledLockGuard schedGuard(st.schedLock);
        victorios::ipc::Endpoint* ep = st.objectTable.endpointAt(epIdx);
        if (ep == nullptr) {
            return victorios::ipc::IpcResult::InvalidArg;
        }
        victorios::smp::OptionalPreDisabledLockGuard cnodeGuard(st.cnodeLock, ep->frontSenderHasCapGrant());
        res = ep->receive(cur, kernelMsg, st.scheduler);
        if (res == victorios::ipc::IpcResult::Blocked) {
            cur->wakeTimedOut      = false;
            cur->sleepDeadlineTick = timeoutTicks > 0ULL
                ? victorios::ipc::saturatingAddTicks(__atomic_load_n(&st.timerTicks, __ATOMIC_RELAXED), timeoutTicks)
                : 0ULL;
            nextThread             = st.scheduler.scheduleNextForCpu(currentCpuId(), false);
        }
    }
    if ((res == victorios::ipc::IpcResult::Blocked) && (nextThread != nullptr) && (nextThread != cur)) {
        switchToThreadPreDisabled(cur, nextThread);
    }
    cur->sleepDeadlineTick = 0ULL;
    return res;
}

/// @brief Handle `SyscallNumber::IpcReceive`.
/// @param cur Active receiver thread.
/// @param frame Saved syscall register frame.
/// @return Zero on success, or negative kernel errno.
/// @satisfies VICTORIOS-IPC-001-08
int64_t handleIpcReceive(victorios::sched::ThreadControlBlock* cur, const victorios::abi::SyscallFrame* frame) noexcept
{
    if (!victorios::abi::isValidUserBuffer(frame->arg1, sizeof(victorios::ipc::IpcMessage))) {
        return victorios::abi::kErrFault;
    }
    victorios::ipc::Capability cap {};
    const int64_t capErr = resolveCapabilityCopy(cur != nullptr ? victorios::ipc::asCNode(cur->rootCNode) : nullptr,
        frame->arg0, victorios::ipc::CapabilityKind::Endpoint, victorios::ipc::kRightRead, cap);
    if (capErr != 0LL) {
        return capErr;
    }
    const size_t epIdx = kernelState().objectTable.findEndpointIndex(cap.objectId);
    if (epIdx >= victorios::ipc::kMaxEndpoints) {
        return victorios::abi::kErrBadCap;
    }
    victorios::ipc::IpcMessage kernelMsg {};
    const victorios::ipc::IpcResult res = performLockedIpcReceive(cur, epIdx, kernelMsg, frame->arg2);
    if ((res != victorios::ipc::IpcResult::Blocked) && (res != victorios::ipc::IpcResult::Delivered)) {
        return mapIpcError(res);
    }
    if ((res == victorios::ipc::IpcResult::Blocked) && unlinkIfSpuriousIpcWake(cur, epIdx)) {
        const bool timedOut = cur->wakeTimedOut;
        cur->wakeTimedOut   = false;
        return timedOut ? victorios::abi::kErrTimedOut : victorios::abi::kErrIntr;
    }
    cur->wakeTimedOut = false;
    return copyToUserObj(frame->arg1, kernelMsg) ? 0LL : victorios::abi::kErrFault;
}

/// @brief Handle `SyscallNumber::IpcCall`.
/// @param cur Active caller thread.
/// @param frame Saved syscall register frame.
/// @return Zero on success, or negative kernel errno.
/// @satisfies VICTORIOS-IPC-001-08
int64_t handleIpcCall(victorios::sched::ThreadControlBlock* cur, const victorios::abi::SyscallFrame* frame) noexcept
{
    if (!victorios::abi::isValidUserBuffer(frame->arg1, sizeof(victorios::ipc::IpcMessage))
        || !victorios::abi::isValidUserBuffer(frame->arg2, sizeof(victorios::ipc::IpcMessage))) {
        return victorios::abi::kErrFault;
    }
    victorios::ipc::Capability cap {};
    const int64_t capErr = resolveCapabilityCopy(cur != nullptr ? victorios::ipc::asCNode(cur->rootCNode) : nullptr,
        frame->arg0, victorios::ipc::CapabilityKind::Endpoint, victorios::ipc::kRightWrite, cap);
    if (capErr != 0LL) {
        return capErr;
    }
    victorios::ipc::IpcMessage reqCopy {};
    if (!copyFromUserObj(reqCopy, frame->arg1)) {
        return victorios::abi::kErrFault;
    }
    victorios::ipc::IpcMessage kernelReply {};
    const int64_t err = executeIpcCall(cur, cap, reqCopy, kernelReply, true);
    if (err != 0LL) {
        return err;
    }
    return copyToUserObj(frame->arg2, kernelReply) ? 0LL : victorios::abi::kErrFault;
}

/// @brief Handle `SyscallNumber::IpcCallFast`.
/// @param cur Active caller thread.
/// @param frame Saved syscall register frame updated with reply registers.
/// @return Zero on success, or negative kernel errno.
/// @satisfies VICTORIOS-IPC-001-08
int64_t handleIpcCallFast(victorios::sched::ThreadControlBlock* cur, victorios::abi::SyscallFrame* frame) noexcept
{
    victorios::ipc::Capability cap {};
    const int64_t capErr = resolveCapabilityCopy(cur != nullptr ? victorios::ipc::asCNode(cur->rootCNode) : nullptr,
        frame->arg0, victorios::ipc::CapabilityKind::Endpoint, victorios::ipc::kRightWrite, cap);
    if (capErr != 0LL) {
        return capErr;
    }
    const victorios::ipc::IpcMessage reqCopy = victorios::ipc::packFastIpcMessage(*frame);

    victorios::ipc::IpcMessage kernelReply {};
    const int64_t err = executeIpcCall(cur, cap, reqCopy, kernelReply, false);
    if (err != 0LL) {
        return err;
    }
    victorios::ipc::unpackFastCallReply(kernelReply, *frame);
    return 0LL;
}

/// @brief Handle `SyscallNumber::IpcReply`.
/// @param cur Active server thread.
/// @param frame Saved syscall register frame.
/// @return Zero on success, or negative kernel errno.
/// @satisfies VICTORIOS-IPC-001-08
int64_t handleIpcReply(victorios::sched::ThreadControlBlock* cur, const victorios::abi::SyscallFrame* frame) noexcept
{
    if (!victorios::abi::isValidUserBuffer(frame->arg0, sizeof(victorios::ipc::IpcMessage))) {
        return victorios::abi::kErrFault;
    }
    if (cur == nullptr) {
        return victorios::abi::kErrInvalidArg;
    }
    victorios::ipc::IpcMessage replyCopy {};
    if (!copyFromUserObj(replyCopy, frame->arg0)) {
        return victorios::abi::kErrFault;
    }
    victorios::sched::ThreadControlBlock* wokenCaller = nullptr;
    int64_t ret                                       = 0LL;
    const uint64_t savedIrq                           = X86IrqPolicy::saveAndDisable();
    {
        victorios::smp::ScopedPreDisabledLockGuard schedGuard(kernelState().schedLock);
        victorios::smp::OptionalPreDisabledLockGuard cnodeGuard(
            kernelState().cnodeLock, replyCopy.transferCapSlot != victorios::ipc::kInvalidCapSlot);
        ret = mapIpcError(victorios::ipc::Endpoint::reply(cur, replyCopy, kernelState().scheduler, &wokenCaller));
    }
    X86IrqPolicy::restore(savedIrq);
    if (wokenCaller != nullptr) {
        kickIdleCpuForThread(wokenCaller);
    }
    return ret;
}

/// @brief Handle `SyscallNumber::IpcReplyRecv`.
/// @param cur Active server thread.
/// @param frame Saved syscall register frame.
/// @return Zero on success, or negative kernel errno.
/// @satisfies VICTORIOS-IPC-001-08
int64_t handleIpcReplyRecv(
    victorios::sched::ThreadControlBlock* cur, const victorios::abi::SyscallFrame* frame) noexcept
{
    if (!victorios::abi::isValidUserBuffer(frame->arg1, sizeof(victorios::ipc::IpcMessage))
        || !victorios::abi::isValidUserBuffer(frame->arg2, sizeof(victorios::ipc::IpcMessage))) {
        return victorios::abi::kErrFault;
    }
    if (cur == nullptr) {
        return victorios::abi::kErrInvalidArg;
    }
    victorios::ipc::Capability cap {};
    const int64_t capErr = resolveCapabilityCopy(victorios::ipc::asCNode(cur->rootCNode), frame->arg0,
        victorios::ipc::CapabilityKind::Endpoint, victorios::ipc::kRightRead, cap);
    if (capErr != 0LL) {
        return capErr;
    }
    victorios::ipc::IpcMessage replyCopy {};
    if (!copyFromUserObj(replyCopy, frame->arg1)) {
        return victorios::abi::kErrFault;
    }
    victorios::ipc::IpcMessage kernelMsg {};
    const int64_t err = executeIpcReplyRecv(cur, cap, replyCopy, kernelMsg);
    if (err != 0LL) {
        return err;
    }
    return copyToUserObj(frame->arg2, kernelMsg) ? 0LL : victorios::abi::kErrFault;
}

/// @brief Handle `SyscallNumber::IpcReplyRecvFast`.
/// @param cur Active server thread.
/// @param frame Saved syscall register frame updated with received request registers.
/// @return Zero on success, or negative kernel errno.
/// @satisfies VICTORIOS-IPC-001-08
int64_t handleIpcReplyRecvFast(victorios::sched::ThreadControlBlock* cur, victorios::abi::SyscallFrame* frame) noexcept
{
    if (cur == nullptr) {
        return victorios::abi::kErrInvalidArg;
    }
    const uint64_t capSlot      = frame->arg0 & 0xFFFFFFFFULL;
    const uint64_t timeoutTicks = frame->arg0 >> 32U;
    victorios::ipc::Capability cap {};
    const int64_t capErr = resolveCapabilityCopy(victorios::ipc::asCNode(cur->rootCNode), capSlot,
        victorios::ipc::CapabilityKind::Endpoint, victorios::ipc::kRightRead, cap);
    if (capErr != 0LL) {
        return capErr;
    }
    const victorios::ipc::IpcMessage replyCopy = victorios::ipc::packFastIpcMessage(*frame);

    victorios::ipc::IpcMessage kernelMsg {};
    const int64_t err = executeIpcReplyRecv(cur, cap, replyCopy, kernelMsg, timeoutTicks);
    if (err != 0LL) {
        return err;
    }
    victorios::ipc::unpackFastReplyRecvRequest(kernelMsg, *frame);
    return 0LL;
}

/// @brief Handle `SyscallNumber::IpcCallFast` with local interrupts already masked (`IF=0`).
/// @satisfies VICTORIOS-IPC-001-09
int64_t handleIpcCallFastPreDisabled(
    victorios::sched::ThreadControlBlock* cur, victorios::abi::SyscallFrame* frame) noexcept
{
    victorios::ipc::Capability cap {};
    const int64_t capErr
        = resolveCapabilityCopyPreDisabled(cur != nullptr ? victorios::ipc::asCNode(cur->rootCNode) : nullptr,
            frame->arg0, victorios::ipc::CapabilityKind::Endpoint, victorios::ipc::kRightWrite, cap);
    if (capErr != 0LL) {
        return capErr;
    }
    const victorios::ipc::IpcMessage reqCopy = victorios::ipc::packFastIpcMessage(*frame);

    victorios::ipc::IpcMessage kernelReply {};
    int64_t err = 0LL;
    if (isVotedFrontDoorEndpoint(cap.objectId)) {
        asm volatile("sti" : : : "memory");
        err = executeVotedIpcCall(cur, cap, reqCopy, kernelReply);
        asm volatile("cli" : : : "memory");
    } else if (isVotedVfsFrontDoorEndpoint(cap.objectId)) {
        asm volatile("sti" : : : "memory");
        err = executeVotedVfsCall(cur, cap, reqCopy, kernelReply, false);
        asm volatile("cli" : : : "memory");
    } else if (isVotedVfsOutboundProxyEndpoint(cap.objectId)) {
        asm volatile("sti" : : : "memory");
        err = executeVotedVfsOutboundCall(cur, cap, reqCopy, kernelReply, false);
        asm volatile("cli" : : : "memory");
    } else if (isVotedPosixFrontDoorEndpoint(cap.objectId)) {
        asm volatile("sti" : : : "memory");
        err = executeVotedPosixCall(cur, cap, reqCopy, kernelReply, false);
        asm volatile("cli" : : : "memory");
    } else if (isVotedPosixOutboundProxyEndpoint(cap.objectId)) {
        asm volatile("sti" : : : "memory");
        err = executeVotedPosixOutboundCall(cur, cap, reqCopy, kernelReply, false);
        asm volatile("cli" : : : "memory");
    } else {
        err = executeIpcCallPreDisabled(cur, cap, reqCopy, kernelReply, false);
    }
    if (err != 0LL) {
        return err;
    }
    victorios::ipc::unpackFastCallReply(kernelReply, *frame);
    return 0LL;
}

/// @brief Handle `SyscallNumber::IpcReplyRecvFast` with local interrupts already masked (`IF=0`).
/// @satisfies VICTORIOS-IPC-001-09
int64_t handleIpcReplyRecvFastPreDisabled(
    victorios::sched::ThreadControlBlock* cur, victorios::abi::SyscallFrame* frame) noexcept
{
    if (cur == nullptr) {
        return victorios::abi::kErrInvalidArg;
    }
    const uint64_t capSlot      = frame->arg0 & 0xFFFFFFFFULL;
    const uint64_t timeoutTicks = frame->arg0 >> 32U;
    victorios::ipc::Capability cap {};
    const int64_t capErr = resolveCapabilityCopyPreDisabled(victorios::ipc::asCNode(cur->rootCNode), capSlot,
        victorios::ipc::CapabilityKind::Endpoint, victorios::ipc::kRightRead, cap);
    if (capErr != 0LL) {
        return capErr;
    }
    const victorios::ipc::IpcMessage replyCopy = victorios::ipc::packFastIpcMessage(*frame);

    victorios::ipc::IpcMessage kernelMsg {};
    const int64_t err = executeIpcReplyRecvPreDisabled(cur, cap, replyCopy, kernelMsg, timeoutTicks);
    if (err != 0LL) {
        return err;
    }
    victorios::ipc::unpackFastReplyRecvRequest(kernelMsg, *frame);
    return 0LL;
}

/// @brief Dispatch IPC, capability, and futex system calls.
/// @satisfies VICTORIOS-IPC-001-09
bool dispatchIpcSyscall(
    victorios::sched::ThreadControlBlock* cur, victorios::abi::SyscallFrame* frame, int64_t& outRet) noexcept
{
    switch (static_cast<victorios::abi::SyscallNumber>(frame->syscallNumber)) {
    case victorios::abi::SyscallNumber::IpcSend:
        outRet = handleIpcSend(cur, frame);
        return true;
    case victorios::abi::SyscallNumber::IpcReceive:
        outRet = handleIpcReceive(cur, frame);
        return true;
    case victorios::abi::SyscallNumber::IpcCall:
        outRet = handleIpcCall(cur, frame);
        return true;
    case victorios::abi::SyscallNumber::IpcCallFast:
        outRet = handleIpcCallFast(cur, frame);
        return true;
    case victorios::abi::SyscallNumber::IpcReply:
        outRet = handleIpcReply(cur, frame);
        return true;
    case victorios::abi::SyscallNumber::IpcReplyRecv:
        outRet = handleIpcReplyRecv(cur, frame);
        return true;
    case victorios::abi::SyscallNumber::IpcReplyRecvFast:
        outRet = handleIpcReplyRecvFast(cur, frame);
        return true;
    default:
        return dispatchCapAndFutexSyscall(cur, frame, outRet);
    }
}

} // namespace victorios::kernel
