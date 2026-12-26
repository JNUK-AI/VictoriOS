#include "PosixInternal.hpp"
#include "victorios/fs/MountProviderOps.hpp"

static_assert(sizeof(victorios::ipc::VfsCallerCreds) <= 84U, "VfsCallerCreds must leave 4 B for callerPid");
static_assert(victorios::fs::kPosixDeferredMountWait == victorios::ipc::kDeferredRpcWaitStatus,
    "kPosixDeferredMountWait must match kDeferredRpcWaitStatus");

/// @brief Base `CNode` slot inside `posix.elf` owning the `8` `64 kB` mount-provider transfer windows.
inline constexpr uint32_t kMountCapSlotBase = 204U;

/// @brief Lifecycle phase of a single pending Remote Procedure Call (`RPC`) slot on an external mount provider.
/// @satisfies VICTORIOS-CORE-004-07
enum class MountSlotPhase : uint8_t {
    /// @brief No client request is in flight.
    Idle = 0U,
    /// @brief Request awaits `read()` by the provider daemon.
    PendingRead = 1U,
    /// @brief Request was read; awaiting `write()` reply by the provider daemon.
    PendingReply = 2U,
    /// @brief Provider reply arrived; awaiting client retry pass.
    ReplyReady = 3U
};

/// @brief State tracked per external mount-provider slot inside `posix.elf`.
/// @satisfies VICTORIOS-CORE-004-04
struct MountProviderSlot {
    /// @brief Construct an empty mount-provider slot.
    constexpr MountProviderSlot() noexcept = default;
    /// @brief True while the slot owns an active mount or pending client cleanup.
    bool active { false };
    /// @brief True after `umount2()` or final provider descriptor close.
    bool disconnected { false };
    /// @brief Owning provider daemon process identifier.
    int32_t ownerPid { 0 };
    /// @brief Open descriptor reference count across `dup` and `fork`.
    uint32_t fdRefs { 0U };
    /// @brief Virtual address of the `64 kB` `MAP_SHARED` transfer window inside `posix.elf`.
    uint8_t* windowPtr { nullptr };
    /// @brief Monotonic request identifier generator.
    uint64_t nextReqId { 0ULL };
    /// @brief Current in-flight Remote Procedure Call (`RPC`) phase.
    MountSlotPhase phase { MountSlotPhase::Idle };
    /// @brief Process identifier of the client waiting on this slot, or zero.
    int32_t waitingPid { 0 };
    /// @brief In-flight wire request waiting for provider consumption.
    victorios::fs::MountWireReq pendingReq {};
    /// @brief Completed wire reply awaiting client retry pass.
    victorios::fs::MountWireRep completedRep {};
};

/// @brief Singleton container for external mount-provider slots in `posix.elf`.
/// @satisfies VICTORIOS-CORE-004-04
struct PosixMountState {
    /// @brief Construct an empty mount-provider table.
    constexpr PosixMountState() noexcept = default;
    /// @brief Fixed array of up to `8` external mount-provider slots.
    MountProviderSlot slots[victorios::fs::kMaxExternalMounts] {};
};

/// @brief Return the process-wide external mount slot state singleton in `posix.elf`.
/// @return Reference to the static `PosixMountState` instance.
/// @satisfies VICTORIOS-CORE-004-07
static PosixMountState& mountState() noexcept
{
    static PosixMountState state {};
    return state;
}

/// @brief Byte offset of the completed provider envelope inside `SharedIpcBuffer::data`.
inline constexpr size_t kMountEnvOffset
    = victorios::ipc::kIpcPayloadMax - sizeof(victorios::fs::MountCompletedEnvelope);

/// @brief Return true when any external mount slot is active.
/// @return Active mount flag used to bypass parallel read fast paths.
/// @satisfies VICTORIOS-CORE-004-04
bool hasActivePosixMounts() noexcept
{
    PosixMountState& ms = mountState();
    for (size_t i = 0U; i < victorios::fs::kMaxExternalMounts; ++i) {
        if (ms.slots[i].active)
            return true;
    }
    return false;
}

