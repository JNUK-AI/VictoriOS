#include "PosixInternal.hpp"

/// @brief Close a VFS node handle on rollback paths.
/// @param nodeIdx VFS node identifier to release.
static void closeVfsNode(int32_t nodeIdx) noexcept
{
    victorios::ipc::IpcMessage cReq { };
    victorios::ipc::IpcMessage cRep { };
    cReq.label   = static_cast<uint64_t>(victorios::ipc::VfsOp::Close);
    cReq.regs[0] = static_cast<uint64_t>(static_cast<int64_t>(nodeIdx));
    (void)victorios::user::sysIpcCallFast(posixState().activeVfsEp, &cReq, &cRep);
}

/// @brief Verify write open and optional truncation on a VFS path reopened via `/proc/<pid>/fd`.
/// @param backendId Target VFS node identifier.
/// @param pLen Byte length of resolved path inside `vfsBuf->path`.
/// @param openFlags Requested POSIX open flags.
/// @param wantsWrite True to recheck write access via `VfsOp::Open`.
/// @return Zero on success, or `kErrPermission` on denial.
static int64_t verifyProcVfsWriteOpen(int32_t backendId, size_t pLen, uint32_t openFlags, bool wantsWrite) noexcept
{
    const uint32_t vfsEp = posixState().activeVfsEp;
    if (wantsWrite) {
        victorios::ipc::IpcMessage oReq { };
        victorios::ipc::IpcMessage oRep { };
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
        victorios::ipc::IpcMessage tReq { };
        victorios::ipc::IpcMessage tRep { };
        tReq.label   = static_cast<uint64_t>(victorios::ipc::VfsOp::Truncate);
        tReq.regs[0] = static_cast<uint64_t>(static_cast<int64_t>(backendId));
        tReq.regs[1] = 0ULL;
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
static int64_t prepareProcVfsFdCopy(
    RequestContext& ctx, victorios::sys::FdEntry& copy, uint32_t openFlags, uint32_t need) noexcept
{
    const uint32_t vfsEp = posixState().activeVfsEp;
    victorios::ipc::IpcMessage sReq { };
    victorios::ipc::IpcMessage sRep { };
    sReq.label   = static_cast<uint64_t>(victorios::ipc::VfsOp::Fstat);
    sReq.regs[0] = static_cast<uint64_t>(static_cast<int64_t>(copy.backendId));
    if ((victorios::user::sysIpcCallFast(vfsEp, &sReq, &sRep) != 0LL) || (static_cast<int64_t>(sRep.regs[0]) != 0LL))
        return victorios::abi::kErrNoEnt;
    const uint32_t fileMode = static_cast<uint32_t>((sRep.regs[1] >> 16U) & 0xFFFULL);
    victorios::ipc::StatExtMeta meta { };
    copyToObject(meta, ctx.vfsBuf->data);
    if (!victorios::sys::checkFileAccess(ctx.proc->creds, fileMode, meta.uid, meta.gid, need))
        return victorios::abi::kErrPermission;
    victorios::ipc::IpcMessage pReq { };
    victorios::ipc::IpcMessage pRep { };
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

/// @brief Validate requested open flags against a duplicated `/proc/<pid>/fd/<fd>` descriptor.
/// @param ctx Active request context.
/// @param copy Mutable descriptor copy being validated.
/// @param openFlags Requested POSIX open flags.
/// @return Zero on success, or negative errno.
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
    return 0LL;
}

/// @brief Open a `/proc/<pid>/fd/<fd>` target by duplicating the underlying descriptor.
/// @param ctx Active request context.
/// @param procPid Target process identifier.
/// @param procFd Target descriptor number.
/// @param openFlags Requested POSIX open flags.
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
    const int64_t valRc          = validateProcFdDup(ctx, copy, openFlags);
    if (valRc != 0LL) {
        ctx.rep.regs[0] = static_cast<uint64_t>(valRc);
        return;
    }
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
static bool checkExistingVfsOpenDac(RequestContext& ctx, int32_t nodeIdx, uint32_t openFlags) noexcept
{
    if (((openFlags & victorios::fs::kOpenCreate) != 0U) || ctx.proc->creds.isRoot())
        return true;
    victorios::ipc::IpcMessage stReq { };
    victorios::ipc::IpcMessage stRep { };
    stReq.label   = static_cast<uint64_t>(victorios::ipc::VfsOp::Fstat);
    stReq.regs[0] = static_cast<uint64_t>(static_cast<int64_t>(nodeIdx));
    if ((victorios::user::sysIpcCallFast(posixState().activeVfsEp, &stReq, &stRep) != 0LL)
        || (static_cast<int64_t>(stRep.regs[0]) != 0LL))
        return true;
    const uint32_t fmode = static_cast<uint32_t>((stRep.regs[1] >> 16U) & 0xFFFULL);
    victorios::ipc::StatExtMeta fmeta { };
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
static void openVfsPath(RequestContext& ctx, size_t copied, uint32_t openFlags) noexcept
{
    const uint32_t createMode
        = (ctx.req.regs[3] != 0ULL ? static_cast<uint32_t>(ctx.req.regs[3]) : 0x1A4U) & ~ctx.proc->umask & 0x1FFU;
    victorios::ipc::IpcMessage vReq { };
    victorios::ipc::IpcMessage vRep { };
    vReq.label           = static_cast<uint64_t>(victorios::ipc::VfsOp::Open);
    vReq.regs[0]         = static_cast<uint64_t>(copied);
    vReq.regs[1]         = static_cast<uint64_t>(openFlags);
    vReq.regs[2]         = static_cast<uint64_t>(createMode);
    const uint32_t vfsEp = posixState().activeVfsEp;
    if (victorios::user::sysIpcCallFast(vfsEp, &vReq, &vRep) != 0LL) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrInvalidArg);
        return;
    }
    int64_t openRc = static_cast<int64_t>(vRep.regs[0]);
    if ((openRc == victorios::abi::kErrIsDir) && ((openFlags & 3U) == victorios::fs::kOpenReadOnly)
        && ((openFlags & (victorios::fs::kOpenCreate | victorios::fs::kOpenTrunc)) == 0U)) {
        vReq.regs[1] = static_cast<uint64_t>(openFlags | victorios::fs::kOpenDirectory);
        if (victorios::user::sysIpcCallFast(vfsEp, &vReq, &vRep) != 0LL) {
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
    openVfsPath(ctx, copied, openFlags);
}

/// @brief Read from a shared memory descriptor into `ctx.clientBuf->data`.
/// @param ctx Active request context.
/// @param entry Shared memory descriptor entry.
/// @param maxBytes Clamped maximum read byte count.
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

/// @brief Read from a socket descriptor (local socketpair or `net.elf`).
/// @param ctx Active request context.
/// @param entry Socket descriptor entry.
/// @param maxBytes Clamped maximum read byte count.
static void readSocketFd(RequestContext& ctx, const victorios::sys::FdEntry& entry, size_t maxBytes) noexcept
{
    size_t end          = 0U;
    LocalUnixPair* pair = getLocalUnixPair(entry.backendId, end);
    if (pair != nullptr) {
        const int64_t got = localUnixRead(*pair, end, ctx.clientBuf->data, maxBytes, false);
        if ((got == victorios::abi::kErrAgain) && ((entry.flags & victorios::fs::kOpenNonBlock) != 0U))
            ctx.rep.regs[1] = 1ULL;
        ctx.rep.regs[0] = static_cast<uint64_t>(got);
        return;
    }
    victorios::ipc::IpcMessage nReq { };
    victorios::ipc::IpcMessage nRep { };
    nReq.label   = static_cast<uint64_t>(victorios::ipc::NetOp::RecvFrom);
    nReq.regs[0] = static_cast<uint64_t>(static_cast<int64_t>(entry.backendId));
    nReq.regs[1] = static_cast<uint64_t>(maxBytes);
    nReq.regs[2] = 0ULL;
    if (victorios::user::sysIpcCallFast(posixState().activeNetEp, &nReq, &nRep) != 0LL) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrInvalidArg);
        return;
    }
    const int64_t got = static_cast<int64_t>(nRep.regs[0]);
    if (got > 0LL)
        copySpan(ctx.clientBuf->data, ctx.netBuf->data, static_cast<size_t>(got));
    ctx.rep.regs[0] = static_cast<uint64_t>(got);
}

/// @brief Build a VFS read IPC message for `VfsFile`, `Rtc`, `PipeRead`, or `Console`.
/// @param entry Open descriptor entry.
/// @param maxBytes Clamped maximum byte count.
/// @param vReq Outgoing VFS IPC request message.
/// @return True when `entry.kind` is a valid VFS-backed readable descriptor.
static bool buildVfsReadRequest(
    const victorios::sys::FdEntry& entry, size_t maxBytes, victorios::ipc::IpcMessage& vReq) noexcept
{
    if ((entry.kind == victorios::sys::FdKind::VfsFile) || (entry.kind == victorios::sys::FdKind::Rtc)) {
        vReq.label   = static_cast<uint64_t>(victorios::ipc::VfsOp::Read);
        vReq.regs[0] = static_cast<uint64_t>(static_cast<int64_t>(entry.backendId));
        vReq.regs[1] = entry.offset;
        vReq.regs[2] = static_cast<uint64_t>(maxBytes);
        return true;
    }
    if (entry.kind == victorios::sys::FdKind::PipeRead) {
        vReq.label   = static_cast<uint64_t>(victorios::ipc::VfsOp::PipeRead);
        vReq.regs[0] = static_cast<uint64_t>(static_cast<int64_t>(entry.backendId));
        vReq.regs[1] = static_cast<uint64_t>(maxBytes);
        return true;
    }
    if (entry.kind == victorios::sys::FdKind::Console) {
        vReq.label   = static_cast<uint64_t>(victorios::ipc::VfsOp::ConsoleRead);
        vReq.regs[0] = static_cast<uint64_t>(maxBytes);
        return true;
    }
    return false;
}

/// @brief Attempt to read from an in-process anonymous pipe ring buffer.
/// @param ctx Active request context.
/// @param entry Pipe descriptor entry.
/// @param maxBytes Clamped maximum read byte count.
/// @return True when handled locally by `localPipes`.
static bool tryReadLocalPipe(RequestContext& ctx, const victorios::sys::FdEntry& entry, size_t maxBytes) noexcept
{
    if (entry.kind != victorios::sys::FdKind::PipeRead)
        return false;
    victorios::fs::PipeBuffer* lp = getLocalPipe(entry.backendId);
    if (lp == nullptr)
        return false;
    int64_t readRc = lp->read(victorios::types::Span<uint8_t>(ctx.clientBuf->data, maxBytes));
    if (ctx.isM6Caller && (readRc == 0LL) && (lp->writerCount() > 0U)) {
        readRc          = victorios::abi::kErrAgain;
        ctx.rep.regs[1] = (entry.flags & victorios::fs::kOpenNonBlock) != 0U ? 1ULL : 0ULL;
    }
    ctx.rep.regs[0] = static_cast<uint64_t>(readRc);
    return true;
}

/// @brief Read from a VFS file, pipe, or console descriptor via `vfs.elf`.
/// @param ctx Active request context.
/// @param entry Descriptor entry.
/// @param maxBytes Clamped maximum read byte count.
static void readVfsOrPipeFd(RequestContext& ctx, victorios::sys::FdEntry& entry, size_t maxBytes) noexcept
{
    if (tryReadLocalPipe(ctx, entry, maxBytes))
        return;
    victorios::ipc::IpcMessage vReq { };
    victorios::ipc::IpcMessage vRep { };
    if (!buildVfsReadRequest(entry, maxBytes, vReq)) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrBadCap);
        return;
    }
    if (victorios::user::sysIpcCallFast(posixState().activeVfsEp, &vReq, &vRep) != 0LL) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrInvalidArg);
        return;
    }
    int64_t readRc = static_cast<int64_t>(vRep.regs[0]);
    if ((entry.kind == victorios::sys::FdKind::PipeRead) && ctx.isM6Caller && (readRc == 0LL)
        && (vRep.regs[1] != 0ULL)) {
        readRc          = victorios::abi::kErrAgain;
        ctx.rep.regs[1] = (entry.flags & victorios::fs::kOpenNonBlock) != 0U ? 1ULL : 0ULL;
    }
    if (readRc > 0LL) {
        copySpan(ctx.clientBuf->data, ctx.vfsBuf->data, static_cast<size_t>(readRc));
        if ((entry.kind == victorios::sys::FdKind::VfsFile) || (entry.kind == victorios::sys::FdKind::Rtc))
            entry.offset = entry.offset + static_cast<uint64_t>(readRc);
    }
    ctx.rep.regs[0] = static_cast<uint64_t>(readRc);
}

