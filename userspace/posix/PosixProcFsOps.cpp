#include "PosixInternal.hpp"
#include "PosixSvcBridgeOps.hpp"

/// @brief Format a `/proc` directory path for `ProcDir` descriptor handles.
/// @satisfies VICTORIOS-SRV-POSIX-001-52
size_t formatProcDirPath(victorios::sys::ProcPathKind kind, int32_t pid, char* out, size_t cap) noexcept
{
    size_t pos = 0U;
    victorios::sys::ProcFs::appendText(out, cap, pos, "/proc");
    if ((kind == victorios::sys::ProcPathKind::PidDir) || (kind == victorios::sys::ProcPathKind::PidFdDir)) {
        victorios::sys::ProcFs::appendText(out, cap, pos, "/");
        victorios::sys::ProcFs::appendI64(out, cap, pos, pid);
        if (kind == victorios::sys::ProcPathKind::PidFdDir)
            victorios::sys::ProcFs::appendText(out, cap, pos, "/fd");
    }
    return pos;
}

/// @brief Check whether a parsed virtual `/proc` path resolves to a valid target.
/// @satisfies VICTORIOS-SRV-POSIX-001-52
bool isProcTargetValid(victorios::sys::ProcPathKind kind, int32_t pid, int32_t fd) noexcept
{
    if (kind == victorios::sys::ProcPathKind::None)
        return false;
    if ((kind == victorios::sys::ProcPathKind::Edac) || (kind == victorios::sys::ProcPathKind::Redundancy)
        || (kind == victorios::sys::ProcPathKind::EdacBadRam) || (kind == victorios::sys::ProcPathKind::Ras)
        || (kind == victorios::sys::ProcPathKind::Services)) {
        return true;
    }
    if (kind >= victorios::sys::ProcPathKind::PidDir) {
        const victorios::sys::ProcessEntry* entry = posixState().procs.findProcess(pid);
        if ((entry == nullptr)
            || ((entry->state != victorios::sys::ProcessState::Running)
                && (entry->state != victorios::sys::ProcessState::Zombie))) {
            return false;
        }
        if (kind == victorios::sys::ProcPathKind::PidFdEntry)
            return entry->fds.getConst(fd) != nullptr;
    }
    return true;
}

/// @brief Snapshot aggregate process counters for global `/proc` virtual files.
/// @satisfies VICTORIOS-SRV-POSIX-001-16
struct ProcSummaryCounters {
    /// @brief Count of running or zombie processes.
    size_t activeProcs { 0U };
    /// @brief Highest observed process identifier.
    int32_t lastPid { 1 };
    /// @brief Cumulative exited user-mode ticks.
    uint64_t totalUserTicks { 0ULL };
    /// @brief Cumulative exited system-mode ticks.
    uint64_t totalSysTicks { 0ULL };
};

/// @brief Collect aggregate process table statistics for `/proc`.
/// @return Populated `ProcSummaryCounters` snapshot.
/// @satisfies VICTORIOS-SRV-POSIX-001-52
static ProcSummaryCounters collectProcSummary() noexcept
{
    ProcSummaryCounters sum {};
    PosixServerState& st = posixState();
    for (size_t i = 0U; i < victorios::sys::kMaxProcesses; ++i) {
        const victorios::sys::ProcessEntry* entry = st.procs.entryAt(i);
        if ((entry == nullptr) || (entry->state == victorios::sys::ProcessState::Unused))
            continue;
        sum.totalUserTicks += entry->exitUserTicks;
        sum.totalSysTicks += entry->exitSysTicks;
        if ((entry->state == victorios::sys::ProcessState::Running)
            || (entry->state == victorios::sys::ProcessState::Zombie)) {
            ++sum.activeProcs;
            if (entry->pid > sum.lastPid)
                sum.lastPid = entry->pid;
        }
    }
    return sum;
}

/// @brief Render one per-process `/proc/<pid>` file into `out`.
/// @param kind Per-process `/proc` file classification.
/// @param pid Target process identifier.
/// @param out Destination character buffer.
/// @param cap Byte capacity of `out`.
/// @return Byte count written excluding trailing null byte.
/// @satisfies VICTORIOS-SRV-POSIX-001-52
static size_t renderPerPidProcFile(victorios::sys::ProcPathKind kind, int32_t pid, char* out, size_t cap) noexcept
{
    const victorios::sys::ProcessEntry* target = posixState().procs.findProcess(pid);
    if ((target == nullptr) || (target->state == victorios::sys::ProcessState::Unused))
        return 0U;
    if (kind == victorios::sys::ProcPathKind::PidStat)
        return victorios::sys::ProcFs::renderPidStat(*target, target->exitUserTicks, target->exitSysTicks, out, cap);
    if (kind == victorios::sys::ProcPathKind::PidStatus) {
        uint64_t sigIgn = 0ULL;
        if (target->kernelTid != 0ULL)
            // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best-effort IPC or syscall status ignored
            (void)victorios::user::sysQuerySigIgn(target->kernelTid, sigIgn);
        return victorios::sys::ProcFs::renderPidStatus(*target, out, cap, sigIgn);
    }
    return victorios::sys::ProcFs::renderPidCmdline(*target, out, cap);
}

