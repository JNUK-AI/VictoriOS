#include "PosixInternal.hpp"

/// @brief Group identifier granted direct access to `/dev/fb0` and `/dev/input0`.
inline constexpr uint32_t kVideoGroupGid = 44U;

/// @brief Maximum byte span allowed for a `/dev/fb0` framebuffer mapping (`32 MB`).
inline constexpr uint64_t kMaxFramebufferMapBytes = 32ULL * 1024ULL * 1024ULL;

/// @brief Check whether `creds` permit access to `/dev/fb0` or `/dev/input0`.
/// @param creds Calling process credentials.
/// @return True for root or members of the video group (`gid 44`).
/// @satisfies VICTORIOS-CORE-003-09
static bool hasVideoInputAccess(const victorios::sys::ProcessCredentials& creds) noexcept
{
    if (creds.isRoot() || (creds.egid == kVideoGroupGid) || (creds.gid == kVideoGroupGid))
        return true;
    const uint32_t ng = creds.ngroups < victorios::sys::kMaxGroups ? creds.ngroups : victorios::sys::kMaxGroups;
    for (uint32_t i = 0U; i < ng; ++i) {
        if (creds.groups[i] == kVideoGroupGid)
            return true;
    }
    return false;
}

/// @brief Query `vfs.elf` for `/dev/fb0` presence and geometry metadata.
/// @param outInfoBytes Receives the reported framebuffer size in bytes.
/// @return Zero when present, or negative kernel errno (`kErrNoDev` when headless).
/// @satisfies VICTORIOS-CORE-003-09
static int64_t probeFramebufferInfo(uint64_t& outInfoBytes) noexcept
{
    victorios::ipc::IpcMessage vReq {};
    victorios::ipc::IpcMessage vRep {};
    vReq.label = static_cast<uint64_t>(victorios::ipc::VfsOp::FbGetInfo);
    if (victorios::user::sysIpcCallFast(posixState().activeVfsEp, &vReq, &vRep) != 0LL)
        return victorios::abi::kErrNoDev;
    const int64_t rc = static_cast<int64_t>(vRep.regs[0]);
    if (rc == 0LL)
        outInfoBytes = vRep.regs[1];
    return rc;
}

/// @brief Open `/dev/fb0` with privilege checks and headless `ENODEV` detection.
/// @param ctx Active request context.
/// @param openFlags Requested POSIX open flags.
/// @satisfies VICTORIOS-CORE-003-09
static void openDevFb(RequestContext& ctx, uint32_t openFlags) noexcept
{
    if (!hasVideoInputAccess(ctx.proc->creds)) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrPermission);
        return;
    }
    uint64_t fbBytes    = 0ULL;
    const int64_t probe = probeFramebufferInfo(fbBytes);
    if (probe != 0LL) {
        ctx.rep.regs[0] = static_cast<uint64_t>(probe);
        return;
    }
    const int32_t fd = ctx.proc->fds.allocate(
        victorios::sys::FdEntry { victorios::sys::FdKind::Framebuffer, 0, 0ULL, openFlags, false });
    if (fd < 0) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrMFile);
        return;
    }
    PosixServerState& st = posixState();
    ++st.fbOpenRefs;
    if (st.fbGraphicsOwnerPid == 0)
        st.fbGraphicsOwnerPid = ctx.proc->pid;
    ctx.rep.regs[0] = static_cast<uint64_t>(fd);
}

/// @brief Open `/dev/input0` with privilege checks.
/// @param ctx Active request context.
/// @param openFlags Requested POSIX open flags.
/// @satisfies VICTORIOS-CORE-003-09
static void openDevInput(RequestContext& ctx, uint32_t openFlags) noexcept
{
    if (!hasVideoInputAccess(ctx.proc->creds)) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrPermission);
        return;
    }
    const int32_t fd = ctx.proc->fds.allocate(
        victorios::sys::FdEntry { victorios::sys::FdKind::InputDevice, 0, 0ULL, openFlags, false });
    ctx.rep.regs[0] = fd >= 0 ? static_cast<uint64_t>(fd) : static_cast<uint64_t>(victorios::abi::kErrMFile);
}

/// @brief Intercept `/dev/fb0` and `/dev/input0` inside `handleOpen`.
/// @param ctx Active request context.
/// @param normPath Normalised VFS path slice.
/// @param openFlags Requested POSIX open flags.
/// @return True when handled by this unit.
/// @satisfies VICTORIOS-CORE-003-09
bool tryOpenDevFbInputPath(RequestContext& ctx, victorios::types::StringView normPath, uint32_t openFlags) noexcept
{
    if (isExactPath(normPath, "/dev/fb0")) {
        openDevFb(ctx, openFlags);
        return true;
    }
    if (isExactPath(normPath, "/dev/input0")) {
        openDevInput(ctx, openFlags);
        return true;
    }
    return false;
}

