#include "PosixInternal.hpp"

/// @brief Intercept `/dev/fb0` and `/dev/input0` inside `handleOpen`.
/// @satisfies VICTORIOS-SRV-POSIX-001-26
bool tryOpenDevFbInputPath(RequestContext& ctx, victorios::types::StringView normPath, uint32_t openFlags) noexcept;
/// @brief Read `16 B` raw keyboard and `PS/2` mouse events from `/dev/input0`.
/// @satisfies VICTORIOS-SRV-POSIX-001-10
void readInputDeviceFd(RequestContext& ctx, const victorios::sys::FdEntry& entry, size_t maxBytes) noexcept;
/// @brief Read status text from `/dev/audio0` or cached reply bytes from `/dev/gpu*`.
void readAudioOrGpuFd(RequestContext& ctx, victorios::sys::FdEntry& entry, size_t maxBytes) noexcept;
/// @brief Write `PCM` audio samples to `/dev/audio0` or control requests to `/dev/gpu*`.
void writeAudioOrGpuFd(RequestContext& ctx, victorios::sys::FdEntry& entry, size_t len) noexcept;
/// @brief Handle `PosixOp::FbIoctl` (`FBIOGET_INFO` and `FBIOSET_MODE`) on `/dev/fb0`.
/// @satisfies VICTORIOS-SRV-POSIX-001-10
void handleFbIoctl(RequestContext& ctx) noexcept;
/// @brief Handle `PosixOp::FbGetMapCap` relaying a non-grantable framebuffer capability.
/// @satisfies VICTORIOS-SRV-POSIX-001-10
void handleFbGetMapCap(RequestContext& ctx) noexcept;
/// @brief Read one pending `320 B` `MountWireReq` from a provider descriptor.
/// @satisfies VICTORIOS-SRV-POSIX-001-10
void readMountRequest(RequestContext& ctx, const victorios::sys::FdEntry& entry, size_t maxBytes) noexcept;
/// @brief Accept one `304 B` `MountWireRep` written by a provider daemon and wake waiters.
/// @satisfies VICTORIOS-SRV-POSIX-001-10
void writeMountReply(RequestContext& ctx, const victorios::sys::FdEntry& entry, size_t len) noexcept;
/// @brief Call `vfs.elf` with non-blocking deferred mount-provider handoff support.
/// @satisfies VICTORIOS-SRV-POSIX-001-10
int64_t callVfsMountAware(
    RequestContext& ctx, victorios::ipc::IpcMessage& vReq, victorios::ipc::IpcMessage& vRep) noexcept;

/// @brief Close a VFS node handle via `vfs.elf`.
/// @satisfies VICTORIOS-SRV-POSIX-001-10
void closeVfsNode(int32_t nodeIdx) noexcept
{
    victorios::ipc::IpcMessage cReq {};
    victorios::ipc::IpcMessage cRep {};
    cReq.label   = static_cast<uint64_t>(victorios::ipc::VfsOp::Close);
    cReq.regs[0] = static_cast<uint64_t>(static_cast<int64_t>(nodeIdx));
    // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best-effort IPC or syscall status ignored
    (void)victorios::user::sysIpcCallFast(posixState().activeVfsEp, &cReq, &cRep);
}

/// @brief Verify write open and optional truncation on a VFS path reopened via `/proc/<pid>/fd`.
/// @param backendId Target VFS node identifier.
/// @param pLen Byte length of resolved path inside `vfsBuf->path`.
/// @param openFlags Requested POSIX open flags.
/// @param wantsWrite True to recheck write access via `VfsOp::Open`.
/// @return Zero on success, or `kErrPermission` on denial.
/// @satisfies VICTORIOS-SRV-POSIX-001-10
static int64_t verifyProcVfsWriteOpen(int32_t backendId, size_t pLen, uint32_t openFlags, bool wantsWrite) noexcept
{
    const uint32_t vfsEp = posixState().activeVfsEp;
    if (wantsWrite) {
        victorios::ipc::IpcMessage oReq {};
        victorios::ipc::IpcMessage oRep {};
        oReq.label   = static_cast<uint64_t>(victorios::ipc::VfsOp::Open);
        oReq.regs[0] = static_cast<uint64_t>(pLen);
        oReq.regs[1] = static_cast<uint64_t>(openFlags);
        oReq.regs[2] = 0ULL;
        if ((victorios::user::sysIpcCallFast(vfsEp, &oReq, &oRep) != 0LL)
            || (static_cast<int64_t>(oRep.regs[0]) != 0LL))
            return victorios::abi::kErrPermission;
        closeVfsNode(static_cast<int32_t>(oRep.regs[1]));
    }
    if ((openFlags & victorios::fs::kOpenTrunc) != 0U) {
        victorios::ipc::IpcMessage tReq {};
        victorios::ipc::IpcMessage tRep {};
        tReq.label   = static_cast<uint64_t>(victorios::ipc::VfsOp::Truncate);
        tReq.regs[0] = static_cast<uint64_t>(static_cast<int64_t>(backendId));
        tReq.regs[1] = 0ULL;
        // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best-effort IPC or syscall status ignored
        (void)victorios::user::sysIpcCallFast(vfsEp, &tReq, &tRep);
    }
    return 0LL;
}

