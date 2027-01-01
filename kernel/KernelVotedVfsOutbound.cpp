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

    /// @brief Build an outbound route descriptor for `slot` and proxy capability `capObjId`.
    /// @param slot Replica slot index.
    /// @param capObjId Outbound proxy endpoint object identifier.
    /// @return Populated route descriptor targeting `drv.elf` or `blk.elf`.
    static VfsOutboundRoute build(uint8_t slot, uint64_t capObjId) noexcept
    {
        const KernelState& st       = kernelState();
        const KernelBssStorage& bss = kernelBss();
        const bool isDrv            = (capObjId == st.votedVfsDrvProxyEpId);
        return isDrv ? VfsOutboundRoute { victorios::sys::VfsOutboundTarget::Driver, st.votedVfsRealDrvEpId, 0x02ULL,
            bss.votedVfsDrvBufPhys[slot], st.votedVfsRealDrvBufPhys }
                     : VfsOutboundRoute { victorios::sys::VfsOutboundTarget::Block, st.votedVfsRealBlkEpId, 0x05ULL,
                           bss.votedVfsBlkBufPhys[slot], st.votedVfsRealBlkBufPhys };
    }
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

/// @brief Return true when staged pool sectors starting at `poolSlot` match `srcData` byte-for-byte.
/// @param bss Global kernel BSS holding staged sector buffers.
/// @param poolSlot Starting sector slot inside `votedVfsStagedWriteData`.
/// @param srcData Source payload buffer to compare.
/// @param byteLen Total payload byte count.
/// @return True when every sector chunk matches identically.
/// @satisfies VICTORIOS-REDUND-005-14
bool stagedWritePayloadMatches(
    const KernelBssStorage& bss, int16_t poolSlot, const uint8_t* srcData, size_t byteLen) noexcept
{
    const size_t sectorBytes   = victorios::sys::kVfsBlkSectorBytes;
    const size_t sectorsNeeded = (byteLen / sectorBytes) + (((byteLen % sectorBytes) != 0U) ? 1U : 0U);
    const size_t baseSlot      = static_cast<size_t>(poolSlot);
    if ((poolSlot < 0) || (baseSlot >= victorios::sys::kMaxVfsStagedWritePool)
        || (sectorsNeeded > (victorios::sys::kMaxVfsStagedWritePool - baseSlot))) {
        return false;
    }
    for (size_t s = 0U; s < sectorsNeeded; ++s) {
        const size_t off   = s * sectorBytes;
        const size_t chunk = (byteLen - off) < sectorBytes ? (byteLen - off) : sectorBytes;
        if (__builtin_memcmp(bss.votedVfsStagedWriteData[baseSlot + s], srcData + off, chunk) != 0) {
            return false;
        }
    }
    return true;
}

/// @brief Find an existing staged-write pool slot whose payload matches `srcData`.
/// @param bss Global kernel BSS holding staged write logs and sector buffers.
/// @param srcData Source payload buffer to deduplicate.
/// @param byteLen Payload length in bytes.
/// @param dataCrc Castagnoli `CRC32C` digest of `srcData`.
/// @return Matching starting pool slot index, or `-1` when absent.
/// @satisfies VICTORIOS-REDUND-005-14
int16_t findMatchingStagedWriteSlot(
    const KernelBssStorage& bss, const uint8_t* srcData, size_t byteLen, uint32_t dataCrc) noexcept
{
    for (uint8_t r = 0U; r < victorios::sys::kMaxRedundancyReplicas; ++r) {
        const victorios::sys::VfsStagedWriteLog<>& log = bss.votedVfsStagedWrites[r];
        for (size_t i = 0U; i < log.count(); ++i) {
            const victorios::sys::VfsStagedWriteEntry* const e = log.entryAt(i);
            const bool matchMeta = (e != nullptr) && e->valid && (e->byteLen == byteLen) && (e->dataCrc == dataCrc)
                && (e->poolSlot >= 0);
            if (matchMeta && stagedWritePayloadMatches(bss, e->poolSlot, srcData, byteLen)) {
                return e->poolSlot;
            }
        }
    }
    return static_cast<int16_t>(-1);
}