/// @brief Read bytes from a virtual `/proc` file descriptor.
/// @param ctx Active request context.
/// @param entry Open `ProcFile` descriptor entry.
/// @param maxBytes Clamped maximum read byte count.
static void readProcFileFd(RequestContext& ctx, victorios::sys::FdEntry& entry, size_t maxBytes) noexcept
{
    victorios::sys::ProcPathKind procKind = victorios::sys::ProcPathKind::None;
    int32_t procPid                       = 0;
    victorios::sys::ProcFs::unpackHandle(entry.backendId, procKind, procPid);
    char tmp[512] { };
    const size_t totalLen = renderProcFile(procKind, procPid, tmp, sizeof(tmp));
    if (entry.offset >= totalLen) {
        ctx.rep.regs[0] = 0ULL;
        return;
    }
    const size_t rem    = totalLen - static_cast<size_t>(entry.offset);
    const size_t toCopy = rem < maxBytes ? rem : maxBytes;
    copySpan(ctx.clientBuf->data, asConstBytePtr(tmp + entry.offset), toCopy);
    entry.offset    = entry.offset + static_cast<uint64_t>(toCopy);
    ctx.rep.regs[0] = static_cast<uint64_t>(toCopy);
}

/// @brief Read from a PTY master or slave descriptor.
/// @param ctx Active request context.
/// @param entry PTY descriptor entry.
/// @param maxBytes Clamped maximum read byte count.
static void readPtyFd(RequestContext& ctx, const victorios::sys::FdEntry& entry, size_t maxBytes) noexcept
{
    const victorios::types::Span<uint8_t> dst(ctx.clientBuf->data, maxBytes);
    PosixServerState& st = posixState();
    const int64_t rc     = (entry.kind == victorios::sys::FdKind::PtyMaster) ? st.ptys.readMaster(entry.backendId, dst)
                                                                             : st.ptys.readSlave(entry.backendId, dst);
    if (rc == victorios::abi::kErrAgain)
        ctx.rep.regs[1] = (entry.flags & victorios::fs::kOpenNonBlock) != 0U ? 1ULL : 2ULL;
    ctx.rep.regs[0] = static_cast<uint64_t>(rc);
}