/// @brief Validate and prepare a VFS file copy opened via `/proc/<pid>/fd/<fd>`.
/// @param ctx Active request context.
/// @param copy Mutable descriptor copy being prepared.
/// @param openFlags Requested POSIX open flags.
/// @param need Requested DAC access mask.
/// @return Zero on success, or negative errno.
/// @satisfies VICTORIOS-SRV-POSIX-001-10
static int64_t prepareProcVfsFdCopy(
    RequestContext& ctx, victorios::sys::FdEntry& copy, uint32_t openFlags, uint32_t need) noexcept
{
    const uint32_t vfsEp = posixState().activeVfsEp;
    victorios::ipc::IpcMessage sReq {};
    victorios::ipc::IpcMessage sRep {};
    sReq.label   = static_cast<uint64_t>(victorios::ipc::VfsOp::Fstat);
    sReq.regs[0] = static_cast<uint64_t>(static_cast<int64_t>(copy.backendId));
    if ((victorios::user::sysIpcCallFast(vfsEp, &sReq, &sRep) != 0LL) || (static_cast<int64_t>(sRep.regs[0]) != 0LL))
        return victorios::abi::kErrNoEnt;
    const uint32_t fileMode = static_cast<uint32_t>((sRep.regs[1] >> 16U) & 0xFFFULL);
    victorios::ipc::StatExtMeta meta {};
    copyToObject(meta, ctx.vfsBuf->data);
    if (!victorios::sys::checkFileAccess(ctx.proc->creds, fileMode, meta.uid, meta.gid, need))
        return victorios::abi::kErrPermission;
    victorios::ipc::IpcMessage pReq {};
    victorios::ipc::IpcMessage pRep {};
    pReq.label   = static_cast<uint64_t>(victorios::ipc::VfsOp::GetPath);
    pReq.regs[0] = static_cast<uint64_t>(static_cast<int64_t>(copy.backendId));
    if ((victorios::user::sysIpcCallFast(vfsEp, &pReq, &pRep) != 0LL) || (static_cast<int64_t>(pRep.regs[0]) <= 0LL))
        return victorios::abi::kErrPermission;
    const size_t pLen = static_cast<size_t>(pRep.regs[0]);
    if (!isPathInsideRootDir(ctx.proc, ctx.vfsBuf->path, pLen))
        return victorios::abi::kErrPermission;
    const int64_t rc
        = verifyProcVfsWriteOpen(copy.backendId, pLen, openFlags, (need & victorios::sys::kAccessWrite) != 0U);
    if (rc != 0LL)
        return rc;
    copy.offset = 0ULL;
    copy.flags  = openFlags;
    return 0LL;
}

/// @brief Validate DAC permissions for duplicating a shared memory descriptor via `/proc`.
/// @param creds Caller process credentials.
/// @param backendId Shared memory slot index.
/// @param openFlags Requested POSIX open flags.
/// @return Zero on success, or negative errno.
/// @satisfies VICTORIOS-SRV-POSIX-001-24
static int64_t validateProcShmDup(
    const victorios::sys::ProcessCredentials& creds, int32_t backendId, uint32_t openFlags) noexcept
{
    const size_t shmSlot = static_cast<size_t>(backendId);
    PosixServerState& st = posixState();
    if ((shmSlot >= kMaxShmObjects) || !st.shm[shmSlot].used)
        return victorios::abi::kErrNoEnt;
    return victorios::sys::checkFileAccess(creds, st.shm[shmSlot].mode, st.shm[shmSlot].uid, st.shm[shmSlot].gid,
               victorios::sys::shmOpenAccessMask(openFlags))
        ? 0LL
        : victorios::abi::kErrPermission;
}

/// @brief Check whether `openFlags` stays within the original descriptor access ceiling.
/// @param copy Descriptor copy carrying original `flags` and `kind`.
/// @param need Required read/write access bitmask.
/// @param wantsWrite True when write or truncate access is requested.
/// @return True when permitted, or false when widening access.
/// @satisfies VICTORIOS-SRV-POSIX-001-26
static bool hasFdAccessCeiling(const victorios::sys::FdEntry& copy, uint32_t need, bool wantsWrite) noexcept
{
    const uint32_t srcAcc = copy.flags & 3U;
    return (((need & victorios::sys::kAccessRead) == 0U) || (srcAcc != victorios::fs::kOpenWriteOnly))
        && (!wantsWrite || (srcAcc != victorios::fs::kOpenReadOnly));
}

/// @brief Validate requested open flags against a duplicated `/proc/<pid>/fd/<fd>` descriptor.
/// @param ctx Active request context.
/// @param copy Mutable descriptor copy being validated.
/// @param openFlags Requested POSIX open flags.
/// @return Zero on success, or negative errno.
/// @satisfies VICTORIOS-SRV-POSIX-001-24
static int64_t validateProcFdDup(RequestContext& ctx, victorios::sys::FdEntry& copy, uint32_t openFlags) noexcept
{
    const uint32_t acc    = openFlags & 3U;
    const bool wantsWrite = (acc != victorios::fs::kOpenReadOnly) || ((openFlags & victorios::fs::kOpenTrunc) != 0U);
    const uint32_t need   = (acc != victorios::fs::kOpenWriteOnly ? victorios::sys::kAccessRead : 0U)
        | (wantsWrite ? victorios::sys::kAccessWrite : 0U);
    if (((copy.kind == victorios::sys::FdKind::PipeRead) && wantsWrite)
        || ((copy.kind == victorios::sys::FdKind::PipeWrite) && ((need & victorios::sys::kAccessRead) != 0U)))
        return victorios::abi::kErrPermission;
    if (copy.kind == victorios::sys::FdKind::Shm)
        return validateProcShmDup(ctx.proc->creds, copy.backendId, openFlags);
    if (copy.kind == victorios::sys::FdKind::VfsFile)
        return prepareProcVfsFdCopy(ctx, copy, openFlags, need);
    return hasFdAccessCeiling(copy, need, wantsWrite) ? 0LL : victorios::abi::kErrPermission;
}

