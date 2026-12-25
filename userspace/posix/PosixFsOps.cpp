#include "PosixInternal.hpp"

/// @brief Populate one `/proc` directory entry name, kind, and inode for `procKind`.
/// @param procKind Parsed `/proc` directory kind.
/// @param procPid Target process identifier.
/// @param offset Directory iteration offset.
/// @param nameBuf Destination name buffer.
/// @param outKind Output VFS node kind.
/// @param outIno Output inode number.
/// @return Name byte length, or `0` at end of directory.
struct ProcDirEntryResult {
    /// @brief Byte length of the listed name, or `0` at end of directory.
    int64_t nameLen { 0LL };
    /// @brief Inode number of the directory entry.
    uint64_t ino { 0ULL };
    /// @brief Node kind of the directory entry.
    victorios::fs::NodeKind kind { victorios::fs::NodeKind::File };
};

/// @brief Determine VFS node kind for one `/proc/<pid>` directory entry name.
/// @param nameBuf Entry name buffer.
/// @param nameLen Entry name length.
/// @return Directory for `"fd"`, Symlink for `"cwd"`, or File otherwise.
static victorios::fs::NodeKind classifyPidDirEntry(const char* nameBuf, int64_t nameLen) noexcept
{
    if ((nameLen == 2LL) && (nameBuf[0] == 'f') && (nameBuf[1] == 'd'))
        return victorios::fs::NodeKind::Directory;
    if ((nameLen == 3LL) && (nameBuf[0] == 'c') && (nameBuf[1] == 'w') && (nameBuf[2] == 'd'))
        return victorios::fs::NodeKind::Symlink;
    return victorios::fs::NodeKind::File;
}

/// @brief List one `/proc` directory entry at `offset` into `nameBuf`.
/// @param procKind Parsed `/proc` directory kind.
/// @param procPid Target process identifier.
/// @param offset Directory entry offset.
/// @param nameBuf Destination name buffer.
/// @param nameCap Byte capacity of `nameBuf`.
/// @return Entry metadata and length.
static ProcDirEntryResult listProcDirEntryAt(
    victorios::sys::ProcPathKind procKind, int32_t procPid, size_t offset, char* nameBuf, size_t nameCap) noexcept
{
    ProcDirEntryResult res { };
    PosixServerState& st = posixState();
    if (procKind == victorios::sys::ProcPathKind::RootDir) {
        victorios::sys::ProcFs::RootEntryOut rootOut { .name = nameBuf, .cap = nameCap, .isDir = false, .inode = 0ULL };

        res.nameLen = victorios::sys::ProcFs::listRootEntry(st.procs, offset, rootOut);
        res.ino     = rootOut.inode;
        res.kind    = rootOut.isDir ? victorios::fs::NodeKind::Directory : victorios::fs::NodeKind::File;
        return res;
    }
    if (procKind == victorios::sys::ProcPathKind::PidDir) {
        res.nameLen = victorios::sys::ProcFs::listPidEntry(procPid, offset, nameBuf, nameCap, res.ino);
        res.kind    = classifyPidDirEntry(nameBuf, res.nameLen);
        return res;
    }
    if (procKind == victorios::sys::ProcPathKind::PidFdDir) {
        const victorios::sys::ProcessEntry* target = st.procs.findProcess(procPid);
        if (target != nullptr)
            res.nameLen = victorios::sys::ProcFs::listPidFdEntry(target->fds, offset, nameBuf, nameCap, res.ino);
        res.kind = victorios::fs::NodeKind::Symlink;
    }
    return res;
}

/// @brief Read the next directory entry from a `/proc` virtual directory descriptor.
/// @param ctx Active request context.
/// @param entry Open `ProcDir` descriptor entry.
static void readProcDirEntry(RequestContext& ctx, victorios::sys::FdEntry& entry) noexcept
{
    victorios::sys::ProcPathKind procKind = victorios::sys::ProcPathKind::None;
    int32_t procPid                       = 0;
    victorios::sys::ProcFs::unpackHandle(entry.backendId, procKind, procPid);
    char nameBuf[victorios::ipc::kIpcPathMax] { };
    const ProcDirEntryResult res
        = listProcDirEntryAt(procKind, procPid, static_cast<size_t>(entry.offset), nameBuf, sizeof(nameBuf));
    if (res.nameLen > 0LL) {
        ++entry.offset;
        const size_t cap     = victorios::ipc::kIpcPathMax - 1U;
        const size_t copyLen = static_cast<size_t>(res.nameLen) < cap ? static_cast<size_t>(res.nameLen) : cap;
        copySpan(asBytePtr(ctx.clientBuf->path), asConstBytePtr(nameBuf), copyLen);
        ctx.clientBuf->path[copyLen] = '\0';
    }
    ctx.rep.regs[0] = static_cast<uint64_t>(res.nameLen);
    ctx.rep.regs[1] = static_cast<uint64_t>(res.kind);
    ctx.rep.regs[2] = res.ino;
}

