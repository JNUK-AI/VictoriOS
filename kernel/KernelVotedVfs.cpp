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

/// @brief Maximum monotonic tick wait when acquiring a VFS CAS lock.
inline constexpr uint64_t kMaxVfsLockTicks = 200ULL;

/// @brief Maximum bounded spins when acquiring a VFS CAS lock.
inline constexpr uint32_t kMaxVfsLockSpins = 200000U;

/// @brief Maximum monotonic tick wait for all `vfs.elf` replicas to enter receive wait.
inline constexpr uint64_t kMaxVfsReadyTicks = 500ULL;

/// @brief Maximum bounded spins waiting for `vfs.elf` replicas to enter receive wait.
inline constexpr uint32_t kMaxVfsReadySpins = 400000U;

/// @brief Map a sender capability badge to its `posix.elf` worker buffer index (`0..3`).
/// @param badge Capability badge stamped on the front-door `IPC` call.
/// @return Worker buffer index in `[0, kMaxServerWorkers)`.
/// @satisfies VICTORIOS-REDUND-005-04
size_t vfsWorkerIndexForBadge(uint64_t badge) noexcept
{
    if ((badge > victorios::ipc::kVfsWorkerBadgeBase)
        && (badge < victorios::ipc::kVfsWorkerBadgeBase + victorios::ipc::kMaxServerWorkers)) {
        return static_cast<size_t>(badge - victorios::ipc::kVfsWorkerBadgeBase);
    }
    return 0U;
}

/// @brief Acquire the round or outbound VFS CAS lock with `IF=1`, yielding on contention.
/// @param isRoundLock True to acquire `votedVfsRoundLock`, false for `votedVfsOutboundLock`.
/// @param cur Active caller thread.
/// @return True when acquired within bounded ticks and spins.
/// @satisfies VICTORIOS-REDUND-005-04
bool acquireVfsCasLock(bool isRoundLock, victorios::sched::ThreadControlBlock* cur) noexcept
{
    KernelState& st        = kernelState();
    uint8_t* const lockPtr = isRoundLock ? &st.votedVfsRoundLock : &st.votedVfsOutboundLock;
    const uint64_t startTk = __atomic_load_n(&st.timerTicks, __ATOMIC_RELAXED);
    for (uint32_t spin = 0U; spin < kMaxVfsLockSpins; ++spin) {
        uint8_t expected = 0U;
        if (__atomic_compare_exchange_n(
                lockPtr, &expected, static_cast<uint8_t>(1U), false, __ATOMIC_ACQUIRE, __ATOMIC_RELAXED))
            return true;
        if ((__atomic_load_n(&st.timerTicks, __ATOMIC_RELAXED) - startTk) > kMaxVfsLockTicks)
            return false;
        if ((spin & 31U) != 31U) {
            asm volatile("pause");
            continue;
        }
        victorios::sched::ThreadControlBlock* next = nullptr;
        {
            victorios::smp::ScopedLockGuard schedGuard(st.schedLock);
            next = st.scheduler.scheduleNextForCpu(currentCpuId(), true);
        }
        if ((next != nullptr) && (next != cur))
            switchToThread(cur, next);
        else if (spin >= 4096U)
            asm volatile("hlt");
        else
            asm volatile("pause");
    }
    return false;
}

/// @brief Copy active `SharedIpcBuffer` regions between physical frames using the active `HHDM` backend.
/// @param dstPhys Destination physical base address.
/// @param srcPhys Source physical base address.
/// @param slice Active buffer regions to copy.
/// @return True when both virtual pointers resolved cleanly.
/// @satisfies VICTORIOS-REDUND-005-04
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

/// @brief Compute `CRC32C` over `byteCount` payload bytes inside a `SharedIpcBuffer`.
/// @param bufPhys Physical address of the `SharedIpcBuffer`.
/// @param byteCount Byte count inside `buf->data` (`0` returns `0`).
/// @return Castagnoli `CRC32C` checksum.
/// @satisfies VICTORIOS-REDUND-005-04
uint32_t hashIpcBufData(uint64_t bufPhys, size_t byteCount) noexcept
{
    if ((byteCount == 0U) || (kernelState().activePageBackend == nullptr)) {
        return 0U;
    }
    const auto* const buf
        = static_cast<const victorios::ipc::SharedIpcBuffer*>(kernelState().activePageBackend->physToVirt(bufPhys));
    if (buf == nullptr) {
        return 0U;
    }
    const size_t n = byteCount < victorios::ipc::kIpcDataMax ? byteCount : victorios::ipc::kIpcDataMax;
    return victorios::mm::Crc32c::compute(buf->data, n);
}