/// @brief Open a `/proc/<pid>/fd/<fd>` target by duplicating the underlying descriptor.
/// @param ctx Active request context.
/// @param procPid Target process identifier.
/// @param procFd Target descriptor number.
/// @param openFlags Requested POSIX open flags.
/// @satisfies VICTORIOS-SRV-POSIX-001-24
static void openProcFdEntry(RequestContext& ctx, int32_t procPid, int32_t procFd, uint32_t openFlags) noexcept
{
    const victorios::sys::ProcessEntry* target = posixState().procs.findProcess(procPid);
    if ((target == nullptr) || (target->state != victorios::sys::ProcessState::Running)) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrNoEnt);
        return;
    }
    if (!victorios::sys::canAccessProcPid(static_cast<unsigned int>(ctx.proc->pid),
            static_cast<unsigned int>(target->pid), ctx.proc->creds.isRoot())) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrPermission);
        return;
    }
    const victorios::sys::FdEntry* src = target->fds.getConst(procFd);
    if (src == nullptr) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrNoEnt);
        return;
    }
    victorios::sys::FdEntry copy = *src;
    copy.cloexec                 = false;
    if ((copy.kind == victorios::sys::FdKind::VfsFile) || (copy.kind == victorios::sys::FdKind::Directory))
        copy.offset = 0ULL;
    const int64_t valRc = validateProcFdDup(ctx, copy, openFlags);
    if (valRc != 0LL) {
        ctx.rep.regs[0] = static_cast<uint64_t>(valRc);
        return;
    }
    copy.flags          = (openFlags & ~0x80000U);
    const int32_t newFd = ctx.proc->fds.allocate(copy);
    if (newFd < 0) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrMFile);
        return;
    }
    updateVfsPipeRef(copy, true);
    ctx.rep.regs[0] = static_cast<uint64_t>(newFd);
}

/// @brief Check whether a resolved `/proc` target kind is a directory.
/// @param kind Effective `/proc` path kind.
/// @return True for `RootDir`, `PidDir`, or `PidFdDir`.
/// @satisfies VICTORIOS-SRV-POSIX-001-24
static bool isProcDirPathKind(victorios::sys::ProcPathKind kind) noexcept
{
    return (kind == victorios::sys::ProcPathKind::RootDir) || (kind == victorios::sys::ProcPathKind::PidDir)
        || (kind == victorios::sys::ProcPathKind::PidFdDir);
}

/// @brief Open a virtual `/proc` path when `procKind` is not `None`.
/// @param ctx Active request context.
/// @param procKind Parsed `/proc` target kind.
/// @param procPid Parsed process identifier.
/// @param procFd Parsed descriptor number for `PidFdEntry`.
/// @param openFlags Requested POSIX open flags.
/// @satisfies VICTORIOS-SRV-POSIX-001-24
static void openProcPath(RequestContext& ctx, victorios::sys::ProcPathKind procKind, int32_t procPid, int32_t procFd,
    uint32_t openFlags) noexcept
{
    if (!isProcTargetValid(procKind, procPid, procFd)) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrNoEnt);
        return;
    }
    if (procKind == victorios::sys::ProcPathKind::PidFdEntry) {
        openProcFdEntry(ctx, procPid, procFd, openFlags);
        return;
    }
    if ((procKind == victorios::sys::ProcPathKind::PidFdDir) && (procPid != ctx.proc->pid)
        && !ctx.proc->creds.isRoot()) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrPermission);
        return;
    }
    const victorios::sys::ProcPathKind effKind
        = (procKind == victorios::sys::ProcPathKind::SelfLink) ? victorios::sys::ProcPathKind::PidDir : procKind;
    const bool isDir = isProcDirPathKind(effKind);
    if (!isDir) {
        if ((openFlags & victorios::fs::kOpenDirectory) != 0U) {
            ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrNotDir);
            return;
        }
        if ((openFlags & 3U) != victorios::fs::kOpenReadOnly) {
            ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrPermission);
            return;
        }
    }
    const victorios::sys::FdKind fdKind = isDir ? victorios::sys::FdKind::ProcDir : victorios::sys::FdKind::ProcFile;
    const int32_t handle                = victorios::sys::ProcFs::packHandle(effKind, procPid);

    const int32_t fd = ctx.proc->fds.allocate(victorios::sys::FdEntry { fdKind, handle, 0ULL, openFlags, false });
    ctx.rep.regs[0]  = fd >= 0 ? static_cast<uint64_t>(fd) : static_cast<uint64_t>(victorios::abi::kErrMFile);
}