/// @brief Handle `PosixOp::GetDents`.
/// @param ctx Active request context.
static void handleGetDents(RequestContext& ctx) noexcept
{
    victorios::sys::FdEntry* entry
        = ctx.proc != nullptr ? ctx.proc->fds.get(static_cast<int32_t>(ctx.req.regs[1])) : nullptr;
    if (entry == nullptr) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrBadCap);
        return;
    }
    if (entry->kind == victorios::sys::FdKind::ProcDir) {
        readProcDirEntry(ctx, *entry);
        return;
    }
    if (entry->kind != victorios::sys::FdKind::Directory) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrNotDir);
        return;
    }
    victorios::ipc::IpcMessage vReq { };
    victorios::ipc::IpcMessage vRep { };
    vReq.label   = static_cast<uint64_t>(victorios::ipc::VfsOp::ReadDir);
    vReq.regs[0] = static_cast<uint64_t>(static_cast<int64_t>(entry->backendId));
    vReq.regs[1] = entry->offset;
    if (victorios::user::sysIpcCallFast(posixState().activeVfsEp, &vReq, &vRep) != 0LL) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrInvalidArg);
        return;
    }
    const int64_t nameLen = static_cast<int64_t>(vRep.regs[0]);
    if (nameLen > 0LL) {
        ++entry->offset;
        const size_t cap     = victorios::ipc::kIpcPathMax - 1U;
        const size_t copyLen = static_cast<size_t>(nameLen) < cap ? static_cast<size_t>(nameLen) : cap;
        copySpan(asBytePtr(ctx.clientBuf->path), asConstBytePtr(ctx.vfsBuf->path), copyLen);
        ctx.clientBuf->path[copyLen] = '\0';
    }
    ctx.rep.regs[0] = static_cast<uint64_t>(nameLen);
    ctx.rep.regs[1] = vRep.regs[1];
    ctx.rep.regs[2] = vRep.regs[2];
}

/// @brief Forward a simple single-path operation to `vfs.elf`.
/// @param ctx Active request context.
/// @param vfsOp Target VFS operation code.
static void forwardSimplePathOp(RequestContext& ctx, victorios::ipc::VfsOp vfsOp) noexcept
{
    const size_t copied
        = resolveClientPathToVfs(ctx.proc, ctx.clientBuf, static_cast<size_t>(ctx.req.regs[1]), ctx.vfsBuf);
    if (copied == 0U) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrInvalidArg);
        return;
    }
    victorios::ipc::IpcMessage vReq { };
    victorios::ipc::IpcMessage vRep { };
    vReq.label      = static_cast<uint64_t>(vfsOp);
    vReq.regs[0]    = static_cast<uint64_t>(copied);
    ctx.rep.regs[0] = victorios::user::sysIpcCallFast(posixState().activeVfsEp, &vReq, &vRep) == 0LL
        ? vRep.regs[0]
        : static_cast<uint64_t>(victorios::abi::kErrInvalidArg);
}

/// @brief Handle `PosixOp::Mkdir`.
/// @param ctx Active request context.
static void handleMkdir(RequestContext& ctx) noexcept
{
    forwardSimplePathOp(ctx, victorios::ipc::VfsOp::Mkdir);
}

/// @brief Handle `PosixOp::Unlink`.
/// @param ctx Active request context.
static void handleUnlink(RequestContext& ctx) noexcept
{
    forwardSimplePathOp(ctx, victorios::ipc::VfsOp::Unlink);
}

/// @brief Handle `PosixOp::Rmdir`.
/// @param ctx Active request context.
static void handleRmdir(RequestContext& ctx) noexcept
{
    forwardSimplePathOp(ctx, victorios::ipc::VfsOp::Rmdir);
}

/// @brief Handle `PosixOp::Mkfifo`.
/// @param ctx Active request context.
static void handleMkfifo(RequestContext& ctx) noexcept
{
    const size_t copied
        = resolveClientPathToVfs(ctx.proc, ctx.clientBuf, static_cast<size_t>(ctx.req.regs[1]), ctx.vfsBuf);
    if (copied == 0U) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrInvalidArg);
        return;
    }
    const uint32_t umaskBits = ctx.proc != nullptr ? ctx.proc->umask : 0x12U;
    const uint32_t mode      = static_cast<uint32_t>(ctx.req.regs[2]) & ~umaskBits & 0x1FFU;
    victorios::ipc::IpcMessage vReq { };
    victorios::ipc::IpcMessage vRep { };
    vReq.label      = static_cast<uint64_t>(victorios::ipc::VfsOp::Mkfifo);
    vReq.regs[0]    = static_cast<uint64_t>(copied);
    vReq.regs[1]    = static_cast<uint64_t>(mode);
    ctx.rep.regs[0] = victorios::user::sysIpcCallFast(posixState().activeVfsEp, &vReq, &vRep) == 0LL
        ? vRep.regs[0]
        : static_cast<uint64_t>(victorios::abi::kErrInvalidArg);
}

/// @brief Handle `PosixOp::GetCwd`.
/// @param ctx Active request context.
static void handleGetCwd(RequestContext& ctx) noexcept
{
    if (ctx.proc == nullptr) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrNoEnt);
        return;
    }
    const size_t len     = boundedLength(ctx.proc->cwd, victorios::sys::kMaxCwdLen);
    const size_t rootLen = boundedLength(ctx.proc->rootDir, victorios::sys::kMaxCwdLen);
    size_t viewOff       = 0U;
    if ((rootLen > 1U) && (len >= rootLen)) {
        bool inside = true;
        for (size_t i = 0U; i < rootLen; ++i) {
            if (ctx.proc->cwd[i] != ctx.proc->rootDir[i]) {
                inside = false;
                break;
            }
        }
        if (inside && ((len == rootLen) || (ctx.proc->cwd[rootLen] == '/')))
            viewOff = (len == rootLen) ? len : rootLen;
    }
    const victorios::types::StringView view = (viewOff == len)
        ? victorios::types::StringView("/", 1U)
        : victorios::types::StringView(ctx.proc->cwd + viewOff, len - viewOff);
    ctx.rep.regs[0] = static_cast<uint64_t>(victorios::ipc::copyPathToBuffer(*ctx.clientBuf, view));
}

