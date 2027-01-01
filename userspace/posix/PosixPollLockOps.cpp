#include "PosixInternal.hpp"

/// @brief Call `vfs.elf` with non-blocking deferred mount-provider handoff support.
/// @satisfies VICTORIOS-SRV-POSIX-001-59
int64_t callVfsMountAware(
    RequestContext& ctx, victorios::ipc::IpcMessage& vReq, victorios::ipc::IpcMessage& vRep) noexcept;

/// @brief Read from a socket descriptor into `ctx.clientBuf`.
/// @satisfies VICTORIOS-SRV-POSIX-001-59
void readSocketFd(RequestContext& ctx, const victorios::sys::FdEntry& entry, size_t maxBytes) noexcept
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
    victorios::ipc::IpcMessage nReq {};
    victorios::ipc::IpcMessage nRep {};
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
/// @satisfies VICTORIOS-SRV-POSIX-001-59
static bool buildVfsReadRequest(
    const victorios::sys::FdEntry& entry, size_t maxBytes, victorios::ipc::IpcMessage& vReq) noexcept
{
    const size_t vfsMax = maxBytes < victorios::ipc::kIpcPayloadMax ? maxBytes : victorios::ipc::kIpcPayloadMax;
    if ((entry.kind == victorios::sys::FdKind::VfsFile) || (entry.kind == victorios::sys::FdKind::Rtc)) {
        vReq.label   = static_cast<uint64_t>(victorios::ipc::VfsOp::Read);
        vReq.regs[0] = static_cast<uint64_t>(static_cast<int64_t>(entry.backendId));
        vReq.regs[1] = entry.offset;
        vReq.regs[2] = static_cast<uint64_t>(vfsMax);
        return true;
    }
    if (entry.kind == victorios::sys::FdKind::PipeRead) {
        vReq.label   = static_cast<uint64_t>(victorios::ipc::VfsOp::PipeRead);
        vReq.regs[0] = static_cast<uint64_t>(static_cast<int64_t>(entry.backendId));
        vReq.regs[1] = static_cast<uint64_t>(vfsMax);
        return true;
    }
    if (entry.kind == victorios::sys::FdKind::Console) {
        vReq.label   = static_cast<uint64_t>(victorios::ipc::VfsOp::ConsoleRead);
        vReq.regs[0] = static_cast<uint64_t>(vfsMax);
        return true;
    }
    return false;
}

/// @brief Attempt to read from an in-process anonymous pipe ring buffer.
/// @param ctx Active request context.
/// @param entry Pipe descriptor entry.
/// @param maxBytes Clamped maximum read byte count.
/// @return True when handled locally by `localPipes`.
/// @satisfies VICTORIOS-SRV-POSIX-001-59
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

