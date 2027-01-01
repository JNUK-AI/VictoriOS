#include "KernelDeclarations.hpp"
#include "victorios/fs/Ext2Types.hpp"
#include "victorios/fs/MountProviderOps.hpp"

/// @brief Live Active-Standby `(1, 1, 1)` and voted `(3, 2, 1)` `TMR` runtime with outbound replay for `vfs.elf`.
namespace victorios::kernel {

static_assert(victorios::sys::kVfsDeferredMountStatus == victorios::fs::kVfsDeferredMountWait,
    "VFS deferred mount status must match MountProviderOps");
static_assert(victorios::sys::kVfsDeferredWireReqBytes == sizeof(victorios::fs::MountWireReq),
    "VFS deferred wire request size must match MountWireReq");
static_assert(
    victorios::sys::kVfsStatFsBytes == sizeof(victorios::fs::Ext2StatFs), "StatFs payload size must match Ext2StatFs");
static_assert(victorios::sys::kVfsRtcDateTimeBytes == sizeof(victorios::hal::RtcDateTime),
    "RTC payload size must match RtcDateTime");

namespace {

/// @brief Logical service identifier for `vfs.elf`.
inline constexpr uint32_t kVfsGroupServiceId = 3U;

/// @brief Maximum monotonic tick wait for all `vfs.elf` replicas to enter receive wait.
inline constexpr uint64_t kMaxVfsReadyTicks = 500ULL;

/// @brief Maximum bounded spins waiting for `vfs.elf` replicas to enter receive wait.
inline constexpr uint32_t kMaxVfsReadySpins = 400000U;

/// @brief Map a sender capability badge to its `posix.elf` worker buffer index (`0..3`).
/// @param badge Capability badge stamped on the front-door `IPC` call.
/// @return Worker buffer index in `[0, kMaxServerWorkers)`.
/// @satisfies VICTORIOS-REDUND-005-05
size_t vfsWorkerIndexForBadge(uint64_t badge) noexcept
{
    if ((badge > victorios::ipc::kVfsWorkerBadgeBase)
        && (badge < victorios::ipc::kVfsWorkerBadgeBase + victorios::ipc::kMaxServerWorkers)) {
        return static_cast<size_t>(badge - victorios::ipc::kVfsWorkerBadgeBase);
    }
    return 0U;
}

/// @brief Copy active `SharedIpcBuffer` regions between physical frames using the active `HHDM` backend.
/// @param dstPhys Destination physical base address.
/// @param srcPhys Source physical base address.
/// @param slice Active buffer regions to copy.
/// @return True when both virtual pointers resolved cleanly.
/// @satisfies VICTORIOS-REDUND-005-05
bool copyVfsIpcBufSlice(uint64_t dstPhys, uint64_t srcPhys, const victorios::sys::IpcBufSlice& slice) noexcept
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

/// @brief Target replica and grant options bundled for `callSingleVotedVfsReplica`.
/// @satisfies VICTORIOS-REDUND-005-05
struct VfsReplicaCallSpec {
    /// @brief Target replica slot index (`0..3`).
    uint8_t slot { 0U };
    /// @brief Sender worker badge preserved across fan-out.
    uint64_t badge { 0ULL };
    /// @brief True when capability grant is permitted (`FbGetMapCap` on leader).
    bool allowGrant { false };
};

/// @brief Caller context bundled for `completeSingleVoterVfsRound` and `executeVotedVfsRound`.
/// @satisfies VICTORIOS-REDUND-005-05
struct VfsRoundCtx {
    /// @brief Active caller thread (`posix.elf`).
    victorios::sched::ThreadControlBlock* cur { nullptr };
    /// @brief Sender worker badge preserved across fan-out.
    uint64_t badge { 0ULL };
    /// @brief Incoming `VfsOp` request payload.
    const victorios::ipc::IpcMessage* req { nullptr };
    /// @brief True when capability grant is permitted (`IpcCall`).
    bool allowGrant { false };
};

/// @brief Call one specific replicated `vfs.elf` slot's private endpoint with interrupts enabled.
/// @param cur Active caller thread (`posix.elf`).
/// @param spec Target replica slot, worker badge, and grant flag.
/// @param req Request message payload.
/// @param outRep Output reply message payload.
/// @return Zero on completed reply, or negative kernel errno.
/// @satisfies VICTORIOS-REDUND-005-05
int64_t callSingleVotedVfsReplica(victorios::sched::ThreadControlBlock* cur, const VfsReplicaCallSpec& spec,
    const victorios::ipc::IpcMessage& req, victorios::ipc::IpcMessage& outRep) noexcept
{
    bool exited = false;
    {
        victorios::smp::ScopedLockGuard schedGuard(kernelState().schedLock);
        exited = (votedVfsThreadForSlot(spec.slot).state == victorios::sched::ThreadState::Exited);
    }
    if (exited) {
        return victorios::abi::kErrPipe;
    }
    const victorios::ipc::Capability repCap {
        .kind     = victorios::ipc::CapabilityKind::Endpoint,
        .rights   = victorios::ipc::CapabilityRights { victorios::ipc::kRightWrite },
        .objectId = kernelBss().votedVfsEpIds[spec.slot],
        .badge    = spec.badge,
    };
    return executeIpcCall(cur, repCap, req, outRep, spec.allowGrant);
}

/// @brief Captured voter and hot-standby replies from one replicated `vfs.elf` round.
/// @satisfies VICTORIOS-REDUND-005-05
struct VotedVfsRoundOutputs {
    /// @brief Reply messages collected from active voters.
    victorios::ipc::IpcMessage voterReplies[victorios::sys::kMaxRedundancyReplicas] {};
    /// @brief True when voter index `k` completed its IPC round cleanly.
    bool voterOk[victorios::sys::kMaxRedundancyReplicas] {};
    /// @brief Reply messages collected from state-synchronised hot standbys.
    victorios::ipc::IpcMessage standbyReplies[victorios::sys::kMaxRedundancyReplicas] {};
    /// @brief True when standby index `s` completed its replay round cleanly.
    bool standbyOk[victorios::sys::kMaxRedundancyReplicas] {};
};

/// @brief Build a reply digest from `rep`, the replica's `SharedIpcBuffer`, and staged writes.
/// @param slot Replica slot index (`0..3`).
/// @param rep Completed reply message from that replica.
/// @return Valid `VoteDigest` combining registers, selected `path`/`data` `CRC32C`, and staged write digest.
/// @satisfies VICTORIOS-REDUND-005-05
victorios::sys::VoteDigest buildVfsSlotReplyDigest(uint8_t slot, const victorios::ipc::IpcMessage& rep) noexcept
{
    const victorios::sys::VfsReplyPayloadSpec spec
        = victorios::sys::VotedVfsProxy::classifyVfsReplyPayload(rep.label, static_cast<int64_t>(rep.regs[0]));
    const auto* const buf = static_cast<const victorios::ipc::SharedIpcBuffer*>(
        kernelState().activePageBackend->physToVirt(kernelBss().votedVfsBufPhys[slot]));
    const uint8_t* const pathPtr
        = buf != nullptr ? static_cast<const uint8_t*>(static_cast<const void*>(buf->path)) : nullptr;
    const uint8_t* const dataPtr = buf != nullptr ? buf->data : nullptr;
    victorios::sys::VoteDigest d = victorios::sys::VotedVfsProxy::makeReplyDigest(rep, pathPtr, dataPtr, spec, slot);
    if (__atomic_load_n(&kernelState().votedVfsStagingWrites, __ATOMIC_ACQUIRE) != 0U) {
        d.regs[3] ^= static_cast<uint64_t>(kernelBss().votedVfsStagedWrites[slot].summaryDigest());
    }
    return d;
}

/// @brief Select the winning voter or promoted standby reply after voting.
/// @param plan Active fan-out plan.
/// @param dec Voting decision outcome and winning index.
/// @param promotedMask Physical slot bitmask promoted on `SimplexFallback`.
/// @param out Captured voter and standby replies.
/// @param outWinSlot Output winning physical slot index.
/// @return Pointer to the selected winning reply message, or `nullptr` when none succeeded.
/// @satisfies VICTORIOS-REDUND-005-05
const victorios::ipc::IpcMessage* selectVfsReplySlot(const victorios::sys::VotedIpcPlan& plan,
    const victorios::sys::VoteDecision& dec, uint8_t promotedMask, const VotedVfsRoundOutputs& out,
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

/// @brief Collect reply digests, apply optional `TMR` silent data corruption injection, and evaluate quorum.
/// @param plan Active fan-out plan.
/// @param out Captured voter and standby replies.
/// @param outQuarantineMask Output bitmask of newly quarantined physical slots.
/// @param outPromotedMask Output bitmask of newly promoted physical slots.
/// @return Evaluated `VoteDecision`.
/// @satisfies VICTORIOS-REDUND-005-10
victorios::sys::VoteDecision evaluateVotedVfsDigests(const victorios::sys::VotedIpcPlan& plan,
    VotedVfsRoundOutputs& out, uint8_t& outQuarantineMask, uint8_t& outPromotedMask) noexcept
{
    KernelState& st       = kernelState();
    KernelBssStorage& bss = kernelBss();
    bool injectSdc        = false;
    {
        const victorios::sys::VfsFaultInjectKind kind
            = (st.drvLiveFaultInjectMode == victorios::sys::LiveFaultInjectMode::VfsTmrSdc)
            ? victorios::sys::VfsFaultInjectKind::TmrSdc
            : victorios::sys::VfsFaultInjectKind::None;
        victorios::smp::ScopedLockGuard guard(st.redundancyLock);
        injectSdc = st.votedVfsProxy.shouldInjectSdc(kind);
    }
    if (injectSdc && (plan.voterCount >= 2U) && out.voterOk[1]) {
        out.voterReplies[1].regs[0] ^= 0x55AAULL;
    }
    victorios::sys::VoteDigest digests[victorios::sys::kMaxRedundancyReplicas] {};
    unsigned int failedMask = 0U;
    for (uint8_t k = 0U; k < plan.voterCount; ++k) {
        if (out.voterOk[k]) {
            digests[k] = buildVfsSlotReplyDigest(plan.voterSlots[k], out.voterReplies[k]);
        } else {
            failedMask |= (1U << static_cast<unsigned int>(k));
        }
    }
    const uint64_t nowTick = __atomic_load_n(&st.timerTicks, __ATOMIC_RELAXED);
    victorios::smp::ScopedLockGuard guard(st.redundancyLock);
    victorios::sys::VoteDecision dec = bss.redundancyTable.evaluateActiveVoteRound(
        kVfsGroupServiceId, digests, plan.voterSlots, plan.voterCount, nowTick);
    dec.dissentingMask = static_cast<uint8_t>(static_cast<unsigned int>(dec.dissentingMask) | failedMask);
    for (uint8_t k = 0U; k < plan.voterCount; ++k) {
        if ((failedMask & (1U << static_cast<unsigned int>(k))) != 0U) {
            (void)bss.redundancyTable.reportReplicaFault(
                kVfsGroupServiceId, plan.voterSlots[k], victorios::sys::FaultReason::ProcessExit, nowTick);
        }
    }
    st.votedVfsProxy.applyVoteDecision(dec, plan, outQuarantineMask, outPromotedMask);
    return dec;
}

/// @brief Quarantine any standby replica whose staged write summary diverges from `winSlot`.
/// @param plan Active fan-out plan.
/// @param out Captured standby outcomes.
/// @param winSlot Winning physical replica slot index.
/// @satisfies VICTORIOS-REDUND-005-10
static void quarantineBadVfsStandbys(
    const victorios::sys::VotedIpcPlan& plan, const VotedVfsRoundOutputs& out, uint8_t winSlot) noexcept
{
    KernelState& st               = kernelState();
    KernelBssStorage& bss         = kernelBss();
    const uint32_t winWriteDigest = bss.votedVfsStagedWrites[winSlot].summaryDigest();
    uint8_t standbyQMask          = 0U;
    for (uint8_t s = 0U; s < plan.standbyCount; ++s) {
        const uint8_t sSlot = plan.standbySlots[s];
        if (sSlot == winSlot) {
            continue;
        }
        const bool badStandby = !out.standbyOk[s] || bss.votedVfsStagedWrites[sSlot].overflowed()
            || (bss.votedVfsStagedWrites[sSlot].summaryDigest() != winWriteDigest);
        if (!badStandby) {
            continue;
        }
        victorios::smp::ScopedLockGuard guard(st.redundancyLock);
        standbyQMask = static_cast<uint8_t>(static_cast<unsigned int>(standbyQMask)
            | static_cast<unsigned int>(st.votedVfsProxy.quarantineSlotForEdac(sSlot)));
    }
    if (standbyQMask != 0U) {
        __atomic_or_fetch(&st.votedVfsPendingQuarantineMask, standbyQMask, __ATOMIC_RELEASE);
    }
}

/// @brief Evaluate reply digests, quarantine dissenters/crashers, and commit the winning VFS reply.
/// @param ctx Active caller request context.
/// @param plan Active fan-out plan.
/// @param out Captured voter and standby replies.
/// @param kernelReply Output winning reply message.
/// @return Zero on commit or Simplex fallback, or `kErrIo` when quorum failed.
/// @satisfies VICTORIOS-REDUND-005-05
int64_t commitVotedVfsDecision(const VfsRoundCtx& ctx, const victorios::sys::VotedIpcPlan& plan,
    VotedVfsRoundOutputs& out, victorios::ipc::IpcMessage& kernelReply) noexcept
{
    KernelState& st                        = kernelState();
    KernelBssStorage& bss                  = kernelBss();
    const size_t workerIdx                 = vfsWorkerIndexForBadge(ctx.badge);
    uint8_t qMask                          = 0U;
    uint8_t pMask                          = 0U;
    const victorios::sys::VoteDecision dec = evaluateVotedVfsDigests(plan, out, qMask, pMask);
    if (qMask != 0U)
        __atomic_or_fetch(&st.votedVfsPendingQuarantineMask, qMask, __ATOMIC_RELEASE);
    if ((dec.outcome != victorios::sys::VoteOutcome::Committed)
        && (dec.outcome != victorios::sys::VoteOutcome::SimplexFallback))
        return victorios::abi::kErrIo;
    if (qMask != 0U) {
        writeKernelConsole(dec.outcome == victorios::sys::VoteOutcome::SimplexFallback
                ? "[VICTORIOS] Live voted VFS Simplex fallback: OK\n"
                : "[VICTORIOS] Live voted VFS TMR divergence masked: OK\n");
    }
    uint8_t winSlot                               = 0U;
    const victorios::ipc::IpcMessage* const reply = selectVfsReplySlot(plan, dec, pMask, out, winSlot);
    if (reply == nullptr)
        return victorios::abi::kErrIo;
    const bool stageWrites = (__atomic_load_n(&st.votedVfsStagingWrites, __ATOMIC_ACQUIRE) != 0U);
    if (stageWrites && (flushVotedVfsStagedWrites(ctx.cur, winSlot) != 0LL)) {
        return victorios::abi::kErrIo;
    }
    if (stageWrites) {
        quarantineBadVfsStandbys(plan, out, winSlot);
    }
    const victorios::sys::IpcBufSlice repSlice
        = victorios::sys::VotedVfsProxy::classifyVfsReplySlice(ctx.req->label, static_cast<int64_t>(reply->regs[0]));
    if (!copyVfsIpcBufSlice(st.votedVfsCallerBufPhys[workerIdx], bss.votedVfsBufPhys[winSlot], repSlice))
        return victorios::abi::kErrIo;
    kernelReply = *reply;
    return 0LL;
}

/// @brief Handle Active-Standby `(1, 1, 1)` or `SimplexSafe` round completion and mid-round crash failover.
/// @param ctx Caller thread, badge, request payload, and grant flag.
/// @param plan Active fan-out plan (`voterCount == 1`).
/// @param out Captured voter and standby replies.
/// @param kernelReply Output reply message payload.
/// @return Zero on success, or `kErrIo` when no surviving replica completed the request.
/// @satisfies VICTORIOS-REDUND-005-10
int64_t completeSingleVoterVfsRound(const VfsRoundCtx& ctx, const victorios::sys::VotedIpcPlan& plan,
    VotedVfsRoundOutputs& out, victorios::ipc::IpcMessage& kernelReply) noexcept
{
    KernelState& st        = kernelState();
    KernelBssStorage& bss  = kernelBss();
    const size_t workerIdx = vfsWorkerIndexForBadge(ctx.badge);
    {
        victorios::smp::ScopedLockGuard guard(st.redundancyLock);
        (void)st.votedVfsProxy.shouldInjectSdc(victorios::sys::VfsFaultInjectKind::None);
    }
    const auto copyReply = [&](uint8_t slot, const victorios::ipc::IpcMessage& rep) noexcept {
        const victorios::sys::IpcBufSlice s
            = victorios::sys::VotedVfsProxy::classifyVfsReplySlice(ctx.req->label, static_cast<int64_t>(rep.regs[0]));
        if (!copyVfsIpcBufSlice(st.votedVfsCallerBufPhys[workerIdx], bss.votedVfsBufPhys[slot], s))
            return false;
        kernelReply = rep;
        return true;
    };
    if ((out.voterOk[0]) && (copyReply(plan.voterSlots[0], out.voterReplies[0])))
        return 0LL;
    const uint64_t nowTick = __atomic_load_n(&st.timerTicks, __ATOMIC_RELAXED);
    uint8_t qMask          = 0U;
    {
        victorios::smp::ScopedLockGuard guard(st.redundancyLock);
        (void)bss.redundancyTable.reportReplicaFault(
            kVfsGroupServiceId, plan.voterSlots[0], victorios::sys::FaultReason::ProcessExit, nowTick);
        qMask = st.votedVfsProxy.quarantineSlotForEdac(plan.voterSlots[0]);
    }
    if (qMask != 0U)
        __atomic_or_fetch(&st.votedVfsPendingQuarantineMask, qMask, __ATOMIC_RELEASE);
    if (plan.standbyCount == 0U)
        return victorios::abi::kErrIo;
    const uint8_t standbySlot                  = plan.standbySlots[0];
    const victorios::sys::IpcBufSlice reqSlice = victorios::sys::VotedVfsProxy::classifyVfsReqSlice(*ctx.req);
    if (!out.standbyOk[0]) {
        bss.votedVfsOutboundLog.reset();
        __atomic_store_n(&st.votedVfsIsLeader, static_cast<uint8_t>(1U), __ATOMIC_RELEASE);
        __atomic_store_n(&st.votedVfsActiveSlotPml4, votedVfsThreadForSlot(standbySlot).pml4Physical, __ATOMIC_RELEASE);
        const VfsReplicaCallSpec callSpec { standbySlot, ctx.badge, ctx.allowGrant };
        out.standbyOk[0]
            = copyVfsIpcBufSlice(bss.votedVfsBufPhys[standbySlot], st.votedVfsCallerBufPhys[workerIdx], reqSlice)
            && (callSingleVotedVfsReplica(ctx.cur, callSpec, *ctx.req, out.standbyReplies[0]) == 0LL);
        __atomic_store_n(&st.votedVfsActiveSlotPml4, 0ULL, __ATOMIC_RELEASE);
        __atomic_store_n(&st.votedVfsIsLeader, static_cast<uint8_t>(0U), __ATOMIC_RELEASE);
    }
    return ((out.standbyOk[0]) && (copyReply(standbySlot, out.standbyReplies[0]))) ? 0LL : victorios::abi::kErrIo;
}

/// @brief Short-circuit a pure-read outbound-log overflow or abort when writes were staged.
/// @param ctx Caller context.
/// @param slot Leader physical replica slot index.
/// @param stageWrites True when outbound block writes were staged for this round.
/// @param leaderReply Leader reply message.
/// @param kernelReply Output reply when pure-read overflow succeeds.
/// @return `1` on pure-read success, or `kErrIo` when writes were staged or copy failed.
/// @satisfies VICTORIOS-REDUND-005-10
static int64_t handleVfsLeaderLogOverflow(const VfsRoundCtx& ctx, uint8_t slot, bool stageWrites,
    const victorios::ipc::IpcMessage& leaderReply, victorios::ipc::IpcMessage& kernelReply) noexcept
{
    if (stageWrites && (kernelBss().votedVfsStagedWrites[slot].count() > 0U)) {
        return victorios::abi::kErrIo;
    }
    const size_t workerIdx                     = vfsWorkerIndexForBadge(ctx.badge);
    const victorios::sys::IpcBufSlice repSlice = victorios::sys::VotedVfsProxy::classifyVfsReplySlice(
        ctx.req->label, static_cast<int64_t>(leaderReply.regs[0]));
    if (!copyVfsIpcBufSlice(
            kernelState().votedVfsCallerBufPhys[workerIdx], kernelBss().votedVfsBufPhys[slot], repSlice)) {
        return victorios::abi::kErrIo;
    }
    kernelReply = leaderReply;
    return 1LL;
}

/// @brief Invoke voters for one `VfsOp` round, masking staged-write overflows and returning early on read-log overflow.
/// @param ctx Caller context.
/// @param plan Active fan-out plan.
/// @param reqSlice Classified request buffer regions.
/// @param out Output voter reply container.
/// @param kernelReply Output reply when a pure-read outbound log overflows cleanly.
/// @return `0` to continue voting, `1` when pure-read overflow returned leader reply, or negative errno.
/// @satisfies VICTORIOS-REDUND-005-05
static int64_t runVotedVfsVoterFanOut(const VfsRoundCtx& ctx, const victorios::sys::VotedIpcPlan& plan,
    const victorios::sys::IpcBufSlice& reqSlice, VotedVfsRoundOutputs& out,
    victorios::ipc::IpcMessage& kernelReply) noexcept
{
    KernelState& st        = kernelState();
    KernelBssStorage& bss  = kernelBss();
    const size_t workerIdx = vfsWorkerIndexForBadge(ctx.badge);
    const bool stageWrites = (plan.voterCount >= 2U);
    bool haveLeader        = false;
    for (uint8_t k = 0U; k < plan.voterCount; ++k) {
        const uint8_t slot   = plan.voterSlots[k];
        const bool runLeader = !haveLeader;
        if (runLeader) {
            bss.votedVfsOutboundLog.reset();
        } else {
            bss.votedVfsOutboundLog.beginReplay();
        }
        __atomic_store_n(&st.votedVfsIsLeader, static_cast<uint8_t>(runLeader ? 1U : 0U), __ATOMIC_RELEASE);
        __atomic_store_n(&st.votedVfsActiveSlotPml4, votedVfsThreadForSlot(slot).pml4Physical, __ATOMIC_RELEASE);
        const VfsReplicaCallSpec callSpec { slot, ctx.badge, runLeader && ctx.allowGrant };
        out.voterOk[k] = copyVfsIpcBufSlice(bss.votedVfsBufPhys[slot], st.votedVfsCallerBufPhys[workerIdx], reqSlice)
            && (callSingleVotedVfsReplica(ctx.cur, callSpec, *ctx.req, out.voterReplies[k]) == 0LL);
        __atomic_store_n(&st.votedVfsActiveSlotPml4, 0ULL, __ATOMIC_RELEASE);
        if (stageWrites && bss.votedVfsStagedWrites[slot].overflowed()) {
            out.voterOk[k] = false;
        }
        if (runLeader && out.voterOk[k]) {
            haveLeader = true;
            if (bss.votedVfsOutboundLog.overflowed()) {
                return handleVfsLeaderLogOverflow(ctx, slot, stageWrites, out.voterReplies[k], kernelReply);
            }
        }
    }
    return 0LL;
}

/// @brief Execute one replicated `VfsOp` round across voters and standbys with outbound replay.
/// @param ctx Caller thread, badge, request payload, and grant flag.
/// @param plan Active fan-out plan.
/// @param kernelReply Output winning reply message.
/// @return Zero on success, or negative kernel errno.
/// @satisfies VICTORIOS-REDUND-005-10
int64_t executeVotedVfsRound(
    const VfsRoundCtx& ctx, const victorios::sys::VotedIpcPlan& plan, victorios::ipc::IpcMessage& kernelReply) noexcept
{
    KernelState& st                            = kernelState();
    KernelBssStorage& bss                      = kernelBss();
    const size_t workerIdx                     = vfsWorkerIndexForBadge(ctx.badge);
    const victorios::sys::IpcBufSlice reqSlice = victorios::sys::VotedVfsProxy::classifyVfsReqSlice(*ctx.req);
    bss.votedVfsOutboundLog.reset();
    const bool stageWrites = (plan.voterCount >= 2U);
    if (stageWrites) {
        bss.votedVfsStagedPoolUsed = 0U;
        for (size_t s = 0U; s < victorios::sys::kMaxRedundancyReplicas; ++s) {
            bss.votedVfsStagedWrites[s].reset();
        }
    }
    __atomic_store_n(&st.votedVfsStagingWrites, static_cast<uint8_t>(stageWrites ? 1U : 0U), __ATOMIC_RELEASE);
    __atomic_store_n(&st.votedVfsRoundActive, static_cast<uint8_t>(1U), __ATOMIC_RELEASE);
    victorios::types::ScopeExit endRound([&st]() noexcept {
        __atomic_store_n(&st.votedVfsActiveSlotPml4, 0ULL, __ATOMIC_RELEASE);
        __atomic_store_n(&st.votedVfsIsLeader, static_cast<uint8_t>(0U), __ATOMIC_RELEASE);
        __atomic_store_n(&st.votedVfsStagingWrites, static_cast<uint8_t>(0U), __ATOMIC_RELEASE);
        __atomic_store_n(&st.votedVfsRoundActive, static_cast<uint8_t>(0U), __ATOMIC_RELEASE);
    });
    VotedVfsRoundOutputs out {};
    const int64_t fanRc = runVotedVfsVoterFanOut(ctx, plan, reqSlice, out, kernelReply);
    if (fanRc != 0LL) {
        return fanRc > 0LL ? 0LL : fanRc;
    }
    __atomic_store_n(&st.votedVfsIsLeader, static_cast<uint8_t>(0U), __ATOMIC_RELEASE);
    for (uint8_t s = 0U; s < plan.standbyCount; ++s) {
        const uint8_t slot = plan.standbySlots[s];
        bss.votedVfsOutboundLog.beginReplay();
        __atomic_store_n(&st.votedVfsActiveSlotPml4, votedVfsThreadForSlot(slot).pml4Physical, __ATOMIC_RELEASE);
        const VfsReplicaCallSpec callSpec { slot, ctx.badge, false };
        out.standbyOk[s] = copyVfsIpcBufSlice(bss.votedVfsBufPhys[slot], st.votedVfsCallerBufPhys[workerIdx], reqSlice)
            && (callSingleVotedVfsReplica(ctx.cur, callSpec, *ctx.req, out.standbyReplies[s]) == 0LL);
        __atomic_store_n(&st.votedVfsActiveSlotPml4, 0ULL, __ATOMIC_RELEASE);
    }
    return plan.voterCount == 1U ? completeSingleVoterVfsRound(ctx, plan, out, kernelReply)
                                 : commitVotedVfsDecision(ctx, plan, out, kernelReply);
}

/// @brief Fan out `VfsOp::Shutdown` so exactly one replica flushes `ext2` and shuts down `blk`/`drv`.
/// @param cur Active caller thread.
/// @param badge Sender worker badge.
/// @param req Shutdown request payload.
/// @param kernelReply Output reply message.
/// @return Zero always after notifying live replicas.
/// @satisfies VICTORIOS-REDUND-005-10
int64_t fanOutVotedVfsShutdown(victorios::sched::ThreadControlBlock* cur, uint64_t badge,
    const victorios::ipc::IpcMessage& req, victorios::ipc::IpcMessage& kernelReply) noexcept
{
    KernelState& st   = kernelState();
    const uint8_t cnt = __atomic_load_n(&st.votedVfsReplicaCountAtomic, __ATOMIC_ACQUIRE);
    bool notQuarantined[victorios::sys::kMaxRedundancyReplicas] {};
    {
        victorios::smp::ScopedLockGuard guard(st.redundancyLock);
        for (uint8_t slot = 0U; (slot < cnt) && (slot < victorios::sys::kMaxRedundancyReplicas); ++slot) {
            notQuarantined[slot] = (st.votedVfsProxy.stateOf(slot) != victorios::sys::VotedReplicaState::Quarantined);
        }
    }
    bool live[victorios::sys::kMaxRedundancyReplicas] {};
    {
        victorios::smp::ScopedLockGuard schedGuard(st.schedLock);
        for (uint8_t slot = 0U; (slot < cnt) && (slot < victorios::sys::kMaxRedundancyReplicas); ++slot) {
            live[slot]
                = notQuarantined[slot] && (votedVfsThreadForSlot(slot).state != victorios::sched::ThreadState::Exited);
        }
    }
    __atomic_store_n(&st.votedVfsShutdownInProgress, static_cast<uint8_t>(1U), __ATOMIC_RELEASE);
    __atomic_store_n(&st.votedVfsRoundActive, static_cast<uint8_t>(1U), __ATOMIC_RELEASE);
    victorios::types::ScopeExit endShut([&st]() noexcept {
        __atomic_store_n(&st.votedVfsActiveSlotPml4, 0ULL, __ATOMIC_RELEASE);
        __atomic_store_n(&st.votedVfsIsLeader, static_cast<uint8_t>(0U), __ATOMIC_RELEASE);
        __atomic_store_n(&st.votedVfsRoundActive, static_cast<uint8_t>(0U), __ATOMIC_RELEASE);
        __atomic_store_n(&st.votedVfsShutdownInProgress, static_cast<uint8_t>(0U), __ATOMIC_RELEASE);
    });
    bool sentLeader = false;
    for (uint8_t slot = 0U; (slot < cnt) && (slot < victorios::sys::kMaxRedundancyReplicas); ++slot) {
        if (!live[slot]) {
            continue;
        }
        const bool isLeader = !sentLeader;
        __atomic_store_n(&st.votedVfsIsLeader, static_cast<uint8_t>(isLeader ? 1U : 0U), __ATOMIC_RELEASE);
        __atomic_store_n(&st.votedVfsActiveSlotPml4, votedVfsThreadForSlot(slot).pml4Physical, __ATOMIC_RELEASE);
        const VfsReplicaCallSpec callSpec { slot, badge, false };
        victorios::ipc::IpcMessage sink {};
        // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best-effort replica shutdown fan-out
        (void)callSingleVotedVfsReplica(cur, callSpec, req, sink);
        __atomic_store_n(&st.votedVfsActiveSlotPml4, 0ULL, __ATOMIC_RELEASE);
        sentLeader = true;
    }
    kernelReply.label   = req.label;
    kernelReply.regs[0] = 0ULL;
    return 0LL;
}

/// @brief Return true when a replicated `vfs.elf` slot is quarantined, unused, exited, or awaiting IPC.
/// @param slot Replica slot index (`0..3`).
/// @return True when calling this slot cannot race with replica startup I/O.
/// @satisfies VICTORIOS-REDUND-005-10
bool isVotedVfsSlotReadyOrDone(uint8_t slot) noexcept
{
    KernelState& st = kernelState();
    {
        victorios::smp::ScopedLockGuard guard(st.redundancyLock);
        const victorios::sys::VotedReplicaState state = st.votedVfsProxy.stateOf(slot);
        if ((state == victorios::sys::VotedReplicaState::Unused)
            || (state == victorios::sys::VotedReplicaState::Quarantined)) {
            return true;
        }
    }
    const size_t epIdx = st.objectTable.findEndpointIndex(kernelBss().votedVfsEpIds[slot]);
    if (epIdx < victorios::ipc::kMaxEndpoints) {
        victorios::smp::ScopedLockGuard epGuard(st.endpointLocks[epIdx]);
        const victorios::ipc::Endpoint* const ep = st.objectTable.endpointAt(epIdx);
        if ((ep != nullptr) && (ep->receiveWaiterCount() > 0U)) {
            return true;
        }
    }
    victorios::smp::ScopedLockGuard schedGuard(st.schedLock);
    return votedVfsThreadForSlot(slot).state == victorios::sched::ThreadState::Exited;
}

/// @brief Wait until every active `vfs.elf` replica completes startup and blocks in `sysIpcReceive`.
/// @param cur Active caller thread (`posix.elf`).
/// @return True when every active replica is ready, or false on timeout.
/// @satisfies VICTORIOS-REDUND-005-10
bool waitForVotedVfsReplicasReady(victorios::sched::ThreadControlBlock* cur) noexcept
{
    if (__atomic_load_n(&kernelBss().votedVfsStartupReady, __ATOMIC_ACQUIRE) != 0U)
        return true;
    KernelState& st        = kernelState();
    const uint8_t cnt      = __atomic_load_n(&st.votedVfsReplicaCountAtomic, __ATOMIC_ACQUIRE);
    const uint64_t startTk = __atomic_load_n(&st.timerTicks, __ATOMIC_RELAXED);
    for (uint32_t spin = 0U; spin < kMaxVfsReadySpins; ++spin) {
        bool allReady = true;
        for (uint8_t r = 0U; (r < cnt) && (r < victorios::sys::kMaxRedundancyReplicas); ++r) {
            if (!isVotedVfsSlotReadyOrDone(r)) {
                allReady = false;
                break;
            }
        }
        if (allReady) {
            __atomic_store_n(&kernelBss().votedVfsStartupReady, static_cast<uint8_t>(1U), __ATOMIC_RELEASE);
            return true;
        }
        if ((__atomic_load_n(&st.timerTicks, __ATOMIC_RELAXED) - startTk) > kMaxVfsReadyTicks)
            return false;
        victorios::sched::ThreadControlBlock* next = nullptr;
        {
            victorios::smp::ScopedLockGuard schedGuard(st.schedLock);
            next = st.scheduler.scheduleNextForCpu(currentCpuId(), true);
        }
        if ((next != nullptr) && (next != cur))
            switchToThread(cur, next);
        else if (spin >= 256U)
            asm volatile("hlt");
        else
            asm volatile("pause");
    }
    return false;
}

} // namespace

/// @brief Linearise, freeze wall clock, fan out, vote, and commit one synchronous `vfs.elf` IPC call.
/// @satisfies VICTORIOS-REDUND-005-10
int64_t executeVotedVfsCall(victorios::sched::ThreadControlBlock* cur, const victorios::ipc::Capability& cap,
    const victorios::ipc::IpcMessage& reqCopy, victorios::ipc::IpcMessage& kernelReply, bool allowGrant) noexcept
{
    KernelState& st = kernelState();
    if (!acquireVfsCasLock(true, cur)) {
        return victorios::abi::kErrAgain;
    }
    victorios::types::ScopeExit unlock([&st]() noexcept {
        __atomic_store_n(&st.votedVfsWallClockFrozen, static_cast<uint8_t>(0U), __ATOMIC_RELEASE);
        __atomic_store_n(&st.votedVfsRoundLock, static_cast<uint8_t>(0U), __ATOMIC_RELEASE);
    });
    if (!waitForVotedVfsReplicasReady(cur))
        return victorios::abi::kErrAgain;
    int64_t wallSec  = 0LL;
    int64_t wallNsec = 0LL;
    readKernelRealtime(wallSec, wallNsec);
    st.votedVfsRoundWallSec  = wallSec;
    st.votedVfsRoundWallNsec = wallNsec;
    __atomic_store_n(&st.votedVfsWallClockFrozen, static_cast<uint8_t>(1U), __ATOMIC_RELEASE);
    if (static_cast<victorios::ipc::VfsOp>(reqCopy.label) == victorios::ipc::VfsOp::Shutdown) {
        return fanOutVotedVfsShutdown(cur, cap.badge, reqCopy, kernelReply);
    }
    victorios::sys::VotedIpcPlan plan {};
    {
        victorios::smp::ScopedLockGuard guard(st.redundancyLock);
        plan = st.votedVfsProxy.buildCallPlan();
    }
    if (plan.voterCount == 0U) {
        return victorios::abi::kErrIo;
    }
    const VfsRoundCtx roundCtx { cur, cap.badge, &reqCopy, allowGrant };
    return executeVotedVfsRound(roundCtx, plan, kernelReply);
}

} // namespace victorios::kernel