/// @brief Stamp `callerPid` into the reserved tail bytes of `vfsBuf->data`.
/// @param vfsBuf Shared IPC buffer between `posix.elf` and `vfs.elf`.
/// @param pid Calling process identifier.
/// @satisfies VICTORIOS-CORE-004-04
void stampVfsCallerPid(victorios::ipc::SharedIpcBuffer* vfsBuf, int32_t pid) noexcept
{
    if (vfsBuf != nullptr)
        __builtin_memcpy(vfsBuf->data + victorios::ipc::kIpcPayloadMax + 84U, &pid, sizeof(pid));
}

/// @brief Release shared capability and mapped `64 kB` transfer window for `slotIdx`.
/// @param slotIdx Slot index in `[0, kMaxExternalMounts)`.
/// @satisfies VICTORIOS-CORE-004-04
static void releaseMountWindow(size_t slotIdx) noexcept
{
    MountProviderSlot& slot = mountState().slots[slotIdx];
    // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best-effort resource rollback on cleanup path
    (void)victorios::user::sysCapRevoke(kMountCapSlotBase + static_cast<uint32_t>(slotIdx));
    if (slot.windowPtr != nullptr) {
        // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best-effort resource rollback on cleanup path
        (void)victorios::user::sysVmUnmap(
            __builtin_bit_cast(uint64_t, slot.windowPtr), victorios::fs::kMountTransferBytes);
        slot.windowPtr = nullptr;
    }
}

/// @brief Allocate a free slot index in `[0, kMaxExternalMounts)`.
/// @return Free index, or `kMaxExternalMounts` when full.
/// @satisfies VICTORIOS-CORE-004-04
static size_t findFreeMountSlot() noexcept
{
    PosixMountState& ms = mountState();
    for (size_t i = 0U; i < victorios::fs::kMaxExternalMounts; ++i) {
        if (!ms.slots[i].active)
            return i;
    }
    return victorios::fs::kMaxExternalMounts;
}

/// @brief Send `VfsOp::MountUnregister` for `slotIdx` to roll back partial setup.
/// @param slotIdx Slot index in `[0, kMaxExternalMounts)`.
/// @satisfies VICTORIOS-CORE-004-04
static void unregisterVfsMountSlot(size_t slotIdx) noexcept
{
    victorios::ipc::IpcMessage vReq {};
    victorios::ipc::IpcMessage vRep {};
    vReq.label   = static_cast<uint64_t>(victorios::ipc::VfsOp::MountUnregister);
    vReq.regs[0] = 1ULL;
    vReq.regs[1] = static_cast<uint64_t>(slotIdx);
    // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best-effort IPC or syscall status ignored
    (void)victorios::user::sysIpcCallFast(posixState().activeVfsEp, &vReq, &vRep);
}

/// @brief Revoke `capSlot` and unmap `mapped` bytes for a failed mount setup.
/// @param capSlot Shared-frame capability slot inside `posix.elf`.
/// @param mapped Virtual base address of the `64 kB` transfer window.
/// @satisfies VICTORIOS-CORE-004-04
static void releaseMappedCap(uint32_t capSlot, uint64_t mapped) noexcept
{
    // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best-effort resource rollback on cleanup path
    (void)victorios::user::sysCapRevoke(capSlot);
    // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best-effort resource rollback on cleanup path
    (void)victorios::user::sysVmUnmap(mapped, victorios::fs::kMountTransferBytes);
}