/// @brief Read from a VFS file or pipe descriptor.
/// @satisfies VICTORIOS-SRV-POSIX-001-59
void readVfsOrPipeFd(RequestContext& ctx, victorios::sys::FdEntry& entry, size_t maxBytes) noexcept
{
    if (tryReadLocalPipe(ctx, entry, maxBytes))
        return;
    victorios::ipc::IpcMessage vReq {};
    victorios::ipc::IpcMessage vRep {};
    if (!buildVfsReadRequest(entry, maxBytes, vReq)) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrBadCap);
        return;
    }
    if (callVfsMountAware(ctx, vReq, vRep) != 0LL) {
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

/// @brief Read from a synthetic `/proc` file descriptor.
/// @satisfies VICTORIOS-SRV-POSIX-001-21
void readProcFileFd(RequestContext& ctx, victorios::sys::FdEntry& entry, size_t maxBytes) noexcept
{
    victorios::sys::ProcPathKind procKind = victorios::sys::ProcPathKind::None;
    int32_t procPid                       = 0;
    victorios::sys::ProcFs::unpackHandle(entry.backendId, procKind, procPid);
    char tmp[2048] {};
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

/// @brief Read from a pseudo-terminal master or slave descriptor.
/// @satisfies VICTORIOS-SRV-POSIX-001-21
void readPtyFd(RequestContext& ctx, const victorios::sys::FdEntry& entry, size_t maxBytes) noexcept
{
    const victorios::types::Span<uint8_t> dst(ctx.clientBuf->data, maxBytes);
    PosixServerState& st = posixState();
    const int64_t rc     = (entry.kind == victorios::sys::FdKind::PtyMaster) ? st.ptys.readMaster(entry.backendId, dst)
                                                                             : st.ptys.readSlave(entry.backendId, dst);
    if (rc == victorios::abi::kErrAgain)
        ctx.rep.regs[1] = (entry.flags & victorios::fs::kOpenNonBlock) != 0U ? 1ULL : 2ULL;
    ctx.rep.regs[0] = static_cast<uint64_t>(rc);
}

/// @brief Return true when any open descriptor other than `(skipProc, skipFd)` references `nodeIdx`.
/// @param skipProc Process currently closing its descriptor.
/// @param skipFd Descriptor slot currently being closed.
/// @param nodeIdx Target VFS file node index.
/// @return True when another open descriptor still references `nodeIdx`.
/// @satisfies VICTORIOS-SRV-POSIX-001-21
static bool isVfsNodeOpenByOtherFd(
    const victorios::sys::ProcessEntry* skipProc, int32_t skipFd, int32_t nodeIdx) noexcept
{
    const PosixServerState& st = posixState();
    for (size_t p = 0U; p < victorios::sys::kMaxProcesses; ++p) {
        const victorios::sys::ProcessEntry* pe = st.procs.entryAt(p);
        if ((pe == nullptr) || (pe->state != victorios::sys::ProcessState::Running))
            continue;
        for (int32_t f = 0; f < static_cast<int32_t>(victorios::sys::kMaxFds); ++f) {
            if ((pe == skipProc) && (f == skipFd))
                continue;
            const victorios::sys::FdEntry* other = pe->fds.getConst(f);
            if ((other != nullptr) && (other->kind == victorios::sys::FdKind::VfsFile)
                && (other->backendId == nodeIdx)) {
                return true;
            }
        }
    }
    return false;
}

/// @brief Copy a VFS absolute path into `ctx.clientBuf->path`, stripping `ctx.proc->rootDir` when chrooted.
/// @param ctx Active request context.
/// @param rawLen Byte length of the absolute path in `ctx.vfsBuf->path`.
/// @return Resulting path byte length written to `ctx.clientBuf->path`.
/// @satisfies VICTORIOS-SRV-POSIX-001-21
static size_t copyChrootStrippedPath(RequestContext& ctx, size_t rawLen) noexcept
{
    size_t srcOff        = 0U;
    size_t srcLen        = rawLen;
    const char* rootRaw  = ctx.proc != nullptr ? ctx.proc->rootDir : "/";
    const size_t rootLen = boundedLength(rootRaw, victorios::sys::kMaxCwdLen);
    if ((rootLen > 1U) && (srcLen >= rootLen)) {
        bool match = true;
        for (size_t i = 0U; i < rootLen; ++i) {
            if (ctx.vfsBuf->path[i] != rootRaw[i]) {
                match = false;
                break;
            }
        }
        if (match && ((srcLen == rootLen) || (ctx.vfsBuf->path[rootLen] == '/'))) {
            srcOff = rootLen;
            srcLen -= rootLen;
        }
    }
    if (srcLen == 0U) {
        ctx.clientBuf->path[0] = '/';
        ctx.clientBuf->path[1] = '\0';
        return 1U;
    }
    const size_t cap     = victorios::ipc::kIpcPathMax - 1U;
    const size_t copyLen = srcLen < cap ? srcLen : cap;
    copySpan(asBytePtr(ctx.clientBuf->path), asConstBytePtr(ctx.vfsBuf->path + srcOff), copyLen);
    ctx.clientBuf->path[copyLen] = '\0';
    return copyLen;
}

/// @brief Handle POSIX `close`.
/// @satisfies VICTORIOS-SRV-POSIX-001-21
void handleClose(RequestContext& ctx) noexcept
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
        victorios::ipc::IpcMessage sReq {};
        victorios::ipc::IpcMessage sRep {};
        sReq.label   = static_cast<uint64_t>(victorios::ipc::VfsOp::Fstat);
        sReq.regs[0] = static_cast<uint64_t>(static_cast<int64_t>(copy.backendId));
        if ((victorios::user::sysIpcCallFast(st.activeVfsEp, &sReq, &sRep) == 0LL)
            && (static_cast<int64_t>(sRep.regs[0]) == 0LL)) {
            victorios::ipc::StatExtMeta meta {};
            copyToObject(meta, ctx.vfsBuf->data);
            const uint64_t dev = meta.dev != 0U ? static_cast<uint64_t>(meta.dev) : 1ULL;
            st.fileLocks.releaseFile(dev, sRep.regs[3], ctx.proc->pid);
        }
    }
    if ((copy.kind == victorios::sys::FdKind::VfsFile) && !isVfsNodeOpenByOtherFd(ctx.proc, fd, copy.backendId))
        dropFileMmapCache(-1, copy.backendId);
    (void)ctx.proc->fds.close(fd);
    updateVfsPipeRef(copy, false);
    ctx.rep.regs[0] = 0ULL;
}