/// @brief Query and format `/proc/edac` telemetry lines into `out`.
/// @param out Destination character buffer.
/// @param cap Capacity of `out` in bytes.
/// @return Formatted byte length excluding trailing null byte.
/// @satisfies VICTORIOS-SRV-POSIX-001-16
static size_t renderEdacProcFile(char* out, size_t cap) noexcept
{
    victorios::abi::EdacTelemetry edacInfo {};
    if (victorios::user::sysEdacInfo(&edacInfo) != 0LL) {
        edacInfo = victorios::abi::EdacTelemetry {};
    }
    return victorios::sys::ProcFs::formatEdacInfo(edacInfo, out, cap);
}

/// @brief Query and format `/proc/redundancy` telemetry lines into `out`.
/// @param out Destination character buffer.
/// @param cap Capacity of `out` in bytes.
/// @return Formatted byte length excluding trailing null byte.
/// @satisfies VICTORIOS-SRV-POSIX-001-16
static size_t renderRedundancyProcFile(char* out, size_t cap) noexcept
{
    victorios::abi::RedundancyTelemetry redInfo {};
    if (victorios::user::sysRedundancyInfo(&redInfo) != 0LL) {
        redInfo = victorios::abi::RedundancyTelemetry {};
    }
    return victorios::sys::ProcFs::formatRedundancyInfo(redInfo, out, cap);
}

/// @brief Query and format `/proc/edac_badram` persisted bad-frame lines into `out`.
/// @param out Destination character buffer.
/// @param cap Capacity of `out` in bytes.
/// @return Formatted byte length excluding trailing null byte.
/// @satisfies VICTORIOS-EDAC-004-06
static size_t renderEdacBadRamProcFile(char* out, size_t cap) noexcept
{
    uint64_t frames[64] {};
    const int64_t count = victorios::user::sysEdacBadFrames(frames, 64ULL);
    const size_t valid  = count > 0LL ? static_cast<size_t>(count) : 0U;
    return victorios::sys::ProcFs::formatEdacBadRam(frames, valid, out, cap);
}

/// @brief Query and format `/proc/ras` platform telemetry lines into `out`.
/// @param out Destination character buffer.
/// @param cap Capacity of `out` in bytes.
/// @return Formatted byte length excluding trailing null byte.
/// @satisfies VICTORIOS-SRV-POSIX-001-76
static size_t renderRasProcFile(char* out, size_t cap) noexcept
{
    const PosixServerState& st = posixState();
    victorios::ipc::PlatformRasSnapshot rasInfo {};
    victorios::ipc::IpcMessage vReq {};
    victorios::ipc::IpcMessage vRep {};
    vReq.label = static_cast<uint64_t>(victorios::ipc::VfsOp::RasGetReport);
    if ((victorios::user::sysIpcCallFast(st.activeVfsEp, &vReq, &vRep) == 0LL)
        && (static_cast<int64_t>(vRep.regs[0]) == 0LL)) {
        const size_t wIdx = static_cast<size_t>(st.activeScratchCap - kPosixScratchCapSlot);
        const victorios::ipc::SharedIpcBuffer* const vfsBuf
            = st.workerVfsBufs[wIdx < victorios::ipc::kMaxServerWorkers ? wIdx : 0U];
        if (vfsBuf != nullptr)
            __builtin_memcpy(&rasInfo, vfsBuf->data, sizeof(rasInfo));
    }
    return victorios::sys::ProcFs::formatRasInfo(rasInfo, out, cap);
}