/// @brief Register a mount prefix with `vfs.elf` on behalf of the calling process.
/// @param ctx Active request context.
/// @param copied Path byte length written to `ctx.vfsBuf`.
/// @param slotIdx Allocated mount slot index in `[0, kMaxExternalMounts)`.
/// @return Zero on success, or negative kernel error code.
/// @satisfies VICTORIOS-CORE-004-07
static int64_t registerMountWithVfs(RequestContext& ctx, size_t copied, size_t slotIdx) noexcept
{
    stampVfsCallerPid(ctx.vfsBuf, ctx.proc->pid);
    victorios::ipc::IpcMessage vReq {};
    victorios::ipc::IpcMessage vRep {};
    vReq.label   = static_cast<uint64_t>(victorios::ipc::VfsOp::MountRegister);
    vReq.regs[0] = static_cast<uint64_t>(copied);
    vReq.regs[1] = static_cast<uint64_t>(slotIdx);
    vReq.regs[2] = ctx.req.regs[2];
    if (victorios::user::sysIpcCallFast(posixState().activeVfsEp, &vReq, &vRep) != 0LL)
        return victorios::abi::kErrIo;
    return static_cast<int64_t>(vRep.regs[0]);
}

/// @brief Map a `64 kB` window, create its shared capability, and register `slotIdx` with `vfs.elf`.
/// @param ctx Active request context.
/// @param copied Path byte length in `ctx.vfsBuf`.
/// @param slotIdx Allocated mount slot index.
/// @param outMapped Receives mapped virtual base address on success.
/// @return Zero on success, or negative error status.
/// @satisfies VICTORIOS-CORE-004-11
static int64_t allocateAndRegisterMount(
    RequestContext& ctx, size_t copied, size_t slotIdx, uint64_t& outMapped) noexcept
{
    const int64_t mapped = victorios::user::sysVmMap(0ULL, victorios::fs::kMountTransferBytes, 3ULL);
    if (mapped <= 0LL)
        return victorios::abi::kErrNoMem;
    const uint32_t capSlot = kMountCapSlotBase + static_cast<uint32_t>(slotIdx);
    // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best-effort resource rollback on cleanup path
    (void)victorios::user::sysCapRevoke(capSlot);
    if (victorios::user::sysVmCreateSharedCap(
            static_cast<uint64_t>(mapped), victorios::fs::kMountTransferPages, capSlot)
        != 0LL) {
        // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best-effort resource rollback on cleanup path
        (void)victorios::user::sysVmUnmap(static_cast<uint64_t>(mapped), victorios::fs::kMountTransferBytes);
        return victorios::abi::kErrNoMem;
    }
    const int64_t regRc = registerMountWithVfs(ctx, copied, slotIdx);
    if (regRc != 0LL) {
        releaseMappedCap(capSlot, static_cast<uint64_t>(mapped));
        return regRc;
    }
    outMapped = static_cast<uint64_t>(mapped);
    return 0LL;
}

/// @brief Handle `PosixOp::MountProvider` registering a root-owned mount and `64 kB` window.
/// @param ctx Active request context.
/// @satisfies VICTORIOS-CORE-004-11
void handleMountProviderOpen(RequestContext& ctx) noexcept
{
    if ((ctx.proc == nullptr) || !ctx.proc->creds.isRoot()) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrPerm);
        return;
    }
    const size_t slotIdx = findFreeMountSlot();
    if (slotIdx >= victorios::fs::kMaxExternalMounts) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrNoMem);
        return;
    }
    const size_t copied
        = resolveClientPathToVfs(ctx.proc, ctx.clientBuf, static_cast<size_t>(ctx.req.regs[1]), ctx.vfsBuf);
    if (copied == 0U) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrInvalidArg);
        return;
    }
    uint64_t mapped     = 0ULL;
    const int64_t regRc = allocateAndRegisterMount(ctx, copied, slotIdx, mapped);
    if (regRc != 0LL) {
        ctx.rep.regs[0] = static_cast<uint64_t>(regRc);
        return;
    }
    const uint32_t capSlot = kMountCapSlotBase + static_cast<uint32_t>(slotIdx);
    const bool cloexec     = (ctx.req.regs[2] & 0x02ULL) != 0ULL;
    const int32_t fd       = ctx.proc->fds.allocate(victorios::sys::FdEntry {
        victorios::sys::FdKind::MountProvider, static_cast<int32_t>(slotIdx), 0ULL, 2U, cloexec });
    if ((fd < 0) || !attachReplySharedCap(ctx.rep, capSlot, true)) {
        if (fd >= 0)
            (void)ctx.proc->fds.close(fd);
        unregisterVfsMountSlot(slotIdx);
        releaseMappedCap(capSlot, mapped);
        ctx.rep.regs[0] = static_cast<uint64_t>(fd < 0 ? victorios::abi::kErrMFile : victorios::abi::kErrNoMem);
        return;
    }
    MountProviderSlot& slot = mountState().slots[slotIdx];
    slot                    = MountProviderSlot {};
    slot.active             = true;
    slot.ownerPid           = ctx.proc->pid;
    slot.fdRefs             = 1U;
    slot.windowPtr          = __builtin_bit_cast(uint8_t*, static_cast<uintptr_t>(mapped));
    ctx.rep.regs[0]         = static_cast<uint64_t>(fd);
    ctx.rep.regs[1]         = victorios::fs::kMountTransferPages;
    ctx.rep.regs[2]         = victorios::fs::kMountTransferBytes;
}