/// @brief Handle POSIX `dup2`.
/// @satisfies VICTORIOS-SRV-POSIX-001-68
void handleDup2(RequestContext& ctx) noexcept
{
    const int32_t oldFd = static_cast<int32_t>(ctx.req.regs[1]);
    const int32_t newFd = static_cast<int32_t>(ctx.req.regs[2]);
    if ((ctx.proc == nullptr) || (newFd < 0)
        || (static_cast<uint64_t>(newFd) >= ctx.proc->rlimCur[victorios::sys::kRlimitNoFile])) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrBadCap);
        return;
    }
    const victorios::sys::FdEntry* replaced       = (oldFd != newFd) ? ctx.proc->fds.getConst(newFd) : nullptr;
    const victorios::sys::FdEntry oldReplacedCopy = replaced != nullptr ? *replaced : victorios::sys::FdEntry {};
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

/// @brief Handle POSIX `dup`.
/// @satisfies VICTORIOS-SRV-POSIX-001-68
void handleDup(RequestContext& ctx) noexcept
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

/// @brief Handle POSIX `fcntl`.
/// @satisfies VICTORIOS-SRV-POSIX-001-68
void handleFcntl(RequestContext& ctx) noexcept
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
/// @satisfies VICTORIOS-SRV-POSIX-001-68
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
        victorios::sys::FileLock found {};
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
    victorios::sys::FileLock conflict {};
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
/// @satisfies VICTORIOS-SRV-POSIX-001-68
static int64_t resolveLockStartOffset(
    const victorios::ipc::FlockWire& fl, uint64_t fdOffset, uint64_t fileSize) noexcept
{
    if (fl.l_whence == 1)
        return fl.l_start + static_cast<int64_t>(fdOffset);
    if (fl.l_whence == 2)
        return fl.l_start + static_cast<int64_t>(fileSize);
    return fl.l_start;
}

/// @brief Handle POSIX advisory file-lock `fcntl`.
/// @satisfies VICTORIOS-SRV-POSIX-001-49
void handleFcntlLock(RequestContext& ctx) noexcept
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
    victorios::ipc::IpcMessage sReq {};
    victorios::ipc::IpcMessage sRep {};
    sReq.label   = static_cast<uint64_t>(victorios::ipc::VfsOp::Fstat);
    sReq.regs[0] = static_cast<uint64_t>(static_cast<int64_t>(entry->backendId));
    if ((victorios::user::sysIpcCallFast(posixState().activeVfsEp, &sReq, &sRep) != 0LL)
        || (static_cast<int64_t>(sRep.regs[0]) != 0LL)) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrIo);
        return;
    }
    victorios::ipc::StatExtMeta extMeta {};
    copyToObject(extMeta, ctx.vfsBuf->data);
    victorios::ipc::FcntlLockWire wire {};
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

/// @brief Handle POSIX `fsync`.
/// @satisfies VICTORIOS-SRV-POSIX-001-49
void handleFsync(RequestContext& ctx) noexcept
{
    const victorios::sys::FdEntry* entry
        = ctx.proc != nullptr ? ctx.proc->fds.getConst(static_cast<int32_t>(ctx.req.regs[1])) : nullptr;
    if (entry == nullptr) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrBadCap);
        return;
    }
    if ((entry->kind == victorios::sys::FdKind::VfsFile) || (entry->kind == victorios::sys::FdKind::Directory)
        || (entry->kind == victorios::sys::FdKind::Shm)) {
        victorios::ipc::IpcMessage vReq {};
        victorios::ipc::IpcMessage vRep {};
        vReq.label      = static_cast<uint64_t>(victorios::ipc::VfsOp::Sync);
        ctx.rep.regs[0] = victorios::user::sysIpcCallFast(posixState().activeVfsEp, &vReq, &vRep) == 0LL
            ? vRep.regs[0]
            : static_cast<uint64_t>(victorios::abi::kErrIo);
        return;
    }
    ctx.rep.regs[0] = 0ULL;
}