/// @brief Render one global `/proc` virtual file into `out` from live counters.
/// @param kind Global `/proc` path classification.
/// @param sum Aggregate process summary counters.
/// @param totalTicks Current monotonic kernel tick count.
/// @param out Destination character buffer.
/// @param cap Byte capacity of `out`.
/// @return Byte count written excluding trailing null byte.
/// @satisfies VICTORIOS-SRV-POSIX-001-76
static size_t renderGlobalProcFile(victorios::sys::ProcPathKind kind, const ProcSummaryCounters& sum,
    uint64_t totalTicks, char* out, size_t cap) noexcept
{
    switch (kind) {
    case victorios::sys::ProcPathKind::Stat:
        return victorios::sys::ProcFs::renderStat(totalTicks, sum.totalUserTicks, sum.totalSysTicks, out, cap);
    case victorios::sys::ProcPathKind::MemInfo:
        return victorios::sys::ProcFs::renderMemInfo(sum.activeProcs, out, cap);
    case victorios::sys::ProcPathKind::LoadAvg:
        return victorios::sys::ProcFs::renderLoadAvg(sum.activeProcs, sum.lastPid, out, cap);
    case victorios::sys::ProcPathKind::Uptime:
        return victorios::sys::ProcFs::renderUptime(totalTicks, out, cap);
    case victorios::sys::ProcPathKind::Edac:
        return renderEdacProcFile(out, cap);
    case victorios::sys::ProcPathKind::Redundancy:
        return renderRedundancyProcFile(out, cap);
    case victorios::sys::ProcPathKind::EdacBadRam:
        return renderEdacBadRamProcFile(out, cap);
    case victorios::sys::ProcPathKind::Ras:
        return renderRasProcFile(out, cap);
    case victorios::sys::ProcPathKind::Services:
        return renderServicesProcFile(out, cap);
    default:
        return 0U;
    }
}

/// @brief Render one `/proc` virtual file into `out` from live counters.
/// @satisfies VICTORIOS-SRV-POSIX-001-16
size_t renderProcFile(victorios::sys::ProcPathKind kind, int32_t pid, char* out, size_t cap) noexcept
{
    const int64_t rawTicks        = victorios::user::sysGetTicks();
    const uint64_t totalTicks     = rawTicks > 0LL ? static_cast<uint64_t>(rawTicks) : 0ULL;
    const ProcSummaryCounters sum = collectProcSummary();
    if ((kind == victorios::sys::ProcPathKind::PidStat) || (kind == victorios::sys::ProcPathKind::PidStatus)
        || (kind == victorios::sys::ProcPathKind::PidCmdline)) {
        return renderPerPidProcFile(kind, pid, out, cap);
    }
    return renderGlobalProcFile(kind, sum, totalTicks, out, cap);
}

/// @brief Populate metadata reply for `/proc/<pid>/fd/<fd>` entries.
/// @param pid Target process identifier.
/// @param fd Target descriptor number.
/// @param followLinks True for `stat`, false for `lstat`.
/// @param rep Destination IPC reply message.
/// @satisfies VICTORIOS-SRV-POSIX-001-16
static void fillProcFdStatReply(int32_t pid, int32_t fd, bool followLinks, victorios::ipc::IpcMessage& rep) noexcept
{
    if (!followLinks) {
        rep.regs[0] = 0ULL;
        rep.regs[1] = static_cast<uint64_t>(victorios::fs::NodeKind::Symlink) | (0x1FFULL << 16U);
        rep.regs[2] = 16ULL;
        rep.regs[3] = 20000ULL + static_cast<uint64_t>(fd);
        return;
    }
    const victorios::sys::ProcessEntry* target = posixState().procs.findProcess(pid);
    const victorios::sys::FdEntry* entry       = target != nullptr ? target->fds.getConst(fd) : nullptr;
    if (entry == nullptr) {
        rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrNoEnt);
        return;
    }
    rep.regs[0] = 0ULL;
    rep.regs[2] = 0ULL;

    const bool isPipe
        = (entry->kind == victorios::sys::FdKind::PipeRead) || (entry->kind == victorios::sys::FdKind::PipeWrite);
    if (entry->kind == victorios::sys::FdKind::Console) {
        rep.regs[1] = static_cast<uint64_t>(victorios::fs::NodeKind::CharDevice)
            | (static_cast<uint64_t>(victorios::fs::DeviceKind::Console) << 8U) | (0x1B6ULL << 16U);
        rep.regs[3] = 2ULL;
    } else if (isPipe) {
        rep.regs[1] = static_cast<uint64_t>(victorios::fs::NodeKind::Fifo) | (0x180ULL << 16U);
        rep.regs[3] = static_cast<uint64_t>(100 + entry->backendId);
    } else if (entry->kind == victorios::sys::FdKind::Directory) {
        rep.regs[1] = static_cast<uint64_t>(victorios::fs::NodeKind::Directory) | (0x1EDULL << 16U);
        rep.regs[3] = static_cast<uint64_t>(entry->backendId + 1);
    } else {
        rep.regs[1] = static_cast<uint64_t>(victorios::fs::NodeKind::File) | (0x1A4ULL << 16U);
        rep.regs[3] = 20000ULL + static_cast<uint64_t>(fd);
    }
}

/// @brief Check whether `kind` represents a `/proc` directory entry.
/// @param kind Parsed `/proc` target kind.
/// @param followLinks True for `stat`, false for `lstat`.
/// @return True when `kind` presents as a directory.
/// @satisfies VICTORIOS-SRV-POSIX-001-16
static bool isProcDirectoryKind(victorios::sys::ProcPathKind kind, bool followLinks) noexcept
{
    return (kind == victorios::sys::ProcPathKind::RootDir) || (kind == victorios::sys::ProcPathKind::PidDir)
        || (kind == victorios::sys::ProcPathKind::PidFdDir)
        || ((kind == victorios::sys::ProcPathKind::SelfLink) && followLinks);
}

