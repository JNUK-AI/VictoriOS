#include "KernelDeclarations.hpp"

/// @brief Outbound `drv.elf`/`blk.elf` replay, slice helpers, and CAS locking for replicated `vfs.elf`.
namespace victorios::kernel {

namespace {

/// @brief Maximum monotonic tick wait when acquiring a VFS CAS lock.
inline constexpr uint64_t kMaxVfsLockTicks = 200ULL;

/// @brief Maximum bounded spins when acquiring a VFS CAS lock.
inline constexpr uint32_t kMaxVfsLockSpins = 4000000U;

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
/// @satisfies VICTORIOS-REDUND-005-04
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

/// @brief Handle or short-circuit an outbound call during `VfsOp::Shutdown` fan-out.
/// @param cur Calling `vfs.elf` replica thread.
/// @param route Resolved outbound route descriptor.
/// @param reqCopy Outbound request message payload.
/// @param kernelReply Output reply message payload.
/// @param allowGrant True when capability transfer is permitted.
/// @return Zero on short-circuit or downstream return code.
/// @satisfies VICTORIOS-REDUND-005-04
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

} // namespace

/// @brief Acquire the round or outbound VFS CAS lock with `IF=1`, yielding on contention.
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

} // namespace victorios::kernel
