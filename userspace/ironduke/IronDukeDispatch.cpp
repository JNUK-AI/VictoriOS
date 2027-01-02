#include "IronDukeDispatch.hpp"
#include "SyscallStubs.hpp"
#include "ironduke/cas/TensorSharedWindow.hpp"
#include "ironduke/ipc/ServerLifecycle.hpp"
#include "ironduke/ipc/SharedBufferCodec.hpp"
#include "ironduke/ipc/SmpServerDispatcher.hpp"
#include "ironduke/security/VolatileZeroiser.hpp"
#include "victorios/abi/Syscall.hpp"
#include "victorios/fs/IronDukeBridgeOps.hpp"
#include "victorios/sys/ServerLock.hpp"

/// @brief Static `.bss` runtime container keeping Iron Duke worker stack frames within `4096 B`.
/// @satisfies VICTORIOS-IRONDUKE-003-04
struct IronDukeServerRuntime {
    /// @brief Construct an empty zero-initialised runtime container.
    constexpr IronDukeServerRuntime() noexcept = default;
    /// @brief Lifecycle controller managing mounted superblock generation and checkpoints.
    ironduke::ipc::ServerLifecycle lifecycle {};
    /// @brief Four-worker `SMP` dispatcher enforcing monotonic lock ranks.
    ironduke::ipc::SmpServerDispatcher dispatcher {};
    /// @brief Adapter presenting `blk.elf` as an `ironduke::disk::BlockDevice`.
    ironduke::ipc::BlkIpcAdapter blkAdapter {};
    /// @brief Extent allocator backing `cow` mutations and snapshots.
    ironduke::cow::ExtentAllocator allocator {};
    /// @brief Shadow `B+tree` mutation context bound to `allocator`.
    ironduke::cow::ShadowMutationContext cowCtx {};
    /// @brief Bounded in-memory `POSIX` namespace serving node and path operations.
    ironduke::posix::MutableNamespace ns {};
    /// @brief Content-addressed deduplicator backing `CAS` operations.
    ironduke::cas::CasDeduplicator cas {};
    /// @brief Immutable pin table guarding exported tensor windows.
    ironduke::cas::ImmutableExtentPinTable pinTable {};
    /// @brief Read-only non-executable `4 MB` shared tensor window mapper.
    ironduke::cas::TensorWindowMapper tensorMapper {};
    /// @brief Subvolume lifecycle registry.
    ironduke::workspace::SubvolumeManager subvols {};
    /// @brief Snapshot engine registering read-only snapshots.
    ironduke::workspace::SnapshotEngine snapshots {};
    /// @brief Append-only `BLAKE3` provenance ledger.
    ironduke::meta::ProvenanceLedger ledger {};
    /// @brief Centroid-partitioned `Q15` vector similarity index.
    ironduke::meta::VectorSimilarityIndex vectors {};
    /// @brief Reusable `8192 B` `SharedIpcFrame` staging buffer avoiding stack allocation.
    ironduke::ipc::SharedIpcFrame frameBuf {};
    /// @brief Session key authenticating `SharedIpcFrame` tails from `vfs.elf`.
    ironduke::security::Digest256 authKey {};
    /// @brief True once `vfs.elf` latched the per-boot session authentication key.
    bool authKeyLatched { false };
    /// @brief True when a verified `ironduke.boot` handoff descriptor was supplied.
    bool hasBootHandoff { false };
    /// @brief Copy of the verified `ironduke.boot` handoff descriptor when present.
    ironduke::boot::RootfsHandoffDescriptor bootDesc {};
    /// @brief Reader-writer lock serialising shared-frame access across `SMP` workers.
    victorios::sys::UserRwLock<victorios::user::ServerFutexPolicy> rwLock {};
};

/// @brief Return the process-wide static Iron Duke runtime singleton.
/// @return Reference to the static `.bss` `IronDukeServerRuntime` instance.
/// @satisfies VICTORIOS-IRONDUKE-003-04
static IronDukeServerRuntime& ironDukeRuntime() noexcept
{
    static IronDukeServerRuntime rt {};
    return rt;
}

/// @brief Store one `64`-bit word as little-endian bytes inside `dst`.
/// @param dst Target `8 B` byte slice.
/// @param val Source `64`-bit word.
/// @satisfies VICTORIOS-IRONDUKE-003-04
static void storeKeyWordLe64(uint8_t* dst, uint64_t val) noexcept
{
    for (size_t b = 0U; b < 8U; ++b) {
        dst[b] = static_cast<uint8_t>((val >> (b * 8U)) & 0xFFULL);
    }
}

/// @brief Populate a `ServerBackendContext` pointing at the static runtime subsystems.
/// @param rt Process-wide `IronDukeServerRuntime` singleton.
/// @return Bound `ServerBackendContext` descriptor.
/// @satisfies VICTORIOS-IRONDUKE-003-04
static ironduke::ipc::ServerBackendContext buildBackendContext(IronDukeServerRuntime& rt) noexcept
{
    ironduke::ipc::ServerBackendContext ctx {};
    ctx.lifecycle = &rt.lifecycle;
    ctx.blk       = rt.blkAdapter.isInitialised() ? &rt.blkAdapter : nullptr;
    ctx.cowCtx    = &rt.cowCtx;
    ctx.ns        = &rt.ns;
    ctx.cas       = &rt.cas;
    ctx.subvols   = &rt.subvols;
    ctx.snapshots = &rt.snapshots;
    ctx.ledger    = &rt.ledger;
    ctx.vectors   = &rt.vectors;
    return ctx;
}