/// @brief Populate an IPC metadata reply for a `/proc` path.
/// @satisfies VICTORIOS-SRV-POSIX-001-16
void fillProcStatReply(victorios::sys::ProcPathKind kind, int32_t pid, int32_t fd, bool followLinks,
    victorios::ipc::IpcMessage& rep) noexcept
{
    if (!isProcTargetValid(kind, pid, fd)) {
        rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrNoEnt);
        return;
    }
    if (isProcDirectoryKind(kind, followLinks)) {
        rep.regs[0]            = 0ULL;
        rep.regs[1]            = static_cast<uint64_t>(victorios::fs::NodeKind::Directory) | (0x16DULL << 16U);
        rep.regs[2]            = 0ULL;
        const uint64_t inoBase = kind == victorios::sys::ProcPathKind::PidFdDir ? 15000ULL : 10000ULL;

        rep.regs[3] = kind == victorios::sys::ProcPathKind::RootDir ? 9000ULL : (inoBase + static_cast<uint64_t>(pid));
        return;
    }
    if (kind == victorios::sys::ProcPathKind::SelfLink) {
        rep.regs[0] = 0ULL;
        rep.regs[1] = static_cast<uint64_t>(victorios::fs::NodeKind::Symlink) | (0x1FFULL << 16U);
        rep.regs[2] = 4ULL;
        rep.regs[3] = 9005ULL;
        return;
    }
    if (kind == victorios::sys::ProcPathKind::PidFdEntry) {
        fillProcFdStatReply(pid, fd, followLinks, rep);
        return;
    }
    if (kind == victorios::sys::ProcPathKind::PidCwd) {
        const victorios::sys::ProcessEntry* target = posixState().procs.findProcess(pid);
        if (target == nullptr) {
            rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrNoEnt);
            return;
        }
        rep.regs[0] = 0ULL;
        rep.regs[1] = static_cast<uint64_t>(victorios::fs::NodeKind::Symlink) | (0x1FFULL << 16U);
        rep.regs[2] = static_cast<uint64_t>(boundedLength(target->cwd, victorios::sys::kMaxCwdLen));
        rep.regs[3] = 11000ULL + static_cast<uint64_t>(kind) + static_cast<uint64_t>(pid) * 16ULL;
        return;
    }
    char tmp[2048] {};
    rep.regs[0] = 0ULL;
    rep.regs[1] = static_cast<uint64_t>(victorios::fs::NodeKind::File) | (0x124ULL << 16U);
    rep.regs[2] = static_cast<uint64_t>(renderProcFile(kind, pid, tmp, sizeof(tmp)));
    rep.regs[3] = 11000ULL + static_cast<uint64_t>(kind) + static_cast<uint64_t>(pid) * 16ULL;
}

/// @brief Handle `PosixOp::RtcTime`.
/// @param ctx Active request context.
/// @satisfies VICTORIOS-SRV-POSIX-001-16
static void handleRtcTime(RequestContext& ctx) noexcept
{
    const victorios::sys::FdEntry* entry
        = ctx.proc != nullptr ? ctx.proc->fds.getConst(static_cast<int32_t>(ctx.req.regs[1])) : nullptr;
    if (entry == nullptr) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrBadCap);
        return;
    }
    if (entry->kind != victorios::sys::FdKind::Rtc) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrNotTty);
        return;
    }
    victorios::ipc::IpcMessage vReq {};
    victorios::ipc::IpcMessage vRep {};
    if (ctx.req.regs[2] == 0ULL) {
        vReq.label = static_cast<uint64_t>(victorios::ipc::VfsOp::RtcRead);
        if (victorios::user::sysIpcCallFast(posixState().activeVfsEp, &vReq, &vRep) != 0LL) {
            ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrIo);
            return;
        }
        if (static_cast<int64_t>(vRep.regs[0]) == 0LL)
            copySpan(ctx.clientBuf->data, ctx.vfsBuf->data, sizeof(victorios::hal::RtcDateTime));
        ctx.rep.regs[0] = vRep.regs[0];
        ctx.rep.regs[1] = vRep.regs[1];
        return;
    }
    if ((entry->flags & 3U) == victorios::fs::kOpenReadOnly) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrBadCap);
        return;
    }
    copySpan(ctx.vfsBuf->data, ctx.clientBuf->data, sizeof(victorios::hal::RtcDateTime));
    vReq.label      = static_cast<uint64_t>(victorios::ipc::VfsOp::RtcWrite);
    ctx.rep.regs[0] = victorios::user::sysIpcCallFast(posixState().activeVfsEp, &vReq, &vRep) == 0LL
        ? vRep.regs[0]
        : static_cast<uint64_t>(victorios::abi::kErrIo);
}