/// @brief Copy `byteCount` payload bytes between `SharedIpcBuffer::data` regions.
/// @param dstPhys Destination `SharedIpcBuffer` physical address.
/// @param srcPhys Source `SharedIpcBuffer` physical address.
/// @param byteCount Byte count to copy.
/// @satisfies VICTORIOS-REDUND-005-04
void copyIpcDataSlice(uint64_t dstPhys, uint64_t srcPhys, size_t byteCount) noexcept
{
    KernelPageBackend* const backend = kernelState().activePageBackend;
    if ((byteCount == 0U) || (backend == nullptr)) {
        return;
    }
    auto* const dst       = static_cast<victorios::ipc::SharedIpcBuffer*>(backend->physToVirt(dstPhys));
    const auto* const src = static_cast<const victorios::ipc::SharedIpcBuffer*>(backend->physToVirt(srcPhys));
    if ((dst == nullptr) || (src == nullptr)) {
        return;
    }
    const size_t n = byteCount < victorios::ipc::kIpcDataMax ? byteCount : victorios::ipc::kIpcDataMax;
    __builtin_memcpy(dst->data, src->data, n);
}

/// @brief Resolve which replica slot index owns `pml4Phys`.
/// @param pml4Phys Caller address-space `PML4` physical address.
/// @return Slot index in `[0, cnt)`, or `kMaxRedundancyReplicas` when unmatched.
/// @satisfies VICTORIOS-REDUND-005-04
uint8_t findVfsSlotByPml4(uint64_t pml4Phys) noexcept
{
    const uint8_t cnt = __atomic_load_n(&kernelState().votedVfsReplicaCountAtomic, __ATOMIC_ACQUIRE);
    for (uint8_t r = 0U; (r < cnt) && (r < victorios::sys::kMaxRedundancyReplicas); ++r) {
        if (votedVfsThreadForSlot(r).pml4Physical == pml4Phys) {
            return r;
        }
    }
    return static_cast<uint8_t>(victorios::sys::kMaxRedundancyReplicas);
}

/// @brief Bundle of endpoints and buffer addresses for one intercepted outbound `drv`/`blk` call.
/// @satisfies VICTORIOS-REDUND-005-04
struct VfsOutboundRoute {
    /// @brief Destination server category (`Driver` or `Block`).
    victorios::sys::VfsOutboundTarget target { victorios::sys::VfsOutboundTarget::Driver };
    /// @brief Real downstream endpoint object ID.
    uint64_t realEpId { 0ULL };
    /// @brief Real endpoint badge expected by downstream server.
    uint64_t realBadge { 0ULL };
    /// @brief Private `SharedIpcBuffer` physical address owned by the calling replica.
    uint64_t replicaBufPhys { 0ULL };
    /// @brief Shared `SharedIpcBuffer` physical address mapped into the real downstream server.
    uint64_t realBufPhys { 0ULL };
};

