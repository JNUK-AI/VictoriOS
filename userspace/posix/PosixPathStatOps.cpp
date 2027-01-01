#include "PosixInternal.hpp"

/// @brief Call `vfs.elf` with non-blocking deferred mount-provider handoff support.
/// @satisfies VICTORIOS-SRV-POSIX-001-60
int64_t callVfsMountAware(
    RequestContext& ctx, victorios::ipc::IpcMessage& vReq, victorios::ipc::IpcMessage& vRep) noexcept;

/// @brief Pathname stat, truncate, permission, timestamp, and `chroot` handlers.
/// @brief Populate `stat` metadata for a `/dev/pts/N` slave device path.
/// @param ctx Active request context.
/// @param ptsStatId Parsed PTY slot identifier.
/// @satisfies VICTORIOS-SRV-POSIX-001-60
static void fillPtsStatReply(RequestContext& ctx, int32_t ptsStatId) noexcept
{
    uint32_t pUid  = 0U;
    uint32_t pGid  = 0U;
    uint32_t pMode = 0x190U;
    if (!posixState().ptys.statSlot(ptsStatId, pUid, pGid, pMode)) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrNoEnt);
        return;
    }
    victorios::ipc::StatExtMeta meta {};
    meta.uid = pUid;
    meta.gid = pGid;
    copyFromObject(ctx.clientBuf->data, meta);
    ctx.rep.regs[0] = 0ULL;
    ctx.rep.regs[1]
        = static_cast<uint64_t>(victorios::fs::NodeKind::CharDevice) | (static_cast<uint64_t>(pMode) << 16U);
    ctx.rep.regs[2] = 0ULL;
    ctx.rep.regs[3] = static_cast<uint64_t>(400 + ptsStatId);
}

/// @brief Check whether `ctx` can inspect a `/proc` path entry.
/// @param ctx Active request context.
/// @param procKind Parsed `/proc` path kind.
/// @param procPid Target process identifier parsed from `/proc`.
/// @return True when access is allowed.
/// @satisfies VICTORIOS-SRV-POSIX-001-60
static bool canStatProcPath(const RequestContext& ctx, victorios::sys::ProcPathKind procKind, int32_t procPid) noexcept
{
    if ((procPid <= 0) || (procKind == victorios::sys::ProcPathKind::RootDir)
        || (procKind == victorios::sys::ProcPathKind::SelfLink)) {
        return true;
    }
    if (ctx.proc == nullptr) {
        return false;
    }
    return victorios::sys::canAccessProcPid(
        static_cast<unsigned int>(ctx.proc->pid), static_cast<unsigned int>(procPid), ctx.proc->creds.isRoot());
}

/// @brief Shared implementation for `PosixOp::Stat` and `PosixOp::Lstat`.
/// @param ctx Active request context.
/// @param followLinks True for `stat`, false for `lstat`.
/// @satisfies VICTORIOS-SRV-POSIX-001-60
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
        if (!canStatProcPath(ctx, procKind, procPid)) {
            ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrPermission);
            clearStatExtMeta(ctx.clientBuf);
            return;
        }
        fillProcStatReply(procKind, procPid, procFd, followLinks, ctx.rep);
        clearStatExtMeta(ctx.clientBuf);
        return;
    }
    int32_t ptsStatId = -1;
    if (victorios::sys::PtyTable::parsePtsPath(pathView, ptsStatId)) {
        fillPtsStatReply(ctx, ptsStatId);
        return;
    }
    victorios::ipc::IpcMessage vReq {};
    victorios::ipc::IpcMessage vRep {};
    vReq.label   = static_cast<uint64_t>(followLinks ? victorios::ipc::VfsOp::Stat : victorios::ipc::VfsOp::Lstat);
    vReq.regs[0] = static_cast<uint64_t>(copied);
    if (callVfsMountAware(ctx, vReq, vRep) != 0LL) {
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

/// @brief Handle POSIX `stat`.
/// @satisfies VICTORIOS-SRV-POSIX-001-60
void handleStat(RequestContext& ctx) noexcept
{
    handlePathStat(ctx, true);
}

/// @brief Handle POSIX `lstat`.
/// @satisfies VICTORIOS-SRV-POSIX-001-60
void handleLstat(RequestContext& ctx) noexcept
{
    handlePathStat(ctx, false);
}

/// @brief Grow backing frames and shared capability for a POSIX shared memory slot.
/// @param obj Shared memory object being expanded.
/// @param slot Shared memory slot index.
/// @param pages Required 4 kB page count.
/// @return Zero on success, or `kErrNoMem`.
/// @satisfies VICTORIOS-SRV-POSIX-001-22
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
    // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best-effort resource rollback on cleanup path
    (void)victorios::user::sysCapRevoke(capSlot);
    if (victorios::user::sysVmCreateSharedCap(static_cast<uint64_t>(mapped), capPages, capSlot) != 0LL) {
        // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best-effort resource rollback on cleanup path
        (void)victorios::user::sysVmUnmap(static_cast<uint64_t>(mapped), needBytes);
        if ((oldVirt != 0ULL) && (oldAlloc != 0ULL)) {
            const uint64_t oldPages    = oldAlloc / 4096ULL;
            const uint64_t oldCapPages = oldPages <= kMaxSharedInfoPages ? oldPages : kMaxSharedInfoPages;
            // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best-effort IPC or syscall status ignored
            (void)victorios::user::sysVmCreateSharedCap(oldVirt, oldCapPages, capSlot);
        }
        return victorios::abi::kErrNoMem;
    }
    if ((oldVirt != 0ULL) && (oldAlloc != 0ULL))
        // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best-effort resource rollback on cleanup path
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
/// @satisfies VICTORIOS-SRV-POSIX-001-22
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

/// @brief Handle POSIX `ftruncate`.
/// @satisfies VICTORIOS-SRV-POSIX-001-22
void handleTruncate(RequestContext& ctx) noexcept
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
    victorios::ipc::IpcMessage vReq {};
    victorios::ipc::IpcMessage vRep {};
    vReq.label      = static_cast<uint64_t>(victorios::ipc::VfsOp::Truncate);
    vReq.regs[0]    = static_cast<uint64_t>(static_cast<int64_t>(entry->backendId));
    vReq.regs[1]    = ctx.req.regs[2];
    ctx.rep.regs[0] = callVfsMountAware(ctx, vReq, vRep) == 0LL ? vRep.regs[0]
                                                                : static_cast<uint64_t>(victorios::abi::kErrInvalidArg);
}