/// @brief Change working directory to a validated path confined to `proc->rootDir`.
/// @param ctx Active request context.
/// @param path Target directory path buffer.
/// @param pathLen Byte length of `path`.
static void applyConfinedChdir(RequestContext& ctx, const char* path, size_t pathLen) noexcept
{
    if (!isPathInsideRootDir(ctx.proc, path, pathLen)) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrPermission);
        return;
    }
    ctx.rep.regs[0] = posixState().procs.setCwd(ctx.proc->pid, path, pathLen)
        ? 0ULL
        : static_cast<uint64_t>(victorios::abi::kErrNameTooLong);
}

/// @brief Handle `chdir` onto `/proc/<pid>/cwd`.
/// @param ctx Active request context.
/// @param chdirPid Target process identifier.
static void handleChdirProcPidCwd(RequestContext& ctx, int32_t chdirPid) noexcept
{
    const victorios::sys::ProcessEntry* target = posixState().procs.findProcess(chdirPid);
    if ((target == nullptr) || (target->state != victorios::sys::ProcessState::Running)) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrNoEnt);
        return;
    }
    if (!victorios::sys::canAccessProcPid(static_cast<unsigned int>(ctx.proc->pid),
            static_cast<unsigned int>(target->pid), ctx.proc->creds.isRoot())) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrPermission);
        return;
    }
    applyConfinedChdir(ctx, target->cwd, boundedLength(target->cwd, victorios::sys::kMaxCwdLen));
}

/// @brief Handle `chdir` onto a parsed `/proc` virtual path.
/// @param ctx Active request context.
/// @param kind Parsed `/proc` path kind.
/// @param chdirPid Parsed process identifier.
/// @param chdirFd Parsed descriptor number.
/// @param copied Byte length of the resolved path in `ctx.vfsBuf->path`.
static void handleChdirProcPath(
    RequestContext& ctx, victorios::sys::ProcPathKind kind, int32_t chdirPid, int32_t chdirFd, size_t copied) noexcept
{
    if (!isProcTargetValid(kind, chdirPid, chdirFd)) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrNoEnt);
        return;
    }
    if (kind == victorios::sys::ProcPathKind::PidCwd) {
        handleChdirProcPidCwd(ctx, chdirPid);
        return;
    }
    if (kind == victorios::sys::ProcPathKind::SelfLink) {
        char selfBuf[32] { };
        size_t selfLen = 0U;
        victorios::sys::ProcFs::appendText(selfBuf, sizeof(selfBuf), selfLen, "/proc/");
        victorios::sys::ProcFs::appendI64(selfBuf, sizeof(selfBuf), selfLen, chdirPid);
        applyConfinedChdir(ctx, selfBuf, selfLen);
        return;
    }
    if ((kind != victorios::sys::ProcPathKind::RootDir) && (kind != victorios::sys::ProcPathKind::PidDir)
        && (kind != victorios::sys::ProcPathKind::PidFdDir)) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrNotDir);
        return;
    }
    ctx.rep.regs[0] = posixState().procs.setCwd(ctx.proc->pid, ctx.vfsBuf->path, copied)
        ? 0ULL
        : static_cast<uint64_t>(victorios::abi::kErrNameTooLong);
}

/// @brief Handle `PosixOp::Chdir`.
/// @param ctx Active request context.
static void handleChdir(RequestContext& ctx) noexcept
{
    if (ctx.proc == nullptr) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrNoEnt);
        return;
    }
    const size_t copied
        = resolveClientPathToVfs(ctx.proc, ctx.clientBuf, static_cast<size_t>(ctx.req.regs[1]), ctx.vfsBuf);
    if (copied == 0U) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrInvalidArg);
        return;
    }
    int32_t chdirPid                             = 0;
    int32_t chdirFd                              = -1;
    const victorios::sys::ProcPathKind chdirKind = victorios::sys::ProcFs::parsePathWithCaller(
        victorios::types::StringView(ctx.vfsBuf->path, copied), ctx.proc->pid, chdirPid, chdirFd);
    if (chdirKind != victorios::sys::ProcPathKind::None) {
        handleChdirProcPath(ctx, chdirKind, chdirPid, chdirFd, copied);
        return;
    }
    victorios::ipc::IpcMessage vReq { };
    victorios::ipc::IpcMessage vRep { };
    vReq.label   = static_cast<uint64_t>(victorios::ipc::VfsOp::Stat);
    vReq.regs[0] = static_cast<uint64_t>(copied);
    if ((victorios::user::sysIpcCallFast(posixState().activeVfsEp, &vReq, &vRep) != 0LL)
        || (static_cast<int64_t>(vRep.regs[0]) != 0LL)) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrNoEnt);
        return;
    }
    if (static_cast<victorios::fs::NodeKind>(vRep.regs[1] & 0xFFULL) != victorios::fs::NodeKind::Directory) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrNotDir);
        return;
    }
    ctx.rep.regs[0] = posixState().procs.setCwd(ctx.proc->pid, ctx.vfsBuf->path, copied)
        ? 0ULL
        : static_cast<uint64_t>(victorios::abi::kErrNameTooLong);
}