/// @brief Execute the real downstream `drv.elf` or `blk.elf` IPC call serialised by `votedVfsOutboundLock`.
/// @param cur Calling `vfs.elf` replica thread.
/// @param route Resolved real endpoint and buffer pair.
/// @param reqCopy Request message payload.
/// @param kernelReply Output reply message payload.
/// @param allowGrant True when capability transfer is permitted.
/// @return Zero on success, or negative kernel errno.
/// @satisfies VICTORIOS-REDUND-005-04
int64_t callRealDownstreamServer(victorios::sched::ThreadControlBlock* cur, const VfsOutboundRoute& route,
    const victorios::ipc::IpcMessage& reqCopy, victorios::ipc::IpcMessage& kernelReply, bool allowGrant) noexcept
{
    KernelState& st = kernelState();
    if (!acquireVfsCasLock(false, cur)) {
        return victorios::abi::kErrAgain;
    }
    victorios::types::ScopeExit unlock(
        [&st]() noexcept { __atomic_store_n(&st.votedVfsOutboundLock, static_cast<uint8_t>(0U), __ATOMIC_RELEASE); });
    const size_t reqBytes = victorios::sys::VotedVfsProxy::classifyOutboundReqDataBytes(route.target, reqCopy);
    const victorios::ipc::Capability realCap {
        .kind     = victorios::ipc::CapabilityKind::Endpoint,
        .rights   = victorios::ipc::CapabilityRights { victorios::ipc::kRightWrite },
        .objectId = route.realEpId,
        .badge    = route.realBadge,
    };
    int64_t rc = victorios::abi::kErrPipe;
    for (uint8_t attempt = 0U; attempt < 3U; ++attempt) {
        kernelReply = victorios::ipc::IpcMessage {};
        copyIpcDataSlice(route.realBufPhys, route.replicaBufPhys, reqBytes);
        rc                  = executeIpcCall(cur, realCap, reqCopy, kernelReply, allowGrant);
        const bool retryDrv = (route.target == victorios::sys::VfsOutboundTarget::Driver) && isDrvStandbyActive();
        const bool retryBlk = (route.target == victorios::sys::VfsOutboundTarget::Block) && isBlkStandbyActive();
        if ((rc != victorios::abi::kErrPipe) || (!retryDrv && !retryBlk)) {
            break;
        }
    }
    if (rc == 0LL) {
        const size_t repBytes = victorios::sys::VotedVfsProxy::classifyOutboundReplyDataBytes(
            route.target, reqCopy.label, static_cast<int64_t>(kernelReply.regs[0]));
        copyIpcDataSlice(route.replicaBufPhys, route.realBufPhys, repBytes);
    }
    return rc;
}

/// @brief Execute a real leader outbound call and persist its reply in `votedVfsOutboundLog`.
/// @param cur Calling leader `vfs.elf` thread.
/// @param route Resolved outbound route descriptor.
/// @param reqCopy Outbound request message payload.
/// @param kernelReply Output reply message payload.
/// @param allowGrant True when capability transfer is permitted.
/// @return Kernel return code from calling the real downstream server.
/// @satisfies VICTORIOS-REDUND-005-10
int64_t recordLeaderOutboundCall(victorios::sched::ThreadControlBlock* cur, const VfsOutboundRoute& route,
    const victorios::ipc::IpcMessage& reqCopy, victorios::ipc::IpcMessage& kernelReply, bool allowGrant) noexcept
{
    KernelState& st       = kernelState();
    KernelBssStorage& bss = kernelBss();
    const size_t reqBytes = victorios::sys::VotedVfsProxy::classifyOutboundReqDataBytes(route.target, reqCopy);
    const uint32_t reqCrc = hashIpcBufData(route.replicaBufPhys, reqBytes);
    const int64_t rc      = callRealDownstreamServer(cur, route, reqCopy, kernelReply, allowGrant);
    const size_t repBytes = (rc == 0LL) ? victorios::sys::VotedVfsProxy::classifyOutboundReplyDataBytes(
                                              route.target, reqCopy.label, static_cast<int64_t>(kernelReply.regs[0]))
                                        : 0U;
    const victorios::sys::VfsOutboundRecordSpec recSpec { route.target, reqCopy, reqCrc, rc, kernelReply, repBytes };
    int16_t dataSlot = static_cast<int16_t>(-1);
    if (!bss.votedVfsOutboundLog.recordCall(recSpec, dataSlot)) {
        writeKernelConsole("[VICTORIOS] WARN: VFS outbound replay log full\n");
        return rc;
    }
    if ((dataSlot >= 0) && (repBytes > 0U) && (st.activePageBackend != nullptr)) {
        const auto* const src = static_cast<const victorios::ipc::SharedIpcBuffer*>(
            st.activePageBackend->physToVirt(route.replicaBufPhys));
        if (src != nullptr) {
            __builtin_memcpy(bss.votedVfsOutboundData[dataSlot], src->data, repBytes);
        }
    }
    return rc;
}