/// @brief Handle POSIX `chmod`.
/// @satisfies VICTORIOS-SRV-POSIX-001-22
void handleChmod(RequestContext& ctx) noexcept
{
    const size_t copied
        = resolveClientPathToVfs(ctx.proc, ctx.clientBuf, static_cast<size_t>(ctx.req.regs[1]), ctx.vfsBuf);
    if (copied == 0U) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrInvalidArg);
        return;
    }
    victorios::ipc::IpcMessage vReq {};
    victorios::ipc::IpcMessage vRep {};
    vReq.label      = static_cast<uint64_t>(victorios::ipc::VfsOp::Chmod);
    vReq.regs[0]    = static_cast<uint64_t>(copied);
    vReq.regs[1]    = ctx.req.regs[2];
    ctx.rep.regs[0] = victorios::user::sysIpcCallFast(posixState().activeVfsEp, &vReq, &vRep) == 0LL
        ? vRep.regs[0]
        : static_cast<uint64_t>(victorios::abi::kErrInvalidArg);
}

/// @brief Handle POSIX `fchmod`.
/// @satisfies VICTORIOS-SRV-POSIX-001-22
void handleFchmod(RequestContext& ctx) noexcept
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
    victorios::ipc::IpcMessage vReq {};
    victorios::ipc::IpcMessage vRep {};
    vReq.label      = static_cast<uint64_t>(victorios::ipc::VfsOp::Fchmod);
    vReq.regs[0]    = static_cast<uint64_t>(static_cast<int64_t>(entry->backendId));
    vReq.regs[1]    = ctx.req.regs[2];
    ctx.rep.regs[0] = victorios::user::sysIpcCallFast(posixState().activeVfsEp, &vReq, &vRep) == 0LL
        ? vRep.regs[0]
        : static_cast<uint64_t>(victorios::abi::kErrInvalidArg);
}

/// @brief Handle POSIX `sync`.
/// @satisfies VICTORIOS-SRV-POSIX-001-67
void handleSync(RequestContext& ctx) noexcept
{
    victorios::ipc::IpcMessage vReq {};
    victorios::ipc::IpcMessage vRep {};
    vReq.label      = static_cast<uint64_t>(victorios::ipc::VfsOp::Sync);
    ctx.rep.regs[0] = victorios::user::sysIpcCallFast(posixState().activeVfsEp, &vReq, &vRep) == 0LL
        ? vRep.regs[0]
        : static_cast<uint64_t>(victorios::abi::kErrIo);
}

/// @brief Handle POSIX `statvfs`/`statfs`.
/// @satisfies VICTORIOS-SRV-POSIX-001-67
void handleStatFs(RequestContext& ctx) noexcept
{
    victorios::ipc::IpcMessage vReq {};
    victorios::ipc::IpcMessage vRep {};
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

/// @brief Handle POSIX `chown`.
/// @satisfies VICTORIOS-SRV-POSIX-001-67
void handleChown(RequestContext& ctx) noexcept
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
    victorios::ipc::IpcMessage vReq {};
    victorios::ipc::IpcMessage vRep {};
    vReq.label      = static_cast<uint64_t>(victorios::ipc::VfsOp::Chown);
    vReq.regs[0]    = static_cast<uint64_t>(copied);
    vReq.regs[1]    = static_cast<uint64_t>(static_cast<uint32_t>(ctx.req.regs[2] >> 32U));
    vReq.regs[2]    = static_cast<uint64_t>(static_cast<uint32_t>(ctx.req.regs[2] & 0xFFFFFFFFULL));
    vReq.regs[3]    = ctx.req.regs[3];
    ctx.rep.regs[0] = victorios::user::sysIpcCallFast(posixState().activeVfsEp, &vReq, &vRep) == 0LL
        ? vRep.regs[0]
        : static_cast<uint64_t>(victorios::abi::kErrInvalidArg);
}