/// @brief Open an existing POSIX shared memory object slot.
/// @param ctx Active request context.
/// @param slot Existing shared memory object slot index.
/// @param oflag POSIX open flags.
/// @satisfies VICTORIOS-SRV-POSIX-001-51
static void openExistingShm(RequestContext& ctx, int32_t slot, uint64_t oflag) noexcept
{
    if (((oflag & 0x40ULL) != 0ULL) && ((oflag & 0x80ULL) != 0ULL)) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrExist);
        return;
    }
    ShmObject& obj = posixState().shm[static_cast<size_t>(slot)];
    if (!victorios::sys::checkFileAccess(
            ctx.proc->creds, obj.mode, obj.uid, obj.gid, victorios::sys::shmOpenAccessMask(oflag))) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrPermission);
        return;
    }
    ++obj.refs;
    if ((oflag & 0x200ULL) != 0ULL) {
        if ((obj.virtBacking != 0ULL) && (obj.sizeBytes > 0ULL)) {
            const uint64_t oldSafe = obj.sizeBytes < obj.allocBytes ? obj.sizeBytes : obj.allocBytes;
            uint8_t* base          = __builtin_bit_cast(uint8_t*, static_cast<uintptr_t>(obj.virtBacking));
            for (uint64_t i = 0ULL; i < oldSafe; ++i)
                base[i] = 0U;
        }
        obj.sizeBytes = 0ULL;
    }
    const int32_t fd = ctx.proc->fds.allocate(
        victorios::sys::FdEntry { victorios::sys::FdKind::Shm, slot, 0ULL, static_cast<uint32_t>(oflag), true });
    if (fd < 0) {
        --obj.refs;
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrMFile);
        return;
    }
    ctx.rep.regs[0] = static_cast<uint64_t>(fd);
}

/// @brief Create a new POSIX shared memory object slot and allocate its descriptor.
/// @param ctx Active request context.
/// @param name Validated shared memory name starting with `'/'`.
/// @param oflag POSIX open flags.
/// @param mode Requested permission bits before umask.
/// @satisfies VICTORIOS-SRV-POSIX-001-51
static void createNewShm(RequestContext& ctx, victorios::types::StringView name, uint64_t oflag, uint32_t mode) noexcept
{
    PosixServerState& st = posixState();
    int32_t freeSlot     = -1;
    for (size_t i = 0U; i < kMaxShmObjects; ++i) {
        if (!st.shm[i].used) {
            freeSlot = static_cast<int32_t>(i);
            break;
        }
    }
    if (freeSlot < 0) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrNoMem);
        return;
    }
    ShmObject& obj = st.shm[static_cast<size_t>(freeSlot)];
    obj            = ShmObject {};
    obj.used       = true;
    obj.refs       = 1U;
    obj.mode       = mode & 0x1FFU & ~ctx.proc->umask;
    obj.uid        = ctx.proc->creds.euid;
    obj.gid        = ctx.proc->creds.egid;
    copySpan(asBytePtr(obj.name), asConstBytePtr(name.data()), name.size());
    obj.name[name.size()] = '\0';
    const int32_t fd      = ctx.proc->fds.allocate(
        victorios::sys::FdEntry { victorios::sys::FdKind::Shm, freeSlot, 0ULL, static_cast<uint32_t>(oflag), true });
    if (fd < 0) {
        obj             = ShmObject {};
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrMFile);
        return;
    }
    ctx.rep.regs[0] = static_cast<uint64_t>(fd);
}

/// @brief Handle `PosixOp::ShmOpen`.
/// @param ctx Active request context.
/// @satisfies VICTORIOS-SRV-POSIX-001-51
static void handleShmOpen(RequestContext& ctx) noexcept
{
    if ((ctx.proc == nullptr) || (ctx.clientBuf == nullptr)) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrNoEnt);
        return;
    }
    const size_t nameLen                    = static_cast<size_t>(ctx.isM6Caller ? ctx.req.regs[1] : ctx.req.regs[0]);
    const uint64_t oflag                    = ctx.isM6Caller ? ctx.req.regs[2] : ctx.req.regs[1];
    const uint32_t mode                     = static_cast<uint32_t>(ctx.isM6Caller ? ctx.req.regs[3] : ctx.req.regs[2]);
    const victorios::types::StringView name = victorios::ipc::readPathFromBuffer(*ctx.clientBuf, nameLen);
    if (name.empty() || (name[0] != '/') || (name.size() >= kMaxShmNameLen)) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrInvalidArg);
        return;
    }
    const int32_t slot = findShmByName(name.data(), name.size());
    if (slot >= 0) {
        openExistingShm(ctx, slot, oflag);
        return;
    }
    if ((oflag & 0x40ULL) == 0ULL) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrNoEnt);
        return;
    }
    createNewShm(ctx, name, oflag, mode);
}