/// @brief Handle `PosixOp::Fchdir`.
/// @param ctx Active request context.
static void handleFchdir(RequestContext& ctx) noexcept
{
    if (ctx.proc == nullptr) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrNoEnt);
        return;
    }
    const victorios::sys::FdEntry* entry = ctx.proc->fds.getConst(static_cast<int32_t>(ctx.req.regs[1]));
    if (entry == nullptr) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrBadCap);
        return;
    }
    if (entry->kind == victorios::sys::FdKind::ProcDir) {
        victorios::sys::ProcPathKind procKind = victorios::sys::ProcPathKind::None;
        int32_t procPid                       = 0;
        victorios::sys::ProcFs::unpackHandle(entry->backendId, procKind, procPid);
        char procPath[32] { };
        applyConfinedChdir(ctx, procPath, formatProcDirPath(procKind, procPid, procPath, sizeof(procPath)));
        return;
    }
    if (entry->kind != victorios::sys::FdKind::Directory) {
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
    applyConfinedChdir(ctx, ctx.vfsBuf->path, static_cast<size_t>(pathLen));
}

/// @brief Handle `PosixOp::Symlink`.
/// @param ctx Active request context.
static void handleSymlink(RequestContext& ctx) noexcept
{
    const victorios::types::StringView target
        = victorios::ipc::readPathFromBuffer(*ctx.clientBuf, static_cast<size_t>(ctx.req.regs[1]));
    const size_t tLen  = victorios::ipc::copyPathToBuffer(*ctx.vfsBuf, target);
    const char* cwdRaw = ctx.proc != nullptr ? ctx.proc->cwd : "/";
    const victorios::types::StringView cwd(cwdRaw, boundedLength(cwdRaw, victorios::sys::kMaxCwdLen));
    const size_t cap     = victorios::ipc::kIpcPathMax - 1U;
    const size_t limit2  = static_cast<size_t>(ctx.req.regs[2]) < cap ? static_cast<size_t>(ctx.req.regs[2]) : cap;
    const char* linkRaw  = asConstCharPtr(ctx.clientBuf->data);
    const size_t actual2 = boundedLength(linkRaw, limit2);
    char resolvedLink[victorios::fs::kMaxVfsPathLen] { };
    size_t resolvedLinkLen = 0U;
    size_t lLen            = 0U;
    if (!victorios::fs::VfsCore::resolvePath(
            cwd, victorios::types::StringView(linkRaw, actual2), resolvedLink, sizeof(resolvedLink), resolvedLinkLen)
        || !applyChrootRoot(ctx.proc, victorios::types::StringView(resolvedLink, resolvedLinkLen),
            asCharPtr(ctx.vfsBuf->data), victorios::ipc::kIpcPathMax, lLen)) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrInvalidArg);
        return;
    }
    victorios::ipc::IpcMessage vReq { };
    victorios::ipc::IpcMessage vRep { };
    vReq.label      = static_cast<uint64_t>(victorios::ipc::VfsOp::Symlink);
    vReq.regs[0]    = static_cast<uint64_t>(tLen);
    vReq.regs[1]    = static_cast<uint64_t>(lLen);
    ctx.rep.regs[0] = victorios::user::sysIpcCallFast(posixState().activeVfsEp, &vReq, &vRep) == 0LL
        ? vRep.regs[0]
        : static_cast<uint64_t>(victorios::abi::kErrInvalidArg);
}

/// @brief Format symlink target text for one `/proc/<pid>/fd/<fd>` entry.
/// @param ctx Active request context.
/// @param entry Target descriptor entry.
/// @param outBuf Destination character buffer.
/// @param outCap Byte capacity of `outBuf`.
/// @return Byte length written to `outBuf`.
static size_t formatProcFdLinkTarget(
    RequestContext& ctx, const victorios::sys::FdEntry& entry, char* outBuf, size_t outCap) noexcept
{
    size_t targetLen = 0U;
    if (entry.kind == victorios::sys::FdKind::Console) {
        victorios::sys::ProcFs::appendText(outBuf, outCap, targetLen, "/dev/console");
        return targetLen;
    }
    if (entry.kind == victorios::sys::FdKind::PtyMaster) {
        victorios::sys::ProcFs::appendText(outBuf, outCap, targetLen, "/dev/ptmx");
        return targetLen;
    }
    if (entry.kind == victorios::sys::FdKind::PtySlave)
        return victorios::sys::PtyTable::formatPtsPath(entry.backendId, outBuf, outCap);
    if ((entry.kind == victorios::sys::FdKind::PipeRead) || (entry.kind == victorios::sys::FdKind::PipeWrite)) {
        victorios::sys::ProcFs::appendText(outBuf, outCap, targetLen, "pipe:[");
        victorios::sys::ProcFs::appendI64(outBuf, outCap, targetLen, entry.backendId);
        victorios::sys::ProcFs::appendText(outBuf, outCap, targetLen, "]");
        return targetLen;
    }
    if ((entry.kind == victorios::sys::FdKind::VfsFile) || (entry.kind == victorios::sys::FdKind::Directory)
        || (entry.kind == victorios::sys::FdKind::Rtc)) {
        victorios::ipc::IpcMessage pReq { };
        victorios::ipc::IpcMessage pRep { };
        pReq.label   = static_cast<uint64_t>(victorios::ipc::VfsOp::GetPath);
        pReq.regs[0] = static_cast<uint64_t>(static_cast<int64_t>(entry.backendId));
        if ((victorios::user::sysIpcCallFast(posixState().activeVfsEp, &pReq, &pRep) == 0LL)
            && (static_cast<int64_t>(pRep.regs[0]) > 0LL)) {
            const size_t pLen
                = static_cast<size_t>(pRep.regs[0]) < outCap ? static_cast<size_t>(pRep.regs[0]) : (outCap - 1U);
            copySpan(asBytePtr(outBuf), asConstBytePtr(ctx.vfsBuf->path), pLen);
            return pLen;
        }
        victorios::sys::ProcFs::appendText(outBuf, outCap, targetLen, "/");
        return targetLen;
    }
    victorios::sys::ProcFs::appendText(outBuf, outCap, targetLen, "/proc/self");
    return targetLen;
}