/// @brief Handle POSIX `fchown`.
/// @satisfies VICTORIOS-SRV-POSIX-001-67
void handleFchown(RequestContext& ctx) noexcept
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
    victorios::ipc::IpcMessage vReq {};
    victorios::ipc::IpcMessage vRep {};
    vReq.label      = static_cast<uint64_t>(victorios::ipc::VfsOp::Fchown);
    vReq.regs[0]    = static_cast<uint64_t>(static_cast<int64_t>(entry->backendId));
    vReq.regs[1]    = static_cast<uint64_t>(static_cast<uint32_t>(ctx.req.regs[2] >> 32U));
    vReq.regs[2]    = static_cast<uint64_t>(static_cast<uint32_t>(ctx.req.regs[2] & 0xFFFFFFFFULL));
    ctx.rep.regs[0] = victorios::user::sysIpcCallFast(posixState().activeVfsEp, &vReq, &vRep) == 0LL
        ? vRep.regs[0]
        : static_cast<uint64_t>(victorios::abi::kErrInvalidArg);
}

/// @brief Validate `utimens` permission against an active `/dev/pts/<N>` slave slot.
/// @param ctx Active request context.
/// @param ptsId Parsed pseudo-terminal slot index.
/// @satisfies VICTORIOS-SRV-POSIX-001-67
static void handlePtsUtimens(RequestContext& ctx, int32_t ptsId) noexcept
{
    uint32_t pUid  = 0U;
    uint32_t pGid  = 0U;
    uint32_t pMode = 0U;
    if (!posixState().ptys.statSlot(ptsId, pUid, pGid, pMode)) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrNoEnt);
        return;
    }
    const victorios::sys::ProcessCredentials creds = ctx.proc != nullptr ? ctx.proc->creds : victorios::sys::kRootCreds;

    const bool isOwner  = creds.isRoot() || (creds.euid == pUid);
    const bool canWrite = victorios::sys::checkFileAccess(creds, pMode, pUid, pGid, victorios::sys::kAccessWrite);
    ctx.rep.regs[0]     = (isOwner || canWrite) ? 0ULL : static_cast<uint64_t>(victorios::abi::kErrPerm);
}

/// @brief Handle POSIX `utimensat`.
/// @satisfies VICTORIOS-SRV-POSIX-001-47
void handleUtimens(RequestContext& ctx) noexcept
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
        handlePtsUtimens(ctx, ptsId);
        return;
    }
    copySpan(ctx.vfsBuf->data, ctx.clientBuf->data, sizeof(victorios::ipc::UtimensPayload));
    victorios::ipc::IpcMessage vReq {};
    victorios::ipc::IpcMessage vRep {};
    vReq.label      = static_cast<uint64_t>(victorios::ipc::VfsOp::Utimens);
    vReq.regs[0]    = static_cast<uint64_t>(copied);
    vReq.regs[1]    = ctx.req.regs[2];
    ctx.rep.regs[0] = victorios::user::sysIpcCallFast(posixState().activeVfsEp, &vReq, &vRep) == 0LL
        ? vRep.regs[0]
        : static_cast<uint64_t>(victorios::abi::kErrInvalidArg);
}

/// @brief Handle POSIX `futimens`.
/// @satisfies VICTORIOS-SRV-POSIX-001-47
void handleFutimens(RequestContext& ctx) noexcept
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
    victorios::ipc::IpcMessage vReq {};
    victorios::ipc::IpcMessage vRep {};
    vReq.label      = static_cast<uint64_t>(victorios::ipc::VfsOp::Futimens);
    vReq.regs[0]    = static_cast<uint64_t>(static_cast<int64_t>(entry->backendId));
    vReq.regs[1]    = ctx.req.regs[2];
    ctx.rep.regs[0] = victorios::user::sysIpcCallFast(posixState().activeVfsEp, &vReq, &vRep) == 0LL
        ? vRep.regs[0]
        : static_cast<uint64_t>(victorios::abi::kErrInvalidArg);
}

/// @brief Handle POSIX `chroot`.
/// @satisfies VICTORIOS-SRV-POSIX-001-47
void handleChroot(RequestContext& ctx) noexcept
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
    victorios::ipc::IpcMessage vReq {};
    victorios::ipc::IpcMessage vRep {};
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