/// @brief Check whether `entry` is non-null and open for reading.
/// @param entry Candidate descriptor pointer.
/// @return True when `entry` permits reading.
static bool isReadableFdEntry(const victorios::sys::FdEntry* entry) noexcept
{
    if (entry == nullptr)
        return false;
    const bool isFileOrRtc
        = ((entry->kind == victorios::sys::FdKind::VfsFile) || (entry->kind == victorios::sys::FdKind::Rtc));
    return !isFileOrRtc || ((entry->flags & 3U) != victorios::fs::kOpenWriteOnly);
}

/// @brief Handle `PosixOp::Read`.
/// @param ctx Active request context.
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
    if ((entry->kind == victorios::sys::FdKind::PtyMaster) || (entry->kind == victorios::sys::FdKind::PtySlave)) {
        readPtyFd(ctx, *entry, maxBytes);
        return;
    }
    readVfsOrPipeFd(ctx, *entry, maxBytes);
}

/// @brief Write to a socket descriptor (local socketpair or `net.elf`).
/// @param ctx Active request context.
/// @param entry Socket descriptor entry.
/// @param len Clamped write byte count.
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
    victorios::ipc::IpcMessage nReq { };
    victorios::ipc::IpcMessage nRep { };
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
        victorios::ipc::IpcMessage sReq { };
        victorios::ipc::IpcMessage sRep { };
        sReq.label   = static_cast<uint64_t>(victorios::ipc::VfsOp::Fstat);
        sReq.regs[0] = static_cast<uint64_t>(static_cast<int64_t>(entry.backendId));
        if ((victorios::user::sysIpcCallFast(vfsEp, &sReq, &sRep) == 0LL)
            && (static_cast<int64_t>(sRep.regs[0]) == 0LL))
            entry.offset = sRep.regs[2];
    }
    const size_t vfsLen = len < victorios::ipc::kIpcPayloadMax ? len : victorios::ipc::kIpcPayloadMax;
    copySpan(ctx.vfsBuf->data, ctx.clientBuf->data, vfsLen);
    victorios::ipc::IpcMessage vReq { };
    victorios::ipc::IpcMessage vRep { };
    const int64_t buildRc = buildVfsWriteRequest(ctx, entry, vfsLen, vReq);
    if (buildRc != 0LL) {
        ctx.rep.regs[0] = static_cast<uint64_t>(buildRc);
        return;
    }
    if (victorios::user::sysIpcCallFast(vfsEp, &vReq, &vRep) != 0LL) {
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

/// @brief Handle `PosixOp::Write`.
/// @param ctx Active request context.
static void handleWrite(RequestContext& ctx) noexcept
{
    victorios::sys::FdEntry* entry
        = ctx.proc != nullptr ? ctx.proc->fds.get(static_cast<int32_t>(ctx.req.regs[1])) : nullptr;
    if ((entry == nullptr)
        || ((entry->kind == victorios::sys::FdKind::VfsFile) && ((entry->flags & 3U) == victorios::fs::kOpenReadOnly))
        || ((entry->kind == victorios::sys::FdKind::Shm) && ((entry->flags & 3U) == 0U))) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrBadCap);
        return;
    }
    const size_t len = ctx.req.regs[2] < victorios::ipc::kIpcDataMax ? static_cast<size_t>(ctx.req.regs[2])
                                                                     : victorios::ipc::kIpcDataMax;
    if (entry->kind == victorios::sys::FdKind::Socket) {
        writeSocketFd(ctx, *entry, len);
        return;
    }
    if ((entry->kind == victorios::sys::FdKind::PtyMaster) || (entry->kind == victorios::sys::FdKind::PtySlave)) {
        writePtyFd(ctx, *entry, len);
        return;
    }
    if (entry->kind == victorios::sys::FdKind::Shm) {
        writeShmFd(ctx, *entry, len);
        return;
    }
    writeVfsOrPipeFd(ctx, *entry, len);
}