/// @brief Fill synthetic `fstat` reply registers for non-VFS descriptors.
/// @param ctx Active request context.
/// @param modeWord Packed node kind, device kind, and permission word.
/// @param ino Synthetic inode identifier.
/// @satisfies VICTORIOS-SRV-POSIX-001-49
static void fillSyntheticStatReply(RequestContext& ctx, uint64_t modeWord, uint64_t ino) noexcept
{
    clearStatExtMeta(ctx.clientBuf);
    ctx.rep.regs[0] = 0ULL;
    ctx.rep.regs[1] = modeWord;
    ctx.rep.regs[2] = 0ULL;
    ctx.rep.regs[3] = ino;
}

/// @brief Populate `fstat` reply for `/proc` pseudo-files and directories.
/// @param ctx Active request context.
/// @param entry Open descriptor entry.
/// @return True when `entry.kind` is a `/proc` descriptor.
/// @satisfies VICTORIOS-SRV-POSIX-001-49
static bool tryFstatProc(RequestContext& ctx, const victorios::sys::FdEntry& entry) noexcept
{
    if ((entry.kind != victorios::sys::FdKind::ProcDir) && (entry.kind != victorios::sys::FdKind::ProcFile))
        return false;
    victorios::sys::ProcPathKind procKind = victorios::sys::ProcPathKind::None;
    int32_t procPid                       = 0;
    victorios::sys::ProcFs::unpackHandle(entry.backendId, procKind, procPid);
    fillProcStatReply(procKind, procPid, -1, true, ctx.rep);
    clearStatExtMeta(ctx.clientBuf);
    return true;
}

/// @brief Return the `GPU` device index bound to an open `GpuFdSlot`.
/// @satisfies VICTORIOS-SRV-POSIX-001-49
uint32_t gpuIndexForFdSlot(int32_t slotIdx) noexcept;

/// @brief Populate `fstat` reply for framebuffer, input, audio, GPU, and mount-provider devices.
/// @param ctx Active request context.
/// @param entry Open descriptor entry.
/// @return True when handled as a synthetic device descriptor.
/// @satisfies VICTORIOS-SRV-POSIX-001-49
static bool tryFstatDeviceFd(RequestContext& ctx, const victorios::sys::FdEntry& entry) noexcept
{
    using victorios::sys::FdKind;
    if ((entry.kind == FdKind::Framebuffer) || (entry.kind == FdKind::InputDevice)) {
        const bool isFb = (entry.kind == FdKind::Framebuffer);
        const victorios::fs::DeviceKind dev
            = isFb ? victorios::fs::DeviceKind::Framebuffer : victorios::fs::DeviceKind::Input;
        fillSyntheticStatReply(ctx,
            static_cast<uint64_t>(victorios::fs::NodeKind::CharDevice) | (static_cast<uint64_t>(dev) << 8U)
                | (0x1B0ULL << 16U),
            isFb ? 500ULL : 501ULL);
        return true;
    }
    if (entry.kind == FdKind::AudioDevice) {
        fillSyntheticStatReply(ctx,
            static_cast<uint64_t>(victorios::fs::NodeKind::CharDevice)
                | (static_cast<uint64_t>(victorios::fs::DeviceKind::Audio) << 8U) | (0x1B0ULL << 16U),
            510ULL);
        return true;
    }
    if (entry.kind == FdKind::GpuDevice) {
        fillSyntheticStatReply(ctx,
            static_cast<uint64_t>(victorios::fs::NodeKind::CharDevice)
                | (static_cast<uint64_t>(victorios::fs::DeviceKind::Gpu) << 8U) | (0x1B0ULL << 16U),
            520ULL + static_cast<uint64_t>(gpuIndexForFdSlot(entry.backendId)));
        ctx.rep.regs[2] = sizeof(victorios::ipc::PlatformGpuReply);
        return true;
    }
    if (entry.kind == FdKind::MountProvider) {
        fillSyntheticStatReply(ctx, static_cast<uint64_t>(victorios::fs::NodeKind::CharDevice) | (0x180ULL << 16U),
            static_cast<uint64_t>(600 + entry.backendId));
        return true;
    }
    return false;
}