/// @brief Copy a bounded symlink result into `ctx.clientBuf->data` and set `ctx.rep.regs[0]`.
/// @param ctx Active request context.
/// @param src Source symlink target bytes.
/// @param srcLen Byte length of `src`.
static void replyReadlinkBytes(RequestContext& ctx, const char* src, size_t srcLen) noexcept
{
    const size_t maxOut = ctx.req.regs[2] < victorios::ipc::kIpcDataMax ? static_cast<size_t>(ctx.req.regs[2])
                                                                        : victorios::ipc::kIpcDataMax;
    const size_t outLen = srcLen < maxOut ? srcLen : maxOut;
    copySpan(ctx.clientBuf->data, asConstBytePtr(src), outLen);
    ctx.rep.regs[0] = static_cast<uint64_t>(outLen);
}

/// @brief Handle `readlink` for virtual `/proc` symlinks.
/// @param ctx Active request context.
/// @param procKind Parsed `/proc` target kind.
/// @param procPid Parsed process identifier.
/// @param procFd Parsed file descriptor number.
static void handleReadlinkProc(
    RequestContext& ctx, victorios::sys::ProcPathKind procKind, int32_t procPid, int32_t procFd) noexcept
{
    if (procKind == victorios::sys::ProcPathKind::SelfLink) {
        char pidBuf[24] { };
        size_t pidLen = 0U;
        victorios::sys::ProcFs::appendI64(pidBuf, sizeof(pidBuf), pidLen, procPid);
        replyReadlinkBytes(ctx, pidBuf, pidLen);
        return;
    }
    if ((procKind != victorios::sys::ProcPathKind::PidFdEntry) && (procKind != victorios::sys::ProcPathKind::PidCwd)) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrInvalidArg);
        return;
    }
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
    if (procKind == victorios::sys::ProcPathKind::PidCwd) {
        replyReadlinkBytes(ctx, target->cwd, boundedLength(target->cwd, victorios::sys::kMaxCwdLen));
        return;
    }
    const victorios::sys::FdEntry* entry = target->fds.getConst(procFd);
    if (entry == nullptr) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrNoEnt);
        return;
    }
    char targetBuf[victorios::ipc::kIpcPathMax] { };
    replyReadlinkBytes(ctx, targetBuf, formatProcFdLinkTarget(ctx, *entry, targetBuf, sizeof(targetBuf)));
}

/// @brief Handle `PosixOp::Readlink`.
/// @param ctx Active request context.
static void handleReadlink(RequestContext& ctx) noexcept
{
    const size_t copied
        = resolveClientPathToVfs(ctx.proc, ctx.clientBuf, static_cast<size_t>(ctx.req.regs[1]), ctx.vfsBuf);
    if (copied == 0U) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrInvalidArg);
        return;
    }
    int32_t procPid = 0;
    int32_t procFd  = -1;
    const victorios::sys::ProcPathKind procKind
        = victorios::sys::ProcFs::parsePathWithCaller(victorios::types::StringView(ctx.vfsBuf->path, copied),
            ctx.proc != nullptr ? ctx.proc->pid : 1, procPid, procFd);
    if (procKind != victorios::sys::ProcPathKind::None) {
        handleReadlinkProc(ctx, procKind, procPid, procFd);
        return;
    }
    victorios::ipc::IpcMessage vReq { };
    victorios::ipc::IpcMessage vRep { };
    vReq.label   = static_cast<uint64_t>(victorios::ipc::VfsOp::Readlink);
    vReq.regs[0] = static_cast<uint64_t>(copied);
    vReq.regs[1] = ctx.req.regs[2];
    if (victorios::user::sysIpcCallFast(posixState().activeVfsEp, &vReq, &vRep) != 0LL) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrInvalidArg);
        return;
    }
    const int64_t rc = static_cast<int64_t>(vRep.regs[0]);
    if (rc > 0LL)
        copySpan(ctx.clientBuf->data, ctx.vfsBuf->data, static_cast<size_t>(rc));
    ctx.rep.regs[0] = vRep.regs[0];
}

/// @brief Handle `PosixOp::Rename` and `PosixOp::Link`.
/// @param ctx Active request context.
static void handleRenameOrLink(RequestContext& ctx) noexcept
{
    size_t l1 = 0U;
    size_t l2 = 0U;
    if (!resolveDualPathsToVfs(
            ctx, static_cast<size_t>(ctx.req.regs[1]), static_cast<size_t>(ctx.req.regs[2]), l1, l2)) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrInvalidArg);
        return;
    }
    const victorios::ipc::PosixOp op = static_cast<victorios::ipc::PosixOp>(ctx.req.label);
    victorios::ipc::IpcMessage vReq { };
    victorios::ipc::IpcMessage vRep { };
    vReq.label = static_cast<uint64_t>(
        op == victorios::ipc::PosixOp::Rename ? victorios::ipc::VfsOp::Rename : victorios::ipc::VfsOp::Link);
    vReq.regs[0]    = static_cast<uint64_t>(l1);
    vReq.regs[1]    = static_cast<uint64_t>(l2);
    ctx.rep.regs[0] = victorios::user::sysIpcCallFast(posixState().activeVfsEp, &vReq, &vRep) == 0LL
        ? vRep.regs[0]
        : static_cast<uint64_t>(victorios::abi::kErrInvalidArg);
}