/// @brief Allocate or deduplicate sector slots for one non-empty staged block write payload.
/// @param bss Global kernel BSS holding staged write logs and sector buffers.
/// @param srcData Source payload buffer pointer.
/// @param byteLen Payload length in bytes (must be `> 0`).
/// @param outCrc Output Castagnoli `CRC32C` digest of `srcData`.
/// @return Assigned starting pool slot index, or `-1` when pool capacity is exhausted.
/// @satisfies VICTORIOS-REDUND-005-14
int16_t allocateStagedWritePoolSlot(
    KernelBssStorage& bss, const uint8_t* srcData, size_t byteLen, uint32_t& outCrc) noexcept
{
    outCrc                 = victorios::mm::Crc32c::compute(srcData, byteLen);
    const int16_t existing = findMatchingStagedWriteSlot(bss, srcData, byteLen, outCrc);
    if (existing >= 0) {
        return existing;
    }
    const size_t sectorBytes   = victorios::sys::kVfsBlkSectorBytes;
    const size_t sectorsNeeded = (byteLen / sectorBytes) + (((byteLen % sectorBytes) != 0U) ? 1U : 0U);
    if (sectorsNeeded > (victorios::sys::kMaxVfsStagedWritePool - bss.votedVfsStagedPoolUsed)) {
        return static_cast<int16_t>(-1);
    }
    const int16_t poolSlot = static_cast<int16_t>(bss.votedVfsStagedPoolUsed);
    bss.votedVfsStagedPoolUsed
        = static_cast<uint16_t>(bss.votedVfsStagedPoolUsed + static_cast<uint16_t>(sectorsNeeded));
    for (size_t s = 0U; s < sectorsNeeded; ++s) {
        const size_t off   = s * sectorBytes;
        const size_t chunk = (byteLen - off) < sectorBytes ? (byteLen - off) : sectorBytes;
        __builtin_memcpy(bss.votedVfsStagedWriteData[static_cast<size_t>(poolSlot) + s], srcData + off, chunk);
    }
    return poolSlot;
}

/// @brief Stage one `BlkOp::WriteSectors` call for `slot` without touching real `blk.elf`.
/// @param slot Calling replica slot index (`0..3`).
/// @param route Resolved outbound block route descriptor.
/// @param reqCopy Outbound `WriteSectors` message payload.
/// @param kernelReply Output synthetic reply matching `blk.elf` success semantics.
/// @return Zero when staged cleanly, or `kErrIo` when staged pool capacity overflowed.
/// @satisfies VICTORIOS-REDUND-005-04
int64_t stageVotedVfsBlockWrite(uint8_t slot, const VfsOutboundRoute& route, const victorios::ipc::IpcMessage& reqCopy,
    victorios::ipc::IpcMessage& kernelReply) noexcept
{
    KernelState& st       = kernelState();
    KernelBssStorage& bss = kernelBss();
    if ((slot >= victorios::sys::kMaxRedundancyReplicas) || (st.activePageBackend == nullptr)) {
        return victorios::abi::kErrIo;
    }
    const size_t byteLen = victorios::sys::VotedVfsProxy::classifyOutboundReqDataBytes(route.target, reqCopy);
    if (byteLen > victorios::ipc::kIpcDataMax) {
        victorios::sys::VfsStagedWriteSpec failSpec {};
        (void)bss.votedVfsStagedWrites[slot].stageWrite(failSpec);
        return victorios::abi::kErrIo;
    }
    int16_t poolSlot = 0;
    uint32_t dataCrc = 0U;
    if (byteLen > 0U) {
        const auto* const src = static_cast<const victorios::ipc::SharedIpcBuffer*>(
            st.activePageBackend->physToVirt(route.replicaBufPhys));
        if (src == nullptr) {
            return victorios::abi::kErrIo;
        }
        poolSlot = allocateStagedWritePoolSlot(bss, src->data, byteLen, dataCrc);
        if (poolSlot < 0) {
            victorios::sys::VfsStagedWriteSpec failSpec {};
            (void)bss.votedVfsStagedWrites[slot].stageWrite(failSpec);
            return victorios::abi::kErrIo;
        }
    }
    const victorios::sys::VfsStagedWriteSpec spec {
        .lba         = reqCopy.regs[0],
        .sectorCount = static_cast<uint32_t>(reqCopy.regs[1]),
        .byteLen     = static_cast<uint32_t>(byteLen),
        .dataCrc     = dataCrc,
        .poolSlot    = poolSlot,
    };
    if (!bss.votedVfsStagedWrites[slot].stageWrite(spec)) {
        return victorios::abi::kErrIo;
    }
    kernelReply.label   = reqCopy.label;
    kernelReply.regs[0] = reqCopy.regs[1];
    return 0LL;
}