/// @brief Handle `PosixOp::Umount` detaching an active external mount prefix.
/// @param ctx Active request context.
/// @satisfies VICTORIOS-CORE-004-11
void handleUmount(RequestContext& ctx) noexcept
{
    if ((ctx.proc == nullptr) || !ctx.proc->creds.isRoot()) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrPerm);
        return;
    }
    const size_t copied
        = resolveClientPathToVfs(ctx.proc, ctx.clientBuf, static_cast<size_t>(ctx.req.regs[1]), ctx.vfsBuf);
    if (copied == 0U) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrInvalidArg);
        return;
    }
    victorios::ipc::IpcMessage vReq {};
    victorios::ipc::IpcMessage vRep {};
    vReq.label   = static_cast<uint64_t>(victorios::ipc::VfsOp::MountUnregister);
    vReq.regs[0] = 0ULL;
    vReq.regs[1] = static_cast<uint64_t>(copied);
    if (victorios::user::sysIpcCallFast(posixState().activeVfsEp, &vReq, &vRep) != 0LL) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrIo);
        return;
    }
    if (static_cast<int64_t>(vRep.regs[0]) == 0LL) {
        const size_t slotIdx = static_cast<size_t>(vRep.regs[1]);
        if (slotIdx < victorios::fs::kMaxExternalMounts) {
            mountState().slots[slotIdx].disconnected = true;
            notifyPollWaiters();
        }
    }
    ctx.rep.regs[0] = vRep.regs[0];
}

/// @brief Read one pending `320 B` `MountWireReq` from a provider descriptor.
/// @param ctx Active request context.
/// @param entry Open `MountProvider` descriptor entry.
/// @param maxBytes Clamped maximum read byte count.
/// @satisfies VICTORIOS-CORE-004-11
void readMountRequest(RequestContext& ctx, const victorios::sys::FdEntry& entry, size_t maxBytes) noexcept
{
    const size_t slotIdx = static_cast<size_t>(entry.backendId);
    PosixMountState& ms  = mountState();
    if ((slotIdx >= victorios::fs::kMaxExternalMounts) || !ms.slots[slotIdx].active) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrNotConn);
        return;
    }
    MountProviderSlot& slot = ms.slots[slotIdx];
    if (slot.disconnected) {
        ctx.rep.regs[0] = 0ULL;
        return;
    }
    if (maxBytes < sizeof(victorios::fs::MountWireReq)) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrInvalidArg);
        return;
    }
    if (slot.phase != MountSlotPhase::PendingRead) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrAgain);
        ctx.rep.regs[1] = (entry.flags & victorios::fs::kOpenNonBlock) != 0U ? 1ULL : 2ULL;
        return;
    }
    __builtin_memcpy(ctx.clientBuf->data, &slot.pendingReq, sizeof(slot.pendingReq));
    slot.phase      = MountSlotPhase::PendingReply;
    ctx.rep.regs[0] = sizeof(slot.pendingReq);
}