/// @brief Handle `PosixOp::Chmod`.
/// @param ctx Active request context.
static void handleChmod(RequestContext& ctx) noexcept
{
    const size_t copied
        = resolveClientPathToVfs(ctx.proc, ctx.clientBuf, static_cast<size_t>(ctx.req.regs[1]), ctx.vfsBuf);
    if (copied == 0U) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrInvalidArg);
        return;
    }
    victorios::ipc::IpcMessage vReq { };
    victorios::ipc::IpcMessage vRep { };
    vReq.label      = static_cast<uint64_t>(victorios::ipc::VfsOp::Chmod);
    vReq.regs[0]    = static_cast<uint64_t>(copied);
    vReq.regs[1]    = ctx.req.regs[2];
    ctx.rep.regs[0] = victorios::user::sysIpcCallFast(posixState().activeVfsEp, &vReq, &vRep) == 0LL
        ? vRep.regs[0]
        : static_cast<uint64_t>(victorios::abi::kErrInvalidArg);
}

/// @brief Handle `PosixOp::Fchmod`.
/// @param ctx Active request context.
static void handleFchmod(RequestContext& ctx) noexcept
{
    const victorios::sys::FdEntry* entry
        = ctx.proc != nullptr ? ctx.proc->fds.getConst(static_cast<int32_t>(ctx.req.regs[1])) : nullptr;
    if (entry == nullptr) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrBadCap);
        return;
    }
    if ((entry->kind != victorios::sys::FdKind::VfsFile) && (entry->kind != victorios::sys::FdKind::Directory)) {
        ctx.rep.regs[0] = 0ULL;
        return;
    }
    victorios::ipc::IpcMessage vReq { };
    victorios::ipc::IpcMessage vRep { };
    vReq.label      = static_cast<uint64_t>(victorios::ipc::VfsOp::Fchmod);
    vReq.regs[0]    = static_cast<uint64_t>(static_cast<int64_t>(entry->backendId));
    vReq.regs[1]    = ctx.req.regs[2];
    ctx.rep.regs[0] = victorios::user::sysIpcCallFast(posixState().activeVfsEp, &vReq, &vRep) == 0LL
        ? vRep.regs[0]
        : static_cast<uint64_t>(victorios::abi::kErrInvalidArg);
}

/// @brief Handle `PosixOp::Sync`.
/// @param ctx Active request context.
static void handleSync(RequestContext& ctx) noexcept
{
    victorios::ipc::IpcMessage vReq { };
    victorios::ipc::IpcMessage vRep { };
    vReq.label      = static_cast<uint64_t>(victorios::ipc::VfsOp::Sync);
    ctx.rep.regs[0] = victorios::user::sysIpcCallFast(posixState().activeVfsEp, &vReq, &vRep) == 0LL
        ? vRep.regs[0]
        : static_cast<uint64_t>(victorios::abi::kErrIo);
}

/// @brief Handle `PosixOp::StatFs`.
/// @param ctx Active request context.
static void handleStatFs(RequestContext& ctx) noexcept
{
    victorios::ipc::IpcMessage vReq { };
    victorios::ipc::IpcMessage vRep { };
    vReq.label = static_cast<uint64_t>(victorios::ipc::VfsOp::StatFs);
    if (ctx.req.regs[1] != 0ULL) {
        const size_t copied
            = resolveClientPathToVfs(ctx.proc, ctx.clientBuf, static_cast<size_t>(ctx.req.regs[2]), ctx.vfsBuf);
        if (copied == 0U) {
            ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrInvalidArg);
            return;
        }
        vReq.regs[0] = 1ULL;
        vReq.regs[1] = static_cast<uint64_t>(copied);
        vReq.regs[2] = static_cast<uint64_t>(-1LL);
    } else {
        const victorios::sys::FdEntry* entry
            = ctx.proc != nullptr ? ctx.proc->fds.getConst(static_cast<int32_t>(ctx.req.regs[3])) : nullptr;
        if (entry == nullptr) {
            ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrBadCap);
            return;
        }
        vReq.regs[0] = 0ULL;
        vReq.regs[1] = 0ULL;
        const bool isVfs
            = ((entry->kind == victorios::sys::FdKind::VfsFile) || (entry->kind == victorios::sys::FdKind::Directory));
        vReq.regs[2]
            = isVfs ? static_cast<uint64_t>(static_cast<int64_t>(entry->backendId)) : static_cast<uint64_t>(-1LL);
    }
    if (victorios::user::sysIpcCallFast(posixState().activeVfsEp, &vReq, &vRep) != 0LL) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrIo);
        return;
    }
    if (static_cast<int64_t>(vRep.regs[0]) == 0LL)
        copySpan(ctx.clientBuf->data, ctx.vfsBuf->data, 40U);
    ctx.rep.regs[0] = vRep.regs[0];
}