/// @brief Handle `PosixOp::ShmUnlink`.
/// @param ctx Active request context.
/// @satisfies VICTORIOS-SRV-POSIX-001-51
static void handleShmUnlink(RequestContext& ctx) noexcept
{
    if (ctx.clientBuf == nullptr) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrInvalidArg);
        return;
    }
    const size_t nameLen                    = static_cast<size_t>(ctx.isM6Caller ? ctx.req.regs[1] : ctx.req.regs[0]);
    const victorios::types::StringView name = victorios::ipc::readPathFromBuffer(*ctx.clientBuf, nameLen);
    const int32_t slot                      = findShmByName(name.data(), name.size());
    if (slot < 0) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrNoEnt);
        return;
    }
    ShmObject& obj = posixState().shm[static_cast<size_t>(slot)];
    if ((ctx.proc != nullptr)
        && !victorios::sys::checkFileAccess(
            ctx.proc->creds, obj.mode, obj.uid, obj.gid, victorios::sys::kAccessWrite)) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrPermission);
        return;
    }
    obj.unlinked = true;
    if (obj.refs == 0U) {
        freeShmBacking(static_cast<size_t>(slot));
        obj = ShmObject {};
    }
    ctx.rep.regs[0] = 0ULL;
}

/// @brief Handle `PosixOp::ShmInfo`.
/// @param ctx Active request context.
/// @satisfies VICTORIOS-SRV-POSIX-001-51
static void handleShmInfo(RequestContext& ctx) noexcept
{
    const victorios::sys::FdEntry* entry
        = ctx.proc != nullptr ? ctx.proc->fds.getConst(static_cast<int32_t>(ctx.req.regs[1])) : nullptr;
    if ((entry == nullptr) || (entry->kind != victorios::sys::FdKind::Shm)) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrInvalidArg);
        return;
    }
    const size_t slot    = static_cast<size_t>(entry->backendId);
    PosixServerState& st = posixState();
    if ((slot >= kMaxShmObjects) || !st.shm[slot].used) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrBadCap);
        return;
    }
    const uint64_t safeSize
        = st.shm[slot].sizeBytes < st.shm[slot].allocBytes ? st.shm[slot].sizeBytes : st.shm[slot].allocBytes;
    const uint64_t shmPages = (safeSize + 4095ULL) / 4096ULL;
    const uint64_t outPages = shmPages <= kMaxSharedInfoPages ? shmPages : 0ULL;
    if ((outPages != 0ULL) && (st.shm[slot].capSlot != victorios::ipc::kInvalidCapSlot)) {
        const uint32_t acc = entry->flags & 3U;
        if (acc == victorios::fs::kOpenWriteOnly) {
            ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrPermission);
            return;
        }
        if (!attachReplySharedCap(ctx.rep, st.shm[slot].capSlot, acc == victorios::fs::kOpenReadWrite)) {
            ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrBadCap);
            return;
        }
    }
    ctx.rep.regs[0] = 0ULL;
    ctx.rep.regs[1] = outPages;
    ctx.rep.regs[2] = safeSize;
}

/// @brief Read up to `allocBytes` from `vfs.elf` file `nodeIdx` into `dst`.
/// @param vfsBuf Worker-private VFS IPC buffer.
/// @param nodeIdx VFS file node identifier.
/// @param dst Mapped destination memory buffer.
/// @param allocBytes Maximum bytes to read.
/// @param outCopied Output byte count copied.
/// @return Zero on success, or negative errno.
/// @satisfies VICTORIOS-SRV-POSIX-001-51
static int64_t readVfsFileIntoBuffer(victorios::ipc::SharedIpcBuffer* vfsBuf, int32_t nodeIdx, uint8_t* dst,
    uint64_t allocBytes, uint64_t& outCopied) noexcept
{
    uint64_t copied = 0ULL;
    while (copied < allocBytes) {
        victorios::ipc::IpcMessage vReq {};
        victorios::ipc::IpcMessage vRep {};
        vReq.label   = static_cast<uint64_t>(victorios::ipc::VfsOp::Read);
        vReq.regs[0] = static_cast<uint64_t>(static_cast<int64_t>(nodeIdx));
        vReq.regs[1] = copied;
        vReq.regs[2] = allocBytes - copied;
        if (victorios::user::sysIpcCallFast(posixState().activeVfsEp, &vReq, &vRep) != 0LL)
            return victorios::abi::kErrInvalidArg;
        const int64_t n = static_cast<int64_t>(vRep.regs[0]);
        if (n <= 0LL) {
            outCopied = copied;
            return n < 0LL ? n : 0LL;
        }
        copySpan(dst + copied, vfsBuf->data, static_cast<size_t>(n));
        copied += static_cast<uint64_t>(n);
    }
    outCopied = copied;
    return 0LL;
}