/// @brief Attempt to open `/dev/ptmx` or `/dev/pts/N`.
/// @param ctx Active request context.
/// @param normPath Normalised VFS path slice.
/// @param openFlags Requested POSIX open flags.
/// @return True when the path matched a PTY device and set `ctx.rep`.
/// @satisfies VICTORIOS-SRV-POSIX-001-24
static bool tryOpenPtyPath(RequestContext& ctx, victorios::types::StringView normPath, uint32_t openFlags) noexcept
{
    PosixServerState& st = posixState();
    if (isExactPath(normPath, "/dev/ptmx")) {
        int32_t ptyId     = -1;
        const int64_t pRc = st.ptys.openMaster(ptyId, ctx.proc->creds.euid, ctx.proc->creds.egid);
        if (pRc != 0LL) {
            ctx.rep.regs[0] = static_cast<uint64_t>(pRc);
            return true;
        }
        const int32_t fd = ctx.proc->fds.allocate(
            victorios::sys::FdEntry { victorios::sys::FdKind::PtyMaster, ptyId, 0ULL, openFlags, false });
        if (fd < 0) {
            st.ptys.closeMaster(ptyId);
            ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrMFile);
            return true;
        }
        ctx.rep.regs[0] = static_cast<uint64_t>(fd);
        return true;
    }
    int32_t slavePtyId = -1;
    if (!victorios::sys::PtyTable::parsePtsPath(normPath, slavePtyId))
        return false;
    const uint32_t acc     = openFlags & 3U;
    const uint32_t ptyNeed = (acc == victorios::fs::kOpenReadWrite)
        ? (victorios::sys::kAccessRead | victorios::sys::kAccessWrite)
        : ((acc == victorios::fs::kOpenWriteOnly) ? victorios::sys::kAccessWrite : victorios::sys::kAccessRead);
    const int64_t pRc      = st.ptys.openSlave(slavePtyId, &ctx.proc->creds, ptyNeed);
    if (pRc != 0LL) {
        ctx.rep.regs[0] = static_cast<uint64_t>(pRc);
        return true;
    }
    const int32_t fd = ctx.proc->fds.allocate(
        victorios::sys::FdEntry { victorios::sys::FdKind::PtySlave, slavePtyId, 0ULL, openFlags, false });
    if (fd < 0) {
        st.ptys.closeSlave(slavePtyId);
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrMFile);
        return true;
    }
    ctx.rep.regs[0] = static_cast<uint64_t>(fd);
    return true;
}

/// @brief Verify DAC permissions when opening an existing VFS file.
/// @param ctx Active request context.
/// @param nodeIdx Opened VFS node identifier.
/// @param openFlags Requested POSIX open flags.
/// @return True when access is permitted.
/// @satisfies VICTORIOS-SRV-POSIX-001-24
static bool checkExistingVfsOpenDac(RequestContext& ctx, int32_t nodeIdx, uint32_t openFlags) noexcept
{
    if (((openFlags & victorios::fs::kOpenCreate) != 0U) || ctx.proc->creds.isRoot())
        return true;
    victorios::ipc::IpcMessage stReq {};
    victorios::ipc::IpcMessage stRep {};
    stReq.label   = static_cast<uint64_t>(victorios::ipc::VfsOp::Fstat);
    stReq.regs[0] = static_cast<uint64_t>(static_cast<int64_t>(nodeIdx));
    if ((victorios::user::sysIpcCallFast(posixState().activeVfsEp, &stReq, &stRep) != 0LL)
        || (static_cast<int64_t>(stRep.regs[0]) != 0LL))
        return true;
    const uint32_t fmode = static_cast<uint32_t>((stRep.regs[1] >> 16U) & 0xFFFULL);
    victorios::ipc::StatExtMeta fmeta {};
    copyToObject(fmeta, ctx.vfsBuf->data);
    const uint32_t acc = openFlags & 3U;
    uint32_t mask      = (acc == victorios::fs::kOpenReadWrite)
        ? (victorios::sys::kAccessRead | victorios::sys::kAccessWrite)
        : ((acc == victorios::fs::kOpenWriteOnly) ? victorios::sys::kAccessWrite : victorios::sys::kAccessRead);
    if ((openFlags & victorios::fs::kOpenTrunc) != 0U)
        mask |= victorios::sys::kAccessWrite;
    return victorios::sys::checkFileAccess(ctx.proc->creds, fmode, fmeta.uid, fmeta.gid, mask);
}

/// @brief Map packed VFS open metadata bits to a POSIX `FdKind`.
/// @param metaWord Packed node and device kind register returned by `VfsOp::Open`.
/// @return Classified `FdKind`.
/// @satisfies VICTORIOS-SRV-POSIX-001-24
static victorios::sys::FdKind classifyVfsOpenKind(uint64_t metaWord) noexcept
{
    const victorios::fs::NodeKind nodeKind  = static_cast<victorios::fs::NodeKind>(metaWord & 0xFFULL);
    const victorios::fs::DeviceKind devKind = static_cast<victorios::fs::DeviceKind>((metaWord >> 8U) & 0xFFULL);
    if (devKind == victorios::fs::DeviceKind::Console)
        return victorios::sys::FdKind::Console;
    if (devKind == victorios::fs::DeviceKind::Rtc)
        return victorios::sys::FdKind::Rtc;
    if (nodeKind == victorios::fs::NodeKind::Directory)
        return victorios::sys::FdKind::Directory;
    return victorios::sys::FdKind::VfsFile;
}