/// @brief Handle `PosixOp::Chown`.
/// @param ctx Active request context.
static void handleChown(RequestContext& ctx) noexcept
{
    const size_t copied
        = resolveClientPathToVfs(ctx.proc, ctx.clientBuf, static_cast<size_t>(ctx.req.regs[1]), ctx.vfsBuf);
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
        ctx.rep.regs[0] = isProcTargetValid(procKind, procPid, procFd)
            ? static_cast<uint64_t>(victorios::abi::kErrPerm)
            : static_cast<uint64_t>(victorios::abi::kErrNoEnt);
        return;
    }
    int32_t ptsId = -1;
    if (victorios::sys::PtyTable::parsePtsPath(pathView, ptsId)) {
        const uint32_t newUid = static_cast<uint32_t>(ctx.req.regs[2] >> 32U);
        const uint32_t newGid = static_cast<uint32_t>(ctx.req.regs[2] & 0xFFFFFFFFULL);
        ctx.rep.regs[0]       = static_cast<uint64_t>(posixState().ptys.chownSlot(
            ptsId, newUid, newGid, ctx.proc != nullptr ? ctx.proc->creds : victorios::sys::kRootCreds));
        return;
    }
    victorios::ipc::IpcMessage vReq { };
    victorios::ipc::IpcMessage vRep { };
    vReq.label      = static_cast<uint64_t>(victorios::ipc::VfsOp::Chown);
    vReq.regs[0]    = static_cast<uint64_t>(copied);
    vReq.regs[1]    = static_cast<uint64_t>(static_cast<uint32_t>(ctx.req.regs[2] >> 32U));
    vReq.regs[2]    = static_cast<uint64_t>(static_cast<uint32_t>(ctx.req.regs[2] & 0xFFFFFFFFULL));
    vReq.regs[3]    = ctx.req.regs[3];
    ctx.rep.regs[0] = victorios::user::sysIpcCallFast(posixState().activeVfsEp, &vReq, &vRep) == 0LL
        ? vRep.regs[0]
        : static_cast<uint64_t>(victorios::abi::kErrInvalidArg);
}

/// @brief Handle `PosixOp::Fchown`.
/// @param ctx Active request context.
static void handleFchown(RequestContext& ctx) noexcept
{
    const victorios::sys::FdEntry* entry
        = ctx.proc != nullptr ? ctx.proc->fds.getConst(static_cast<int32_t>(ctx.req.regs[1])) : nullptr;
    if (entry == nullptr) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrBadCap);
        return;
    }
    if ((entry->kind == victorios::sys::FdKind::ProcDir) || (entry->kind == victorios::sys::FdKind::ProcFile)) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrPerm);
        return;
    }
    if ((entry->kind != victorios::sys::FdKind::VfsFile) && (entry->kind != victorios::sys::FdKind::Directory)) {
        ctx.rep.regs[0] = 0ULL;
        return;
    }
    victorios::ipc::IpcMessage vReq { };
    victorios::ipc::IpcMessage vRep { };
    vReq.label      = static_cast<uint64_t>(victorios::ipc::VfsOp::Fchown);
    vReq.regs[0]    = static_cast<uint64_t>(static_cast<int64_t>(entry->backendId));
    vReq.regs[1]    = static_cast<uint64_t>(static_cast<uint32_t>(ctx.req.regs[2] >> 32U));
    vReq.regs[2]    = static_cast<uint64_t>(static_cast<uint32_t>(ctx.req.regs[2] & 0xFFFFFFFFULL));
    ctx.rep.regs[0] = victorios::user::sysIpcCallFast(posixState().activeVfsEp, &vReq, &vRep) == 0LL
        ? vRep.regs[0]
        : static_cast<uint64_t>(victorios::abi::kErrInvalidArg);
}

/// @brief Handle `PosixOp::Utimens`.
/// @param ctx Active request context.
static void handleUtimens(RequestContext& ctx) noexcept
{
    if (ctx.clientBuf == nullptr) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrInvalidArg);
        return;
    }
    const size_t copied
        = resolveClientPathToVfs(ctx.proc, ctx.clientBuf, static_cast<size_t>(ctx.req.regs[1]), ctx.vfsBuf);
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
        ctx.rep.regs[0] = isProcTargetValid(procKind, procPid, procFd)
            ? static_cast<uint64_t>(victorios::abi::kErrPerm)
            : static_cast<uint64_t>(victorios::abi::kErrNoEnt);
        return;
    }
    int32_t ptsId = -1;
    if (victorios::sys::PtyTable::parsePtsPath(pathView, ptsId)) {
        const uint32_t newUid = static_cast<uint32_t>(ctx.req.regs[2] >> 32U);
        const uint32_t newGid = static_cast<uint32_t>(ctx.req.regs[2] & 0xFFFFFFFFULL);
        ctx.rep.regs[0]       = static_cast<uint64_t>(posixState().ptys.chownSlot(
            ptsId, newUid, newGid, ctx.proc != nullptr ? ctx.proc->creds : victorios::sys::kRootCreds));
        return;
    }
    copySpan(ctx.vfsBuf->data, ctx.clientBuf->data, sizeof(victorios::ipc::UtimensPayload));
    victorios::ipc::IpcMessage vReq { };
    victorios::ipc::IpcMessage vRep { };
    vReq.label      = static_cast<uint64_t>(victorios::ipc::VfsOp::Utimens);
    vReq.regs[0]    = static_cast<uint64_t>(copied);
    vReq.regs[1]    = ctx.req.regs[2];
    ctx.rep.regs[0] = victorios::user::sysIpcCallFast(posixState().activeVfsEp, &vReq, &vRep) == 0LL
        ? vRep.regs[0]
        : static_cast<uint64_t>(victorios::abi::kErrInvalidArg);
}