/// @brief Read `16 B` raw keyboard and `PS/2` mouse events from `/dev/input0`.
/// @param ctx Active request context.
/// @param entry Open `InputDevice` descriptor entry.
/// @param maxBytes Clamped maximum read byte count.
/// @satisfies VICTORIOS-CORE-003-07
void readInputDeviceFd(RequestContext& ctx, const victorios::sys::FdEntry& entry, size_t maxBytes) noexcept
{
    victorios::ipc::IpcMessage vReq {};
    victorios::ipc::IpcMessage vRep {};
    vReq.label   = static_cast<uint64_t>(victorios::ipc::VfsOp::InputRead);
    vReq.regs[0] = static_cast<uint64_t>(maxBytes);
    if (victorios::user::sysIpcCallFast(posixState().activeVfsEp, &vReq, &vRep) != 0LL) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrIo);
        return;
    }
    const int64_t rc = static_cast<int64_t>(vRep.regs[0]);
    if (rc > 0LL) {
        copySpan(ctx.clientBuf->data, ctx.vfsBuf->data, static_cast<size_t>(rc));
    } else if (rc == victorios::abi::kErrAgain) {
        ctx.rep.regs[1] = (entry.flags & victorios::fs::kOpenNonBlock) != 0U ? 1ULL : 2ULL;
    } else {
        // Return other negative error codes directly.
    }
    ctx.rep.regs[0] = static_cast<uint64_t>(rc);
}

/// @brief Evaluate `poll()` wire readiness for `/dev/fb0` and `/dev/input0`.
/// @param entry Open descriptor entry.
/// @param outExternal Set true when `drv.elf` hardware polling is required.
/// @param outRc Receives zero or negative kernel errno.
/// @return Wire readiness mask.
/// @satisfies VICTORIOS-CORE-003-07
uint64_t pollDevFbInputFd(const victorios::sys::FdEntry& entry, bool& outExternal, int64_t& outRc) noexcept
{
    outRc = 0LL;
    if (entry.kind == victorios::sys::FdKind::Framebuffer) {
        outExternal = false;
        return 0x05ULL;
    }
    outExternal = true;
    victorios::ipc::IpcMessage vReq {};
    victorios::ipc::IpcMessage vRep {};
    vReq.label = static_cast<uint64_t>(victorios::ipc::VfsOp::InputPoll);
    if (victorios::user::sysIpcCallFast(posixState().activeVfsEp, &vReq, &vRep) != 0LL)
        return 0ULL;
    return vRep.regs[0] != 0ULL ? 0x01ULL : 0ULL;
}

/// @brief Handle `PosixOp::FbIoctl` (`FBIOGET_INFO` and `FBIOSET_MODE`) on `/dev/fb0`.
/// @param ctx Active request context.
/// @satisfies VICTORIOS-CORE-003-07
void handleFbIoctl(RequestContext& ctx) noexcept
{
    const victorios::sys::FdEntry* entry
        = ctx.proc != nullptr ? ctx.proc->fds.getConst(static_cast<int32_t>(ctx.req.regs[1])) : nullptr;
    if ((entry == nullptr) || (entry->kind != victorios::sys::FdKind::Framebuffer)) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrNotTty);
        return;
    }
    const uint64_t cmd = ctx.req.regs[2];
    victorios::ipc::IpcMessage vReq {};
    victorios::ipc::IpcMessage vRep {};
    if (cmd == 0ULL) {
        vReq.label = static_cast<uint64_t>(victorios::ipc::VfsOp::FbGetInfo);
    } else if (cmd == 1ULL) {
        vReq.label   = static_cast<uint64_t>(victorios::ipc::VfsOp::FbSetMode);
        vReq.regs[0] = ctx.req.regs[3];
    } else {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrInvalidArg);
        return;
    }
    if (victorios::user::sysIpcCallFast(posixState().activeVfsEp, &vReq, &vRep) != 0LL) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrIo);
        return;
    }
    if ((cmd == 0ULL) && (static_cast<int64_t>(vRep.regs[0]) == 0LL) && (ctx.clientBuf != nullptr))
        copySpan(ctx.clientBuf->data, ctx.vfsBuf->data, 32U);
    ctx.rep.regs[0] = vRep.regs[0];
    ctx.rep.regs[1] = vRep.regs[1];
}