/// @brief Open a resolved path through `vfs.elf` and install its descriptor.
/// @param ctx Active request context.
/// @param copied Byte length of resolved path inside `ctx.vfsBuf->path`.
/// @param openFlags Requested POSIX open flags.
/// @satisfies VICTORIOS-SRV-POSIX-001-24
static void openVfsPath(RequestContext& ctx, size_t copied, uint32_t openFlags) noexcept
{
    const uint32_t createMode
        = (ctx.req.regs[3] != 0ULL ? static_cast<uint32_t>(ctx.req.regs[3]) : 0x1A4U) & ~ctx.proc->umask & 0x1FFU;
    victorios::ipc::IpcMessage vReq {};
    victorios::ipc::IpcMessage vRep {};
    vReq.label   = static_cast<uint64_t>(victorios::ipc::VfsOp::Open);
    vReq.regs[0] = static_cast<uint64_t>(copied);
    vReq.regs[1] = static_cast<uint64_t>(openFlags);
    vReq.regs[2] = static_cast<uint64_t>(createMode);
    if (callVfsMountAware(ctx, vReq, vRep) != 0LL) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrInvalidArg);
        return;
    }
    int64_t openRc = static_cast<int64_t>(vRep.regs[0]);
    if ((openRc == victorios::abi::kErrIsDir) && ((openFlags & 3U) == victorios::fs::kOpenReadOnly)
        && ((openFlags & (victorios::fs::kOpenCreate | victorios::fs::kOpenTrunc)) == 0U)) {
        vReq.regs[1] = static_cast<uint64_t>(openFlags | victorios::fs::kOpenDirectory);
        if (callVfsMountAware(ctx, vReq, vRep) != 0LL) {
            ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrInvalidArg);
            return;
        }
        openRc = static_cast<int64_t>(vRep.regs[0]);
    }
    if (openRc != 0LL) {
        ctx.rep.regs[0] = static_cast<uint64_t>(openRc);
        return;
    }
    const int32_t nodeIdx             = static_cast<int32_t>(vRep.regs[1]);
    const victorios::sys::FdKind kind = classifyVfsOpenKind(vRep.regs[2]);
    if ((kind == victorios::sys::FdKind::VfsFile) && !checkExistingVfsOpenDac(ctx, nodeIdx, openFlags)) {
        closeVfsNode(nodeIdx);
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrPermission);
        return;
    }
    const int32_t fd = ctx.proc->fds.allocate(victorios::sys::FdEntry { kind, nodeIdx, 0ULL, openFlags, false });
    if (fd < 0) {
        closeVfsNode(nodeIdx);
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrMFile);
        return;
    }
    ctx.rep.regs[0] = static_cast<uint64_t>(fd);
}

/// @brief Handle `PosixOp::Open`.
/// @param ctx Active request context.
/// @satisfies VICTORIOS-SRV-POSIX-001-24
static void handleOpen(RequestContext& ctx) noexcept
{
    if (ctx.proc == nullptr) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrNoEnt);
        return;
    }
    if (ctx.proc->fds.openCount() >= ctx.proc->rlimCur[victorios::sys::kRlimitNoFile]) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrMFile);
        return;
    }
    const size_t copied
        = resolveClientPathToVfs(ctx.proc, ctx.clientBuf, static_cast<size_t>(ctx.req.regs[1]), ctx.vfsBuf);
    if (copied == 0U) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrInvalidArg);
        return;
    }
    const uint32_t openFlags = static_cast<uint32_t>(ctx.req.regs[2]);
    const victorios::types::StringView normPath(ctx.vfsBuf->path, copied);
    int32_t procPid = 0;
    int32_t procFd  = -1;
    const victorios::sys::ProcPathKind procKind
        = victorios::sys::ProcFs::parsePathWithCaller(normPath, ctx.proc->pid, procPid, procFd);
    if (procKind != victorios::sys::ProcPathKind::None) {
        openProcPath(ctx, procKind, procPid, procFd, openFlags);
        return;
    }
    if (tryOpenPtyPath(ctx, normPath, openFlags))
        return;
    if (tryOpenDevFbInputPath(ctx, normPath, openFlags))
        return;
    openVfsPath(ctx, copied, openFlags);
}

/// @brief Read from a shared memory descriptor into `ctx.clientBuf->data`.
/// @param ctx Active request context.
/// @param entry Shared memory descriptor entry.
/// @param maxBytes Clamped maximum read byte count.
/// @satisfies VICTORIOS-SRV-POSIX-001-26
static void readShmFd(RequestContext& ctx, victorios::sys::FdEntry& entry, size_t maxBytes) noexcept
{
    const size_t slot    = static_cast<size_t>(entry.backendId);
    PosixServerState& st = posixState();
    if (((entry.flags & 3U) == 1U) || (slot >= kMaxShmObjects) || !st.shm[slot].used
        || (st.shm[slot].virtBacking == 0ULL)) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrBadCap);
        return;
    }
    const uint64_t safeSize
        = st.shm[slot].sizeBytes < st.shm[slot].allocBytes ? st.shm[slot].sizeBytes : st.shm[slot].allocBytes;
    const uint64_t avail = entry.offset < safeSize ? safeSize - entry.offset : 0ULL;
    const size_t n       = maxBytes < avail ? maxBytes : static_cast<size_t>(avail);
    if (n > 0U) {
        const uint8_t* src
            = __builtin_bit_cast(const uint8_t*, static_cast<uintptr_t>(st.shm[slot].virtBacking + entry.offset));
        copySpan(ctx.clientBuf->data, src, n);
        entry.offset = entry.offset + n;
    }
    ctx.rep.regs[0] = static_cast<uint64_t>(n);
}

/// @brief Return true when a descriptor entry permits reading.
/// @satisfies VICTORIOS-SRV-POSIX-001-25
bool isReadableFdEntry(const victorios::sys::FdEntry* entry) noexcept
{
    if (entry == nullptr)
        return false;
    const victorios::sys::FdKind k = entry->kind;
    const bool checkMode           = (k == victorios::sys::FdKind::VfsFile) || (k == victorios::sys::FdKind::Rtc)
        || (k == victorios::sys::FdKind::InputDevice) || (k == victorios::sys::FdKind::AudioDevice)
        || (k == victorios::sys::FdKind::GpuDevice);
    return !checkMode || ((entry->flags & 3U) != victorios::fs::kOpenWriteOnly);
}