/// @brief Populate `fstat` reply for synthetic non-VFS descriptor kinds.
/// @param ctx Active request context.
/// @param entry Open descriptor entry.
/// @return True when handled as a synthetic descriptor.
/// @satisfies VICTORIOS-SRV-POSIX-001-69
static bool tryFstatSynthetic(RequestContext& ctx, const victorios::sys::FdEntry& entry) noexcept
{
    using victorios::sys::FdKind;
    if (tryFstatProc(ctx, entry) || tryFstatDeviceFd(ctx, entry))
        return true;
    if (entry.kind == FdKind::Console) {
        fillSyntheticStatReply(ctx,
            static_cast<uint64_t>(victorios::fs::NodeKind::CharDevice)
                | (static_cast<uint64_t>(victorios::fs::DeviceKind::Console) << 8U) | (0x1B6ULL << 16U),
            2ULL);
        return true;
    }
    if ((entry.kind == FdKind::PipeRead) || (entry.kind == FdKind::PipeWrite)) {
        fillSyntheticStatReply(ctx, 5ULL | (0x180ULL << 16U), static_cast<uint64_t>(100 + entry.backendId));
        return true;
    }
    if (entry.kind == FdKind::Socket) {
        fillSyntheticStatReply(ctx, 6ULL | (0x1FFULL << 16U), static_cast<uint64_t>(300 + entry.backendId));
        return true;
    }
    if ((entry.kind == FdKind::PtyMaster) || (entry.kind == FdKind::PtySlave)) {
        fillSyntheticStatReply(ctx, static_cast<uint64_t>(victorios::fs::NodeKind::CharDevice) | (0x190ULL << 16U),
            static_cast<uint64_t>(400 + entry.backendId));
        return true;
    }
    return false;
}

/// @brief Handle POSIX `fstat`.
/// @satisfies VICTORIOS-SRV-POSIX-001-69
void handleFstat(RequestContext& ctx) noexcept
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
    victorios::ipc::IpcMessage vReq {};
    victorios::ipc::IpcMessage vRep {};
    vReq.label   = static_cast<uint64_t>(victorios::ipc::VfsOp::Fstat);
    vReq.regs[0] = static_cast<uint64_t>(static_cast<int64_t>(entry->backendId));
    if (callVfsMountAware(ctx, vReq, vRep) != 0LL) {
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

/// @brief Handle POSIX `lseek`.
/// @satisfies VICTORIOS-SRV-POSIX-001-69
void handleLseek(RequestContext& ctx) noexcept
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
            char tmp[2048] {};
            fileSize = static_cast<uint64_t>(renderProcFile(procKind, procPid, tmp, sizeof(tmp)));
        } else if (entry->kind == victorios::sys::FdKind::GpuDevice) {
            fileSize = sizeof(victorios::ipc::PlatformGpuReply);
        } else if (entry->kind == victorios::sys::FdKind::VfsFile) {
            victorios::ipc::IpcMessage vReq {};
            victorios::ipc::IpcMessage vRep {};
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

/// @brief Handle POSIX `isatty`.
/// @satisfies VICTORIOS-SRV-POSIX-001-69
void handleIsatty(RequestContext& ctx) noexcept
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
/// @satisfies VICTORIOS-SRV-POSIX-001-50
static bool isGetPathEligible(victorios::sys::FdKind kind, bool requireDir) noexcept
{
    if (kind == victorios::sys::FdKind::Directory)
        return true;
    return !requireDir && ((kind == victorios::sys::FdKind::VfsFile) || (kind == victorios::sys::FdKind::Rtc));
}

/// @brief Handle POSIX `pread`.
/// @satisfies VICTORIOS-SRV-POSIX-001-50
void handlePread(RequestContext& ctx) noexcept
{
    const victorios::sys::FdEntry* entry
        = ctx.proc != nullptr ? ctx.proc->fds.getConst(static_cast<int32_t>(ctx.req.regs[1])) : nullptr;
    if (!isReadableFdEntry(entry) || (ctx.clientBuf == nullptr) || (ctx.vfsBuf == nullptr)) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrBadCap);
        return;
    }
    if ((entry->kind != victorios::sys::FdKind::VfsFile) && (entry->kind != victorios::sys::FdKind::Rtc)) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrInvalidArg);
        return;
    }
    const size_t maxBytes = ctx.req.regs[2] < victorios::ipc::kIpcPayloadMax ? static_cast<size_t>(ctx.req.regs[2])
                                                                             : victorios::ipc::kIpcPayloadMax;
    victorios::ipc::IpcMessage vReq {};
    victorios::ipc::IpcMessage vRep {};
    vReq.label   = static_cast<uint64_t>(victorios::ipc::VfsOp::Read);
    vReq.regs[0] = static_cast<uint64_t>(static_cast<int64_t>(entry->backendId));
    vReq.regs[1] = ctx.req.regs[3];
    vReq.regs[2] = static_cast<uint64_t>(maxBytes);
    if (callVfsMountAware(ctx, vReq, vRep) != 0LL) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrInvalidArg);
        return;
    }
    const int64_t readRc = static_cast<int64_t>(vRep.regs[0]);
    if (readRc > 0LL)
        copySpan(ctx.clientBuf->data, ctx.vfsBuf->data, static_cast<size_t>(readRc));
    ctx.rep.regs[0] = static_cast<uint64_t>(readRc);
}