/// @brief Handle `PosixOp::Close`.
/// @param ctx Active request context.
static void handleClose(RequestContext& ctx) noexcept
{
    const int32_t fd                     = static_cast<int32_t>(ctx.req.regs[1]);
    const victorios::sys::FdEntry* entry = ctx.proc != nullptr ? ctx.proc->fds.getConst(fd) : nullptr;
    if (entry == nullptr) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrBadCap);
        return;
    }
    const victorios::sys::FdEntry copy = *entry;
    PosixServerState& st               = posixState();
    if (((copy.kind == victorios::sys::FdKind::VfsFile) || (copy.kind == victorios::sys::FdKind::Directory))
        && st.fileLocks.hasLocksForProcess(ctx.proc->pid)) {
        victorios::ipc::IpcMessage sReq { };
        victorios::ipc::IpcMessage sRep { };
        sReq.label   = static_cast<uint64_t>(victorios::ipc::VfsOp::Fstat);
        sReq.regs[0] = static_cast<uint64_t>(static_cast<int64_t>(copy.backendId));
        if ((victorios::user::sysIpcCallFast(st.activeVfsEp, &sReq, &sRep) == 0LL)
            && (static_cast<int64_t>(sRep.regs[0]) == 0LL)) {
            victorios::ipc::StatExtMeta meta { };
            copyToObject(meta, ctx.vfsBuf->data);
            const uint64_t dev = meta.dev != 0U ? static_cast<uint64_t>(meta.dev) : 1ULL;
            st.fileLocks.releaseFile(dev, sRep.regs[3], ctx.proc->pid);
        }
    }
    if (copy.kind == victorios::sys::FdKind::VfsFile)
        dropFileMmapCache(-1, copy.backendId);
    (void)ctx.proc->fds.close(fd);
    updateVfsPipeRef(copy, false);
    ctx.rep.regs[0] = 0ULL;
}

/// @brief Populate `stat` metadata for a `/dev/pts/N` slave device path.
/// @param ctx Active request context.
/// @param ptsStatId Parsed PTY slot identifier.
static void fillPtsStatReply(RequestContext& ctx, int32_t ptsStatId) noexcept
{
    uint32_t pUid  = 0U;
    uint32_t pGid  = 0U;
    uint32_t pMode = 0x190U;
    if (!posixState().ptys.statSlot(ptsStatId, pUid, pGid, pMode)) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrNoEnt);
        return;
    }
    victorios::ipc::StatExtMeta meta { };
    meta.uid = pUid;
    meta.gid = pGid;
    copyFromObject(ctx.clientBuf->data, meta);
    ctx.rep.regs[0] = 0ULL;
    ctx.rep.regs[1]
        = static_cast<uint64_t>(victorios::fs::NodeKind::CharDevice) | (static_cast<uint64_t>(pMode) << 16U);
    ctx.rep.regs[2] = 0ULL;
    ctx.rep.regs[3] = static_cast<uint64_t>(400 + ptsStatId);
}

/// @brief Shared implementation for `PosixOp::Stat` and `PosixOp::Lstat`.
/// @param ctx Active request context.
/// @param followLinks True for `stat`, false for `lstat`.
static void handlePathStat(RequestContext& ctx, bool followLinks) noexcept
{
    const size_t lenIdx = (followLinks && !ctx.isM6Caller) ? 0U : 1U;
    const size_t copied
        = resolveClientPathToVfs(ctx.proc, ctx.clientBuf, static_cast<size_t>(ctx.req.regs[lenIdx]), ctx.vfsBuf);
    if (copied == 0U) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrInvalidArg);
        return;
    }
    const victorios::types::StringView pathView(ctx.vfsBuf->path, copied);
    int32_t procPid                             = 0;
    int32_t procFd                              = -1;
    const victorios::sys::ProcPathKind procKind = victorios::sys::ProcFs::parsePathWithCaller(
        pathView, ctx.proc != nullptr ? ctx.proc->pid : 1, procPid, procFd);
    if (procKind != victorios::sys::ProcPathKind::None) {
        fillProcStatReply(procKind, procPid, procFd, followLinks, ctx.rep);
        clearStatExtMeta(ctx.clientBuf);
        return;
    }
    int32_t ptsStatId = -1;
    if (victorios::sys::PtyTable::parsePtsPath(pathView, ptsStatId)) {
        fillPtsStatReply(ctx, ptsStatId);
        return;
    }
    victorios::ipc::IpcMessage vReq { };
    victorios::ipc::IpcMessage vRep { };
    vReq.label   = static_cast<uint64_t>(followLinks ? victorios::ipc::VfsOp::Stat : victorios::ipc::VfsOp::Lstat);
    vReq.regs[0] = static_cast<uint64_t>(copied);
    if (victorios::user::sysIpcCallFast(posixState().activeVfsEp, &vReq, &vRep) != 0LL) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrInvalidArg);
        return;
    }
    if ((static_cast<int64_t>(vRep.regs[0]) == 0LL) && (ctx.clientBuf != nullptr))
        copySpan(ctx.clientBuf->data, ctx.vfsBuf->data, sizeof(victorios::ipc::StatExtMeta));
    ctx.rep.regs[0] = vRep.regs[0];
    ctx.rep.regs[1] = vRep.regs[1];
    ctx.rep.regs[2] = vRep.regs[2];
    ctx.rep.regs[3] = vRep.regs[3];
}

/// @brief Handle `PosixOp::Stat`.
/// @param ctx Active request context.
static void handleStat(RequestContext& ctx) noexcept
{
    handlePathStat(ctx, true);
}

/// @brief Handle `PosixOp::Lstat`.
/// @param ctx Active request context.
static void handleLstat(RequestContext& ctx) noexcept
{
    handlePathStat(ctx, false);
}

/// @brief Handle `PosixOp::Dup2`.
/// @param ctx Active request context.
static void handleDup2(RequestContext& ctx) noexcept
{
    const int32_t oldFd = static_cast<int32_t>(ctx.req.regs[1]);
    const int32_t newFd = static_cast<int32_t>(ctx.req.regs[2]);
    if ((ctx.proc == nullptr) || (newFd < 0)
        || (static_cast<uint64_t>(newFd) >= ctx.proc->rlimCur[victorios::sys::kRlimitNoFile])) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrBadCap);
        return;
    }
    const victorios::sys::FdEntry* replaced       = (oldFd != newFd) ? ctx.proc->fds.getConst(newFd) : nullptr;
    const victorios::sys::FdEntry oldReplacedCopy = replaced != nullptr ? *replaced : victorios::sys::FdEntry { };
    const int32_t rc                              = ctx.proc->fds.dup2(oldFd, newFd);
    if ((rc >= 0) && (oldFd != newFd)) {
        if (oldReplacedCopy.kind != victorios::sys::FdKind::Closed)
            updateVfsPipeRef(oldReplacedCopy, false);
        const victorios::sys::FdEntry* duplicated = ctx.proc->fds.getConst(rc);
        if (duplicated != nullptr)
            updateVfsPipeRef(*duplicated, true);
    }
    ctx.rep.regs[0] = rc >= 0 ? static_cast<uint64_t>(rc) : static_cast<uint64_t>(victorios::abi::kErrBadCap);
}