/// @brief Dispatch reads for `/dev/input0`, `/dev/fb0`, and pseudo-terminal descriptors.
/// @param ctx Active request context.
/// @param entry Open descriptor entry.
/// @param maxBytes Clamped maximum read byte count.
/// @return True when handled as a device descriptor.
/// @satisfies VICTORIOS-SRV-POSIX-001-25
static bool tryReadDeviceFd(RequestContext& ctx, victorios::sys::FdEntry& entry, size_t maxBytes) noexcept
{
    if ((entry.kind == victorios::sys::FdKind::PtyMaster) || (entry.kind == victorios::sys::FdKind::PtySlave)) {
        readPtyFd(ctx, entry, maxBytes);
        return true;
    }
    if (entry.kind == victorios::sys::FdKind::InputDevice) {
        readInputDeviceFd(ctx, entry, maxBytes);
        return true;
    }
    if ((entry.kind == victorios::sys::FdKind::AudioDevice) || (entry.kind == victorios::sys::FdKind::GpuDevice)) {
        readAudioOrGpuFd(ctx, entry, maxBytes);
        return true;
    }
    if (entry.kind == victorios::sys::FdKind::Framebuffer) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrInvalidArg);
        return true;
    }
    if (entry.kind == victorios::sys::FdKind::MountProvider) {
        readMountRequest(ctx, entry, maxBytes);
        return true;
    }
    return false;
}

/// @brief Handle `PosixOp::Read`.
/// @param ctx Active request context.
/// @satisfies VICTORIOS-SRV-POSIX-001-25
static void handleRead(RequestContext& ctx) noexcept
{
    victorios::sys::FdEntry* entry
        = ctx.proc != nullptr ? ctx.proc->fds.get(static_cast<int32_t>(ctx.req.regs[1])) : nullptr;
    if (!isReadableFdEntry(entry)) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrBadCap);
        return;
    }
    if ((entry->kind == victorios::sys::FdKind::Directory) || (entry->kind == victorios::sys::FdKind::ProcDir)) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrIsDir);
        return;
    }
    const size_t maxBytes = ctx.req.regs[2] < victorios::ipc::kIpcDataMax ? static_cast<size_t>(ctx.req.regs[2])
                                                                          : victorios::ipc::kIpcDataMax;
    if (entry->kind == victorios::sys::FdKind::Shm) {
        readShmFd(ctx, *entry, maxBytes);
        return;
    }
    if (entry->kind == victorios::sys::FdKind::Socket) {
        readSocketFd(ctx, *entry, maxBytes);
        return;
    }
    if (entry->kind == victorios::sys::FdKind::ProcFile) {
        readProcFileFd(ctx, *entry, maxBytes);
        return;
    }
    if (tryReadDeviceFd(ctx, *entry, maxBytes))
        return;
    readVfsOrPipeFd(ctx, *entry, maxBytes);
}

/// @brief Write to a socket descriptor (local socketpair or `net.elf`).
/// @param ctx Active request context.
/// @param entry Socket descriptor entry.
/// @param len Clamped write byte count.
/// @satisfies VICTORIOS-SRV-POSIX-001-25
static void writeSocketFd(RequestContext& ctx, const victorios::sys::FdEntry& entry, size_t len) noexcept
{
    size_t end          = 0U;
    LocalUnixPair* pair = getLocalUnixPair(entry.backendId, end);
    if (pair != nullptr) {
        const int64_t wrote = localUnixWrite(*pair, end, ctx.clientBuf->data, len);
        if ((wrote == victorios::abi::kErrAgain) && ((entry.flags & victorios::fs::kOpenNonBlock) != 0U))
            ctx.rep.regs[1] = 1ULL;
        ctx.rep.regs[0] = static_cast<uint64_t>(wrote);
        return;
    }
    copySpan(ctx.netBuf->data, ctx.clientBuf->data, len);
    victorios::ipc::IpcMessage nReq {};
    victorios::ipc::IpcMessage nRep {};
    nReq.label      = static_cast<uint64_t>(victorios::ipc::NetOp::SendTo);
    nReq.regs[0]    = static_cast<uint64_t>(static_cast<int64_t>(entry.backendId));
    nReq.regs[1]    = static_cast<uint64_t>(len);
    nReq.regs[2]    = 0ULL;
    ctx.rep.regs[0] = victorios::user::sysIpcCallFast(posixState().activeNetEp, &nReq, &nRep) == 0LL
        ? nRep.regs[0]
        : static_cast<uint64_t>(victorios::abi::kErrInvalidArg);
}

/// @brief Write to a shared memory descriptor from `ctx.clientBuf->data`.
/// @param ctx Active request context.
/// @param entry Shared memory descriptor entry.
/// @param len Clamped write byte count.
/// @satisfies VICTORIOS-SRV-POSIX-001-25
static void writeShmFd(RequestContext& ctx, victorios::sys::FdEntry& entry, size_t len) noexcept
{
    const size_t slot    = static_cast<size_t>(entry.backendId);
    PosixServerState& st = posixState();
    if ((slot >= kMaxShmObjects) || !st.shm[slot].used || (st.shm[slot].virtBacking == 0ULL)) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrBadCap);
        return;
    }
    const uint64_t safeSize
        = st.shm[slot].sizeBytes < st.shm[slot].allocBytes ? st.shm[slot].sizeBytes : st.shm[slot].allocBytes;
    const uint64_t avail = entry.offset < safeSize ? safeSize - entry.offset : 0ULL;
    const size_t n       = len < avail ? len : static_cast<size_t>(avail);
    if (n > 0U) {
        uint8_t* dst = __builtin_bit_cast(uint8_t*, static_cast<uintptr_t>(st.shm[slot].virtBacking + entry.offset));
        copySpan(dst, ctx.clientBuf->data, n);
        entry.offset = entry.offset + n;
    }
    ctx.rep.regs[0] = static_cast<uint64_t>(n);
}