/// @brief Find the first unused `FileMmapCache` slot.
/// @return Free slot index, or `-1` when the cache is full.
/// @satisfies VICTORIOS-SRV-POSIX-001-51
static int32_t findFreeFileMmapSlot() noexcept
{
    PosixServerState& st = posixState();
    for (size_t i = 0U; i < kMaxFileMmapCache; ++i) {
        if (!st.fileMmapCache[i].used)
            return static_cast<int32_t>(i);
    }
    return -1;
}

/// @brief Compute page-aligned backing size for a `FileMmap` request.
/// @param req Incoming `FileMmap` IPC request.
/// @return Page-aligned backing allocation size in bytes.
/// @satisfies VICTORIOS-SRV-POSIX-001-51
static uint64_t computeFileMmapAllocBytes(const victorios::ipc::IpcMessage& req) noexcept
{
    constexpr uint64_t kMaxFileMmapBytes = kMaxSharedInfoPages * 4096ULL;
    const uint64_t mapLen                = req.regs[3] != 0ULL ? req.regs[3] : 4096ULL;
    const uint64_t boundedLen            = mapLen <= kMaxFileMmapBytes ? mapLen : kMaxFileMmapBytes;
    const uint64_t reqEnd
        = req.regs[2] <= (kMaxFileMmapBytes - boundedLen) ? (req.regs[2] + boundedLen) : kMaxFileMmapBytes;

    const uint64_t wantBytes = reqEnd != 0ULL ? reqEnd : 4096ULL;
    return (wantBytes + 4095ULL) & ~4095ULL;
}

/// @brief Populate a fresh `FileMmapCache` entry by reading file contents from `vfs.elf`.
/// @param ctx Active request context.
/// @param pid Owning process identifier.
/// @param nodeIdx VFS file node identifier.
/// @param outCacheIdx Output cache slot index on success.
/// @return Zero on success, positive `1` for empty file, or negative errno.
/// @satisfies VICTORIOS-SRV-POSIX-001-51
static int64_t populateFileMmapCache(RequestContext& ctx, int32_t pid, int32_t nodeIdx, int32_t& outCacheIdx) noexcept
{
    const uint64_t allocBytes = computeFileMmapAllocBytes(ctx.req);
    const int64_t mapped      = victorios::user::sysVmMap(0ULL, allocBytes, 3ULL);
    if (mapped <= 0LL)
        return victorios::abi::kErrNoMem;
    uint64_t copied      = 0ULL;
    const int64_t readRc = readVfsFileIntoBuffer(
        ctx.vfsBuf, nodeIdx, __builtin_bit_cast(uint8_t*, static_cast<uintptr_t>(mapped)), allocBytes, copied);
    if ((readRc < 0LL) || (copied == 0ULL)) {
        // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best-effort resource rollback on cleanup path
        (void)victorios::user::sysVmUnmap(static_cast<uint64_t>(mapped), allocBytes);
        return readRc < 0LL ? readRc : 1LL;
    }
    const int32_t freeSlot   = findFreeFileMmapSlot();
    const uint64_t backPages = allocBytes / 4096ULL;
    const uint64_t filePages = (copied + 4095ULL) / 4096ULL;
    uint64_t reportPages     = filePages < backPages ? filePages : backPages;
    if (reportPages > kMaxSharedInfoPages)
        reportPages = kMaxSharedInfoPages;
    const uint32_t capSlot = freeSlot >= 0 ? (kFileMmapCapSlotBase + static_cast<uint32_t>(freeSlot)) : 0U;
    bool capFailed         = (freeSlot < 0);
    if (!capFailed) {
        // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best-effort resource rollback on cleanup path
        (void)victorios::user::sysCapRevoke(capSlot);
        capFailed = (victorios::user::sysVmCreateSharedCap(static_cast<uint64_t>(mapped), reportPages, capSlot) != 0LL);
    }
    if (capFailed) {
        // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best-effort resource rollback on cleanup path
        (void)victorios::user::sysVmUnmap(static_cast<uint64_t>(mapped), allocBytes);
        return victorios::abi::kErrNoMem;
    }
    posixState().fileMmapCache[static_cast<size_t>(freeSlot)]
        = FileMmapCache { true, pid, nodeIdx, static_cast<uint64_t>(mapped), allocBytes, copied, capSlot, reportPages };
    outCacheIdx = freeSlot;
    return 0LL;
}