/// @brief Handle `PosixOp::Dup`.
/// @param ctx Active request context.
static void handleDup(RequestContext& ctx) noexcept
{
    if (ctx.proc == nullptr) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrBadCap);
        return;
    }
    const int32_t oldFd = static_cast<int32_t>(ctx.req.regs[1]);
    const int32_t minFd = static_cast<int32_t>(ctx.req.regs[2]);
    if (ctx.proc->fds.getConst(oldFd) == nullptr) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrBadCap);
        return;
    }
    if ((minFd < 0) || (static_cast<uint64_t>(minFd) >= ctx.proc->rlimCur[victorios::sys::kRlimitNoFile])) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrInvalidArg);
        return;
    }
    if (ctx.proc->fds.openCount() >= ctx.proc->rlimCur[victorios::sys::kRlimitNoFile]) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrMFile);
        return;
    }
    const int32_t rc = ctx.proc->fds.dupFrom(oldFd, minFd);
    if (rc >= 0) {
        if (static_cast<uint64_t>(rc) >= ctx.proc->rlimCur[victorios::sys::kRlimitNoFile]) {
            (void)ctx.proc->fds.close(rc);
            ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrMFile);
            return;
        }
        const victorios::sys::FdEntry* duplicated = ctx.proc->fds.getConst(rc);
        if (duplicated != nullptr)
            updateVfsPipeRef(*duplicated, true);
    }
    ctx.rep.regs[0] = rc >= 0 ? static_cast<uint64_t>(rc) : static_cast<uint64_t>(victorios::abi::kErrMFile);
}

/// @brief Handle `PosixOp::Fcntl`.
/// @param ctx Active request context.
static void handleFcntl(RequestContext& ctx) noexcept
{
    victorios::sys::FdEntry* entry
        = ctx.proc != nullptr ? ctx.proc->fds.get(static_cast<int32_t>(ctx.req.regs[1])) : nullptr;
    if (entry == nullptr) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrBadCap);
        return;
    }
    const uint64_t cmd = ctx.req.regs[2];
    if (cmd == 1ULL) {
        ctx.rep.regs[0] = entry->cloexec ? 1ULL : 0ULL;
    } else if (cmd == 2ULL) {
        entry->cloexec  = (ctx.req.regs[3] != 0ULL);
        ctx.rep.regs[0] = 0ULL;
    } else if (cmd == 3ULL) {
        ctx.rep.regs[0] = static_cast<uint64_t>(entry->flags);
    } else if (cmd == 4ULL) {
        const uint32_t mod
            = static_cast<uint32_t>(ctx.req.regs[3]) & (victorios::fs::kOpenAppend | victorios::fs::kOpenNonBlock);
        entry->flags    = (entry->flags & 3U) | mod;
        ctx.rep.regs[0] = 0ULL;
    } else {
        ctx.rep.regs[0] = 0ULL;
    }
}

/// @brief Apply an advisory record lock request (`F_GETLK`, `F_SETLK`, or `F_SETLKW`).
/// @param ctx Active request context.
/// @param entry Descriptor entry being locked.
/// @param wire Wire payload populated with authoritative device and inode.
/// @param start Resolved byte offset of the lock range.
static void applyFcntlLockCmd(RequestContext& ctx, const victorios::sys::FdEntry& entry,
    victorios::ipc::FcntlLockWire& wire, int64_t start) noexcept
{
    PosixServerState& st = posixState();
    const victorios::sys::FileLockTable::LockRequest lockReq {
        .dev   = wire.dev,
        .ino   = wire.ino,
        .pid   = ctx.proc->pid,
        .type  = wire.fl.l_type,
        .start = start,
        .len   = wire.fl.l_len,
    };
    if (wire.cmd == 5LL) {
        victorios::sys::FileLock found { };
        const int64_t rc = st.fileLocks.getLock(lockReq, found);
        wire.fl.l_type   = found.used ? found.type : static_cast<int16_t>(victorios::sys::FileLockType::Unlock);
        wire.fl.l_pid    = found.used ? found.pid : 0;
        copyFromObject(ctx.clientBuf->data, wire);
        ctx.rep.regs[0] = static_cast<uint64_t>(rc);
        return;
    }
    if ((wire.cmd != 6LL) && (wire.cmd != 7LL)) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrInvalidArg);
        return;
    }
    const uint32_t acc = entry.flags & 3U;
    if (((wire.fl.l_type == static_cast<int16_t>(victorios::sys::FileLockType::Read))
            && (acc == victorios::fs::kOpenWriteOnly))
        || ((wire.fl.l_type == static_cast<int16_t>(victorios::sys::FileLockType::Write))
            && (acc == victorios::fs::kOpenReadOnly))) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrBadCap);
        return;
    }
    victorios::sys::FileLock conflict { };
    const int64_t rc = st.fileLocks.setLock(lockReq, wire.cmd == 7LL, conflict);
    if ((rc != 0LL) && conflict.used) {
        wire.fl.l_type = conflict.type;
        wire.fl.l_pid  = conflict.pid;
        copyFromObject(ctx.clientBuf->data, wire);
    }
    ctx.rep.regs[0] = static_cast<uint64_t>(rc);
}

/// @brief Resolve lock starting byte offset from `l_start`, `l_whence`, and file metadata.
/// @param fl Wire flock record.
/// @param fdOffset Current descriptor seek offset.
/// @param fileSize Current file byte size.
/// @return Resolved starting offset, or a negative value on invalid input.
static int64_t resolveLockStartOffset(
    const victorios::ipc::FlockWire& fl, uint64_t fdOffset, uint64_t fileSize) noexcept
{
    if (fl.l_whence == 1)
        return fl.l_start + static_cast<int64_t>(fdOffset);
    if (fl.l_whence == 2)
        return fl.l_start + static_cast<int64_t>(fileSize);
    return fl.l_start;
}