/// @brief Build a VFS write IPC message for `Console`, `VfsFile`, or `PipeWrite`.
/// @param ctx Active request context.
/// @param entry Open descriptor entry.
/// @param vfsLen Clamped VFS payload byte count.
/// @param vReq Outgoing VFS IPC request message.
/// @return Zero on success, or negative errno on failure.
/// @satisfies VICTORIOS-SRV-POSIX-001-25
static int64_t buildVfsWriteRequest(
    RequestContext& ctx, const victorios::sys::FdEntry& entry, size_t vfsLen, victorios::ipc::IpcMessage& vReq) noexcept
{
    if (entry.kind == victorios::sys::FdKind::Console) {
        const int32_t conNode = ensureConsoleNode(ctx.vfsBuf);
        if (conNode < 0)
            return victorios::abi::kErrNoEnt;
        copySpan(ctx.vfsBuf->data, ctx.clientBuf->data, vfsLen);
        vReq.label   = static_cast<uint64_t>(victorios::ipc::VfsOp::Write);
        vReq.regs[0] = static_cast<uint64_t>(static_cast<int64_t>(conNode));
        vReq.regs[1] = 0ULL;
        vReq.regs[2] = static_cast<uint64_t>(vfsLen);
        return 0LL;
    }
    if (entry.kind == victorios::sys::FdKind::VfsFile) {
        vReq.label   = static_cast<uint64_t>(victorios::ipc::VfsOp::Write);
        vReq.regs[0] = static_cast<uint64_t>(static_cast<int64_t>(entry.backendId));
        vReq.regs[1] = entry.offset;
        vReq.regs[2] = static_cast<uint64_t>(vfsLen);
        return 0LL;
    }
    if (entry.kind == victorios::sys::FdKind::PipeWrite) {
        vReq.label   = static_cast<uint64_t>(victorios::ipc::VfsOp::PipeWrite);
        vReq.regs[0] = static_cast<uint64_t>(static_cast<int64_t>(entry.backendId));
        vReq.regs[1] = static_cast<uint64_t>(vfsLen);
        return 0LL;
    }
    return victorios::abi::kErrBadCap;
}

/// @brief Write to a VFS file, pipe, or console descriptor via `vfs.elf`.
/// @param ctx Active request context.
/// @param entry Descriptor entry.
/// @param len Clamped write byte count.
/// @satisfies VICTORIOS-SRV-POSIX-001-25
static void writeVfsOrPipeFd(RequestContext& ctx, victorios::sys::FdEntry& entry, size_t len) noexcept
{
    if (entry.kind == victorios::sys::FdKind::PipeWrite) {
        victorios::fs::PipeBuffer* lp = getLocalPipe(entry.backendId);
        if (lp != nullptr) {
            ctx.rep.regs[0]
                = static_cast<uint64_t>(lp->write(victorios::types::Span<const uint8_t>(ctx.clientBuf->data, len)));
            return;
        }
    }
    const uint32_t vfsEp = posixState().activeVfsEp;
    if ((entry.kind == victorios::sys::FdKind::VfsFile) && ((entry.flags & victorios::fs::kOpenAppend) != 0U)) {
        victorios::ipc::IpcMessage sReq {};
        victorios::ipc::IpcMessage sRep {};
        sReq.label   = static_cast<uint64_t>(victorios::ipc::VfsOp::Fstat);
        sReq.regs[0] = static_cast<uint64_t>(static_cast<int64_t>(entry.backendId));
        if ((victorios::user::sysIpcCallFast(vfsEp, &sReq, &sRep) == 0LL)
            && (static_cast<int64_t>(sRep.regs[0]) == 0LL))
            entry.offset = sRep.regs[2];
    }
    const size_t vfsLen = len < victorios::ipc::kIpcPayloadMax ? len : victorios::ipc::kIpcPayloadMax;
    copySpan(ctx.vfsBuf->data, ctx.clientBuf->data, vfsLen);
    victorios::ipc::IpcMessage vReq {};
    victorios::ipc::IpcMessage vRep {};
    const int64_t buildRc = buildVfsWriteRequest(ctx, entry, vfsLen, vReq);
    if (buildRc != 0LL) {
        ctx.rep.regs[0] = static_cast<uint64_t>(buildRc);
        return;
    }
    if (callVfsMountAware(ctx, vReq, vRep) != 0LL) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrInvalidArg);
        return;
    }
    const int64_t writeRc = static_cast<int64_t>(vRep.regs[0]);
    if ((writeRc > 0LL) && (entry.kind == victorios::sys::FdKind::VfsFile))
        entry.offset = entry.offset + static_cast<uint64_t>(writeRc);
    ctx.rep.regs[0] = static_cast<uint64_t>(writeRc);
}

/// @brief Write to a PTY master or slave descriptor.
/// @param ctx Active request context.
/// @param entry PTY descriptor entry.
/// @param len Clamped write byte count.
/// @satisfies VICTORIOS-SRV-POSIX-001-25
static void writePtyFd(RequestContext& ctx, const victorios::sys::FdEntry& entry, size_t len) noexcept
{
    PosixServerState& st = posixState();
    const victorios::types::Span<const uint8_t> data(ctx.clientBuf->data, len);
    if (entry.kind == victorios::sys::FdKind::PtyMaster) {
        uint32_t sig     = 0U;
        const int64_t rc = st.ptys.writeMaster(entry.backendId, data, sig);
        if (sig != 0U)
            deliverPtySignal(entry.backendId, st.ptys.fgPgid(entry.backendId), sig);
        ctx.rep.regs[0] = static_cast<uint64_t>(rc);
        return;
    }
    ctx.rep.regs[0] = static_cast<uint64_t>(st.ptys.writeSlave(entry.backendId, data));
}