/// @brief Handle POSIX `pwrite`.
/// @satisfies VICTORIOS-SRV-POSIX-001-50
void handlePwrite(RequestContext& ctx) noexcept
{
    const victorios::sys::FdEntry* entry
        = ctx.proc != nullptr ? ctx.proc->fds.getConst(static_cast<int32_t>(ctx.req.regs[1])) : nullptr;
    if ((entry == nullptr) || (ctx.clientBuf == nullptr) || (ctx.vfsBuf == nullptr)) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrBadCap);
        return;
    }
    if ((entry->kind != victorios::sys::FdKind::VfsFile) || ((entry->flags & 3U) == victorios::fs::kOpenReadOnly)) {
        ctx.rep.regs[0]
            = static_cast<uint64_t>(entry->kind == victorios::sys::FdKind::VfsFile ? victorios::abi::kErrBadCap
                                                                                   : victorios::abi::kErrInvalidArg);
        return;
    }
    const size_t len = ctx.req.regs[2] < victorios::ipc::kIpcPayloadMax ? static_cast<size_t>(ctx.req.regs[2])
                                                                        : victorios::ipc::kIpcPayloadMax;
    copySpan(ctx.vfsBuf->data, ctx.clientBuf->data, len);
    victorios::ipc::IpcMessage vReq {};
    victorios::ipc::IpcMessage vRep {};
    vReq.label   = static_cast<uint64_t>(victorios::ipc::VfsOp::Write);
    vReq.regs[0] = static_cast<uint64_t>(static_cast<int64_t>(entry->backendId));
    vReq.regs[1] = ctx.req.regs[3];
    vReq.regs[2] = static_cast<uint64_t>(len);
    if (callVfsMountAware(ctx, vReq, vRep) != 0LL) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrInvalidArg);
        return;
    }
    ctx.rep.regs[0] = vRep.regs[0];
}

/// @brief Handle `GetFdPath` lookup.
/// @satisfies VICTORIOS-SRV-POSIX-001-50
void handleGetFdPath(RequestContext& ctx) noexcept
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
    victorios::ipc::IpcMessage vReq {};
    victorios::ipc::IpcMessage vRep {};
    vReq.label   = static_cast<uint64_t>(victorios::ipc::VfsOp::GetPath);
    vReq.regs[0] = static_cast<uint64_t>(static_cast<int64_t>(entry->backendId));
    if (callVfsMountAware(ctx, vReq, vRep) != 0LL) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrInvalidArg);
        return;
    }
    const int64_t pathLen = static_cast<int64_t>(vRep.regs[0]);
    if (pathLen <= 0LL) {
        ctx.rep.regs[0] = static_cast<uint64_t>(pathLen < 0LL ? pathLen : victorios::abi::kErrNoEnt);
        return;
    }
    ctx.rep.regs[0] = static_cast<uint64_t>(copyChrootStrippedPath(ctx, static_cast<size_t>(pathLen)));
}