/// @brief Handle `PosixOp::FcntlLock`.
/// @param ctx Active request context.
static void handleFcntlLock(RequestContext& ctx) noexcept
{
    const int32_t fd                     = static_cast<int32_t>(ctx.req.regs[1]);
    const victorios::sys::FdEntry* entry = ctx.proc != nullptr ? ctx.proc->fds.getConst(fd) : nullptr;
    if ((entry == nullptr)
        || ((entry->kind != victorios::sys::FdKind::VfsFile) && (entry->kind != victorios::sys::FdKind::Directory))) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrBadCap);
        return;
    }
    if ((ctx.clientBuf == nullptr) || (ctx.vfsBuf == nullptr)) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrNoEnt);
        return;
    }
    victorios::ipc::IpcMessage sReq { };
    victorios::ipc::IpcMessage sRep { };
    sReq.label   = static_cast<uint64_t>(victorios::ipc::VfsOp::Fstat);
    sReq.regs[0] = static_cast<uint64_t>(static_cast<int64_t>(entry->backendId));
    if ((victorios::user::sysIpcCallFast(posixState().activeVfsEp, &sReq, &sRep) != 0LL)
        || (static_cast<int64_t>(sRep.regs[0]) != 0LL)) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrIo);
        return;
    }
    victorios::ipc::StatExtMeta extMeta { };
    copyToObject(extMeta, ctx.vfsBuf->data);
    victorios::ipc::FcntlLockWire wire { };
    copyToObject(wire, ctx.clientBuf->data);
    wire.dev            = extMeta.dev != 0U ? static_cast<uint64_t>(extMeta.dev) : 1ULL;
    wire.ino            = sRep.regs[3] > 0ULL ? sRep.regs[3] : 1ULL;
    const int64_t start = resolveLockStartOffset(wire.fl, entry->offset, sRep.regs[2]);
    if (start < 0LL) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrInvalidArg);
        return;
    }
    applyFcntlLockCmd(ctx, *entry, wire, start);
}

/// @brief Handle `PosixOp::Fsync`.
/// @param ctx Active request context.
static void handleFsync(RequestContext& ctx) noexcept
{
    const victorios::sys::FdEntry* entry
        = ctx.proc != nullptr ? ctx.proc->fds.getConst(static_cast<int32_t>(ctx.req.regs[1])) : nullptr;
    if (entry == nullptr) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrBadCap);
        return;
    }
    if ((entry->kind == victorios::sys::FdKind::VfsFile) || (entry->kind == victorios::sys::FdKind::Directory)
        || (entry->kind == victorios::sys::FdKind::Shm)) {
        victorios::ipc::IpcMessage vReq { };
        victorios::ipc::IpcMessage vRep { };
        vReq.label      = static_cast<uint64_t>(victorios::ipc::VfsOp::Sync);
        ctx.rep.regs[0] = victorios::user::sysIpcCallFast(posixState().activeVfsEp, &vReq, &vRep) == 0LL
            ? vRep.regs[0]
            : static_cast<uint64_t>(victorios::abi::kErrIo);
        return;
    }
    ctx.rep.regs[0] = 0ULL;
}

/// @brief Populate `fstat` reply for synthetic non-VFS descriptor kinds.
/// @param ctx Active request context.
/// @param entry Open descriptor entry.
/// @return True when handled as a synthetic descriptor.
static bool tryFstatSynthetic(RequestContext& ctx, const victorios::sys::FdEntry& entry) noexcept
{
    if ((entry.kind == victorios::sys::FdKind::ProcDir) || (entry.kind == victorios::sys::FdKind::ProcFile)) {
        victorios::sys::ProcPathKind procKind = victorios::sys::ProcPathKind::None;
        int32_t procPid                       = 0;
        victorios::sys::ProcFs::unpackHandle(entry.backendId, procKind, procPid);
        fillProcStatReply(procKind, procPid, -1, true, ctx.rep);
        clearStatExtMeta(ctx.clientBuf);
        return true;
    }
    if (entry.kind == victorios::sys::FdKind::Console) {
        clearStatExtMeta(ctx.clientBuf);
        ctx.rep.regs[0] = 0ULL;
        ctx.rep.regs[1] = static_cast<uint64_t>(victorios::fs::NodeKind::CharDevice)
            | (static_cast<uint64_t>(victorios::fs::DeviceKind::Console) << 8U) | (0x1B6ULL << 16U);
        ctx.rep.regs[2] = 0ULL;
        ctx.rep.regs[3] = 2ULL;
        return true;
    }
    if ((entry.kind == victorios::sys::FdKind::PipeRead) || (entry.kind == victorios::sys::FdKind::PipeWrite)) {
        clearStatExtMeta(ctx.clientBuf);
        ctx.rep.regs[0] = 0ULL;
        ctx.rep.regs[1] = 5ULL | (0x180ULL << 16U);
        ctx.rep.regs[2] = 0ULL;
        ctx.rep.regs[3] = static_cast<uint64_t>(100 + entry.backendId);
        return true;
    }
    if (entry.kind == victorios::sys::FdKind::Socket) {
        clearStatExtMeta(ctx.clientBuf);
        ctx.rep.regs[0] = 0ULL;
        ctx.rep.regs[1] = 6ULL | (0x1FFULL << 16U);
        ctx.rep.regs[2] = 0ULL;
        ctx.rep.regs[3] = static_cast<uint64_t>(300 + entry.backendId);
        return true;
    }
    if ((entry.kind == victorios::sys::FdKind::PtyMaster) || (entry.kind == victorios::sys::FdKind::PtySlave)) {
        clearStatExtMeta(ctx.clientBuf);
        ctx.rep.regs[0] = 0ULL;
        ctx.rep.regs[1] = static_cast<uint64_t>(victorios::fs::NodeKind::CharDevice) | (0x190ULL << 16U);
        ctx.rep.regs[2] = 0ULL;
        ctx.rep.regs[3] = static_cast<uint64_t>(400 + entry.backendId);
        return true;
    }
    return false;
}

