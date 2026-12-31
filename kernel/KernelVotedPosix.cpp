#include "KernelDeclarations.hpp"

/// @brief Synchronous Active-Standby `(1, 1, 1)` round execution and replay runtime for `posix.elf`.
namespace victorios::kernel {

/// @cond
/// @brief Forward declaration for fast syscall dispatch in `KernelSyscall.cpp`.
bool dispatchHotSyscall(
    victorios::sched::ThreadControlBlock* cur, const victorios::abi::SyscallFrame* frame, int64_t& outRet) noexcept;
/// @brief Forward declaration for core process syscall dispatch in `KernelSyscall.cpp`.
bool dispatchCoreProcessSyscall(victorios::sched::ThreadControlBlock* cur, victorios::abi::SyscallFrame* frame,
    int64_t& outRet, bool& outCheckSignals) noexcept;
/// @endcond

static_assert(sizeof(victorios::abi::EdacTelemetry) <= victorios::sys::kMaxPosixSyscallDataBytes,
    "EdacTelemetry must fit in syscall replay buffer");
static_assert(sizeof(victorios::abi::RedundancyTelemetry) <= victorios::sys::kMaxPosixSyscallDataBytes,
    "RedundancyTelemetry must fit in syscall replay buffer");

namespace {

/// @brief Maximum monotonic tick wait when acquiring a POSIX CAS lock.
inline constexpr uint64_t kMaxPosixLockTicks = 200ULL;

/// @brief Maximum bounded spins when acquiring a POSIX CAS lock.
inline constexpr uint32_t kMaxPosixLockSpins = 200000U;

/// @brief Maximum monotonic tick wait for `posix.elf` replicas to enter receive wait.
inline constexpr uint64_t kMaxPosixReadyTicks = 500ULL;

/// @brief Maximum bounded spins waiting for `posix.elf` replicas to enter receive wait.
inline constexpr uint32_t kMaxPosixReadySpins = 400000U;

/// @brief Resolve which `posix.elf` replica slot (`0` or `1`) owns `pml4Phys`.
/// @param pml4Phys Caller address-space `PML4` physical address.
/// @return Slot index (`0` or `1`), or `kInvalidPosixReplicaSlot`.
/// @satisfies VICTORIOS-REDUND-007-04
uint8_t findPosixSlotByPml4(uint64_t pml4Phys) noexcept
{
    if (pml4Phys == 0ULL) {
        return victorios::sys::kInvalidPosixReplicaSlot;
    }
    if (kernelState().m6Threads[4].pml4Physical == pml4Phys) {
        return 0U;
    }
    if (kernelBss().votedPosix.thread.pml4Physical == pml4Phys) {
        return 1U;
    }
    return victorios::sys::kInvalidPosixReplicaSlot;
}

/// @brief Compute `CRC32C` over active `SharedIpcBuffer` regions inside a physical frame.
/// @param bufPhys Physical frame address.
/// @param slice Active buffer regions to checksum.
/// @return Castagnoli `CRC32C` digest (`0` when empty or unmapped).
/// @satisfies VICTORIOS-REDUND-007-04
uint32_t hashPosixBufSlice(uint64_t bufPhys, const victorios::sys::IpcBufSlice& slice) noexcept
{
    KernelPageBackend* const backend = kernelState().activePageBackend;
    if (slice.empty() || (bufPhys == 0ULL) || (backend == nullptr))
        return 0U;
    const auto* const buf = static_cast<const victorios::ipc::SharedIpcBuffer*>(backend->physToVirt(bufPhys));
    return buf != nullptr ? slice.computeDigest(*buf) : 0U;
}

/// @brief Acquire the round or outbound POSIX CAS lock with `IF=1`, yielding on contention.
/// @param isRoundLock True for `roundLock`, false for `outboundLock`.
/// @param cur Active caller thread.
/// @return True when acquired within bounded ticks and spins.
/// @satisfies VICTORIOS-REDUND-007-04
bool acquirePosixCasLock(bool isRoundLock, victorios::sched::ThreadControlBlock* cur) noexcept
{
    KernelState& st        = kernelState();
    VotedPosixStorage& p   = kernelBss().votedPosix;
    uint8_t* const lockPtr = isRoundLock ? &p.roundLock : &p.outboundLock;
    const uint64_t startTk = __atomic_load_n(&st.timerTicks, __ATOMIC_RELAXED);
    for (uint32_t spin = 0U; spin < kMaxPosixLockSpins; ++spin) {
        uint8_t expected = 0U;
        if (__atomic_compare_exchange_n(
                lockPtr, &expected, static_cast<uint8_t>(1U), false, __ATOMIC_ACQUIRE, __ATOMIC_RELAXED))
            return true;
        if ((__atomic_load_n(&st.timerTicks, __ATOMIC_RELAXED) - startTk) > kMaxPosixLockTicks)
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
/// @param dstPhys Destination physical address.
/// @param srcPhys Source physical address.
/// @param slice Active buffer regions to copy.
/// @return True when copied cleanly.
/// @satisfies VICTORIOS-REDUND-007-05
bool copyPosixIpcBufSlice(uint64_t dstPhys, uint64_t srcPhys, const victorios::sys::IpcBufSlice& slice) noexcept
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

/// @brief Outbound route descriptor for intercepted `posix.elf` downstream `IPC`.
/// @satisfies VICTORIOS-REDUND-007-09
struct PosixOutboundRoute {
    /// @brief Target downstream server enum.
    victorios::sys::PosixOutboundTarget target { victorios::sys::PosixOutboundTarget::Vfs };
    /// @brief Real downstream endpoint object ID.
    uint64_t realEpId { 0ULL };
    /// @brief Original capability badge stamped on the real endpoint.
    uint64_t realBadge { 0ULL };
    /// @brief Replica-private shared buffer physical address (`0` for `init.elf`).
    uint64_t replicaBufPhys { 0ULL };
    /// @brief Real shared buffer physical address (`0` for `init.elf`).
    uint64_t realBufPhys { 0ULL };
};

/// @brief Forward one leader outbound call to real `vfs.elf`, `net.elf`, or `init.elf` with retry.
/// @param cur Calling leader `posix.elf` thread.
/// @param route Resolved outbound route descriptor.
/// @param reqCopy Outbound request payload.
/// @param kernelReply Output reply payload.
/// @param allowGrant True when capability transfer is permitted.
/// @return Kernel return code.
/// @satisfies VICTORIOS-REDUND-007-04
int64_t callRealPosixDownstream(victorios::sched::ThreadControlBlock* cur, const PosixOutboundRoute& route,
    const victorios::ipc::IpcMessage& reqCopy, victorios::ipc::IpcMessage& kernelReply, bool allowGrant) noexcept
{
    VotedPosixStorage& p = kernelBss().votedPosix;
    if (!acquirePosixCasLock(false, cur)) {
        return victorios::abi::kErrAgain;
    }
    victorios::types::ScopeExit unlock(
        [&p]() noexcept { __atomic_store_n(&p.outboundLock, static_cast<uint8_t>(0U), __ATOMIC_RELEASE); });
    const victorios::ipc::Capability realCap {
        .kind     = victorios::ipc::CapabilityKind::Endpoint,
        .rights   = victorios::ipc::CapabilityRights { victorios::ipc::kRightWrite },
        .objectId = route.realEpId,
        .badge    = route.realBadge,
    };
    const victorios::sys::IpcBufSlice reqSlice
        = victorios::sys::VotedPosixProxy::classifyOutboundReqSlice(route.target, reqCopy);
    const bool hasBuf = (route.realBufPhys != 0ULL) && (route.replicaBufPhys != 0ULL);
    int64_t rc        = victorios::abi::kErrPipe;
    for (uint8_t attempt = 0U; attempt < 3U; ++attempt) {
        kernelReply = victorios::ipc::IpcMessage {};
        if (hasBuf)
            // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best-effort shared buffer snapshot
            (void)copyPosixIpcBufSlice(route.realBufPhys, route.replicaBufPhys, reqSlice);
        rc = executeIpcCall(cur, realCap, reqCopy, kernelReply, allowGrant);
        if (rc != victorios::abi::kErrPipe)
            break;
    }
    if ((rc == 0LL) && hasBuf) {
        const victorios::sys::IpcBufSlice repSlice = victorios::sys::VotedPosixProxy::classifyOutboundReplySlice(
            route.target, reqCopy.label, static_cast<int64_t>(kernelReply.regs[0]));
        // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best-effort shared buffer snapshot
        (void)copyPosixIpcBufSlice(route.replicaBufPhys, route.realBufPhys, repSlice);
    }
    return rc;
}

/// @brief Execute and log a leader outbound call into `votedPosix.outboundLog`.
/// @param cur Calling leader thread.
/// @param route Resolved outbound route descriptor.
/// @param reqCopy Outbound request payload.
/// @param kernelReply Output reply payload.
/// @param allowGrant True when capability transfer is permitted.
/// @return Downstream kernel return code.
/// @satisfies VICTORIOS-REDUND-007-04
int64_t recordLeaderPosixOutbound(victorios::sched::ThreadControlBlock* cur, const PosixOutboundRoute& route,
    const victorios::ipc::IpcMessage& reqCopy, victorios::ipc::IpcMessage& kernelReply, bool allowGrant) noexcept
{
    VotedPosixStorage& p = kernelBss().votedPosix;
    const victorios::sys::IpcBufSlice reqSlice
        = victorios::sys::VotedPosixProxy::classifyOutboundReqSlice(route.target, reqCopy);
    const uint32_t reqCrc                      = hashPosixBufSlice(route.replicaBufPhys, reqSlice);
    const int64_t rc                           = callRealPosixDownstream(cur, route, reqCopy, kernelReply, allowGrant);
    const victorios::sys::IpcBufSlice repSlice = (rc == 0LL)
        ? victorios::sys::VotedPosixProxy::classifyOutboundReplySlice(
              route.target, reqCopy.label, static_cast<int64_t>(kernelReply.regs[0]))
        : victorios::sys::IpcBufSlice {};
    const bool saveBuf                         = (rc == 0LL) && (route.replicaBufPhys != 0ULL) && !repSlice.empty();
    const victorios::sys::PosixOutboundRecordSpec spec { route.target, reqCopy, reqCrc, rc, kernelReply, saveBuf };
    int16_t slot = static_cast<int16_t>(-1);
    if (p.outboundLog.recordCall(spec, slot) && (slot >= 0) && (kernelState().activePageBackend != nullptr)) {
        const auto* const src = static_cast<const victorios::ipc::SharedIpcBuffer*>(
            kernelState().activePageBackend->physToVirt(route.replicaBufPhys));
        if (src != nullptr)
            repSlice.copyBetween(p.outboundData[slot], *src);
    }
    return rc;
}

/// @brief Serve a standby outbound call strictly from `votedPosix.outboundLog`.
/// @param route Resolved outbound route descriptor.
/// @param reqCopy Standby outbound request payload.
/// @param kernelReply Output replayed reply payload.
/// @return Replayed return code or `kErrIo` on mismatch.
/// @satisfies VICTORIOS-REDUND-007-04
int64_t replayStandbyPosixOutbound(const PosixOutboundRoute& route, const victorios::ipc::IpcMessage& reqCopy,
    victorios::ipc::IpcMessage& kernelReply) noexcept
{
    VotedPosixStorage& p = kernelBss().votedPosix;
    const victorios::sys::IpcBufSlice reqSlice
        = victorios::sys::VotedPosixProxy::classifyOutboundReqSlice(route.target, reqCopy);
    victorios::sys::PosixOutboundReplayResult out {};
    if (!p.outboundLog.matchReplay(route.target, reqCopy, hashPosixBufSlice(route.replicaBufPhys, reqSlice), out))
        return victorios::abi::kErrIo;
    if (out.hasReplyBuf && (out.dataSlot >= 0) && (route.replicaBufPhys != 0ULL)
        && (kernelState().activePageBackend != nullptr)) {
        auto* const dst = static_cast<victorios::ipc::SharedIpcBuffer*>(
            kernelState().activePageBackend->physToVirt(route.replicaBufPhys));
        if (dst != nullptr) {
            const victorios::sys::IpcBufSlice repSlice = victorios::sys::VotedPosixProxy::classifyOutboundReplySlice(
                route.target, reqCopy.label, static_cast<int64_t>(out.reply.regs[0]));
            repSlice.copyBetween(*dst, p.outboundData[out.dataSlot]);
        }
    }
    kernelReply = out.reply;
    return out.replyRc;
}

/// @brief Capture non-null `WallClock` output pointers into `dst`.
/// @param frame Completed leader syscall register frame.
/// @param dst Destination 16-byte companion pool buffer.
/// @satisfies VICTORIOS-REDUND-007-09
void captureWallClockOutBuffer(const victorios::abi::SyscallFrame* frame, uint8_t* dst) noexcept
{
    memset(dst, 0, 2U * sizeof(int64_t));
    if (frame->arg1 != 0ULL)
        // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best-effort syscall out-buffer snapshot
        (void)copyFromUser(dst, frame->arg1, sizeof(int64_t));
    if (frame->arg2 != 0ULL)
        // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best-effort syscall out-buffer snapshot
        (void)copyFromUser(dst + sizeof(int64_t), frame->arg2, sizeof(int64_t));
}

/// @brief Capture out-buffer bytes written by a leader syscall into `votedPosix.syscallData`.
/// @param frame Completed leader syscall register frame.
/// @param slot Allocated companion pool slot index.
/// @param outLen Number of valid output bytes to snapshot.
/// @satisfies VICTORIOS-REDUND-007-04
void captureSyscallOutBuffer(const victorios::abi::SyscallFrame* frame, int16_t slot, size_t outLen) noexcept
{
    if ((slot < 0) || (outLen == 0U)) {
        return;
    }
    const size_t copyLen
        = outLen <= victorios::sys::kMaxPosixSyscallDataBytes ? outLen : victorios::sys::kMaxPosixSyscallDataBytes;
    uint8_t* const dst = kernelBss().votedPosix.syscallData[slot];
    switch (static_cast<victorios::abi::SyscallNumber>(frame->syscallNumber)) {
    case victorios::abi::SyscallNumber::GetTicks:
        // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best-effort syscall out-buffer snapshot
        (void)copyFromUser(dst, frame->arg0, 2U * sizeof(uint64_t));
        break;
    case victorios::abi::SyscallNumber::WallClock:
        captureWallClockOutBuffer(frame, dst);
        break;
    case victorios::abi::SyscallNumber::GetEntropy:
    case victorios::abi::SyscallNumber::EdacInfo:
        // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best-effort syscall out-buffer snapshot
        (void)copyFromUser(dst, frame->arg0, copyLen);
        break;
    case victorios::abi::SyscallNumber::RedundancyInfo:
        // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best-effort syscall out-buffer snapshot
        (void)copyFromUser(dst, frame->arg0, sizeof(victorios::abi::RedundancyTelemetry));
        break;
    case victorios::abi::SyscallNumber::SigAction:
        // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best-effort syscall out-buffer snapshot
        (void)copyFromUser(dst, frame->arg2, sizeof(uint64_t));
        break;
    default:
        break;
    }
}

/// @brief Replay non-null `WallClock` output pointers from `src`.
/// @param frame Standby syscall register frame.
/// @param src Source 16-byte companion pool buffer.
/// @satisfies VICTORIOS-REDUND-007-09
void replayWallClockOutBuffer(const victorios::abi::SyscallFrame* frame, const uint8_t* src) noexcept
{
    if (frame->arg1 != 0ULL)
        // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best-effort syscall out-buffer replay
        (void)copyToUser(frame->arg1, src, sizeof(int64_t));
    if (frame->arg2 != 0ULL)
        // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best-effort syscall out-buffer replay
        (void)copyToUser(frame->arg2, src + sizeof(int64_t), sizeof(int64_t));
}

/// @brief Replay captured out-buffer bytes into standby user memory.
/// @param frame Standby syscall register frame.
/// @param rec Matched syscall replay record.
/// @satisfies VICTORIOS-REDUND-007-04
void replaySyscallOutBuffer(
    const victorios::abi::SyscallFrame* frame, const victorios::sys::PosixSyscallRecord& rec) noexcept
{
    if ((rec.dataSlot < 0) || (rec.dataLen == 0U)) {
        return;
    }
    const size_t copyLen     = rec.dataLen <= victorios::sys::kMaxPosixSyscallDataBytes
        ? rec.dataLen
        : victorios::sys::kMaxPosixSyscallDataBytes;
    const uint8_t* const src = kernelBss().votedPosix.syscallData[rec.dataSlot];
    switch (static_cast<victorios::abi::SyscallNumber>(frame->syscallNumber)) {
    case victorios::abi::SyscallNumber::GetTicks:
        // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best-effort syscall out-buffer replay
        (void)copyToUser(frame->arg0, src, 2U * sizeof(uint64_t));
        break;
    case victorios::abi::SyscallNumber::WallClock:
        replayWallClockOutBuffer(frame, src);
        break;
    case victorios::abi::SyscallNumber::GetEntropy:
    case victorios::abi::SyscallNumber::EdacInfo:
        // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best-effort syscall out-buffer replay
        (void)copyToUser(frame->arg0, src, copyLen);
        break;
    case victorios::abi::SyscallNumber::RedundancyInfo:
        // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best-effort syscall out-buffer replay
        (void)copyToUser(frame->arg0, src, sizeof(victorios::abi::RedundancyTelemetry));
        break;
    case victorios::abi::SyscallNumber::SigAction:
        // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best-effort syscall out-buffer replay
        (void)copyToUser(frame->arg2, src, sizeof(uint64_t));
        break;
    default:
        break;
    }
}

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
/// @satisfies VICTORIOS-REDUND-007-09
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
/// @satisfies VICTORIOS-REDUND-007-10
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
/// @satisfies VICTORIOS-REDUND-007-10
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
                leaderReply, hashPosixBufSlice(ctx.clientBufPhys, repSlice));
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
    copyPosixClientBuf(ctx.clientBufPhys, p.savedReqBuf, ctx.reqSlice, true);
    const uint64_t standbyPml4 = standbySlot == 0U ? st.m6Threads[4].pml4Physical : p.thread.pml4Physical;
    __atomic_store_n(&p.isLeader, static_cast<uint8_t>(0U), __ATOMIC_RELEASE);
    __atomic_store_n(&p.activeSlotPml4, standbyPml4, __ATOMIC_RELEASE);
    victorios::ipc::IpcMessage standbyReply {};
    const int64_t rc = callSingleVotedPosixReplica(ctx, standbySlot, false, standbyReply);
    __atomic_store_n(&p.activeSlotPml4, 0ULL, __ATOMIC_RELEASE);
    const uint32_t standbyDigest = victorios::sys::VotedPosixProxy::computeReplyDigest(
        standbyReply, hashPosixBufSlice(ctx.clientBufPhys, repSlice));
    if ((rc != 0LL) || (standbyDigest != leaderDigest)) {
        bool promoted = false;
        victorios::smp::ScopedLockGuard guard(st.redundancyLock);
        p.proxy.recordDivergence();
        if (p.proxy.quarantineSlot(standbySlot, promoted))
            __atomic_or_fetch(&p.pendingQuarantineMask,
                static_cast<uint8_t>(1U << static_cast<unsigned int>(standbySlot)), __ATOMIC_RELEASE);
    }
}

/// @brief Return byte count to capture for telemetry and signal-query syscalls.
/// @param frame Active syscall register frame.
/// @param outRet Non-negative return value from the leader syscall handler.
/// @return Out-buffer size in bytes (`0` when absent).
/// @satisfies VICTORIOS-REDUND-007-09
size_t classifyTelemetryOutBytes(const victorios::abi::SyscallFrame* frame, int64_t outRet) noexcept
{
    using victorios::abi::SyscallNumber;
    const SyscallNumber num = static_cast<SyscallNumber>(frame->syscallNumber);
    if (num == SyscallNumber::EdacInfo) {
        if (frame->arg1 == 1ULL) {
            const uint64_t maxFrames = victorios::boot::kMaxBootBadFrames;
            const uint64_t count
                = static_cast<uint64_t>(outRet) < maxFrames ? static_cast<uint64_t>(outRet) : maxFrames;
            return frame->arg0 != 0ULL ? (static_cast<size_t>(count) * sizeof(uint64_t)) : 0U;
        }
        return frame->arg0 != 0ULL ? sizeof(victorios::abi::EdacTelemetry) : 0U;
    }
    if (num == SyscallNumber::RedundancyInfo) {
        return frame->arg0 != 0ULL ? sizeof(victorios::abi::RedundancyTelemetry) : 0U;
    }
    return ((num == SyscallNumber::SigAction) && (frame->arg0 == 0ULL) && (frame->arg2 != 0ULL)) ? sizeof(uint64_t)
                                                                                                 : 0U;
}

/// @brief Return byte count to capture for one intercepted `posix.elf` syscall out-buffer.
/// @param frame Active syscall register frame.
/// @param outRet Signed return value from the leader syscall handler.
/// @return Out-buffer size in bytes (`0` when register-only, failed, or side-effect-only).
/// @satisfies VICTORIOS-REDUND-007-09
size_t classifySyscallOutBytes(const victorios::abi::SyscallFrame* frame, int64_t outRet) noexcept
{
    using victorios::abi::SyscallNumber;
    if (outRet < 0LL) {
        return 0U;
    }
    const SyscallNumber num = static_cast<SyscallNumber>(frame->syscallNumber);
    if (num == SyscallNumber::GetTicks) {
        return frame->arg0 != 0ULL ? (2U * sizeof(uint64_t)) : 0U;
    }
    if (num == SyscallNumber::WallClock) {
        return (frame->arg0 == 0ULL) && ((frame->arg1 != 0ULL) || (frame->arg2 != 0ULL)) ? (2U * sizeof(int64_t)) : 0U;
    }
    if (num == SyscallNumber::GetEntropy) {
        if (frame->arg1 == 0ULL) {
            return 0U;
        }
        return frame->arg1 <= victorios::sys::kMaxPosixSyscallDataBytes
            ? static_cast<size_t>(frame->arg1)
            : (victorios::sys::kMaxPosixSyscallDataBytes + 1U);
    }
    return classifyTelemetryOutBytes(frame, outRet);
}

/// @brief Return true when `frame` invokes a syscall recorded and replayed for `posix.elf`.
/// @param frame Active syscall register frame.
/// @return True when intercepted.
/// @satisfies VICTORIOS-REDUND-007-09
bool isInterceptedPosixSyscall(const victorios::abi::SyscallFrame* frame) noexcept
{
    using victorios::abi::SyscallNumber;
    constexpr SyscallNumber kReplayList[] {
        SyscallNumber::GetTicks,
        SyscallNumber::WallClock,
        SyscallNumber::GetEntropy,
        SyscallNumber::EdacInfo,
        SyscallNumber::RedundancyInfo,
        SyscallNumber::KillTid,
        SyscallNumber::SigQueue,
        SyscallNumber::ExecImage,
        SyscallNumber::SetRlimitAs,
        SyscallNumber::SetRlimitMemlock,
        SyscallNumber::SchedSetPolicy,
        SyscallNumber::FutexWake,
    };
    const SyscallNumber num = static_cast<SyscallNumber>(frame->syscallNumber);
    if (num == SyscallNumber::SigAction) {
        return frame->arg0 == 0ULL;
    }
    for (const SyscallNumber entry : kReplayList) {
        if (num == entry) {
            return true;
        }
    }
    return false;
}

} // namespace

/// @brief Intercept an outbound `vfs`, `net`, or `init` `IPC` call from a replicated `posix.elf` slot.
/// @satisfies VICTORIOS-REDUND-007-04
int64_t executeVotedPosixOutboundCall(victorios::sched::ThreadControlBlock* cur, const victorios::ipc::Capability& cap,
    const victorios::ipc::IpcMessage& reqCopy, victorios::ipc::IpcMessage& kernelReply, bool allowGrant) noexcept
{
    if (cur == nullptr) {
        return victorios::abi::kErrInvalidArg;
    }
    VotedPosixStorage& p = kernelBss().votedPosix;
    const uint8_t slot   = findPosixSlotByPml4(cur->pml4Physical);
    if (slot >= victorios::sys::kMaxPosixReplicas) {
        return victorios::abi::kErrBadCap;
    }
    PosixOutboundRoute route {};
    if (cap.objectId == p.vfsProxyEpId) {
        route = { victorios::sys::PosixOutboundTarget::Vfs, p.realVfsEpId, 0x03ULL, p.vfsBufPhys[slot],
            p.realVfsBufPhys };
    } else if (cap.objectId == p.netProxyEpId) {
        route = { victorios::sys::PosixOutboundTarget::Net, p.realNetEpId, 0x04ULL, p.netBufPhys[slot],
            p.realNetBufPhys };
    } else {
        route = { victorios::sys::PosixOutboundTarget::Init, p.realInitEpId, 0x7FULL, 0ULL, 0ULL };
    }
    const bool inActiveRound = (__atomic_load_n(&p.roundActive, __ATOMIC_ACQUIRE) != 0U)
        && (__atomic_load_n(&p.activeSlotPml4, __ATOMIC_ACQUIRE) == cur->pml4Physical);
    if (!inActiveRound) {
        if ((route.target == victorios::sys::PosixOutboundTarget::Init) && (slot == 1U)) {
            kernelReply.label   = reqCopy.label;
            kernelReply.regs[0] = 0ULL;
            return 0LL;
        }
        return callRealPosixDownstream(cur, route, reqCopy, kernelReply, allowGrant);
    }
    if (__atomic_load_n(&p.isLeader, __ATOMIC_ACQUIRE) != 0U) {
        return recordLeaderPosixOutbound(cur, route, reqCopy, kernelReply, allowGrant);
    }
    return replayStandbyPosixOutbound(route, reqCopy, kernelReply);
}

/// @brief Dispatch one intercepted syscall directly through subsystem handlers.
/// @param cur Active caller thread.
/// @param frame Saved syscall register frame.
/// @param outRet Output signed return value.
/// @satisfies VICTORIOS-REDUND-007-09
void dispatchInterceptedPosixSyscall(
    victorios::sched::ThreadControlBlock* cur, victorios::abi::SyscallFrame* frame, int64_t& outRet) noexcept
{
    bool checkSig      = true;
    const bool handled = dispatchHotSyscall(cur, frame, outRet) || dispatchMmSyscall(cur, frame, outRet)
        || dispatchCoreProcessSyscall(cur, frame, outRet, checkSig) || dispatchSignalSyscall(cur, frame, outRet)
        || dispatchDeviceAndSchedSyscall(cur, frame, outRet);
    (void)handled;
}

/// @brief Record or replay side-effecting and non-deterministic syscalls inside `posix.elf` rounds.
/// @satisfies VICTORIOS-REDUND-007-04
bool tryInterceptVotedPosixSyscall(
    victorios::sched::ThreadControlBlock* cur, victorios::abi::SyscallFrame* frame, int64_t& outRet) noexcept
{
    VotedPosixStorage& p = kernelBss().votedPosix;
    if ((cur == nullptr) || !isVotedPosixActive() || (__atomic_load_n(&p.roundActive, __ATOMIC_ACQUIRE) == 0U)
        || (__atomic_load_n(&p.activeSlotPml4, __ATOMIC_ACQUIRE) != cur->pml4Physical)
        || !isInterceptedPosixSyscall(frame)) {
        return false;
    }
    if (__atomic_load_n(&p.isLeader, __ATOMIC_ACQUIRE) != 0U) {
        dispatchInterceptedPosixSyscall(cur, frame, outRet);
        const size_t outLen = classifySyscallOutBytes(frame, outRet);
        int16_t slot        = static_cast<int16_t>(-1);
        if (p.syscallLog.record(frame->syscallNumber, frame->arg0, frame->arg1, outRet, outLen, slot)) {
            captureSyscallOutBuffer(frame, slot, outLen);
        }
        return true;
    }
    victorios::sys::PosixSyscallRecord rec {};
    if (!p.syscallLog.matchReplay(frame->syscallNumber, frame->arg0, frame->arg1, rec)) {
        outRet = victorios::abi::kErrIo;
        return true;
    }
    replaySyscallOutBuffer(frame, rec);
    outRet = rec.retVal;
    return true;
}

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