/// @brief Request a relayed framebuffer capability from `vfs.elf` and validate byte length.
/// @param wantsWrite True to request writable scanout rights.
/// @param reqLen Requested mapping length in bytes.
/// @param outSizeBytes Receives reported framebuffer size in bytes on success.
/// @return Zero on success, or negative kernel errno.
/// @satisfies VICTORIOS-CORE-003-07
static int64_t requestVfsFbCap(bool wantsWrite, uint64_t reqLen, uint64_t& outSizeBytes) noexcept
{
    PosixServerState& st = posixState();
    // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best-effort resource rollback on cleanup path
    (void)victorios::user::sysCapRevoke(st.activeScratchCap);
    victorios::ipc::IpcMessage vReq {};
    victorios::ipc::IpcMessage vRep {};
    vReq.label   = static_cast<uint64_t>(victorios::ipc::VfsOp::FbGetMapCap);
    vReq.regs[0] = wantsWrite ? 1ULL : 0ULL;
    vReq.regs[1] = st.activeScratchCap;
    if (victorios::user::sysIpcCall(st.activeVfsEp, &vReq, &vRep) != 0LL)
        return victorios::abi::kErrIo;
    const int64_t vRc = static_cast<int64_t>(vRep.regs[0]);
    if ((vRc != 0LL) || (vRep.transferCapSlot == victorios::ipc::kInvalidCapSlot))
        return vRc != 0LL ? vRc : victorios::abi::kErrNoDev;
    if (reqLen > vRep.regs[1]) {
        // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best-effort resource rollback on cleanup path
        (void)victorios::user::sysCapRevoke(st.activeScratchCap);
        return victorios::abi::kErrInvalidArg;
    }
    outSizeBytes = vRep.regs[1];
    return 0LL;
}

/// @brief Handle `PosixOp::FbGetMapCap` relaying a non-grantable framebuffer capability.
/// @param ctx Active request context.
/// @satisfies VICTORIOS-CORE-003-07
void handleFbGetMapCap(RequestContext& ctx) noexcept
{
    const victorios::sys::FdEntry* entry
        = ctx.proc != nullptr ? ctx.proc->fds.getConst(static_cast<int32_t>(ctx.req.regs[1])) : nullptr;
    if ((entry == nullptr) || (entry->kind != victorios::sys::FdKind::Framebuffer)) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrNoDev);
        return;
    }
    const uint64_t reqLen = ctx.req.regs[2];
    const uint64_t reqOff = ctx.req.regs[3];
    if ((reqOff != 0ULL) || (reqLen == 0ULL) || (reqLen > kMaxFramebufferMapBytes)) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrInvalidArg);
        return;
    }
    uint64_t fbSizeBytes = 0ULL;
    const int64_t rc     = requestVfsFbCap(((entry->flags & 3U) != victorios::fs::kOpenReadOnly), reqLen, fbSizeBytes);
    if (rc != 0LL) {
        ctx.rep.regs[0] = static_cast<uint64_t>(rc);
        return;
    }
    ctx.rep.regs[0]         = 0ULL;
    ctx.rep.regs[1]         = fbSizeBytes;
    ctx.rep.transferCapSlot = posixState().activeScratchCap;
    ctx.rep.recvCapSlot     = kClientSharedMapRecvSlot;
}

/// @brief Notify `drv.elf` to restore `VT100` blits when graphics ownership releases.
/// @satisfies VICTORIOS-CORE-003-09
void releaseFbIfOwned() noexcept
{
    PosixServerState& st = posixState();
    if (st.fbOpenRefs > 0U)
        return;
    st.fbGraphicsOwnerPid = 0;
    victorios::ipc::IpcMessage vReq {};
    victorios::ipc::IpcMessage vRep {};
    vReq.label = static_cast<uint64_t>(victorios::ipc::VfsOp::FbRelease);
    // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best-effort IPC or syscall status ignored
    (void)victorios::user::sysIpcCallFast(st.activeVfsEp, &vReq, &vRep);
}

/// @brief Track open descriptor references for `/dev/fb0` and restore text mode on final close.
/// @param increment True on dup/fork, false on close/exit.
/// @satisfies VICTORIOS-CORE-003-09
void updateDevFbRef(bool increment) noexcept
{
    PosixServerState& st = posixState();
    if (increment) {
        ++st.fbOpenRefs;
        return;
    }
    if (st.fbOpenRefs > 0U) {
        --st.fbOpenRefs;
        if (st.fbOpenRefs == 0U)
            releaseFbIfOwned();
    }
}