/// @brief Handle `PosixOp::Fstat`.
/// @param ctx Active request context.
static void handleFstat(RequestContext& ctx) noexcept
{
    const victorios::sys::FdEntry* entry
        = ctx.proc != nullptr ? ctx.proc->fds.getConst(static_cast<int32_t>(ctx.req.regs[1])) : nullptr;
    if (entry == nullptr) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrBadCap);
        return;
    }
    if (tryFstatSynthetic(ctx, *entry))
        return;
    if (entry->kind == victorios::sys::FdKind::Shm) {
        const size_t slot    = static_cast<size_t>(entry->backendId);
        PosixServerState& st = posixState();
        if ((slot >= kMaxShmObjects) || !st.shm[slot].used) {
            ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrBadCap);
            return;
        }
        clearStatExtMeta(ctx.clientBuf);
        ctx.rep.regs[0] = 0ULL;
        ctx.rep.regs[1] = 7ULL | (static_cast<uint64_t>(st.shm[slot].mode != 0U ? st.shm[slot].mode : 0x180U) << 16U);
        ctx.rep.regs[2] = st.shm[slot].sizeBytes;
        ctx.rep.regs[3] = static_cast<uint64_t>(1000 + slot);
        return;
    }
    victorios::ipc::IpcMessage vReq { };
    victorios::ipc::IpcMessage vRep { };
    vReq.label   = static_cast<uint64_t>(victorios::ipc::VfsOp::Fstat);
    vReq.regs[0] = static_cast<uint64_t>(static_cast<int64_t>(entry->backendId));
    if (victorios::user::sysIpcCallFast(posixState().activeVfsEp, &vReq, &vRep) != 0LL) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrBadCap);
        return;
    }
    if ((static_cast<int64_t>(vRep.regs[0]) == 0LL) && (ctx.clientBuf != nullptr))
        copySpan(ctx.clientBuf->data, ctx.vfsBuf->data, sizeof(victorios::ipc::StatExtMeta));
    ctx.rep.regs[0] = vRep.regs[0];
    ctx.rep.regs[1] = vRep.regs[1];
    ctx.rep.regs[2] = vRep.regs[2];
    ctx.rep.regs[3] = vRep.regs[3];
}

/// @brief Handle `PosixOp::Lseek`.
/// @param ctx Active request context.
static void handleLseek(RequestContext& ctx) noexcept
{
    victorios::sys::FdEntry* entry
        = ctx.proc != nullptr ? ctx.proc->fds.get(static_cast<int32_t>(ctx.req.regs[1])) : nullptr;
    if (entry == nullptr) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrBadCap);
        return;
    }
    const int32_t whence = static_cast<int32_t>(ctx.req.regs[3]);
    uint64_t fileSize    = 0ULL;
    if (whence == 2) {
        if (entry->kind == victorios::sys::FdKind::ProcFile) {
            victorios::sys::ProcPathKind procKind = victorios::sys::ProcPathKind::None;
            int32_t procPid                       = 0;
            victorios::sys::ProcFs::unpackHandle(entry->backendId, procKind, procPid);
            char tmp[512] { };
            fileSize = static_cast<uint64_t>(renderProcFile(procKind, procPid, tmp, sizeof(tmp)));
        } else if (entry->kind == victorios::sys::FdKind::VfsFile) {
            victorios::ipc::IpcMessage vReq { };
            victorios::ipc::IpcMessage vRep { };
            vReq.label   = static_cast<uint64_t>(victorios::ipc::VfsOp::Fstat);
            vReq.regs[0] = static_cast<uint64_t>(static_cast<int64_t>(entry->backendId));
            if ((victorios::user::sysIpcCallFast(posixState().activeVfsEp, &vReq, &vRep) == 0LL)
                && (static_cast<int64_t>(vRep.regs[0]) == 0LL))
                fileSize = vRep.regs[2];
        }
        // else: intentionally unhandled
    }
    const int64_t nextOff = ctx.proc->fds.seek(
        static_cast<int32_t>(ctx.req.regs[1]), static_cast<int64_t>(ctx.req.regs[2]), whence, fileSize);
    ctx.rep.regs[0] = static_cast<uint64_t>(nextOff);
}

/// @brief Grow backing frames and shared capability for a POSIX shared memory slot.
/// @param obj Shared memory object being expanded.
/// @param slot Shared memory slot index.
/// @param pages Required 4 kB page count.
/// @return Zero on success, or `kErrNoMem`.
static int64_t growShmBacking(ShmObject& obj, size_t slot, uint64_t pages) noexcept
{
    const uint64_t needBytes = pages * 4096ULL;
    const uint64_t oldVirt   = obj.virtBacking;
    const uint64_t oldAlloc  = obj.allocBytes;
    const int64_t mapped     = victorios::user::sysVmMap(0ULL, needBytes, 3ULL);
    if (mapped <= 0LL)
        return victorios::abi::kErrNoMem;
    if ((oldVirt != 0ULL) && (obj.sizeBytes > 0ULL)) {
        const uint64_t oldSafe = obj.sizeBytes < oldAlloc ? obj.sizeBytes : oldAlloc;
        copySpan(__builtin_bit_cast(uint8_t*, static_cast<uintptr_t>(mapped)),
            __builtin_bit_cast(const uint8_t*, static_cast<uintptr_t>(oldVirt)), static_cast<size_t>(oldSafe));
    }
    const uint64_t capPages = pages <= kMaxSharedInfoPages ? pages : kMaxSharedInfoPages;
    const uint32_t capSlot  = kShmCapSlotBase + static_cast<uint32_t>(slot);
    (void)victorios::user::sysCapRevoke(capSlot);
    if (victorios::user::sysVmCreateSharedCap(static_cast<uint64_t>(mapped), capPages, capSlot) != 0LL) {
        (void)victorios::user::sysVmUnmap(static_cast<uint64_t>(mapped), needBytes);
        if ((oldVirt != 0ULL) && (oldAlloc != 0ULL)) {
            const uint64_t oldPages    = oldAlloc / 4096ULL;
            const uint64_t oldCapPages = oldPages <= kMaxSharedInfoPages ? oldPages : kMaxSharedInfoPages;
            (void)victorios::user::sysVmCreateSharedCap(oldVirt, oldCapPages, capSlot);
        }
        return victorios::abi::kErrNoMem;
    }
    if ((oldVirt != 0ULL) && (oldAlloc != 0ULL))
        (void)victorios::user::sysVmUnmap(oldVirt, oldAlloc);
    obj.virtBacking = static_cast<uint64_t>(mapped);
    obj.allocBytes  = needBytes;
    obj.capSlot     = capSlot;
    return 0LL;
}

/// @brief Grow or shrink backing frames for a POSIX shared memory object.
/// @param slot Shared memory slot index.
/// @param newLen Requested logical byte size.
/// @param pages Required 4 kB page count.
/// @return Zero on success, or negative errno.
static int64_t resizeShmObject(size_t slot, uint64_t newLen, uint64_t pages) noexcept
{
    ShmObject& obj = posixState().shm[slot];
    if (pages * 4096ULL > obj.allocBytes) {
        const int64_t rc = growShmBacking(obj, slot, pages);
        if (rc != 0LL)
            return rc;
    } else if ((newLen < obj.sizeBytes) && (obj.virtBacking != 0ULL)) {
        const uint64_t oldSafe = obj.sizeBytes < obj.allocBytes ? obj.sizeBytes : obj.allocBytes;
        if (newLen < oldSafe) {
            uint8_t* base = __builtin_bit_cast(uint8_t*, static_cast<uintptr_t>(obj.virtBacking));
            for (uint64_t i = newLen; i < oldSafe; ++i)
                base[i] = 0U;
        }
    }
    // else: intentionally unhandled
    obj.sizeBytes = newLen;
    return 0LL;
}