/// @brief Accept one `304 B` `MountWireRep` written by a provider daemon and wake waiters.
/// @param ctx Active request context.
/// @param entry Open `MountProvider` descriptor entry.
/// @param len Clamped write byte count.
/// @satisfies VICTORIOS-CORE-004-11
void writeMountReply(RequestContext& ctx, const victorios::sys::FdEntry& entry, size_t len) noexcept
{
    const size_t slotIdx = static_cast<size_t>(entry.backendId);
    PosixMountState& ms  = mountState();
    if ((slotIdx >= victorios::fs::kMaxExternalMounts) || !ms.slots[slotIdx].active || ms.slots[slotIdx].disconnected) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrNotConn);
        return;
    }
    if (len < sizeof(victorios::fs::MountWireRep)) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrInvalidArg);
        return;
    }
    MountProviderSlot& slot = ms.slots[slotIdx];
    victorios::fs::MountWireRep rep {};
    __builtin_memcpy(&rep, ctx.clientBuf->data, sizeof(rep));
    if ((slot.phase != MountSlotPhase::PendingReply) || (rep.reqId != slot.pendingReq.reqId)) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrInvalidArg);
        return;
    }
    slot.completedRep = rep;
    slot.phase        = MountSlotPhase::ReplyReady;
    notifyPollWaiters();
    ctx.rep.regs[0] = sizeof(rep);
}

/// @brief Update open descriptor references on a mount provider and unmount at zero refs.
/// @param slotId Backend mount slot identifier.
/// @param increment True on `dup`/`fork`, false on `close`/exit.
/// @satisfies VICTORIOS-CORE-004-06
void closeMountProvider(int32_t slotId, bool increment) noexcept
{
    const size_t slotIdx = static_cast<size_t>(slotId);
    PosixMountState& ms  = mountState();
    if ((slotId < 0) || (slotIdx >= victorios::fs::kMaxExternalMounts) || !ms.slots[slotIdx].active)
        return;
    MountProviderSlot& slot = ms.slots[slotIdx];
    if (increment) {
        ++slot.fdRefs;
        return;
    }
    if (slot.fdRefs > 0U)
        --slot.fdRefs;
    if (slot.fdRefs > 0U)
        return;
    if (!slot.disconnected) {
        victorios::ipc::IpcMessage vReq {};
        victorios::ipc::IpcMessage vRep {};
        vReq.label   = static_cast<uint64_t>(victorios::ipc::VfsOp::MountUnregister);
        vReq.regs[0] = 1ULL;
        vReq.regs[1] = static_cast<uint64_t>(slotIdx);
        // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best-effort IPC or syscall status ignored
        (void)victorios::user::sysIpcCallFast(posixState().activeVfsEp, &vReq, &vRep);
    }
    slot.disconnected = true;
    releaseMountWindow(slotIdx);
    if (slot.waitingPid == 0)
        slot = MountProviderSlot {};
    notifyPollWaiters();
}

/// @brief Evaluate `poll()` readiness bits for a `MountProvider` descriptor.
/// @param entry Open `MountProvider` descriptor entry.
/// @param outExternal Set false because provider state resides inside `posix.elf`.
/// @param outRc Receives zero status.
/// @return Readiness bitmask (`POLLIN`, `POLLOUT`, or `POLLHUP`).
/// @satisfies VICTORIOS-CORE-004-06
uint64_t pollMountProviderFd(const victorios::sys::FdEntry& entry, bool& outExternal, int64_t& outRc) noexcept
{
    outExternal          = false;
    outRc                = 0LL;
    const size_t slotIdx = static_cast<size_t>(entry.backendId);
    PosixMountState& ms  = mountState();
    if ((entry.backendId < 0) || (slotIdx >= victorios::fs::kMaxExternalMounts) || !ms.slots[slotIdx].active
        || ms.slots[slotIdx].disconnected) {
        return 0x10ULL;
    }
    const MountSlotPhase phase = ms.slots[slotIdx].phase;
    if (phase == MountSlotPhase::PendingRead)
        return 0x01ULL;
    if (phase == MountSlotPhase::PendingReply)
        return 0x04ULL;
    return 0ULL;
}