/// @brief Handle the one-time `kVfsIronDukeBadge`-authenticated session-key handshake.
/// @param rt Process-wide `IronDukeServerRuntime` singleton.
/// @param req Incoming handshake message carrying `32 B` session key in `regs[0..3]`.
/// @param rep Reply message reporting mount state and boot-handoff metadata.
/// @satisfies VICTORIOS-IRONDUKE-003-04
static void handleSessionHandshake(
    IronDukeServerRuntime& rt, const victorios::ipc::IpcMessage& req, victorios::ipc::IpcMessage& rep) noexcept
{
    if (!rt.authKeyLatched) {
        storeKeyWordLe64(&rt.authKey.bytes[0], req.regs[0]);
        storeKeyWordLe64(&rt.authKey.bytes[8], req.regs[1]);
        storeKeyWordLe64(&rt.authKey.bytes[16], req.regs[2]);
        storeKeyWordLe64(&rt.authKey.bytes[24], req.regs[3]);
        rt.authKeyLatched = true;
    }
    const bool mounted = (rt.lifecycle.state == ironduke::ipc::ServerState::Mounted);
    rep.regs[0]        = mounted ? 0ULL : static_cast<uint64_t>(victorios::abi::kErrNoDev);
    rep.regs[1]        = rt.lifecycle.mountedGeneration;
    rep.regs[2]        = rt.hasBootHandoff ? 1ULL : 0ULL;
    rep.regs[3]        = rt.lifecycle.totalBlocks;
}

/// @brief Zeroise session authentication material before clean server termination.
/// @param rt Process-wide `IronDukeServerRuntime` singleton.
/// @satisfies VICTORIOS-IRONDUKE-003-04
static void zeroiseRuntimeSecrets(IronDukeServerRuntime& rt) noexcept
{
    ironduke::security::volatileZero(rt.authKey.bytes, sizeof(rt.authKey.bytes));
    rt.authKeyLatched = false;
}

/// @brief Initialise the static Iron Duke server runtime and attempt volume recovery.
bool initIronDukeRuntime(
    IronDukeBlkTransport& transport, const ironduke::boot::RootfsHandoffDescriptor* bootDesc) noexcept
{
    IronDukeServerRuntime& rt = ironDukeRuntime();
    rt.cowCtx.allocator       = &rt.allocator;
    if (bootDesc != nullptr) {
        rt.bootDesc       = *bootDesc;
        rt.hasBootHandoff = true;
    }
    if (!transport.connected
        || !initIronDukeBlkTransport(transport, transport.ipcBuf, transport.portSelector, rt.blkAdapter)) {
        return false;
    }
    const ironduke::ipc::LifecycleStatus st = ironduke::ipc::startAndRecover(rt.lifecycle, rt.blkAdapter);
    if (st != ironduke::ipc::LifecycleStatus::Ok) {
        return false;
    }
    if (ironduke::cow::initExtentAllocator(rt.allocator, rt.lifecycle.totalBlocks, rt.lifecycle.mountedGeneration)
        != ironduke::cow::AllocStatus::Ok) {
        return false;
    }
    rt.cowCtx.committedGeneration = rt.lifecycle.mountedGeneration;
    rt.cowCtx.nextGeneration      = rt.lifecycle.mountedGeneration + 1ULL;
    rt.dispatcher.volumeMounted   = true;
    return true;
}

/// @brief Authenticate and dispatch one incoming `vfs.elf` `IPC` request message.
bool handleIronDukeIpcMessage(size_t workerIdx, victorios::ipc::SharedIpcBuffer& vfsBuf,
    const victorios::ipc::IpcMessage& req, victorios::ipc::IpcMessage& rep) noexcept
{
    rep.label = req.label;
    if (req.badge != victorios::ipc::kVfsIronDukeBadge) {
        rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrPerm);
        return false;
    }
    IronDukeServerRuntime& rt = ironDukeRuntime();
    victorios::sys::ScopedWriteLock<victorios::user::ServerFutexPolicy> guard(rt.rwLock);

    if (req.label == static_cast<uint64_t>(ironduke::ipc::IronDukeOp::MountVolume)) {
        handleSessionHandshake(rt, req, rep);
        return false;
    }
    if (!rt.authKeyLatched) {
        rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrPerm);
        return false;
    }
    __builtin_memcpy(rt.frameBuf.bytes, &vfsBuf, sizeof(rt.frameBuf.bytes));
    ironduke::ipc::DecodedIpcRequest decoded {};
    if (ironduke::ipc::decodeFrame(rt.authKey, rt.frameBuf, decoded) != ironduke::ipc::FrameStatus::Ok) {
        rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrPerm);
        return false;
    }
    ironduke::ipc::ServerBackendContext backend = buildBackendContext(rt);
    const ironduke::ipc::DispatchStatus drc
        = ironduke::ipc::dispatchRequestWithBackend(rt.dispatcher, workerIdx, decoded, backend);
    rep.regs[0] = static_cast<uint64_t>(victorios::fs::translateIronDukeDispatchError(static_cast<uint8_t>(drc)));
    rep.regs[1] = rt.lifecycle.mountedGeneration;
    rep.regs[2] = rt.lifecycle.checkpointsCommitted;
    if (decoded.opcode == ironduke::ipc::IronDukeOp::Shutdown) {
        zeroiseRuntimeSecrets(rt);
        return true;
    }
    return false;
}
