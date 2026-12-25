#include "KernelInternal.hpp"

namespace victorios::kernel {

/// @brief Look up and validate an Endpoint capability inside the current thread CNode.
const victorios::ipc::Capability* resolveEndpointCap(const victorios::sched::ThreadControlBlock* cur, uint64_t capSlot,
    uint32_t requiredRights, int64_t& outErr) noexcept
{
    return victorios::ipc::resolveCapability(cur != nullptr ? cur->rootCNode : nullptr, capSlot,
        victorios::ipc::CapabilityKind::Endpoint, requiredRights, outErr);
}

namespace {

/// @brief Select the next runnable thread using direct handoff to `woken` when possible (caller holds `schedLock`).
/// @param cpuId Executing logical CPU index.
/// @param cur Outgoing blocked thread.
/// @param woken Optional thread woken by the IPC operation.
/// @param outHandedOff Output flag set true when direct handoff succeeded.
/// @return Selected next thread pointer.
victorios::sched::ThreadControlBlock* selectHandoffNextUnlocked(uint32_t cpuId,
    victorios::sched::ThreadControlBlock* cur, victorios::sched::ThreadControlBlock* woken, bool& outHandedOff) noexcept
{
    return victorios::ipc::selectHandoffNext(kernelState().scheduler, cpuId, cur, woken, outHandedOff);
}

/// @brief Complete an IPC direct-handoff or peer-CPU wakeup after releasing endpoint and scheduler locks.
/// @param cur Outgoing thread.
/// @param woken Optional woken peer thread.
/// @param nextThread Selected next thread to switch to.
/// @param handedOff True when `nextThread` was directly handed off.
void completeIpcHandoff(victorios::sched::ThreadControlBlock* cur, const victorios::sched::ThreadControlBlock* woken,
    victorios::sched::ThreadControlBlock* nextThread, bool handedOff) noexcept
{
    if (!handedOff && (woken != nullptr) && (woken != nextThread)) {
        kickIdleCpuForThread(woken);
    }
    if ((nextThread != nullptr) && (nextThread != cur)) {
        switchToThread(cur, nextThread);
    }
}

/// @brief Execute a synchronous `Endpoint::call` with direct-handoff scheduling.
/// @param cur Active caller thread.
/// @param cap Validated endpoint capability.
/// @param reqCopy Request message payload.
/// @param kernelReply Output reply message payload.
/// @param allowGrant True when capability transfer is permitted.
/// @return Zero on completed reply, or negative kernel errno.
int64_t executeIpcCall(victorios::sched::ThreadControlBlock* cur, const victorios::ipc::Capability* cap,
    const victorios::ipc::IpcMessage& reqCopy, victorios::ipc::IpcMessage& kernelReply, bool allowGrant) noexcept
{
    KernelState& st    = kernelState();
    const size_t epIdx = st.objectTable.findEndpointIndex(cap->objectId);
    if (epIdx >= victorios::ipc::kMaxEndpoints) {
        return victorios::abi::kErrBadCap;
    }
    victorios::ipc::IpcResult res                       = victorios::ipc::IpcResult::InvalidArg;
    victorios::sched::ThreadControlBlock* wokenReceiver = nullptr;
    victorios::sched::ThreadControlBlock* nextThread    = nullptr;
    bool handedOff                                      = false;
    const uint64_t savedIrq                             = X86IrqPolicy::saveAndDisable();
    victorios::types::ScopeExit irqRestore([savedIrq]() noexcept { X86IrqPolicy::restore(savedIrq); });
    const uint32_t cpuId = currentCpuId();
    {
        victorios::smp::ScopedLockGuard epGuard(st.endpointLocks[epIdx]);
        victorios::smp::ScopedLockGuard schedGuard(st.schedLock);
        victorios::ipc::Endpoint* ep = st.objectTable.endpointAt(epIdx);
        if (ep == nullptr) {
            return victorios::abi::kErrBadCap;
        }
        const victorios::ipc::IpcCallOptions callOpts {
            .senderBadge      = cap->badge,
            .canGrant         = allowGrant && cap->hasRights(victorios::ipc::kRightGrant),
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
    completeIpcHandoff(cur, wokenReceiver, nextThread, handedOff);
    return 0LL;
}

/// @brief Execute a combined `Endpoint::reply` and `Endpoint::receive` with direct handoff.
/// @param cur Active server thread.
/// @param cap Validated endpoint capability.
/// @param replyCopy Reply message payload.
/// @param kernelMsg Output next received request message.
/// @return Zero on success, or negative kernel errno.
int64_t executeIpcReplyRecv(victorios::sched::ThreadControlBlock* cur, const victorios::ipc::Capability* cap,
    const victorios::ipc::IpcMessage& replyCopy, victorios::ipc::IpcMessage& kernelMsg) noexcept
{
    KernelState& st    = kernelState();
    const size_t epIdx = st.objectTable.findEndpointIndex(cap->objectId);
    if (epIdx >= victorios::ipc::kMaxEndpoints) {
        return victorios::abi::kErrBadCap;
    }
    victorios::ipc::IpcResult res                     = victorios::ipc::IpcResult::InvalidArg;
    victorios::sched::ThreadControlBlock* wokenCaller = nullptr;
    victorios::sched::ThreadControlBlock* nextThread  = nullptr;
    bool handedOff                                    = false;
    const uint64_t savedIrq                           = X86IrqPolicy::saveAndDisable();
    victorios::types::ScopeExit irqRestore([savedIrq]() noexcept { X86IrqPolicy::restore(savedIrq); });
    const uint32_t cpuId = currentCpuId();
    {
        victorios::smp::ScopedLockGuard epGuard(st.endpointLocks[epIdx]);
        victorios::smp::ScopedLockGuard schedGuard(st.schedLock);
        victorios::ipc::Endpoint* ep = st.objectTable.endpointAt(epIdx);
        if (ep == nullptr) {
            return victorios::abi::kErrBadCap;
        }
        const victorios::ipc::IpcResult replyRes
            = victorios::ipc::Endpoint::reply(cur, replyCopy, st.scheduler, &wokenCaller, true);
        if (replyRes != victorios::ipc::IpcResult::Delivered) {
            return mapIpcError(replyRes);
        }
        res = ep->receive(cur, kernelMsg, st.scheduler);
        if (res == victorios::ipc::IpcResult::Blocked) {
            nextThread = selectHandoffNextUnlocked(cpuId, cur, wokenCaller, handedOff);
        } else if (wokenCaller != nullptr) {
            (void)st.scheduler.wakeThreadDirect(wokenCaller);
        }
        // else: intentionally unhandled
    }
    if (res == victorios::ipc::IpcResult::Blocked) {
        completeIpcHandoff(cur, wokenCaller, nextThread, handedOff);
        return 0LL;
    }
    if (wokenCaller != nullptr) {
        kickIdleCpuForThread(wokenCaller);
    }
    return res == victorios::ipc::IpcResult::Delivered ? 0LL : mapIpcError(res);
}

/// @brief Notify peer CPUs or switch away after an `Endpoint::send` operation.
/// @param cur Outgoing caller thread.
/// @param res Result returned by `Endpoint::send`.
/// @param nextThread Optional next thread when `res == Blocked`.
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
int64_t handleIpcSend(victorios::sched::ThreadControlBlock* cur, const victorios::abi::SyscallFrame* frame) noexcept
{
    int64_t capErr                        = victorios::abi::kErrBadCap;
    const victorios::ipc::Capability* cap = resolveEndpointCap(cur, frame->arg0, victorios::ipc::kRightWrite, capErr);
    if (cap == nullptr) {
        return capErr;
    }
    victorios::ipc::IpcMessage msgCopy { };
    if (!victorios::abi::isValidUserBuffer(frame->arg1, sizeof(msgCopy)) || !copyFromUserObj(msgCopy, frame->arg1)) {
        return victorios::abi::kErrFault;
    }
    KernelState& st    = kernelState();
    const size_t epIdx = st.objectTable.findEndpointIndex(cap->objectId);
    if (epIdx >= victorios::ipc::kMaxEndpoints) {
        return victorios::abi::kErrBadCap;
    }
    victorios::ipc::IpcResult res                    = victorios::ipc::IpcResult::InvalidArg;
    victorios::sched::ThreadControlBlock* nextThread = nullptr;
    const uint64_t savedIrq                          = X86IrqPolicy::saveAndDisable();
    victorios::types::ScopeExit irqRestore([savedIrq]() noexcept { X86IrqPolicy::restore(savedIrq); });
    {
        victorios::smp::ScopedLockGuard epGuard(st.endpointLocks[epIdx]);
        victorios::smp::ScopedLockGuard schedGuard(st.schedLock);
        victorios::ipc::Endpoint* ep = st.objectTable.endpointAt(epIdx);
        if (ep == nullptr) {
            return victorios::abi::kErrBadCap;
        }
        const victorios::ipc::IpcSendOptions sendOpts {
            .senderBadge = cap->badge,
            .canGrant    = cap->hasRights(victorios::ipc::kRightGrant),
            .callerCpuId = currentCpuId(),
        };
        res = ep->send(cur, msgCopy, sendOpts, st.scheduler);
        if (res == victorios::ipc::IpcResult::Blocked) {
            nextThread = st.scheduler.scheduleNextForCpu(currentCpuId(), false);
        }
    }
    finishIpcSend(cur, res, nextThread);
    return mapIpcError(res);
}

/// @brief Handle `SyscallNumber::IpcReceive`.
/// @param cur Active receiver thread.
/// @param frame Saved syscall register frame.
/// @return Zero on success, or negative kernel errno.
int64_t handleIpcReceive(victorios::sched::ThreadControlBlock* cur, const victorios::abi::SyscallFrame* frame) noexcept
{
    if (!victorios::abi::isValidUserBuffer(frame->arg1, sizeof(victorios::ipc::IpcMessage))) {
        return victorios::abi::kErrFault;
    }
    int64_t capErr                        = victorios::abi::kErrBadCap;
    const victorios::ipc::Capability* cap = resolveEndpointCap(cur, frame->arg0, victorios::ipc::kRightRead, capErr);
    if (cap == nullptr) {
        return capErr;
    }
    KernelState& st    = kernelState();
    const size_t epIdx = st.objectTable.findEndpointIndex(cap->objectId);
    if (epIdx >= victorios::ipc::kMaxEndpoints) {
        return victorios::abi::kErrBadCap;
    }
    victorios::ipc::IpcMessage kernelMsg { };
    victorios::ipc::IpcResult res                    = victorios::ipc::IpcResult::InvalidArg;
    victorios::sched::ThreadControlBlock* nextThread = nullptr;
    {
        const uint64_t savedIrq = X86IrqPolicy::saveAndDisable();
        victorios::types::ScopeExit irqRestore([savedIrq]() noexcept { X86IrqPolicy::restore(savedIrq); });
        {
            victorios::smp::ScopedLockGuard epGuard(st.endpointLocks[epIdx]);
            victorios::smp::ScopedLockGuard schedGuard(st.schedLock);
            victorios::ipc::Endpoint* ep = st.objectTable.endpointAt(epIdx);
            if (ep == nullptr) {
                return victorios::abi::kErrBadCap;
            }
            res = ep->receive(cur, kernelMsg, st.scheduler);
            if (res == victorios::ipc::IpcResult::Blocked) {
                nextThread = st.scheduler.scheduleNextForCpu(currentCpuId(), false);
            }
        }
        if (res == victorios::ipc::IpcResult::Blocked) {
            if ((nextThread != nullptr) && (nextThread != cur)) {
                switchToThread(cur, nextThread);
            }
        } else if (res != victorios::ipc::IpcResult::Delivered) {
            return mapIpcError(res);
        }
        // else: intentionally unhandled
    }
    return copyToUserObj(frame->arg1, kernelMsg) ? 0LL : victorios::abi::kErrFault;
}

/// @brief Handle `SyscallNumber::IpcCall`.
/// @param cur Active caller thread.
/// @param frame Saved syscall register frame.
/// @return Zero on success, or negative kernel errno.
int64_t handleIpcCall(victorios::sched::ThreadControlBlock* cur, const victorios::abi::SyscallFrame* frame) noexcept
{
    if (!victorios::abi::isValidUserBuffer(frame->arg1, sizeof(victorios::ipc::IpcMessage))
        || !victorios::abi::isValidUserBuffer(frame->arg2, sizeof(victorios::ipc::IpcMessage))) {
        return victorios::abi::kErrFault;
    }
    int64_t capErr                        = victorios::abi::kErrBadCap;
    const victorios::ipc::Capability* cap = resolveEndpointCap(cur, frame->arg0, victorios::ipc::kRightWrite, capErr);
    if (cap == nullptr) {
        return capErr;
    }
    victorios::ipc::IpcMessage reqCopy { };
    if (!copyFromUserObj(reqCopy, frame->arg1)) {
        return victorios::abi::kErrFault;
    }
    victorios::ipc::IpcMessage kernelReply { };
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
int64_t handleIpcCallFast(victorios::sched::ThreadControlBlock* cur, victorios::abi::SyscallFrame* frame) noexcept
{
    int64_t capErr                        = victorios::abi::kErrBadCap;
    const victorios::ipc::Capability* cap = resolveEndpointCap(cur, frame->arg0, victorios::ipc::kRightWrite, capErr);
    if (cap == nullptr) {
        return capErr;
    }
    const victorios::ipc::IpcMessage reqCopy = victorios::ipc::packFastIpcMessage(*frame);

    victorios::ipc::IpcMessage kernelReply { };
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
int64_t handleIpcReply(victorios::sched::ThreadControlBlock* cur, const victorios::abi::SyscallFrame* frame) noexcept
{
    if (!victorios::abi::isValidUserBuffer(frame->arg0, sizeof(victorios::ipc::IpcMessage))) {
        return victorios::abi::kErrFault;
    }
    if (cur == nullptr) {
        return victorios::abi::kErrInvalidArg;
    }
    victorios::ipc::IpcMessage replyCopy { };
    if (!copyFromUserObj(replyCopy, frame->arg0)) {
        return victorios::abi::kErrFault;
    }
    victorios::sched::ThreadControlBlock* wokenCaller = nullptr;
    int64_t ret                                       = 0LL;
    {
        victorios::smp::ScopedLockGuard schedGuard(kernelState().schedLock);
        ret = mapIpcError(victorios::ipc::Endpoint::reply(cur, replyCopy, kernelState().scheduler, &wokenCaller));
    }
    if (wokenCaller != nullptr) {
        kickIdleCpuForThread(wokenCaller);
    }
    return ret;
}

/// @brief Handle `SyscallNumber::IpcReplyRecv`.
/// @param cur Active server thread.
/// @param frame Saved syscall register frame.
/// @return Zero on success, or negative kernel errno.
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
    int64_t capErr                        = victorios::abi::kErrBadCap;
    const victorios::ipc::Capability* cap = resolveEndpointCap(cur, frame->arg0, victorios::ipc::kRightRead, capErr);
    if (cap == nullptr) {
        return capErr;
    }
    victorios::ipc::IpcMessage replyCopy { };
    if (!copyFromUserObj(replyCopy, frame->arg1)) {
        return victorios::abi::kErrFault;
    }
    victorios::ipc::IpcMessage kernelMsg { };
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
int64_t handleIpcReplyRecvFast(victorios::sched::ThreadControlBlock* cur, victorios::abi::SyscallFrame* frame) noexcept
{
    if (cur == nullptr) {
        return victorios::abi::kErrInvalidArg;
    }
    int64_t capErr                        = victorios::abi::kErrBadCap;
    const victorios::ipc::Capability* cap = resolveEndpointCap(cur, frame->arg0, victorios::ipc::kRightRead, capErr);
    if (cap == nullptr) {
        return capErr;
    }
    const victorios::ipc::IpcMessage replyCopy = victorios::ipc::packFastIpcMessage(*frame);

    victorios::ipc::IpcMessage kernelMsg { };
    const int64_t err = executeIpcReplyRecv(cur, cap, replyCopy, kernelMsg);
    if (err != 0LL) {
        return err;
    }
    victorios::ipc::unpackFastReplyRecvRequest(kernelMsg, *frame);
    return 0LL;
}

/// @brief Handle `SyscallNumber::CapRevoke`.
/// @param cur Active caller thread.
/// @param frame Saved syscall register frame.
/// @return Zero on success, or negative kernel errno.
int64_t handleCapRevoke(
    const victorios::sched::ThreadControlBlock* cur, const victorios::abi::SyscallFrame* frame) noexcept
{
    KernelState& st = kernelState();
    const victorios::ipc::CapRevokeOutcome outcome
        = victorios::ipc::revokeCapabilitySlot(cur != nullptr ? cur->rootCNode : nullptr, frame->arg0);
    if (outcome.status != 0LL) {
        return outcome.status;
    }
    if (outcome.destroySharedRegion && (st.activePageBackend != nullptr)) {
        victorios::smp::ScopedLockGuard ipcGuard(st.ipcLock);
        (void)st.sharedRegions.destroy(outcome.sharedObjectId, *st.activePageBackend);
    }
    return 0LL;
}

/// @brief Compute remaining monotonic ticks until `absRealNs` against `CLOCK_REALTIME`.
/// @param absRealNs Target absolute `CLOCK_REALTIME` timestamp in nanoseconds.
/// @return Positive relative tick count.
uint64_t computeAbsRealRemainingTicks(uint64_t absRealNs) noexcept
{
    int64_t rtSec  = 0LL;
    int64_t rtNsec = 0LL;
    readKernelRealtime(rtSec, rtNsec);
    return victorios::ipc::computeAbsRealRemainingTicks(absRealNs, rtSec, rtNsec);
}

/// @brief Resolve a user futex virtual address to its physical word address.
/// @param cur Active user thread.
/// @param userAddr Canonical 4-byte-aligned user address.
/// @param outPhys Output physical address.
/// @return Zero on success, or negative kernel errno.
int64_t translateFutexPhys(
    const victorios::sched::ThreadControlBlock* cur, uint64_t userAddr, uint64_t& outPhys) noexcept
{
    KernelState& st = kernelState();
    if ((cur == nullptr) || !cur->isUser || (st.activePageBackend == nullptr)) {
        return victorios::abi::kErrInvalidArg;
    }
    if (((userAddr & 3ULL) != 0ULL) || !checkUserMapped(cur->pml4Physical, userAddr, sizeof(uint32_t), false)) {
        return victorios::abi::kErrFault;
    }
    victorios::mm::PageTableMapper<KernelPageBackend> mapper(*st.activePageBackend);
    uint64_t flags = 0ULL;
    return mapper.translate(cur->pml4Physical, userAddr, outPhys, flags) ? 0LL : victorios::abi::kErrFault;
}

/// @brief Atomically check the futex word and block `cur` when it equals `expectedVal`.
/// @param cur Active user thread.
/// @param frame Saved syscall register frame.
/// @param phys Physical futex key.
/// @param relTicks Relative tick timeout (`UINT64_MAX` for infinite).
/// @return `1` when blocked, or a negative errno (`kErrFault`, `kErrAgain`, `kErrTimedOut`).
int64_t tryBlockOnFutex(victorios::sched::ThreadControlBlock* cur, const victorios::abi::SyscallFrame* frame,
    uint64_t phys, uint64_t relTicks) noexcept
{
    KernelState& st = kernelState();
    victorios::smp::ScopedLockGuard ipcGuard(st.ipcLock);
    victorios::smp::ScopedLockGuard schedGuard(st.schedLock);
    uint32_t currentVal = 0U;
    if (!loadUserU32(frame->arg0, currentVal)) {
        return victorios::abi::kErrFault;
    }
    if (currentVal != static_cast<uint32_t>(frame->arg1)) {
        cur->sleepDeadlineTick = 0ULL;
        cur->absRealDeadlineNs = 0ULL;
        return victorios::abi::kErrAgain;
    }
    if (frame->arg2 == 0ULL) {
        return victorios::abi::kErrTimedOut;
    }
    if ((frame->arg3 & 1ULL) != 0ULL) {
        cur->absRealDeadlineNs = frame->arg2;
    }
    cur->futexKey          = phys;
    cur->futexEnqueueSeq   = ++st.futexSeqCounter;
    cur->sleepDeadlineTick = (relTicks == UINT64_MAX) ? 0ULL : (st.timerTicks + relTicks);
    cur->wakeTimedOut      = false;
    cur->wakeInterrupted   = false;
    cur->wakeReeval        = false;
    (void)st.scheduler.blockThread(cur);
    return 1LL;
}

/// @brief Clear futex wait deadline fields on `cur` and return `code`.
/// @param cur Active user thread.
/// @param code Return code to propagate.
/// @return `code`.
int64_t finishFutexWait(victorios::sched::ThreadControlBlock* cur, int64_t code) noexcept
{
    cur->sleepDeadlineTick = 0ULL;
    cur->absRealDeadlineNs = 0ULL;
    return code;
}

/// @brief Classify a woken futex thread's post-switch status; return `1` to continue waiting.
/// @param cur Active user thread.
/// @param frame Saved syscall register frame.
/// @param deadline Absolute monotonic tick deadline (`0` for infinite).
/// @param relTicks In/out remaining relative ticks for retry.
/// @param outRet Output return code when wait finishes.
/// @return True when wait must loop and re-block.
bool evaluateFutexWakeReason(victorios::sched::ThreadControlBlock* cur, const victorios::abi::SyscallFrame* frame,
    uint64_t deadline, uint64_t& relTicks, int64_t& outRet) noexcept
{
    KernelState& st = kernelState();
    cur->futexKey   = 0ULL;
    if (cur->wakeTimedOut) {
        cur->wakeTimedOut = false;
        outRet            = finishFutexWait(cur, victorios::abi::kErrTimedOut);
        return false;
    }
    if (cur->wakeReeval && ((frame->arg3 & 1ULL) != 0ULL)) {
        relTicks = computeAbsRealRemainingTicks(frame->arg2);
        return true;
    }
    if (!cur->wakeInterrupted) {
        outRet = finishFutexWait(cur, 0LL);
        return false;
    }
    cur->wakeInterrupted = false;
    if (hasInterruptingPending(cur)) {
        outRet = finishFutexWait(cur, victorios::abi::kErrIntr);
        return false;
    }
    if ((deadline != 0ULL) && (st.timerTicks >= deadline)) {
        outRet = finishFutexWait(cur, victorios::abi::kErrTimedOut);
        return false;
    }
    relTicks = (deadline != 0ULL) ? (deadline - st.timerTicks) : relTicks;
    return true;
}

/// @brief Handle `SyscallNumber::FutexWait`.
/// @param cur Active user thread.
/// @param frame Saved syscall register frame.
/// @return Zero on wake, or negative kernel errno.
int64_t handleFutexWait(victorios::sched::ThreadControlBlock* cur, const victorios::abi::SyscallFrame* frame) noexcept
{
    uint64_t phys          = 0ULL;
    const int64_t transErr = translateFutexPhys(cur, frame->arg0, phys);
    if (transErr != 0LL) {
        return transErr;
    }
    KernelState& st         = kernelState();
    uint64_t relTicks       = ((frame->arg3 & 1ULL) != 0ULL) ? computeAbsRealRemainingTicks(frame->arg2) : frame->arg2;
    const uint64_t deadline = (relTicks == UINT64_MAX) ? 0ULL : (st.timerTicks + relTicks);
    for (;;) {
        const int64_t blk = tryBlockOnFutex(cur, frame, phys, relTicks);
        if (blk <= 0LL) {
            return blk;
        }
        switchAfterIpcBlock(cur);
        int64_t doneRet = 0LL;
        if (!evaluateFutexWakeReason(cur, frame, deadline, relTicks, doneRet)) {
            return doneRet;
        }
    }
}

/// @brief Find the highest-priority blocked waiter on `phys` (caller holds `ipcLock` and `schedLock`).
/// @param phys Physical futex key.
/// @return Best waiting thread pointer, or nullptr.
victorios::sched::ThreadControlBlock* findBestFutexWaiterUnlocked(uint64_t phys) noexcept
{
    return victorios::ipc::selectBestFutexWaiter(kernelState().scheduler, phys);
}

/// @brief Handle `SyscallNumber::FutexWake`.
/// @param cur Active user thread.
/// @param frame Saved syscall register frame.
/// @return Number of woken threads, or negative kernel errno.
int64_t handleFutexWake(victorios::sched::ThreadControlBlock* cur, const victorios::abi::SyscallFrame* frame) noexcept
{
    uint64_t phys          = 0ULL;
    const int64_t transErr = translateFutexPhys(cur, frame->arg0, phys);
    if (transErr != 0LL) {
        return transErr;
    }
    KernelState& st    = kernelState();
    uint64_t woken     = 0ULL;
    bool shouldPreempt = false;
    {
        victorios::smp::ScopedLockGuard ipcGuard(st.ipcLock);
        victorios::smp::ScopedLockGuard schedGuard(st.schedLock);
        const size_t count    = st.scheduler.threadCount();
        const size_t maxWakes = (frame->arg1 < static_cast<uint64_t>(count)) ? static_cast<size_t>(frame->arg1) : count;
        for (size_t step = 0U; step < maxWakes; ++step) {
            victorios::sched::ThreadControlBlock* best = findBestFutexWaiterUnlocked(phys);
            if (best == nullptr) {
                break;
            }
            best->futexKey          = 0ULL;
            best->sleepDeadlineTick = 0ULL;
            (void)st.scheduler.wakeThread(best->tid);
            if (best->schedPriority > cur->schedPriority) {
                shouldPreempt = true;
            }
            ++woken;
        }
    }
    if (woken > 0ULL) {
        kickIdleCpuForThread(nullptr);
    }
    if (shouldPreempt) {
        switchAfterIpcBlock(cur);
    }
    return static_cast<int64_t>(woken);
}

/// @brief Dispatch capability and futex syscalls.
/// @param cur Active thread issuing the syscall.
/// @param frame Saved syscall register frame.
/// @param outRet Output signed return value.
/// @return True when handled.
bool dispatchCapAndFutexSyscall(
    victorios::sched::ThreadControlBlock* cur, const victorios::abi::SyscallFrame* frame, int64_t& outRet) noexcept
{
    switch (static_cast<victorios::abi::SyscallNumber>(frame->syscallNumber)) {
    case victorios::abi::SyscallNumber::CapMint:
        outRet = victorios::ipc::mintCapabilitySlot(cur != nullptr ? cur->rootCNode : nullptr, frame->arg0, frame->arg1,
            static_cast<uint32_t>(frame->arg2), frame->arg3);
        return true;
    case victorios::abi::SyscallNumber::CapRevoke:
        outRet = handleCapRevoke(cur, frame);
        return true;
    case victorios::abi::SyscallNumber::FutexWait:
        outRet = handleFutexWait(cur, frame);
        return true;
    case victorios::abi::SyscallNumber::FutexWake:
        outRet = handleFutexWake(cur, frame);
        return true;
    default:
        return false;
    }
}

} // namespace

/// @brief Dispatch IPC, capability, and futex system calls.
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