/// @brief Return true when a descriptor entry permits writing.
/// @param entry Descriptor table entry pointer.
/// @return True when writable.
/// @satisfies VICTORIOS-SRV-POSIX-001-25
static bool isWritableFdEntry(const victorios::sys::FdEntry* entry) noexcept
{
    if (entry == nullptr)
        return false;
    const victorios::sys::FdKind k = entry->kind;
    const bool checkMode = (k == victorios::sys::FdKind::VfsFile) || (k == victorios::sys::FdKind::AudioDevice)
        || (k == victorios::sys::FdKind::GpuDevice);
    if (checkMode && ((entry->flags & 3U) == victorios::fs::kOpenReadOnly))
        return false;
    return (k != victorios::sys::FdKind::Shm) || ((entry->flags & 3U) != 0U);
}

/// @brief Dispatch writes for sockets, pseudo-terminals, shared memory, and device descriptors.
/// @param ctx Active request context.
/// @param entry Open writable descriptor entry.
/// @param len Clamped write byte count.
/// @return True when handled by a specialised descriptor backend.
/// @satisfies VICTORIOS-SRV-POSIX-001-26
static bool tryWriteDeviceFd(RequestContext& ctx, victorios::sys::FdEntry& entry, size_t len) noexcept
{
    if (entry.kind == victorios::sys::FdKind::Socket) {
        writeSocketFd(ctx, entry, len);
        return true;
    }
    if ((entry.kind == victorios::sys::FdKind::PtyMaster) || (entry.kind == victorios::sys::FdKind::PtySlave)) {
        writePtyFd(ctx, entry, len);
        return true;
    }
    if (entry.kind == victorios::sys::FdKind::Shm) {
        writeShmFd(ctx, entry, len);
        return true;
    }
    if ((entry.kind == victorios::sys::FdKind::AudioDevice) || (entry.kind == victorios::sys::FdKind::GpuDevice)) {
        writeAudioOrGpuFd(ctx, entry, len);
        return true;
    }
    if ((entry.kind == victorios::sys::FdKind::Framebuffer) || (entry.kind == victorios::sys::FdKind::InputDevice)) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrInvalidArg);
        return true;
    }
    if (entry.kind == victorios::sys::FdKind::MountProvider) {
        writeMountReply(ctx, entry, len);
        return true;
    }
    return false;
}

/// @brief Handle `PosixOp::Write`.
/// @param ctx Active request context.
/// @satisfies VICTORIOS-SRV-POSIX-001-26
static void handleWrite(RequestContext& ctx) noexcept
{
    victorios::sys::FdEntry* entry
        = ctx.proc != nullptr ? ctx.proc->fds.get(static_cast<int32_t>(ctx.req.regs[1])) : nullptr;
    if (!isWritableFdEntry(entry)) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrBadCap);
        return;
    }
    const size_t len = ctx.req.regs[2] < victorios::ipc::kIpcDataMax ? static_cast<size_t>(ctx.req.regs[2])
                                                                     : victorios::ipc::kIpcDataMax;
    if (tryWriteDeviceFd(ctx, *entry, len))
        return;
    writeVfsOrPipeFd(ctx, *entry, len);
}

/// @brief Dispatch file descriptor operations including `Open`, `Read`, `Write`, `Close`, and `Stat`.
/// @satisfies VICTORIOS-SRV-POSIX-001-26
bool dispatchFdOp(victorios::ipc::PosixOp op, RequestContext& ctx) noexcept
{
    static constexpr PosixOpRoute kRoutes[] = {
        { victorios::ipc::PosixOp::Open, &handleOpen },
        { victorios::ipc::PosixOp::Read, &handleRead },
        { victorios::ipc::PosixOp::Write, &handleWrite },
        { victorios::ipc::PosixOp::Pread, &handlePread },
        { victorios::ipc::PosixOp::Pwrite, &handlePwrite },
        { victorios::ipc::PosixOp::Close, &handleClose },
        { victorios::ipc::PosixOp::Stat, &handleStat },
        { victorios::ipc::PosixOp::Lstat, &handleLstat },
        { victorios::ipc::PosixOp::Dup2, &handleDup2 },
        { victorios::ipc::PosixOp::Dup, &handleDup },
        { victorios::ipc::PosixOp::Fcntl, &handleFcntl },
        { victorios::ipc::PosixOp::FcntlLock, &handleFcntlLock },
        { victorios::ipc::PosixOp::Fsync, &handleFsync },
        { victorios::ipc::PosixOp::Fstat, &handleFstat },
        { victorios::ipc::PosixOp::Lseek, &handleLseek },
        { victorios::ipc::PosixOp::Truncate, &handleTruncate },
        { victorios::ipc::PosixOp::Isatty, &handleIsatty },
        { victorios::ipc::PosixOp::GetFdPath, &handleGetFdPath },
        { victorios::ipc::PosixOp::FbIoctl, &handleFbIoctl },
        { victorios::ipc::PosixOp::FbGetMapCap, &handleFbGetMapCap },
    };
    return dispatchOpTable(op, ctx, kRoutes, sizeof(kRoutes) / sizeof(kRoutes[0]));
}