/// @brief Handle `PosixOp::Futimens`.
/// @param ctx Active request context.
static void handleFutimens(RequestContext& ctx) noexcept
{
    if (ctx.clientBuf == nullptr) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrInvalidArg);
        return;
    }
    const victorios::sys::FdEntry* entry
        = ctx.proc != nullptr ? ctx.proc->fds.getConst(static_cast<int32_t>(ctx.req.regs[1])) : nullptr;
    if (entry == nullptr) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrBadCap);
        return;
    }
    if ((entry->kind == victorios::sys::FdKind::ProcDir) || (entry->kind == victorios::sys::FdKind::ProcFile)) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrPerm);
        return;
    }
    if ((entry->kind != victorios::sys::FdKind::VfsFile) && (entry->kind != victorios::sys::FdKind::Directory)) {
        ctx.rep.regs[0] = 0ULL;
        return;
    }
    copySpan(ctx.vfsBuf->data, ctx.clientBuf->data, sizeof(victorios::ipc::UtimensPayload));
    victorios::ipc::IpcMessage vReq { };
    victorios::ipc::IpcMessage vRep { };
    vReq.label      = static_cast<uint64_t>(victorios::ipc::VfsOp::Futimens);
    vReq.regs[0]    = static_cast<uint64_t>(static_cast<int64_t>(entry->backendId));
    vReq.regs[1]    = ctx.req.regs[2];
    ctx.rep.regs[0] = victorios::user::sysIpcCallFast(posixState().activeVfsEp, &vReq, &vRep) == 0LL
        ? vRep.regs[0]
        : static_cast<uint64_t>(victorios::abi::kErrInvalidArg);
}

/// @brief Handle `PosixOp::Chroot`.
/// @param ctx Active request context.
static void handleChroot(RequestContext& ctx) noexcept
{
    if ((ctx.proc == nullptr) || (ctx.clientBuf == nullptr)) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrNoEnt);
        return;
    }
    if (!ctx.proc->creds.isRoot()) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrPerm);
        return;
    }
    const size_t pathLenArg = static_cast<size_t>(ctx.isM6Caller ? ctx.req.regs[1] : ctx.req.regs[0]);
    const size_t copied     = resolveClientPathToVfs(ctx.proc, ctx.clientBuf, pathLenArg, ctx.vfsBuf);
    if (copied == 0U) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrInvalidArg);
        return;
    }
    victorios::ipc::IpcMessage vReq { };
    victorios::ipc::IpcMessage vRep { };
    vReq.label           = static_cast<uint64_t>(victorios::ipc::VfsOp::Stat);
    vReq.regs[0]         = static_cast<uint64_t>(copied);
    PosixServerState& st = posixState();
    if ((victorios::user::sysIpcCallFast(st.activeVfsEp, &vReq, &vRep) != 0LL)
        || (static_cast<int64_t>(vRep.regs[0]) != 0LL)) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrNoEnt);
        return;
    }
    if (static_cast<victorios::fs::NodeKind>(vRep.regs[1] & 0xFFULL) != victorios::fs::NodeKind::Directory) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrNotDir);
        return;
    }
    if (!st.procs.setRootDir(ctx.proc->pid, ctx.vfsBuf->path, copied)
        || !st.procs.setCwd(ctx.proc->pid, ctx.vfsBuf->path, copied)) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrNameTooLong);
        return;
    }
    st.vfsChrootEverUsed = true;
    ctx.rep.regs[0]      = 0ULL;
}

/// @brief Dispatch filesystem namespace operations including `Mkdir`, `Unlink`, `Rename`, and `Chmod`.
bool dispatchFsOp(victorios::ipc::PosixOp op, RequestContext& ctx) noexcept
{
    static constexpr PosixOpRoute kRoutes[] = {
        { victorios::ipc::PosixOp::GetDents, &handleGetDents },
        { victorios::ipc::PosixOp::Mkdir, &handleMkdir },
        { victorios::ipc::PosixOp::Mkfifo, &handleMkfifo },
        { victorios::ipc::PosixOp::Unlink, &handleUnlink },
        { victorios::ipc::PosixOp::GetCwd, &handleGetCwd },
        { victorios::ipc::PosixOp::Chdir, &handleChdir },
        { victorios::ipc::PosixOp::Fchdir, &handleFchdir },
        { victorios::ipc::PosixOp::Symlink, &handleSymlink },
        { victorios::ipc::PosixOp::Readlink, &handleReadlink },
        { victorios::ipc::PosixOp::Rename, &handleRenameOrLink },
        { victorios::ipc::PosixOp::Link, &handleRenameOrLink },
        { victorios::ipc::PosixOp::Rmdir, &handleRmdir },
        { victorios::ipc::PosixOp::Chmod, &handleChmod },
        { victorios::ipc::PosixOp::Fchmod, &handleFchmod },
        { victorios::ipc::PosixOp::Sync, &handleSync },
        { victorios::ipc::PosixOp::StatFs, &handleStatFs },
        { victorios::ipc::PosixOp::Chown, &handleChown },
        { victorios::ipc::PosixOp::Fchown, &handleFchown },
        { victorios::ipc::PosixOp::Utimens, &handleUtimens },
        { victorios::ipc::PosixOp::Futimens, &handleFutimens },
        { victorios::ipc::PosixOp::Chroot, &handleChroot },
    };
    return dispatchOpTable(op, ctx, kRoutes, sizeof(kRoutes) / sizeof(kRoutes[0]));
}