/// @brief Handle `PosixOp::Truncate`.
/// @param ctx Active request context.
static void handleTruncate(RequestContext& ctx) noexcept
{
    const victorios::sys::FdEntry* entry
        = ctx.proc != nullptr ? ctx.proc->fds.getConst(static_cast<int32_t>(ctx.req.regs[1])) : nullptr;
    if (entry == nullptr) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrBadCap);
        return;
    }
    if (entry->kind == victorios::sys::FdKind::Shm) {
        const size_t slot     = static_cast<size_t>(entry->backendId);
        const uint64_t newLen = ctx.req.regs[2];
        if ((slot >= kMaxShmObjects) || !posixState().shm[slot].used) {
            ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrBadCap);
            return;
        }
        uint64_t pages = 0ULL;
        if (((entry->flags & 3U) == 0U) || !victorios::sys::computeShmBackingPages(newLen, kMaxShmPages, pages)) {
            ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrInvalidArg);
            return;
        }
        ctx.rep.regs[0] = static_cast<uint64_t>(resizeShmObject(slot, newLen, pages));
        return;
    }
    if (entry->kind != victorios::sys::FdKind::VfsFile) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrInvalidArg);
        return;
    }
    victorios::ipc::IpcMessage vReq { };
    victorios::ipc::IpcMessage vRep { };
    vReq.label      = static_cast<uint64_t>(victorios::ipc::VfsOp::Truncate);
    vReq.regs[0]    = static_cast<uint64_t>(static_cast<int64_t>(entry->backendId));
    vReq.regs[1]    = ctx.req.regs[2];
    ctx.rep.regs[0] = victorios::user::sysIpcCallFast(posixState().activeVfsEp, &vReq, &vRep) == 0LL
        ? vRep.regs[0]
        : static_cast<uint64_t>(victorios::abi::kErrInvalidArg);
}

/// @brief Handle `PosixOp::Isatty`.
/// @param ctx Active request context.
static void handleIsatty(RequestContext& ctx) noexcept
{
    const victorios::sys::FdEntry* entry
        = ctx.proc != nullptr ? ctx.proc->fds.getConst(static_cast<int32_t>(ctx.req.regs[1])) : nullptr;
    if (entry == nullptr) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrBadCap);
        return;
    }
    const bool isTty = ((entry->kind == victorios::sys::FdKind::Console)
        || (entry->kind == victorios::sys::FdKind::PtyMaster) || (entry->kind == victorios::sys::FdKind::PtySlave));
    ctx.rep.regs[0]  = isTty ? 0ULL : static_cast<uint64_t>(victorios::abi::kErrNotTty);
}

/// @brief Check whether `kind` supports `VfsOp::GetPath` given `requireDir`.
/// @param kind File descriptor kind.
/// @param requireDir True when only directory descriptors are accepted.
/// @return True when `GetPath` can query `vfs.elf`.
static bool isGetPathEligible(victorios::sys::FdKind kind, bool requireDir) noexcept
{
    if (kind == victorios::sys::FdKind::Directory)
        return true;
    return !requireDir && ((kind == victorios::sys::FdKind::VfsFile) || (kind == victorios::sys::FdKind::Rtc));
}

/// @brief Handle `PosixOp::GetFdPath`.
/// @param ctx Active request context.
static void handleGetFdPath(RequestContext& ctx) noexcept
{
    const victorios::sys::FdEntry* entry = ((ctx.proc != nullptr) && (ctx.clientBuf != nullptr))
        ? ctx.proc->fds.getConst(static_cast<int32_t>(ctx.req.regs[1]))
        : nullptr;
    if (entry == nullptr) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrBadCap);
        return;
    }
    if (entry->kind == victorios::sys::FdKind::ProcDir) {
        victorios::sys::ProcPathKind procKind = victorios::sys::ProcPathKind::None;
        int32_t procPid                       = 0;
        victorios::sys::ProcFs::unpackHandle(entry->backendId, procKind, procPid);
        ctx.rep.regs[0] = static_cast<uint64_t>(
            formatProcDirPath(procKind, procPid, ctx.clientBuf->path, victorios::ipc::kIpcPathMax));
        return;
    }
    if (!isGetPathEligible(entry->kind, ctx.req.regs[2] != 0ULL)) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrNotDir);
        return;
    }
    victorios::ipc::IpcMessage vReq { };
    victorios::ipc::IpcMessage vRep { };
    vReq.label   = static_cast<uint64_t>(victorios::ipc::VfsOp::GetPath);
    vReq.regs[0] = static_cast<uint64_t>(static_cast<int64_t>(entry->backendId));
    if (victorios::user::sysIpcCallFast(posixState().activeVfsEp, &vReq, &vRep) != 0LL) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrInvalidArg);
        return;
    }
    const int64_t pathLen = static_cast<int64_t>(vRep.regs[0]);
    if (pathLen <= 0LL) {
        ctx.rep.regs[0] = static_cast<uint64_t>(pathLen < 0LL ? pathLen : victorios::abi::kErrNoEnt);
        return;
    }
    const size_t cap     = victorios::ipc::kIpcPathMax - 1U;
    const size_t copyLen = static_cast<size_t>(pathLen) < cap ? static_cast<size_t>(pathLen) : cap;
    copySpan(asBytePtr(ctx.clientBuf->path), asConstBytePtr(ctx.vfsBuf->path), copyLen);
    ctx.clientBuf->path[copyLen] = '\0';
    ctx.rep.regs[0]              = static_cast<uint64_t>(copyLen);
}

/// @brief Dispatch file descriptor operations including `Open`, `Read`, `Write`, `Close`, and `Stat`.
bool dispatchFdOp(victorios::ipc::PosixOp op, RequestContext& ctx) noexcept
{
    static constexpr PosixOpRoute kRoutes[] = {
        { victorios::ipc::PosixOp::Open, &handleOpen },
        { victorios::ipc::PosixOp::Read, &handleRead },
        { victorios::ipc::PosixOp::Write, &handleWrite },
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
    };
    return dispatchOpTable(op, ctx, kRoutes, sizeof(kRoutes) / sizeof(kRoutes[0]));
}