/// @brief Handle `PosixOp::FileMmap`.
/// @param ctx Active request context.
/// @satisfies VICTORIOS-SRV-POSIX-001-51
static void handleFileMmap(RequestContext& ctx) noexcept
{
    const victorios::sys::FdEntry* entry
        = ctx.proc != nullptr ? ctx.proc->fds.getConst(static_cast<int32_t>(ctx.req.regs[1])) : nullptr;
    if ((entry == nullptr) || (entry->kind != victorios::sys::FdKind::VfsFile) || (ctx.vfsBuf == nullptr)) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrInvalidArg);
        return;
    }
    const int32_t pid     = ctx.proc->pid;
    const int32_t nodeIdx = entry->backendId;
    int32_t cacheIdx      = findFileMmapCache(pid, nodeIdx);
    if (cacheIdx < 0) {
        const int64_t rc = populateFileMmapCache(ctx, pid, nodeIdx, cacheIdx);
        if (rc != 0LL) {
            ctx.rep.regs[0] = rc > 0LL ? 0ULL : static_cast<uint64_t>(rc);
            ctx.rep.regs[1] = 0ULL;
            ctx.rep.regs[2] = 0ULL;
            ctx.rep.regs[3] = 0ULL;
            return;
        }
    }
    const FileMmapCache& cache = posixState().fileMmapCache[static_cast<size_t>(cacheIdx)];
    const uint32_t acc         = entry->flags & 3U;
    if (acc == victorios::fs::kOpenWriteOnly) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrPermission);
        return;
    }
    if (!attachReplySharedCap(ctx.rep, cache.capSlot, acc == victorios::fs::kOpenReadWrite)) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrBadCap);
        return;
    }
    ctx.rep.regs[0] = 0ULL;
    ctx.rep.regs[1] = cache.reportPages;
    ctx.rep.regs[2] = cache.allocBytes;
    ctx.rep.regs[3] = cache.fileBytes;
}

/// @brief Handle `PosixOp::SetWallClock`.
/// @param ctx Active request context.
/// @satisfies VICTORIOS-SRV-POSIX-001-52
static void handleSetWallClock(RequestContext& ctx) noexcept
{
    if (!ctx.proc->creds.isRoot()) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrPerm);
        return;
    }
    ctx.rep.regs[0] = static_cast<uint64_t>(
        victorios::user::sysSetWallClock(static_cast<int64_t>(ctx.req.regs[1]), static_cast<int64_t>(ctx.req.regs[2])));
}

/// @brief Handle `PosixOp::Shutdown`.
/// @param ctx Active request context.
/// @satisfies VICTORIOS-SRV-POSIX-001-52
static void handleShutdown(RequestContext& ctx) noexcept
{
    shutdownSvcServer();
    PosixServerState& st = posixState();
    victorios::ipc::IpcMessage iReq {};
    victorios::ipc::IpcMessage iRep {};
    iReq.label = 0x1103ULL;
    // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best-effort IPC or syscall status ignored
    (void)victorios::user::sysIpcCallFast(7U, &iReq, &iRep);
    victorios::ipc::IpcMessage vReq {};
    victorios::ipc::IpcMessage vRep {};
    vReq.label = static_cast<uint64_t>(victorios::ipc::VfsOp::Shutdown);
    // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best-effort IPC or syscall status ignored
    (void)victorios::user::sysIpcCallFast(st.activeVfsEp, &vReq, &vRep);
    victorios::ipc::IpcMessage nReq {};
    victorios::ipc::IpcMessage nRep {};
    nReq.label = static_cast<uint64_t>(victorios::ipc::NetOp::ServerShutdown);
    // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best-effort IPC or syscall status ignored
    (void)victorios::user::sysIpcCallFast(st.activeNetEp, &nReq, &nRep);
    ctx.rep.regs[0] = 0ULL;
    // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best-effort notification or hardware register write
    (void)victorios::user::sysIpcReply(&ctx.rep);
    victorios::user::sysExit(0LL);
}

/// @brief Dispatch shared memory, file mmap, clock, and shutdown operations.
/// @satisfies VICTORIOS-SRV-POSIX-001-52
bool dispatchProcFsMiscOp(victorios::ipc::PosixOp op, RequestContext& ctx) noexcept
{
    static constexpr PosixOpRoute kRoutes[] = {
        { victorios::ipc::PosixOp::RtcTime, &handleRtcTime },
        { victorios::ipc::PosixOp::ShmOpen, &handleShmOpen },
        { victorios::ipc::PosixOp::ShmUnlink, &handleShmUnlink },
        { victorios::ipc::PosixOp::ShmInfo, &handleShmInfo },
        { victorios::ipc::PosixOp::FileMmap, &handleFileMmap },
        { victorios::ipc::PosixOp::SetWallClock, &handleSetWallClock },
        { victorios::ipc::PosixOp::Shutdown, &handleShutdown },
    };
    return dispatchOpTable(op, ctx, kRoutes, sizeof(kRoutes) / sizeof(kRoutes[0]));
}