/// @brief Find any mount slot currently holding a deferred request for `pid`.
/// @param pid Calling process identifier.
/// @return Slot index in `[0, kMaxExternalMounts)`, or `kMaxExternalMounts` when none.
/// @satisfies VICTORIOS-CORE-004-06
static size_t findWaitingMountSlot(int32_t pid) noexcept
{
    if (pid <= 0)
        return victorios::fs::kMaxExternalMounts;
    PosixMountState& ms = mountState();
    for (size_t i = 0U; i < victorios::fs::kMaxExternalMounts; ++i) {
        if (ms.slots[i].active && (ms.slots[i].waitingPid == pid))
            return i;
    }
    return victorios::fs::kMaxExternalMounts;
}

/// @brief Arm a deferred client wait against the shared wake-epoch word.
/// @param ctx Active request context receiving the wake-epoch snapshot in `regs[3]`.
/// @param vRep Reply message populated with `kPosixDeferredMountWait` and observed epoch.
/// @satisfies VICTORIOS-CORE-004-06
static void armDeferredReply(RequestContext& ctx, victorios::ipc::IpcMessage& vRep) noexcept
{
    PosixServerState& st = posixState();
    if (st.pollWakeWord != nullptr)
        __atomic_store_n(&st.pollWaitersArmed, 1U, __ATOMIC_SEQ_CST);
    const uint32_t epoch = (st.pollWakeWord != nullptr) ? __atomic_load_n(st.pollWakeWord, __ATOMIC_SEQ_CST) : 0U;
    vRep.regs[0]         = static_cast<uint64_t>(victorios::fs::kPosixDeferredMountWait);
    vRep.regs[3]         = static_cast<uint64_t>(epoch);
    ctx.rep.regs[3]      = static_cast<uint64_t>(epoch);
}

/// @brief Finish a previously deferred client retry once the provider replied or disconnected.
/// @param ctx Active request context.
/// @param slotIdx Waiting mount slot index.
/// @param vReq Outgoing VFS request message.
/// @param vRep Receiving VFS reply message.
/// @return Zero on completion, or `kErrIo` on IPC transport error.
/// @satisfies VICTORIOS-CORE-004-07
static int64_t completeDeferredRetry(
    RequestContext& ctx, size_t slotIdx, victorios::ipc::IpcMessage& vReq, victorios::ipc::IpcMessage& vRep) noexcept
{
    MountProviderSlot& slot = mountState().slots[slotIdx];
    if (slot.disconnected) {
        slot.waitingPid = 0;
        slot.phase      = MountSlotPhase::Idle;
        if (slot.fdRefs == 0U)
            slot = MountProviderSlot {};
        notifyPollWaiters();
        vRep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrNotConn);
        return 0LL;
    }
    if (slot.phase != MountSlotPhase::ReplyReady) {
        armDeferredReply(ctx, vRep);
        return 0LL;
    }
    const victorios::fs::MountCompletedEnvelope env { victorios::fs::kMountCompletedMagic, slot.completedRep };
    __builtin_memcpy(ctx.vfsBuf->data + kMountEnvOffset, &env, sizeof(env));
    const int64_t rc = victorios::user::sysIpcCallFast(posixState().activeVfsEp, &vReq, &vRep);
    if ((rc == 0LL) && (slot.pendingReq.op == static_cast<uint32_t>(victorios::fs::MountWireOp::Read))
        && (static_cast<int64_t>(vRep.regs[0]) > 0LL) && (slot.windowPtr != nullptr)) {
        const size_t maxCopy = victorios::ipc::kIpcPayloadMax < victorios::fs::kMountTransferBytes
            ? victorios::ipc::kIpcPayloadMax
            : victorios::fs::kMountTransferBytes;
        const size_t got = static_cast<size_t>(vRep.regs[0]) < maxCopy ? static_cast<size_t>(vRep.regs[0]) : maxCopy;
        __builtin_memcpy(ctx.vfsBuf->data, slot.windowPtr, got);
        vRep.regs[0] = static_cast<uint64_t>(got);
    }
    slot.phase      = MountSlotPhase::Idle;
    slot.waitingPid = 0;
    if (slot.disconnected && (slot.fdRefs == 0U))
        slot = MountProviderSlot {};
    notifyPollWaiters();
    return rc;
}

