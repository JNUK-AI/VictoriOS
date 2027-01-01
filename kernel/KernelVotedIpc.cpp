#include "KernelDeclarations.hpp"

/// @brief Live multi-replica `(2, 2, 1)` Lockstep and `(3, 2, 1)` `TMR` voted IPC runtime for `net.elf`.
namespace victorios::kernel {

namespace {

/// @brief Logical service identifier for `net.elf`.
inline constexpr uint32_t kNetGroupServiceId = 4U;

/// @brief Maximum monotonic tick wait when acquiring `votedNetRoundLock`.
inline constexpr uint64_t kMaxVotedRoundLockTicks = 200ULL;

/// @brief Maximum bounded spins when acquiring `votedNetRoundLock` before timing out.
inline constexpr uint32_t kMaxVotedRoundLockSpins = 4000000U;

/// @brief Map a sender capability badge to its `posix.elf` worker buffer index (`0..3`).
/// @param badge Capability badge stamped on the front-door `IPC` call.
/// @return Worker buffer index in `[0, kMaxServerWorkers)`.
/// @satisfies VICTORIOS-REDUND-004-03
size_t workerIndexForBadge(uint64_t badge) noexcept
{
    if ((badge > victorios::ipc::kNetWorkerBadgeBase)
        && (badge < victorios::ipc::kNetWorkerBadgeBase + victorios::ipc::kMaxServerWorkers)) {
        return static_cast<size_t>(badge - victorios::ipc::kNetWorkerBadgeBase);
    }
    return 0U;
}

/// @brief Yield or pause while waiting on a voted-net lock or quarantine drain.
/// @param cur Active caller thread.
/// @param spin Current bounded spin iteration index.
/// @satisfies VICTORIOS-REDUND-004-03
void yieldOrPauseVotedCaller(victorios::sched::ThreadControlBlock* cur, uint32_t spin) noexcept
{
    if ((spin & 31U) != 31U) {
        asm volatile("pause");
        return;
    }
    KernelState& st                            = kernelState();
    victorios::sched::ThreadControlBlock* next = nullptr;
    {
        victorios::smp::ScopedLockGuard schedGuard(st.schedLock);
        next = st.scheduler.scheduleNextForCpu(currentCpuId(), true);
    }
    if ((next != nullptr) && (next != cur)) {
        switchToThread(cur, next);
    } else if (spin >= 4096U) {
        asm volatile("hlt");
    } else {
        asm volatile("pause");
    }
}

/// @brief Acquire the global voted-net round CAS lock with `IF=1`, yielding on contention.
/// @param cur Active caller thread.
/// @return True when acquired within bounded ticks and spins.
/// @satisfies VICTORIOS-REDUND-004-03
bool acquireVotedRoundLock(victorios::sched::ThreadControlBlock* cur) noexcept
{
    KernelState& st        = kernelState();
    const uint64_t startTk = __atomic_load_n(&st.timerTicks, __ATOMIC_RELAXED);
    for (uint32_t spin = 0U; spin < kMaxVotedRoundLockSpins; ++spin) {
        uint8_t expected = 0U;
        if (__atomic_compare_exchange_n(&st.votedNetRoundLock, &expected, static_cast<uint8_t>(1U), false,
                __ATOMIC_ACQUIRE, __ATOMIC_RELAXED)) {
            return true;
        }
        if ((__atomic_load_n(&st.timerTicks, __ATOMIC_RELAXED) - startTk) > kMaxVotedRoundLockTicks) {
            return false;
        }
        yieldOrPauseVotedCaller(cur, spin);
    }
    return false;
}

/// @brief Drain any pending voted-net replica quarantine and owner handoff before continuing.
/// @param cur Active caller thread.
/// @satisfies VICTORIOS-REDUND-004-08
void drainPendingVotedNetQuarantine(victorios::sched::ThreadControlBlock* cur) noexcept
{
    KernelState& st = kernelState();
    for (uint32_t spin = 0U; spin < 100000U; ++spin) {
        if (__atomic_load_n(&st.votedNetPendingQuarantineMask, __ATOMIC_ACQUIRE) == 0U) {
            return;
        }
        serviceVotedNetQuarantine();
        if (__atomic_load_n(&st.votedNetPendingQuarantineMask, __ATOMIC_ACQUIRE) == 0U) {
            return;
        }
        yieldOrPauseVotedCaller(cur, spin);
    }
}

/// @brief Return the active voted silent data corruption fault-injection kind.
/// @return `LockstepSdc`, `TmrSdc`, or `None`.
/// @satisfies VICTORIOS-REDUND-004-03
victorios::sys::VotedFaultInjectKind activeVotedFaultKind() noexcept
{
    const victorios::sys::LiveFaultInjectMode mode = kernelState().drvLiveFaultInjectMode;
    if (mode == victorios::sys::LiveFaultInjectMode::VoteLockstep) {
        return victorios::sys::VotedFaultInjectKind::LockstepSdc;
    }
    if (mode == victorios::sys::LiveFaultInjectMode::VoteTmr) {
        return victorios::sys::VotedFaultInjectKind::TmrSdc;
    }
    return victorios::sys::VotedFaultInjectKind::None;
}

/// @brief Copy active `SharedIpcBuffer` regions between physical frames using the active `HHDM` backend.
/// @param dstPhys Destination 4 kB-aligned physical address.
/// @param srcPhys Source 4 kB-aligned physical address.
/// @param slice Active buffer regions to copy.
/// @return True when both virtual mappings resolved cleanly.
/// @satisfies VICTORIOS-REDUND-004-03
bool copyIpcBufSlice(uint64_t dstPhys, uint64_t srcPhys, const victorios::sys::IpcBufSlice& slice) noexcept
{
    if (slice.empty())
        return true;
    KernelPageBackend* const backend = kernelState().activePageBackend;
    if ((backend == nullptr) || (dstPhys == 0ULL) || (srcPhys == 0ULL))
        return false;
    auto* const dst       = static_cast<victorios::ipc::SharedIpcBuffer*>(backend->physToVirt(dstPhys));
    const auto* const src = static_cast<const victorios::ipc::SharedIpcBuffer*>(backend->physToVirt(srcPhys));
    if ((dst == nullptr) || (src == nullptr))
        return false;
    slice.copyBetween(*dst, *src);
    return true;
}

/// @brief Call one specific voted `net.elf` replica's private endpoint with interrupts enabled.
/// @param cur Active caller thread.
/// @param slot Target replica slot index (`0..3`).
/// @param badge Sender worker badge preserved across fan-out.
/// @param req Request message payload.
/// @param outRep Output reply message payload.
/// @return Zero on completed reply, or negative kernel errno.
/// @satisfies VICTORIOS-REDUND-004-03
int64_t callSingleVotedReplica(victorios::sched::ThreadControlBlock* cur, uint8_t slot, uint64_t badge,
    const victorios::ipc::IpcMessage& req, victorios::ipc::IpcMessage& outRep) noexcept
{
    const victorios::ipc::Capability repCap {
        .kind     = victorios::ipc::CapabilityKind::Endpoint,
        .rights   = victorios::ipc::CapabilityRights { victorios::ipc::kRightWrite },
        .objectId = kernelBss().votedNetEpIds[slot],
        .badge    = badge,
    };
    return executeIpcCall(cur, repCap, req, outRep, false);
}

/// @brief Build a reply digest from `rep` and the replica's private `SharedIpcBuffer`.
/// @param slot Replica slot index (`0..3`).
/// @param workerIdx Worker buffer index (`0..3`).
/// @param reqLabel Original request `NetOp` opcode value.
/// @param rep Completed reply message from that replica.
/// @return Valid `VoteDigest` combining registers and payload/path `CRC32C`.
/// @satisfies VICTORIOS-REDUND-004-03
victorios::sys::VoteDigest buildSlotReplyDigest(
    uint8_t slot, size_t workerIdx, uint64_t reqLabel, const victorios::ipc::IpcMessage& rep) noexcept
{
    const uint64_t bufPhys = kernelBss().votedNetBufPhys[slot][workerIdx];
    const auto* const buf
        = static_cast<const victorios::ipc::SharedIpcBuffer*>(kernelState().activePageBackend->physToVirt(bufPhys));
    if (buf == nullptr) {
        return victorios::sys::VotedIpcProxy::makeReplyDigest(rep, nullptr, 0U, slot);
    }
    const victorios::sys::IpcBufSlice slice
        = victorios::sys::VotedIpcProxy::classifyNetReplySlice(reqLabel, static_cast<int64_t>(rep.regs[0]));
    const auto* const pathPtr = static_cast<const uint8_t*>(static_cast<const void*>(buf->path));
    if (slice.usePath && (slice.dataBytes > 0U)) {
        return victorios::sys::VotedIpcProxy::makeRecvFromDigest(rep, pathPtr, buf->data, slice.dataBytes, slot);
    }
    if (slice.usePath) {
        return victorios::sys::VotedIpcProxy::makeReplyDigest(rep, pathPtr, victorios::ipc::kIpcPathMax, slot);
    }
    return victorios::sys::VotedIpcProxy::makeReplyDigest(rep, nullptr, 0U, slot);
}

/// @brief Execute a hardware-owning passthrough call directly on the active owner replica.
/// @param cur Active caller thread.
/// @param badge Sender worker badge.
/// @param workerIdx Caller worker buffer index.
/// @param req Request message payload.
/// @param kernelReply Output reply message payload.
/// @return Zero on success, or negative kernel errno.
/// @satisfies VICTORIOS-REDUND-004-03
int64_t executeHardwarePassthrough(victorios::sched::ThreadControlBlock* cur, uint64_t badge, size_t workerIdx,
    const victorios::ipc::IpcMessage& req, victorios::ipc::IpcMessage& kernelReply) noexcept
{
    KernelState& st                              = kernelState();
    KernelBssStorage& bss                        = kernelBss();
    uint8_t ownerSlot                            = static_cast<uint8_t>(victorios::sys::kMaxRedundancyReplicas);
    victorios::sys::VotedReplicaState ownerState = victorios::sys::VotedReplicaState::Unused;
    {
        victorios::smp::ScopedLockGuard guard(st.redundancyLock);
        ownerSlot  = st.votedNetProxy.hardwareOwnerSlot();
        ownerState = st.votedNetProxy.stateOf(ownerSlot);
    }
    if (ownerSlot >= victorios::sys::kMaxRedundancyReplicas) {
        return victorios::abi::kErrIo;
    }
    bool ownerExited = false;
    {
        victorios::smp::ScopedLockGuard schedGuard(st.schedLock);
        ownerExited = (votedNetThreadForSlot(ownerSlot).state == victorios::sched::ThreadState::Exited);
    }
    if ((ownerState == victorios::sys::VotedReplicaState::Quarantined)
        || (ownerState == victorios::sys::VotedReplicaState::Unused) || ownerExited) {
        return victorios::abi::kErrIo;
    }
    const victorios::sys::IpcBufSlice reqSlice = victorios::sys::VotedIpcProxy::classifyNetReqSlice(req);
    if (!copyIpcBufSlice(bss.votedNetBufPhys[ownerSlot][workerIdx], st.votedNetCallerBufPhys[workerIdx], reqSlice)) {
        return victorios::abi::kErrFault;
    }
    const int64_t rc = callSingleVotedReplica(cur, ownerSlot, badge, req, kernelReply);
    if (rc != 0LL) {
        return rc;
    }
    const victorios::sys::IpcBufSlice repSlice
        = victorios::sys::VotedIpcProxy::classifyNetReplySlice(req.label, static_cast<int64_t>(kernelReply.regs[0]));
    return copyIpcBufSlice(st.votedNetCallerBufPhys[workerIdx], bss.votedNetBufPhys[ownerSlot][workerIdx], repSlice)
        ? 0LL
        : victorios::abi::kErrFault;
}

/// @brief Commit one winning voted reply back to the caller buffer and update socket tracking.
/// @param slot Winning physical replica slot index.
/// @param workerIdx Caller worker buffer index.
/// @param req Original request payload.
/// @param winReply Winning reply message payload.
/// @param kernelReply Output reply message payload.
/// @return Zero on success, or `kErrFault` on copy failure.
/// @satisfies VICTORIOS-REDUND-004-03
int64_t copyVotedReplyToCaller(uint8_t slot, size_t workerIdx, const victorios::ipc::IpcMessage& req,
    const victorios::ipc::IpcMessage& winReply, victorios::ipc::IpcMessage& kernelReply) noexcept
{
    KernelState& st       = kernelState();
    KernelBssStorage& bss = kernelBss();
    const victorios::sys::IpcBufSlice repSlice
        = victorios::sys::VotedIpcProxy::classifyNetReplySlice(req.label, static_cast<int64_t>(winReply.regs[0]));
    if (!copyIpcBufSlice(st.votedNetCallerBufPhys[workerIdx], bss.votedNetBufPhys[slot][workerIdx], repSlice)) {
        return victorios::abi::kErrFault;
    }
    kernelReply = winReply;
    victorios::smp::ScopedLockGuard guard(st.redundancyLock);
    st.votedNetProxy.trackSocketOp(req.label, req, static_cast<int64_t>(winReply.regs[0]));
    return 0LL;
}

/// @brief Captured voter and hot-standby replies from one voted `net.elf` fan-out round.
/// @satisfies VICTORIOS-REDUND-004-03
struct VotedRoundOutputs {
    /// @brief Reply messages collected from active voters.
    victorios::ipc::IpcMessage voterReplies[victorios::sys::kMaxRedundancyReplicas] {};
    /// @brief True when voter index `k` completed its IPC round cleanly.
    bool voterOk[victorios::sys::kMaxRedundancyReplicas] {};
    /// @brief Reply messages collected from state-synced hot standbys.
    victorios::ipc::IpcMessage standbyReplies[victorios::sys::kMaxRedundancyReplicas] {};
    /// @brief True when standby index `s` completed its state-sync IPC cleanly.
    bool standbyOk[victorios::sys::kMaxRedundancyReplicas] {};
};

/// @brief Select and commit the winning voter or promoted standby reply after voting.
/// @param plan Active fan-out plan.
/// @param dec Voting decision outcome and winning index.
/// @param promotedMask Physical slot bitmask promoted on `SimplexFallback`.
/// @param out Captured voter and standby replies.
/// @param outWinSlot Output winning physical slot index.
/// @return Pointer to the selected winning reply message, or `nullptr` when none succeeded.
/// @satisfies VICTORIOS-REDUND-004-08
const victorios::ipc::IpcMessage* selectVotedReplySlot(const victorios::sys::VotedIpcPlan& plan,
    const victorios::sys::VoteDecision& dec, uint8_t promotedMask, const VotedRoundOutputs& out,
    uint8_t& outWinSlot) noexcept
{
    if ((dec.outcome == victorios::sys::VoteOutcome::SimplexFallback) && (promotedMask != 0U)) {
        for (uint8_t s = 0U; s < plan.standbyCount; ++s) {
            const unsigned int bit = 1U << static_cast<unsigned int>(plan.standbySlots[s]);
            if (((static_cast<unsigned int>(promotedMask) & bit) != 0U) && out.standbyOk[s]) {
                outWinSlot = plan.standbySlots[s];
                return &out.standbyReplies[s];
            }
        }
    }
    if ((dec.winningIndex < plan.voterCount) && out.voterOk[dec.winningIndex]) {
        outWinSlot = plan.voterSlots[dec.winningIndex];
        return &out.voterReplies[dec.winningIndex];
    }
    return nullptr;
}

/// @brief Collect reply digests and the bitmask of voters whose IPC failed.
/// @param plan Active fan-out plan.
/// @param workerIdx Caller worker buffer index.
/// @param reqLabel Original request `NetOp` opcode value.
/// @param out Captured voter and standby replies.
/// @param digests Output digest array for completed voters.
/// @return Bitmask of compact voter indices that failed IPC.
/// @satisfies VICTORIOS-REDUND-004-08
uint8_t buildVotedRoundDigests(const victorios::sys::VotedIpcPlan& plan, size_t workerIdx, uint64_t reqLabel,
    VotedRoundOutputs& out, victorios::sys::VoteDigest (&digests)[victorios::sys::kMaxRedundancyReplicas]) noexcept
{
    KernelState& st = kernelState();
    bool injectSdc  = false;
    {
        victorios::smp::ScopedLockGuard guard(st.redundancyLock);
        injectSdc = st.votedNetProxy.shouldInjectSdc(activeVotedFaultKind());
    }
    if (injectSdc && (plan.voterCount >= 2U) && out.voterOk[1]) {
        out.voterReplies[1].regs[0] ^= 0x55AAULL;
    }
    unsigned int failedMask = 0U;
    for (uint8_t k = 0U; k < plan.voterCount; ++k) {
        if (out.voterOk[k]) {
            digests[k] = buildSlotReplyDigest(plan.voterSlots[k], workerIdx, reqLabel, out.voterReplies[k]);
        } else {
            failedMask |= (1U << static_cast<unsigned int>(k));
        }
    }
    return static_cast<uint8_t>(failedMask);
}

/// @brief Evaluate reply digests, quarantine dissenters/crashers, and commit the winning reply.
/// @param plan Active fan-out plan.
/// @param workerIdx Caller worker buffer index.
/// @param req Original request message payload.
/// @param out Captured voter and standby replies from the round.
/// @param kernelReply Output winning reply message payload.
/// @return Zero on commit or Simplex fallback, or `kErrIo` when quorum failed.
/// @satisfies VICTORIOS-REDUND-004-08
int64_t commitVotedDecision(const victorios::sys::VotedIpcPlan& plan, size_t workerIdx,
    const victorios::ipc::IpcMessage& req, VotedRoundOutputs& out, victorios::ipc::IpcMessage& kernelReply) noexcept
{
    KernelState& st       = kernelState();
    KernelBssStorage& bss = kernelBss();
    victorios::sys::VoteDigest digests[victorios::sys::kMaxRedundancyReplicas] {};
    const uint8_t failedMask = buildVotedRoundDigests(plan, workerIdx, req.label, out, digests);
    const uint64_t nowTick   = __atomic_load_n(&st.timerTicks, __ATOMIC_RELAXED);
    victorios::sys::VoteDecision dec {};
    uint8_t qMask = 0U;
    uint8_t pMask = 0U;
    {
        victorios::smp::ScopedLockGuard guard(st.redundancyLock);
        dec = bss.redundancyTable.evaluateActiveVoteRound(
            kNetGroupServiceId, digests, plan.voterSlots, plan.voterCount, nowTick);
        dec.dissentingMask = static_cast<uint8_t>(
            static_cast<unsigned int>(dec.dissentingMask) | static_cast<unsigned int>(failedMask));
        for (uint8_t k = 0U; k < plan.voterCount; ++k) {
            if ((static_cast<unsigned int>(failedMask) & (1U << static_cast<unsigned int>(k))) != 0U) {
                (void)bss.redundancyTable.reportReplicaFault(
                    kNetGroupServiceId, plan.voterSlots[k], victorios::sys::FaultReason::ProcessExit, nowTick);
            }
        }
        st.votedNetProxy.applyVoteDecision(dec, plan, qMask, pMask);
    }
    if (qMask != 0U) {
        __atomic_or_fetch(&st.votedNetPendingQuarantineMask, qMask, __ATOMIC_RELEASE);
    }
    if ((dec.outcome != victorios::sys::VoteOutcome::Committed)
        && (dec.outcome != victorios::sys::VoteOutcome::SimplexFallback)) {
        return victorios::abi::kErrIo;
    }
    if (qMask != 0U) {
        writeKernelConsole(dec.outcome == victorios::sys::VoteOutcome::SimplexFallback
                ? "[VICTORIOS] Live voted IPC Simplex fallback: OK\n"
                : "[VICTORIOS] Live voted IPC TMR divergence masked: OK\n");
    }
    uint8_t winSlot                               = 0U;
    const victorios::ipc::IpcMessage* const reply = selectVotedReplySlot(plan, dec, pMask, out, winSlot);
    return reply != nullptr ? copyVotedReplyToCaller(winSlot, workerIdx, req, *reply, kernelReply)
                            : victorios::abi::kErrIo;
}

/// @brief Execute one full `(V, K, S)` voted round across voters and state-synced standbys.
/// @param cur Active caller thread.
/// @param badge Sender worker badge.
/// @param plan Active fan-out plan.
/// @param req Request message payload.
/// @param kernelReply Output winning reply message payload.
/// @return Zero on commit or Simplex fallback, or negative kernel errno.
/// @satisfies VICTORIOS-REDUND-004-08
int64_t executeVotedSvrRound(victorios::sched::ThreadControlBlock* cur, uint64_t badge,
    const victorios::sys::VotedIpcPlan& plan, const victorios::ipc::IpcMessage& req,
    victorios::ipc::IpcMessage& kernelReply) noexcept
{
    KernelState& st        = kernelState();
    KernelBssStorage& bss  = kernelBss();
    const size_t workerIdx = workerIndexForBadge(badge);
    VotedRoundOutputs out {};
    const victorios::sys::IpcBufSlice reqSlice = victorios::sys::VotedIpcProxy::classifyNetReqSlice(req);
    for (uint8_t k = 0U; k < plan.voterCount; ++k) {
        const uint8_t slot = plan.voterSlots[k];
        out.voterOk[k]
            = copyIpcBufSlice(bss.votedNetBufPhys[slot][workerIdx], st.votedNetCallerBufPhys[workerIdx], reqSlice)
            && (callSingleVotedReplica(cur, slot, badge, req, out.voterReplies[k]) == 0LL);
    }
    for (uint8_t s = 0U; s < plan.standbyCount; ++s) {
        const uint8_t slot = plan.standbySlots[s];
        out.standbyOk[s]
            = copyIpcBufSlice(bss.votedNetBufPhys[slot][workerIdx], st.votedNetCallerBufPhys[workerIdx], reqSlice)
            && (callSingleVotedReplica(cur, slot, badge, req, out.standbyReplies[s]) == 0LL);
    }
    if (plan.simplexMode && (plan.voterCount == 1U)) {
        return out.voterOk[0]
            ? copyVotedReplyToCaller(plan.voterSlots[0], workerIdx, req, out.voterReplies[0], kernelReply)
            : victorios::abi::kErrIo;
    }
    return commitVotedDecision(plan, workerIdx, req, out, kernelReply);
}

/// @brief Handle `NetOp::ServerShutdown` fan-out across all live voted `net.elf` replicas.
/// @param cur Active caller thread.
/// @param badge Sender worker badge.
/// @param plan Active fan-out plan.
/// @param req Shutdown request payload.
/// @param kernelReply Output reply message.
/// @return Zero always after notifying live replicas.
/// @satisfies VICTORIOS-REDUND-004-08
int64_t fanOutVotedShutdown(victorios::sched::ThreadControlBlock* cur, uint64_t badge,
    const victorios::sys::VotedIpcPlan& plan, const victorios::ipc::IpcMessage& req,
    victorios::ipc::IpcMessage& kernelReply) noexcept
{
    (void)plan;
    KernelState& st   = kernelState();
    const uint8_t cnt = __atomic_load_n(&st.votedNetReplicaCountAtomic, __ATOMIC_ACQUIRE);
    bool live[victorios::sys::kMaxRedundancyReplicas] {};
    {
        victorios::smp::ScopedLockGuard guard(st.redundancyLock);
        for (uint8_t slot = 0U; (slot < cnt) && (slot < victorios::sys::kMaxRedundancyReplicas); ++slot) {
            live[slot] = (st.votedNetProxy.stateOf(slot) != victorios::sys::VotedReplicaState::Quarantined);
        }
    }
    {
        victorios::smp::ScopedLockGuard schedGuard(st.schedLock);
        for (uint8_t slot = 0U; (slot < cnt) && (slot < victorios::sys::kMaxRedundancyReplicas); ++slot) {
            live[slot] = live[slot] && (votedNetThreadForSlot(slot).state != victorios::sched::ThreadState::Exited);
        }
    }
    for (uint8_t slot = 0U; (slot < cnt) && (slot < victorios::sys::kMaxRedundancyReplicas); ++slot) {
        if (live[slot]) {
            victorios::ipc::IpcMessage sink {};
            // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best-effort replica shutdown fan-out
            (void)callSingleVotedReplica(cur, slot, badge, req, sink);
        }
    }
    kernelReply.label   = req.label;
    kernelReply.regs[0] = 0ULL;
    return 0LL;
}

/// @brief Close a shadow descriptor on the live `NIC` hardware owner after a voted `Close`.
/// @param cur Active caller thread.
/// @param badge Sender worker badge.
/// @param ownerSlot Replica slot currently owning `NIC` hardware capabilities.
/// @param hwCloseSockId Shadow descriptor to close on `ownerSlot`.
/// @satisfies VICTORIOS-REDUND-004-08
void closeOwnerShadowSocket(
    victorios::sched::ThreadControlBlock* cur, uint64_t badge, uint8_t ownerSlot, int32_t hwCloseSockId) noexcept
{
    if ((hwCloseSockId < 0) || (ownerSlot >= victorios::sys::kMaxRedundancyReplicas)) {
        return;
    }
    KernelState& st                              = kernelState();
    victorios::sys::VotedReplicaState ownerState = victorios::sys::VotedReplicaState::Unused;
    {
        victorios::smp::ScopedLockGuard guard(st.redundancyLock);
        ownerState = st.votedNetProxy.stateOf(ownerSlot);
    }
    bool ownerExited = false;
    {
        victorios::smp::ScopedLockGuard schedGuard(st.schedLock);
        ownerExited = (votedNetThreadForSlot(ownerSlot).state == victorios::sched::ThreadState::Exited);
    }
    if ((ownerState == victorios::sys::VotedReplicaState::Quarantined)
        || (ownerState == victorios::sys::VotedReplicaState::Unused) || ownerExited) {
        return;
    }
    victorios::ipc::IpcMessage closeReq {};
    closeReq.label   = static_cast<uint64_t>(victorios::ipc::NetOp::Close);
    closeReq.regs[0] = static_cast<uint64_t>(static_cast<int64_t>(hwCloseSockId));
    victorios::ipc::IpcMessage sink {};
    // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - close owner shadow descriptor
    (void)callSingleVotedReplica(cur, ownerSlot, badge, closeReq, sink);
}

} // namespace

/// @brief Linearise, fan out, vote, and commit one synchronous `net.elf` IPC call with `IF=1`.
/// @satisfies VICTORIOS-REDUND-004-08
int64_t executeVotedIpcCall(victorios::sched::ThreadControlBlock* cur, const victorios::ipc::Capability& cap,
    const victorios::ipc::IpcMessage& reqCopy, victorios::ipc::IpcMessage& kernelReply) noexcept
{
    KernelState& st = kernelState();
    if (!acquireVotedRoundLock(cur)) {
        return victorios::abi::kErrAgain;
    }
    victorios::types::ScopeExit unlock(
        [&st]() noexcept { __atomic_store_n(&st.votedNetRoundLock, static_cast<uint8_t>(0U), __ATOMIC_RELEASE); });
    if (__atomic_load_n(&st.votedNetPendingQuarantineMask, __ATOMIC_ACQUIRE) != 0U) {
        drainPendingVotedNetQuarantine(cur);
    }
    const size_t workerIdx = workerIndexForBadge(cap.badge);
    const auto* const buf  = static_cast<const victorios::ipc::SharedIpcBuffer*>(st.activePageBackend != nullptr
            ? st.activePageBackend->physToVirt(st.votedNetCallerBufPhys[workerIdx])
            : nullptr);
    const uint8_t* const pathBytes
        = buf != nullptr ? static_cast<const uint8_t*>(static_cast<const void*>(buf->path)) : nullptr;
    victorios::sys::VotedIpcPlan plan {};
    {
        victorios::smp::ScopedLockGuard guard(st.redundancyLock);
        plan = st.votedNetProxy.buildCallPlan(reqCopy.label, pathBytes, victorios::ipc::kIpcPathMax,
            static_cast<int32_t>(static_cast<int64_t>(reqCopy.regs[0])), reqCopy.regs[2] != 0ULL);
    }
    const auto op = static_cast<victorios::ipc::NetOp>(reqCopy.label);
    if (op == victorios::ipc::NetOp::ServerShutdown) {
        return fanOutVotedShutdown(cur, cap.badge, plan, reqCopy, kernelReply);
    }
    if (plan.hardwarePassthrough) {
        const int64_t rc = executeHardwarePassthrough(cur, cap.badge, workerIdx, reqCopy, kernelReply);
        if ((rc == 0LL)
            && ((op == victorios::ipc::NetOp::Connect)
                || ((op == victorios::ipc::NetOp::SendTo) && (reqCopy.regs[2] != 0ULL)))) {
            victorios::smp::ScopedLockGuard guard(st.redundancyLock);
            st.votedNetProxy.markExternalSocket(static_cast<int32_t>(static_cast<int64_t>(reqCopy.regs[0])));
        }
        return rc;
    }
    const int64_t rc = executeVotedSvrRound(cur, cap.badge, plan, reqCopy, kernelReply);
    if (op == victorios::ipc::NetOp::Close) {
        closeOwnerShadowSocket(cur, cap.badge, plan.hardwareOwnerSlot, plan.hwCloseSockId);
    }
    return rc;
}

} // namespace victorios::kernel