/// @brief Serve a follower or standby outbound call exclusively from `votedVfsOutboundLog`.
/// @param route Resolved outbound route descriptor.
/// @param reqCopy Request message emitted by the follower.
/// @param reqDataCrc Checksum of the follower's request payload bytes.
/// @param kernelReply Output replayed reply message.
/// @return Replayed kernel return code, or `kErrIo` on mismatch.
/// @satisfies VICTORIOS-REDUND-005-04
int64_t replayFollowerOutboundCall(const VfsOutboundRoute& route, const victorios::ipc::IpcMessage& reqCopy,
    uint32_t reqDataCrc, victorios::ipc::IpcMessage& kernelReply) noexcept
{
    victorios::sys::VfsOutboundReplayResult replay {};
    if (!kernelBss().votedVfsOutboundLog.matchReplay(route.target, reqCopy, reqDataCrc, replay)) {
        writeKernelConsole("[VICTORIOS] WARN: VFS outbound replay mismatch\n");
        return victorios::abi::kErrIo;
    }
    if ((replay.dataSlot >= 0) && (replay.replyDataLen > 0U) && (kernelState().activePageBackend != nullptr)) {
        auto* const dst = static_cast<victorios::ipc::SharedIpcBuffer*>(
            kernelState().activePageBackend->physToVirt(route.replicaBufPhys));
        if (dst != nullptr) {
            __builtin_memcpy(dst->data, kernelBss().votedVfsOutboundData[replay.dataSlot], replay.replyDataLen);
        }
    }
    kernelReply = replay.reply;
    return replay.replyRc;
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

/// @brief Build a reply digest from `rep` and the replica's private `SharedIpcBuffer`.
/// @param slot Replica slot index (`0..3`).
/// @param rep Completed reply message from that replica.
/// @return Valid `VoteDigest` combining registers and selected `path`/`data` `CRC32C`.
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
    return victorios::sys::VotedVfsProxy::makeReplyDigest(rep, pathPtr, dataPtr, spec, slot);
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

/// @brief Execute one replicated `VfsOp` round across voters and standbys with outbound replay.
/// @param ctx Caller thread, badge, request payload, and grant flag.
/// @param plan Active fan-out plan.
/// @param kernelReply Output winning reply message.
/// @return Zero on success, or negative kernel errno.
/// @satisfies VICTORIOS-REDUND-005-05
int64_t executeVotedVfsRound(
    const VfsRoundCtx& ctx, const victorios::sys::VotedIpcPlan& plan, victorios::ipc::IpcMessage& kernelReply) noexcept
{
    KernelState& st                            = kernelState();
    KernelBssStorage& bss                      = kernelBss();
    const size_t workerIdx                     = vfsWorkerIndexForBadge(ctx.badge);
    const victorios::sys::IpcBufSlice reqSlice = victorios::sys::VotedVfsProxy::classifyVfsReqSlice(*ctx.req);
    bss.votedVfsOutboundLog.reset();
    __atomic_store_n(&st.votedVfsRoundActive, static_cast<uint8_t>(1U), __ATOMIC_RELEASE);
    victorios::types::ScopeExit endRound([&st]() noexcept {
        __atomic_store_n(&st.votedVfsActiveSlotPml4, 0ULL, __ATOMIC_RELEASE);
        __atomic_store_n(&st.votedVfsIsLeader, static_cast<uint8_t>(0U), __ATOMIC_RELEASE);
        __atomic_store_n(&st.votedVfsRoundActive, static_cast<uint8_t>(0U), __ATOMIC_RELEASE);
    });
    VotedVfsRoundOutputs out {};
    bool haveLeader = false;
    for (uint8_t k = 0U; k < plan.voterCount; ++k) {
        const uint8_t slot   = plan.voterSlots[k];
        const bool runLeader = !haveLeader;
        if (runLeader)
            bss.votedVfsOutboundLog.reset();
        else
            bss.votedVfsOutboundLog.beginReplay();
        __atomic_store_n(&st.votedVfsIsLeader, static_cast<uint8_t>(runLeader ? 1U : 0U), __ATOMIC_RELEASE);
        __atomic_store_n(&st.votedVfsActiveSlotPml4, votedVfsThreadForSlot(slot).pml4Physical, __ATOMIC_RELEASE);
        const VfsReplicaCallSpec callSpec { slot, ctx.badge, runLeader && ctx.allowGrant };
        out.voterOk[k] = copyVfsIpcBufSlice(bss.votedVfsBufPhys[slot], st.votedVfsCallerBufPhys[workerIdx], reqSlice)
            && (callSingleVotedVfsReplica(ctx.cur, callSpec, *ctx.req, out.voterReplies[k]) == 0LL);
        __atomic_store_n(&st.votedVfsActiveSlotPml4, 0ULL, __ATOMIC_RELEASE);
        if (runLeader && out.voterOk[k])
            haveLeader = true;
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
/// @satisfies VICTORIOS-REDUND-005-05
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

/// @brief Handle or short-circuit an outbound call during `VfsOp::Shutdown` fan-out.
/// @param cur Calling `vfs.elf` replica thread.
/// @param route Resolved outbound route descriptor.
/// @param reqCopy Outbound request message payload.
/// @param kernelReply Output reply message payload.
/// @param allowGrant True when capability transfer is permitted.
/// @return Zero on short-circuit or downstream return code.
/// @satisfies VICTORIOS-REDUND-005-10
int64_t handleShutdownOutboundCall(victorios::sched::ThreadControlBlock* cur, const VfsOutboundRoute& route,
    const victorios::ipc::IpcMessage& reqCopy, victorios::ipc::IpcMessage& kernelReply, bool allowGrant) noexcept
{
    if (__atomic_load_n(&kernelState().votedVfsIsLeader, __ATOMIC_ACQUIRE) != 0U) {
        return callRealDownstreamServer(cur, route, reqCopy, kernelReply, allowGrant);
    }
    kernelReply.label  = reqCopy.label;
    const bool isWrite = (route.target == victorios::sys::VfsOutboundTarget::Block)
        && (static_cast<victorios::ipc::BlkOp>(reqCopy.label) == victorios::ipc::BlkOp::WriteSectors);
    kernelReply.regs[0] = isWrite ? reqCopy.regs[1] : 0ULL;
    return 0LL;
}

/// @brief Intercept an outbound `drv.elf` or `blk.elf` IPC call from a replicated `vfs.elf` slot.
/// @satisfies VICTORIOS-REDUND-005-04
int64_t executeVotedVfsOutboundCall(victorios::sched::ThreadControlBlock* cur, const victorios::ipc::Capability& cap,
    const victorios::ipc::IpcMessage& reqCopy, victorios::ipc::IpcMessage& kernelReply, bool allowGrant) noexcept
{
    if (cur == nullptr) {
        return victorios::abi::kErrInvalidArg;
    }
    KernelState& st       = kernelState();
    KernelBssStorage& bss = kernelBss();
    const uint8_t slot    = findVfsSlotByPml4(cur->pml4Physical);
    if (slot >= victorios::sys::kMaxRedundancyReplicas) {
        return victorios::abi::kErrBadCap;
    }
    const bool isDrv = (cap.objectId == st.votedVfsDrvProxyEpId);
    const VfsOutboundRoute route {
        .target         = isDrv ? victorios::sys::VfsOutboundTarget::Driver : victorios::sys::VfsOutboundTarget::Block,
        .realEpId       = isDrv ? st.votedVfsRealDrvEpId : st.votedVfsRealBlkEpId,
        .realBadge      = isDrv ? 0x02ULL : 0x05ULL,
        .replicaBufPhys = isDrv ? bss.votedVfsDrvBufPhys[slot] : bss.votedVfsBlkBufPhys[slot],
        .realBufPhys    = isDrv ? st.votedVfsRealDrvBufPhys : st.votedVfsRealBlkBufPhys,
    };
    const bool inActiveRound = (__atomic_load_n(&st.votedVfsRoundActive, __ATOMIC_ACQUIRE) != 0U)
        && (__atomic_load_n(&st.votedVfsActiveSlotPml4, __ATOMIC_ACQUIRE) == cur->pml4Physical);
    if (!inActiveRound) {
        return callRealDownstreamServer(cur, route, reqCopy, kernelReply, allowGrant);
    }
    if (__atomic_load_n(&st.votedVfsShutdownInProgress, __ATOMIC_ACQUIRE) != 0U) {
        return handleShutdownOutboundCall(cur, route, reqCopy, kernelReply, allowGrant);
    }
    if (__atomic_load_n(&st.votedVfsIsLeader, __ATOMIC_ACQUIRE) != 0U) {
        return recordLeaderOutboundCall(cur, route, reqCopy, kernelReply, allowGrant);
    }
    const size_t reqBytes = victorios::sys::VotedVfsProxy::classifyOutboundReqDataBytes(route.target, reqCopy);
    return replayFollowerOutboundCall(route, reqCopy, hashIpcBufData(route.replicaBufPhys, reqBytes), kernelReply);
}

/// @brief Linearise, freeze wall clock, fan out, vote, and commit one synchronous `vfs.elf` IPC call.
/// @satisfies VICTORIOS-REDUND-005-05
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