/// @brief Stage an incoming deferred request and optional write payload into an idle mount slot.
/// @param ctx Active request context carrying client and VFS shared buffers.
/// @param slot Target external mount-provider slot.
/// @param callerPid Process identifier of the deferred client caller.
/// @satisfies VICTORIOS-CORE-004-07
static void stageDeferredMountReq(RequestContext& ctx, MountProviderSlot& slot, int32_t callerPid) noexcept
{
    if (slot.phase != MountSlotPhase::Idle)
        return;
    __builtin_memcpy(&slot.pendingReq, ctx.vfsBuf->data, sizeof(slot.pendingReq));
    slot.pendingReq.reqId = ++slot.nextReqId;
    if ((slot.pendingReq.op == static_cast<uint32_t>(victorios::fs::MountWireOp::Write)) && (slot.windowPtr != nullptr)
        && (ctx.clientBuf != nullptr)) {
        const size_t n     = slot.pendingReq.length < victorios::fs::kMountTransferBytes
            ? static_cast<size_t>(slot.pendingReq.length)
            : victorios::fs::kMountTransferBytes;
        const size_t safeN = n < victorios::ipc::kIpcPayloadMax ? n : victorios::ipc::kIpcPayloadMax;
        __builtin_memcpy(slot.windowPtr, ctx.clientBuf->data, safeN);
    }
    slot.waitingPid = callerPid;
    slot.phase      = MountSlotPhase::PendingRead;
    notifyPollWaiters();
}

/// @brief Call `vfs.elf` with non-blocking deferred mount-provider handoff support.
/// @param ctx Active request context.
/// @param vReq Outgoing VFS request message.
/// @param vRep Outgoing VFS reply message.
/// @return Zero on IPC delivery, or negative transport error code.
/// @satisfies VICTORIOS-CORE-004-07
int64_t callVfsMountAware(
    RequestContext& ctx, victorios::ipc::IpcMessage& vReq, victorios::ipc::IpcMessage& vRep) noexcept
{
    const int32_t callerPid = ctx.proc != nullptr ? ctx.proc->pid : 0;
    stampVfsCallerPid(ctx.vfsBuf, callerPid);
    const size_t waitIdx = findWaitingMountSlot(callerPid);
    if (waitIdx < victorios::fs::kMaxExternalMounts)
        return completeDeferredRetry(ctx, waitIdx, vReq, vRep);
    const int64_t rc = victorios::user::sysIpcCallFast(posixState().activeVfsEp, &vReq, &vRep);
    if ((rc != 0LL) || (static_cast<int64_t>(vRep.regs[0]) != victorios::fs::kVfsDeferredMountWait))
        return rc;
    const size_t slotIdx = static_cast<size_t>(vRep.regs[1]);
    PosixMountState& ms  = mountState();
    if ((slotIdx >= victorios::fs::kMaxExternalMounts) || !ms.slots[slotIdx].active || ms.slots[slotIdx].disconnected) {
        vRep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrNotConn);
        return 0LL;
    }
    stageDeferredMountReq(ctx, ms.slots[slotIdx], callerPid);
    armDeferredReply(ctx, vRep);
    return 0LL;
}
