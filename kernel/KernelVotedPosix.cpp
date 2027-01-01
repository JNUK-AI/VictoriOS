#include "KernelDeclarations.hpp"

/// @brief Synchronous Active-Standby `(1, 1, 1)` round execution and failover runtime for `posix.elf`.
namespace victorios::kernel {

namespace {

/// @brief Maximum monotonic tick wait for `posix.elf` replicas to enter receive wait.
inline constexpr uint64_t kMaxPosixReadyTicks = 500ULL;

/// @brief Maximum bounded spins waiting for `posix.elf` replicas to enter receive wait.
inline constexpr uint32_t kMaxPosixReadySpins = 400000U;

/// @brief Resolve caller `SharedIpcBuffer` physical address from a client capability badge.
/// @param badge Capability badge stamped on the front-door `posix.elf` call.
/// @return Physical buffer address, or zero when unmapped.
/// @satisfies VICTORIOS-REDUND-007-05
uint64_t resolveClientBufPhysForBadge(uint64_t badge) noexcept
{
    const KernelState& st = kernelState();
    if ((badge >= 0x100ULL) && (badge < 0x100ULL + kMaxClientPoolSlots)) {
        return st.clientPoolFrames[badge - 0x100ULL];
    }
    return st.clientPoolFrames[0];
}

/// @brief Return true when a replicated `posix.elf` slot is quarantined, unused, exited, or awaiting IPC.
/// @param slot Replica slot index (`0` or `1`).
/// @return True when calling this slot cannot race with startup initialisation.
/// @satisfies VICTORIOS-REDUND-007-05
bool isVotedPosixSlotReadyOrDone(uint8_t slot) noexcept
{
    KernelState& st      = kernelState();
    VotedPosixStorage& p = kernelBss().votedPosix;
    {
        victorios::smp::ScopedLockGuard guard(st.redundancyLock);
        const victorios::sys::PosixReplicaState state = p.proxy.stateOf(slot);
        if ((state == victorios::sys::PosixReplicaState::Unused)
            || (state == victorios::sys::PosixReplicaState::Quarantined)) {
            return true;
        }
    }
    const size_t epIdx = st.objectTable.findEndpointIndex(p.replicaEpIds[slot]);
    if (epIdx < victorios::ipc::kMaxEndpoints) {
        victorios::smp::ScopedLockGuard epGuard(st.endpointLocks[epIdx]);
        const victorios::ipc::Endpoint* const ep = st.objectTable.endpointAt(epIdx);
        if ((ep != nullptr) && (ep->receiveWaiterCount() > 0U)) {
            return true;
        }
    }
    victorios::smp::ScopedLockGuard schedGuard(st.schedLock);
    const victorios::sched::ThreadControlBlock& tcb = slot == 0U ? st.m6Threads[4] : p.thread;
    return tcb.state == victorios::sched::ThreadState::Exited;
}

/// @brief Wait until both `posix.elf` replicas complete startup and block in `sysIpcReceive`.
/// @param cur Active caller thread.
/// @satisfies VICTORIOS-REDUND-007-05
void waitForVotedPosixReplicasReady(victorios::sched::ThreadControlBlock* cur) noexcept
{
    if (__atomic_load_n(&kernelBss().votedPosix.startupReady, __ATOMIC_ACQUIRE) != 0U)
        return;
    KernelState& st        = kernelState();
    const uint64_t startTk = __atomic_load_n(&st.timerTicks, __ATOMIC_RELAXED);
    for (uint32_t spin = 0U; spin < kMaxPosixReadySpins; ++spin) {
        if (isVotedPosixSlotReadyOrDone(0U) && isVotedPosixSlotReadyOrDone(1U)) {
            __atomic_store_n(&kernelBss().votedPosix.startupReady, static_cast<uint8_t>(1U), __ATOMIC_RELEASE);
            return;
        }
        if ((__atomic_load_n(&st.timerTicks, __ATOMIC_RELAXED) - startTk) > kMaxPosixReadyTicks)
            return;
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
}

/// @brief Call metadata shared by `callSingleVotedPosixReplica`, leader attempt, and standby verification.
/// @satisfies VICTORIOS-REDUND-007-05
struct PosixRoundCtx {
    /// @brief Calling client thread.
    victorios::sched::ThreadControlBlock* cur { nullptr };
    /// @brief Caller capability badge.
    uint64_t badge { 0ULL };
    /// @brief Caller shared buffer physical address.
    uint64_t clientBufPhys { 0ULL };
    /// @brief Request message pointer.
    const victorios::ipc::IpcMessage* req { nullptr };
    /// @brief Active request buffer regions.
    victorios::sys::IpcBufSlice reqSlice {};
    /// @brief True when capability grant is permitted for the leader.
    bool allowGrant { false };
    /// @brief True when the caller uses a pooled Milestone 6 badge.
    bool isM6Caller { false };
};

/// @brief Execute one synchronous `IPC` call against a single `posix.elf` replica slot.
/// @param ctx Active round context.
/// @param slot Target replica slot (`0` or `1`).
/// @param allowGrant True when capability transfer is permitted.
/// @param reply Output reply message payload.
/// @return Zero on success or negative kernel errno.
/// @satisfies VICTORIOS-REDUND-007-05
int64_t callSingleVotedPosixReplica(
    const PosixRoundCtx& ctx, uint8_t slot, bool allowGrant, victorios::ipc::IpcMessage& reply) noexcept
{
    KernelState& st      = kernelState();
    VotedPosixStorage& p = kernelBss().votedPosix;
    {
        victorios::smp::ScopedLockGuard schedGuard(st.schedLock);
        const victorios::sched::ThreadControlBlock& tcb = slot == 0U ? st.m6Threads[4] : p.thread;
        if (tcb.state == victorios::sched::ThreadState::Exited) {
            return victorios::abi::kErrPipe;
        }
    }
    const victorios::ipc::Capability repCap {
        .kind     = victorios::ipc::CapabilityKind::Endpoint,
        .rights   = victorios::ipc::CapabilityRights { victorios::ipc::kRightWrite },
        .objectId = p.replicaEpIds[slot],
        .badge    = ctx.badge,
    };
    return executeIpcCall(ctx.cur, repCap, *ctx.req, reply, allowGrant);
}

/// @brief Copy active client `SharedIpcBuffer` regions to or from a kernel round snapshot frame.
/// @param clientBufPhys Caller shared buffer physical address.
/// @param snap Kernel snapshot buffer (`savedReqBuf` or `leaderRepBuf`).
/// @param slice Active buffer regions to copy.
/// @param toClient True to copy `snap -> client`, false to copy `client -> snap`.
/// @satisfies VICTORIOS-REDUND-007-05
void copyPosixClientBuf(uint64_t clientBufPhys, victorios::ipc::SharedIpcBuffer& snap,
    const victorios::sys::IpcBufSlice& slice, bool toClient) noexcept
{
    KernelPageBackend* const backend = kernelState().activePageBackend;
    if (slice.empty() || (clientBufPhys == 0ULL) || (backend == nullptr))
        return;
    auto* const mapped = static_cast<victorios::ipc::SharedIpcBuffer*>(backend->physToVirt(clientBufPhys));
    if (mapped == nullptr)
        return;
    if (toClient)
        slice.copyBetween(*mapped, snap);
    else
        slice.copyBetween(snap, *mapped);
}

/// @brief Quarantine a failed `posix.elf` leader slot and return the active leader slot index.
/// @param failedSlot Slot index that just failed.
/// @return Current leader slot after quarantine, or `kInvalidPosixReplicaSlot`.
/// @satisfies VICTORIOS-REDUND-007-05
uint8_t quarantineAndReloadPosixLeader(uint8_t failedSlot) noexcept
{
    KernelState& st      = kernelState();
    VotedPosixStorage& p = kernelBss().votedPosix;
    bool promoted        = false;
    victorios::smp::ScopedLockGuard guard(st.redundancyLock);
    (void)p.proxy.quarantineSlot(failedSlot, promoted);
    __atomic_or_fetch(
        &p.pendingQuarantineMask, static_cast<uint8_t>(1U << static_cast<unsigned int>(failedSlot)), __ATOMIC_RELEASE);
    return p.proxy.leaderSlot();
}

/// @brief Zero active reply regions in `clientBufPhys` before invoking standby verification.
/// @param clientBufPhys Caller shared buffer physical address.
/// @param slice Active reply buffer regions to zero.
/// @satisfies VICTORIOS-REDUND-007-11
void clearPosixClientReplySlice(uint64_t clientBufPhys, const victorios::sys::IpcBufSlice& slice) noexcept
{
    KernelPageBackend* const backend = kernelState().activePageBackend;
    if (slice.empty() || (clientBufPhys == 0ULL) || (backend == nullptr))
        return;
    auto* const mapped = static_cast<victorios::ipc::SharedIpcBuffer*>(backend->physToVirt(clientBufPhys));
    if (mapped == nullptr)
        return;
    if (slice.usePath) {
        __builtin_memset(mapped->path, 0, sizeof(mapped->path));
    }
    const size_t cap = slice.copyCredsTail ? victorios::ipc::kIpcPayloadMax : victorios::ipc::kIpcDataMax;
    const size_t n   = slice.dataBytes < cap ? slice.dataBytes : cap;
    if (n > 0U) {
        __builtin_memset(mapped->data, 0, n);
    }
    if (slice.copyCredsTail) {
        __builtin_memset(
            mapped->data + victorios::sys::IpcBufSlice::kVfsTailOffset, 0, victorios::sys::IpcBufSlice::kVfsTailBytes);
    }
}

/// @brief Run the leader replica and capture its reply buffer and digest, cutting over on failure.
/// @param ctx Active round context.
/// @param leaderSlot In/out winning leader slot index.
/// @param leaderReply Output winning reply message.
/// @param leaderDigest Output reply digest.
/// @return Zero on success or negative kernel errno.
/// @satisfies VICTORIOS-REDUND-007-05
int64_t runPosixLeaderAttempt(const PosixRoundCtx& ctx, uint8_t& leaderSlot, victorios::ipc::IpcMessage& leaderReply,
    uint32_t& leaderDigest) noexcept
{
    KernelState& st      = kernelState();
    VotedPosixStorage& p = kernelBss().votedPosix;
    for (uint8_t attempt = 0U; attempt < victorios::sys::kMaxPosixReplicas; ++attempt) {
        if (leaderSlot >= victorios::sys::kMaxPosixReplicas)
            return victorios::abi::kErrIo;
        p.outboundLog.reset();
        p.syscallLog.reset();
        const uint64_t leaderPml4 = leaderSlot == 0U ? st.m6Threads[4].pml4Physical : p.thread.pml4Physical;
        __atomic_store_n(&p.isLeader, static_cast<uint8_t>(1U), __ATOMIC_RELEASE);
        __atomic_store_n(&p.activeSlotPml4, leaderPml4, __ATOMIC_RELEASE);
        const int64_t rc = callSingleVotedPosixReplica(ctx, leaderSlot, ctx.allowGrant, leaderReply);
        __atomic_store_n(&p.activeSlotPml4, 0ULL, __ATOMIC_RELEASE);
        if (rc == 0LL) {
            const victorios::sys::IpcBufSlice repSlice
                = victorios::sys::VotedPosixProxy::classifyPosixReplySlice(*ctx.req, leaderReply, ctx.isM6Caller);
            copyPosixClientBuf(ctx.clientBufPhys, p.leaderRepBuf, repSlice, false);
            leaderDigest = victorios::sys::VotedPosixProxy::computeReplyDigest(
                leaderReply, repSlice.computeDigest(p.leaderRepBuf));
            return 0LL;
        }
        const uint8_t failedSlot = leaderSlot;
        leaderSlot               = quarantineAndReloadPosixLeader(failedSlot);
        if ((leaderSlot >= victorios::sys::kMaxPosixReplicas) || (leaderSlot == failedSlot))
            return rc;
        copyPosixClientBuf(ctx.clientBufPhys, p.savedReqBuf, ctx.reqSlice, true);
    }
    return victorios::abi::kErrIo;
}

/// @brief Replay the completed round against the standby replica and quarantine on crash or divergence.
/// @param ctx Active round context.
/// @param standbySlot Standby replica slot index.
/// @param repSlice Active reply buffer regions to compare.
/// @param leaderDigest Expected deterministic reply digest.
/// @satisfies VICTORIOS-REDUND-007-05
void runPosixStandbyVerify(const PosixRoundCtx& ctx, uint8_t standbySlot, const victorios::sys::IpcBufSlice& repSlice,
    uint32_t leaderDigest) noexcept
{
    KernelState& st      = kernelState();
    VotedPosixStorage& p = kernelBss().votedPosix;
    clearPosixClientReplySlice(ctx.clientBufPhys, repSlice);
    copyPosixClientBuf(ctx.clientBufPhys, p.savedReqBuf, ctx.reqSlice, true);
    const uint64_t standbyPml4 = standbySlot == 0U ? st.m6Threads[4].pml4Physical : p.thread.pml4Physical;
    __atomic_store_n(&p.isLeader, static_cast<uint8_t>(0U), __ATOMIC_RELEASE);
    __atomic_store_n(&p.activeSlotPml4, standbyPml4, __ATOMIC_RELEASE);
    victorios::ipc::IpcMessage standbyReply {};
    const int64_t rc = callSingleVotedPosixReplica(ctx, standbySlot, false, standbyReply);
    __atomic_store_n(&p.activeSlotPml4, 0ULL, __ATOMIC_RELEASE);
    copyPosixClientBuf(ctx.clientBufPhys, p.standbyRepBuf, repSlice, false);
    const uint32_t standbyDigest
        = victorios::sys::VotedPosixProxy::computeReplyDigest(standbyReply, repSlice.computeDigest(p.standbyRepBuf));
    if ((rc != 0LL) || (standbyDigest != leaderDigest)) {
        bool promoted = false;
        victorios::smp::ScopedLockGuard guard(st.redundancyLock);
        p.proxy.recordDivergence();
        if (p.proxy.quarantineSlot(standbySlot, promoted))
            __atomic_or_fetch(&p.pendingQuarantineMask,
                static_cast<uint8_t>(1U << static_cast<unsigned int>(standbySlot)), __ATOMIC_RELEASE);
    }
}

} // namespace

/// @brief Serialise, snapshot, execute, verify, and cut over one `posix.elf` `IPC` call.
/// @satisfies VICTORIOS-REDUND-007-05
int64_t executeVotedPosixCall(victorios::sched::ThreadControlBlock* cur, const victorios::ipc::Capability& cap,
    const victorios::ipc::IpcMessage& reqCopy, victorios::ipc::IpcMessage& kernelReply, bool allowGrant) noexcept
{
    KernelState& st      = kernelState();
    VotedPosixStorage& p = kernelBss().votedPosix;
    if (!acquirePosixCasLock(true, cur)) {
        return victorios::abi::kErrAgain;
    }
    victorios::types::ScopeExit unlock([&p]() noexcept {
        __atomic_store_n(&p.activeSlotPml4, 0ULL, __ATOMIC_RELEASE);
        __atomic_store_n(&p.isLeader, static_cast<uint8_t>(0U), __ATOMIC_RELEASE);
        __atomic_store_n(&p.roundActive, static_cast<uint8_t>(0U), __ATOMIC_RELEASE);
        __atomic_store_n(&p.roundLock, static_cast<uint8_t>(0U), __ATOMIC_RELEASE);
    });
    waitForVotedPosixReplicasReady(cur);
    uint8_t leaderSlot = victorios::sys::kInvalidPosixReplicaSlot;
    {
        victorios::smp::ScopedLockGuard guard(st.redundancyLock);
        leaderSlot = p.proxy.leaderSlot();
    }
    const uint64_t clientBufPhys               = resolveClientBufPhysForBadge(cap.badge);
    const bool isM6                            = victorios::sys::VotedPosixProxy::isPooledClientBadge(cap.badge);
    const victorios::sys::IpcBufSlice reqSlice = victorios::sys::VotedPosixProxy::classifyPosixReqSlice(reqCopy, isM6);
    copyPosixClientBuf(clientBufPhys, p.savedReqBuf, reqSlice, false);
    __atomic_store_n(&p.roundActive, static_cast<uint8_t>(1U), __ATOMIC_RELEASE);
    const PosixRoundCtx ctx { cur, cap.badge, clientBufPhys, &reqCopy, reqSlice, allowGrant, isM6 };
    uint32_t leaderDigest = 0U;
    const int64_t rc      = runPosixLeaderAttempt(ctx, leaderSlot, kernelReply, leaderDigest);
    if (rc != 0LL)
        return rc;
    const victorios::sys::IpcBufSlice repSlice
        = victorios::sys::VotedPosixProxy::classifyPosixReplySlice(reqCopy, kernelReply, isM6);
    uint8_t standbySlot = victorios::sys::kInvalidPosixReplicaSlot;
    {
        victorios::smp::ScopedLockGuard guard(st.redundancyLock);
        standbySlot = p.proxy.standbySlot();
    }
    if ((standbySlot < victorios::sys::kMaxPosixReplicas) && (standbySlot != leaderSlot))
        runPosixStandbyVerify(ctx, standbySlot, repSlice, leaderDigest);
    copyPosixClientBuf(clientBufPhys, p.leaderRepBuf, repSlice, true);
    victorios::smp::ScopedLockGuard guard(st.redundancyLock);
    p.proxy.recordRoundCompleted();
    return 0LL;
}

} // namespace victorios::kernel