/// @brief Overlay any staged `BlkOp::WriteSectors` belonging to `slot` onto a completed `ReadSectors`.
/// @param slot Calling replica slot index (`0..3`).
/// @param route Outbound route descriptor.
/// @param reqCopy Outbound `ReadSectors` request payload.
/// @param kernelReply Reply message whose `regs[0]` carries transferred sector count.
/// @satisfies VICTORIOS-REDUND-005-04
void overlayStagedReadIfNeeded(uint8_t slot, const VfsOutboundRoute& route, const victorios::ipc::IpcMessage& reqCopy,
    const victorios::ipc::IpcMessage& kernelReply) noexcept
{
    if ((slot >= victorios::sys::kMaxRedundancyReplicas) || (route.target != victorios::sys::VfsOutboundTarget::Block)
        || (static_cast<victorios::ipc::BlkOp>(reqCopy.label) != victorios::ipc::BlkOp::ReadSectors)
        || (static_cast<int64_t>(kernelReply.regs[0]) <= 0LL) || (kernelState().activePageBackend == nullptr)) {
        return;
    }
    auto* const dst = static_cast<victorios::ipc::SharedIpcBuffer*>(
        kernelState().activePageBackend->physToVirt(route.replicaBufPhys));
    if (dst == nullptr) {
        return;
    }
    const victorios::sys::VfsReadOverlaySpec readSpec {
        .readLba     = reqCopy.regs[0],
        .readSectors = static_cast<uint32_t>(kernelReply.regs[0]),
        .dst         = dst->data,
        .dstBytes    = victorios::ipc::kIpcDataMax,
    };
    kernelBss().votedVfsStagedWrites[slot].overlayReadSectors(kernelBss().votedVfsStagedWriteData, readSpec);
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
/// @satisfies VICTORIOS-REDUND-005-14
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

/// @brief Slot, grant flag, and resolved route descriptor for an active outbound VFS call.
/// @satisfies VICTORIOS-REDUND-005-14
struct ActiveVfsOutboundSpec {
    /// @brief Calling replica slot index (`0..3`).
    uint8_t slot { 0U };
    /// @brief True when capability transfer is permitted.
    bool allowGrant { false };
    /// @brief Resolved outbound route descriptor.
    VfsOutboundRoute route {};
};

/// @brief Dispatch one in-round outbound call with optional write staging and read overlay.
/// @param cur Calling replica thread.
/// @param spec Slot, grant flag, and resolved route descriptor.
/// @param reqCopy Outbound request message payload.
/// @param kernelReply Output reply message payload.
/// @return Downstream or staged return code.
/// @satisfies VICTORIOS-REDUND-005-14
static int64_t dispatchActiveVfsOutbound(victorios::sched::ThreadControlBlock* cur, const ActiveVfsOutboundSpec& spec,
    const victorios::ipc::IpcMessage& reqCopy, victorios::ipc::IpcMessage& kernelReply) noexcept
{
    KernelState& st          = kernelState();
    const bool stagingWrites = (__atomic_load_n(&st.votedVfsStagingWrites, __ATOMIC_ACQUIRE) != 0U);
    const bool isBlkWrite    = (spec.route.target == victorios::sys::VfsOutboundTarget::Block)
        && (static_cast<victorios::ipc::BlkOp>(reqCopy.label) == victorios::ipc::BlkOp::WriteSectors);
    if (stagingWrites && isBlkWrite) {
        return stageVotedVfsBlockWrite(spec.slot, spec.route, reqCopy, kernelReply);
    }
    int64_t rc = 0LL;
    if (__atomic_load_n(&st.votedVfsIsLeader, __ATOMIC_ACQUIRE) != 0U) {
        rc = recordLeaderOutboundCall(cur, spec.route, reqCopy, kernelReply, spec.allowGrant);
    } else {
        const size_t reqBytes = victorios::sys::VotedVfsProxy::classifyOutboundReqDataBytes(spec.route.target, reqCopy);
        rc                    = replayFollowerOutboundCall(
            spec.route, reqCopy, hashIpcBufData(spec.route.replicaBufPhys, reqBytes), kernelReply);
    }
    if (stagingWrites && (rc == 0LL)) {
        overlayStagedReadIfNeeded(spec.slot, spec.route, reqCopy, kernelReply);
    }
    return rc;
}

/// @brief Copy staged sector payload bytes for `e` into `dstBufPhys`.
/// @param dstBufPhys Destination `SharedIpcBuffer` physical address.
/// @param e Staged write entry to materialise.
/// @return True when valid and copied cleanly, or false on bounds/mapping failure.
/// @satisfies VICTORIOS-REDUND-005-14
static bool copyStagedWriteToBuf(uint64_t dstBufPhys, const victorios::sys::VfsStagedWriteEntry& e) noexcept
{
    const size_t sectorBytes   = victorios::sys::kVfsBlkSectorBytes;
    const size_t sectorsNeeded = (e.byteLen / sectorBytes) + (((e.byteLen % sectorBytes) != 0U) ? 1U : 0U);
    const size_t baseSlot      = static_cast<size_t>(e.poolSlot);
    if ((e.byteLen > victorios::ipc::kIpcDataMax) || (baseSlot >= victorios::sys::kMaxVfsStagedWritePool)
        || (sectorsNeeded > (victorios::sys::kMaxVfsStagedWritePool - baseSlot))) {
        return false;
    }
    if (e.byteLen == 0U) {
        return true;
    }
    KernelPageBackend* const backend = kernelState().activePageBackend;
    victorios::ipc::SharedIpcBuffer* const dst
        = backend != nullptr ? static_cast<victorios::ipc::SharedIpcBuffer*>(backend->physToVirt(dstBufPhys)) : nullptr;
    if (dst == nullptr) {
        return false;
    }
    const KernelBssStorage& bss = kernelBss();
    for (size_t s = 0U; s < sectorsNeeded; ++s) {
        const size_t off   = s * sectorBytes;
        const size_t chunk = (e.byteLen - off) < sectorBytes ? (e.byteLen - off) : sectorBytes;
        __builtin_memcpy(dst->data + off, bss.votedVfsStagedWriteData[baseSlot + s], chunk);
    }
    return true;
}

/// @brief Flush one staged write entry to real `blk.elf`.
/// @param cur Calling thread (`posix.elf`).
/// @param route Downstream block server route descriptor.
/// @param e Staged write entry to commit.
/// @return Zero on success, or negative kernel errno.
/// @satisfies VICTORIOS-REDUND-005-14
static int64_t flushSingleStagedVfsWrite(victorios::sched::ThreadControlBlock* cur, const VfsOutboundRoute& route,
    const victorios::sys::VfsStagedWriteEntry* e) noexcept
{
    if ((e == nullptr) || !e->valid || (e->poolSlot < 0) || !copyStagedWriteToBuf(route.replicaBufPhys, *e)) {
        return victorios::abi::kErrIo;
    }
    victorios::ipc::IpcMessage req {};
    req.label   = static_cast<uint64_t>(victorios::ipc::BlkOp::WriteSectors);
    req.regs[0] = e->lba;
    req.regs[1] = static_cast<uint64_t>(e->sectorCount);
    victorios::ipc::IpcMessage rep {};
    const int64_t rc = callRealDownstreamServer(cur, route, req, rep, false);
    if ((rc != 0LL) || (static_cast<int64_t>(rep.regs[0]) < 0LL)) {
        return rc != 0LL ? rc : victorios::abi::kErrIo;
    }
    return 0LL;
}

/// @brief Intercept an outbound `drv.elf` or `blk.elf` IPC call from a replicated `vfs.elf` slot.
/// @satisfies VICTORIOS-REDUND-005-14
int64_t executeVotedVfsOutboundCall(victorios::sched::ThreadControlBlock* cur, const victorios::ipc::Capability& cap,
    const victorios::ipc::IpcMessage& reqCopy, victorios::ipc::IpcMessage& kernelReply, bool allowGrant) noexcept
{
    if (cur == nullptr) {
        return victorios::abi::kErrInvalidArg;
    }
    KernelState& st    = kernelState();
    const uint8_t slot = findVfsSlotByPml4(cur->pml4Physical);
    if (slot >= victorios::sys::kMaxRedundancyReplicas) {
        return victorios::abi::kErrBadCap;
    }
    victorios::sys::VotedReplicaState slotState = victorios::sys::VotedReplicaState::Unused;
    {
        victorios::smp::ScopedLockGuard guard(st.redundancyLock);
        slotState = st.votedVfsProxy.stateOf(slot);
    }
    if ((slotState == victorios::sys::VotedReplicaState::Unused)
        || (slotState == victorios::sys::VotedReplicaState::Quarantined)) {
        return victorios::abi::kErrPerm;
    }
    const VfsOutboundRoute route = VfsOutboundRoute::build(slot, cap.objectId);
    const bool inActiveRound     = (__atomic_load_n(&st.votedVfsRoundActive, __ATOMIC_ACQUIRE) != 0U)
        && (__atomic_load_n(&st.votedVfsActiveSlotPml4, __ATOMIC_ACQUIRE) == cur->pml4Physical);
    if (!inActiveRound) {
        if (__atomic_load_n(&kernelBss().votedVfsStartupReady, __ATOMIC_ACQUIRE) != 0U) {
            return victorios::abi::kErrPerm;
        }
        return callRealDownstreamServer(cur, route, reqCopy, kernelReply, allowGrant);
    }
    if (__atomic_load_n(&st.votedVfsShutdownInProgress, __ATOMIC_ACQUIRE) != 0U) {
        return handleShutdownOutboundCall(cur, route, reqCopy, kernelReply, allowGrant);
    }
    const ActiveVfsOutboundSpec spec { slot, allowGrant, route };
    return dispatchActiveVfsOutbound(cur, spec, reqCopy, kernelReply);
}

/// @brief Flush all staged `BlkOp::WriteSectors` entries of winning slot `winSlot` to real `blk.elf`.
/// @satisfies VICTORIOS-REDUND-005-14
int64_t flushVotedVfsStagedWrites(victorios::sched::ThreadControlBlock* cur, uint8_t winSlot) noexcept
{
    if ((cur == nullptr) || (winSlot >= victorios::sys::kMaxRedundancyReplicas)) {
        return victorios::abi::kErrInvalidArg;
    }
    KernelState& st                                = kernelState();
    KernelBssStorage& bss                          = kernelBss();
    const victorios::sys::VfsStagedWriteLog<>& log = bss.votedVfsStagedWrites[winSlot];
    if (log.overflowed()) {
        return victorios::abi::kErrIo;
    }
    const VfsOutboundRoute route {
        .target         = victorios::sys::VfsOutboundTarget::Block,
        .realEpId       = st.votedVfsRealBlkEpId,
        .realBadge      = 0x05ULL,
        .replicaBufPhys = bss.votedVfsBlkBufPhys[winSlot],
        .realBufPhys    = st.votedVfsRealBlkBufPhys,
    };
    for (size_t i = 0U; i < log.count(); ++i) {
        const int64_t rc = flushSingleStagedVfsWrite(cur, route, log.entryAt(i));
        if (rc != 0LL) {
            return rc;
        }
    }
    return 0LL;
}

} // namespace victorios::kernel
