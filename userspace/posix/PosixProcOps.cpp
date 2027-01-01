#include "PosixInternal.hpp"

/// @brief Check whether the caller has reached its `RLIMIT_NPROC` process quota.
/// @param proc Calling process entry.
/// @return True when spawning one more process exceeds `RLIMIT_NPROC`.
/// @satisfies VICTORIOS-SRV-POSIX-001-17
static bool exceedsNprocLimit(const victorios::sys::ProcessEntry& proc) noexcept
{
    const uint64_t nprocLimit = proc.rlimCur[victorios::sys::kRlimitNProc];
    if (nprocLimit == victorios::sys::kRlimInfinity)
        return false;
    PosixServerState& st = posixState();
    uint64_t live        = 0ULL;
    for (size_t idx = 0U; idx < victorios::sys::kMaxProcesses; ++idx) {
        const victorios::sys::ProcessEntry* e = st.procs.entryAt(idx);
        if ((e != nullptr) && (e->state != victorios::sys::ProcessState::Unused) && (e->creds.uid == proc.creds.uid))
            ++live;
    }
    return live >= nprocLimit;
}

namespace victorios::posix {
/// @brief Clone sandbox rules from `parentPid` to `childPid` and synchronise with `vfs.elf`.
void cloneSandboxWithVfs(uint32_t vfsEp, int32_t parentPid, int32_t childPid) noexcept;
} // namespace victorios::posix

/// @brief Clone inherited POSIX message queue and semaphore reference counts for a forked child.
/// @param childProc Newly created child process entry.
/// @satisfies VICTORIOS-SRV-POSIX-001-17
static void cloneChildIpcRefs(victorios::sys::ProcessEntry& childProc) noexcept
{
    PosixServerState& st = posixState();
    for (size_t m = 0U; m < victorios::sys::kProcessMaxMqs; ++m) {
        const int32_t mqId = static_cast<int32_t>(m);
        if (childProc.mqOpenRefs[m] == 0U)
            continue;
        if (!st.posixMqs.isActive(mqId) || (st.posixMqs.mqGeneration(mqId) != childProc.mqOpenGen[m])
            || (st.posixMqs.mqAddRef(mqId, childProc.mqOpenRefs[m]) != 0LL)) {
            childProc.mqOpenRefs[m]   = 0U;
            childProc.mqOpenGen[m]    = 0ULL;
            childProc.mqAccessMask[m] = 0U;
        }
    }
    for (size_t s = 0U; s < victorios::sys::kProcessMaxSems; ++s) {
        const int32_t semId = static_cast<int32_t>(s);
        if (childProc.semOpenRefs[s] == 0U)
            continue;
        if (!st.posixSems.isActive(semId) || (st.posixSems.semGeneration(semId) != childProc.semOpenGen[s])
            || !(st.posixSems.semBacking(semId) != 0UL)
            || (st.posixSems.semAddRef(semId, childProc.semOpenRefs[s]) != 0LL)) {
            childProc.semOpenRefs[s] = 0U;
            childProc.semOpenGen[s]  = 0ULL;
        }
    }
}

/// @brief Handle `PosixOp::Fork`.
/// @param ctx Active request context.
/// @satisfies VICTORIOS-SRV-POSIX-001-17
static void handleFork(RequestContext& ctx) noexcept
{
    const int32_t parentPid
        = ctx.isM6Caller && (ctx.proc != nullptr) ? ctx.proc->pid : static_cast<int32_t>(ctx.req.regs[0]);
    if ((ctx.proc != nullptr) && exceedsNprocLimit(*ctx.proc)) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrAgain);
        return;
    }
    const uint64_t bindToken = ctx.isM6Caller ? nextForkBindToken() : 0ULL;
    if (ctx.isM6Caller && (bindToken == 0ULL)) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrIo);
        return;
    }
    PosixServerState& st   = posixState();
    const int32_t childPid = st.procs.forkProcess(parentPid);
    if (childPid <= 0) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrNoMem);
        return;
    }
    victorios::sys::ProcessEntry* childProc = st.procs.findProcess(childPid);
    if (childProc != nullptr) {
        (void)st.procs.setClientSlot(childPid, ctx.isM6Caller ? victorios::sys::kUnboundClientSlot : 0U);
        childProc->forkBindToken = bindToken;
        updateTablePipeRefs(childProc->fds, true);
        cloneChildIpcRefs(*childProc);
        victorios::posix::cloneSandboxWithVfs(st.activeVfsEp, parentPid, childPid);
    }
    ctx.rep.regs[0] = static_cast<uint64_t>(childPid);
    ctx.rep.regs[1] = bindToken;
}

/// @brief Check whether four captured header bytes contain the ELF magic signature.
/// @param magic Captured prefix bytes.
/// @param magicGot Number of captured prefix bytes.
/// @return True when `magic` begins with `0x7F 'E' 'L' 'F'`.
/// @satisfies VICTORIOS-SRV-POSIX-001-17
static bool hasElfMagic(const uint8_t (&magic)[4], size_t magicGot) noexcept
{
    return (magicGot == 4U) && (magic[0] == 0x7FU) && (magic[1] == 'E') && (magic[2] == 'L') && (magic[3] == 'F');
}

/// @brief Stream an open VFS executable node into `digest` and verify ELF magic.
/// @param vfsBuf Worker-private VFS IPC buffer.
/// @param execNode Open VFS file node identifier.
/// @param digest Output `SHA-256` digest on success.
/// @return True when the file is a non-empty valid ELF binary.
/// @satisfies VICTORIOS-SRV-POSIX-001-17
static bool hashOpenVfsElf(
    victorios::ipc::SharedIpcBuffer* vfsBuf, int32_t execNode, victorios::sys::Sha256Digest& digest) noexcept
{
    victorios::sys::Sha256 hasher;
    uint64_t offset = 0ULL;
    uint8_t magic[4] {};
    size_t magicGot = 0U;
    bool readOk     = true;
    while (offset <= victorios::abi::kMaxExecImageBytes) {
        victorios::ipc::IpcMessage rReq {};
        victorios::ipc::IpcMessage rRep {};
        rReq.label   = static_cast<uint64_t>(victorios::ipc::VfsOp::Read);
        rReq.regs[0] = static_cast<uint64_t>(static_cast<int64_t>(execNode));
        rReq.regs[1] = offset;
        rReq.regs[2] = victorios::ipc::kIpcPayloadMax;
        if (victorios::user::sysIpcCallFast(posixState().activeVfsEp, &rReq, &rRep) != 0LL) {
            readOk = false;
            break;
        }
        const int64_t got = static_cast<int64_t>(rRep.regs[0]);
        if (got <= 0LL) {
            readOk = (got == 0LL);
            break;
        }
        const size_t n = static_cast<size_t>(got);
        for (size_t i = 0U; (i < n) && (magicGot < 4U); ++i)
            magic[magicGot++] = vfsBuf->data[i];
        hasher.update(vfsBuf->data, n);
        offset += static_cast<uint64_t>(n);
    }
    if (!readOk || !hasElfMagic(magic, magicGot) || (offset == 0ULL))
        return false;
    hasher.finalize(digest);
    return true;
}

/// @brief Hash an authoritative VFS ELF image and arm kernel setuid/setgid verification.
/// @param ctx Active request context.
/// @param execResolved Length of resolved path inside `ctx.vfsBuf->path`.
/// @param meta Extended stat metadata of the executable.
/// @param wantsSetUid True when set-user-ID bit requires elevation.
/// @param wantsSetGid True when set-group-ID bit requires elevation.
/// @satisfies VICTORIOS-SRV-POSIX-001-17
static void armPendingSetIdExec(RequestContext& ctx, size_t execResolved, const victorios::ipc::StatExtMeta& meta,
    bool wantsSetUid, bool wantsSetGid) noexcept
{
    PosixServerState& st             = posixState();
    st.hasLastVfsCreds[ctx.workerId] = false;
    victorios::sys::writeCallerCreds(*ctx.vfsBuf, victorios::sys::kRootCreds);
    victorios::ipc::IpcMessage oReq {};
    victorios::ipc::IpcMessage oRep {};
    oReq.label   = static_cast<uint64_t>(victorios::ipc::VfsOp::Open);
    oReq.regs[0] = static_cast<uint64_t>(execResolved);
    if ((victorios::user::sysIpcCallFast(st.activeVfsEp, &oReq, &oRep) != 0LL)
        || (static_cast<int64_t>(oRep.regs[0]) != 0LL)) {
        st.hasLastVfsCreds[ctx.workerId] = false;
        syncVfsCallerCreds(ctx.workerId, *ctx.vfsBuf, ctx.proc->creds);
        return;
    }
    const int32_t execNode = static_cast<int32_t>(oRep.regs[1]);
    victorios::sys::Sha256Digest digest {};
    const bool hashed = hashOpenVfsElf(ctx.vfsBuf, execNode, digest);
    victorios::ipc::IpcMessage cReq {};
    victorios::ipc::IpcMessage cRep {};
    cReq.label   = static_cast<uint64_t>(victorios::ipc::VfsOp::Close);
    cReq.regs[0] = static_cast<uint64_t>(static_cast<int64_t>(execNode));
    // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best-effort IPC or syscall status ignored
    (void)victorios::user::sysIpcCallFast(st.activeVfsEp, &cReq, &cRep);
    st.hasLastVfsCreds[ctx.workerId] = false;
    syncVfsCallerCreds(ctx.workerId, *ctx.vfsBuf, ctx.proc->creds);
    if (!hashed)
        return;
    const int64_t armRc = victorios::user::rawSyscall4(static_cast<uint64_t>(victorios::abi::SyscallNumber::ExecImage),
        ctx.proc->kernelTid, UINT64_MAX, __builtin_bit_cast(uint64_t, &digest.bytes[0]), 1ULL);
    if (armRc == 0LL) {
        ctx.proc->pendingSetUidValid = wantsSetUid;
        ctx.proc->pendingSetUid      = wantsSetUid ? meta.uid : 0U;
        ctx.proc->pendingSetGidValid = wantsSetGid;
        ctx.proc->pendingSetGid      = wantsSetGid ? meta.gid : 0U;
    }
}

/// @brief Update `ctx.proc->kernelTid` from the `ExecNotify` sender metadata.
/// @param ctx Active request context.
/// @satisfies VICTORIOS-SRV-POSIX-001-17
static void updateExecKernelTid(RequestContext& ctx) noexcept
{
    if (ctx.isM6Caller) {
        if (ctx.req.senderTid != 0ULL)
            ctx.proc->kernelTid = ctx.req.senderTid;
        return;
    }
    if ((ctx.req.regs[2] != 0ULL) && ((ctx.proc->kernelTid == 0ULL) || (ctx.proc->kernelTid == ctx.req.regs[2])))
        ctx.proc->kernelTid = ctx.req.regs[2];
}

/// @brief Update process state and arm optional setuid/setgid transition after exec validation.
/// @param ctx Active request context.
/// @param execPath Raw executable path view.
/// @param execResolved Resolved path length in `ctx.vfsBuf->path`.
/// @param fileMode Mode bits of the executable.
/// @param meta Extended stat metadata of the executable.
/// @satisfies VICTORIOS-SRV-POSIX-001-17
static void commitExecTransition(RequestContext& ctx, victorios::types::StringView execPath, size_t execResolved,
    uint32_t fileMode, const victorios::ipc::StatExtMeta& meta) noexcept
{
    closeCloexecWithNotify(ctx.proc->fds);
    releaseProcIpcHandles(*ctx.proc);
    ctx.proc->hasExeced = true;
    ctx.proc->noCldWait = false;
    updateExecKernelTid(ctx);
    posixState().procs.setComm(ctx.proc->pid, execPath.data(), execPath.size());
    const bool wantsSetUid = ((fileMode & victorios::sys::kModeSetUid) != 0U)
        && ((meta.uid != ctx.proc->creds.euid) || (meta.uid != ctx.proc->creds.suid));
    const bool wantsSetGid = ((fileMode & victorios::sys::kModeSetGid) != 0U)
        && ((meta.gid != ctx.proc->creds.egid) || (meta.gid != ctx.proc->creds.sgid));
    if ((wantsSetUid || wantsSetGid) && (ctx.proc->kernelTid != 0ULL))
        armPendingSetIdExec(ctx, execResolved, meta, wantsSetUid, wantsSetGid);
    if (!ctx.proc->pendingSetUidValid)
        ctx.proc->creds.suid = ctx.proc->creds.euid;
    if (!ctx.proc->pendingSetGidValid)
        ctx.proc->creds.sgid = ctx.proc->creds.egid;
}

/// @brief Handle `PosixOp::ExecNotify`.
/// @param ctx Active request context.
/// @satisfies VICTORIOS-SRV-POSIX-001-17
static void handleExecNotify(RequestContext& ctx) noexcept
{
    ctx.proc->pendingSetUidValid = false;
    ctx.proc->pendingSetGidValid = false;
    const size_t pathLen         = static_cast<size_t>(ctx.req.regs[1]);
    if (pathLen == 0U) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrInvalidArg);
        return;
    }
    const victorios::types::StringView execPath = victorios::ipc::readPathFromBuffer(*ctx.clientBuf, pathLen);
    const size_t execResolved                   = resolveClientPathToVfs(ctx.proc, ctx.clientBuf, pathLen, ctx.vfsBuf);
    if (execResolved == 0U) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrInvalidArg);
        return;
    }
    victorios::ipc::IpcMessage sReq {};
    victorios::ipc::IpcMessage sRep {};
    sReq.label   = static_cast<uint64_t>(victorios::ipc::VfsOp::Stat);
    sReq.regs[0] = static_cast<uint64_t>(execResolved);
    if ((victorios::user::sysIpcCallFast(posixState().activeVfsEp, &sReq, &sRep) != 0LL)
        || (static_cast<int64_t>(sRep.regs[0]) != 0LL)) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrNoEnt);
        return;
    }
    const victorios::fs::NodeKind execKind = static_cast<victorios::fs::NodeKind>(sRep.regs[1] & 0xFFULL);
    const uint32_t fileMode                = static_cast<uint32_t>((sRep.regs[1] >> 16U) & 0xFFFULL);
    victorios::ipc::StatExtMeta meta {};
    copyToObject(meta, ctx.vfsBuf->data);
    if ((execKind != victorios::fs::NodeKind::File)
        || !victorios::sys::checkFileAccess(
            ctx.proc->creds, fileMode, meta.uid, meta.gid, victorios::sys::kAccessExec)) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrPermission);
        return;
    }
    commitExecTransition(ctx, execPath, execResolved, fileMode, meta);
    ctx.rep.regs[0] = 0ULL;
}

/// @brief Handle `PosixOp::Umask`.
/// @param ctx Active request context.
/// @satisfies VICTORIOS-SRV-POSIX-001-17
static void handleUmask(RequestContext& ctx) noexcept
{
    if (ctx.proc == nullptr) {
        ctx.rep.regs[0] = 0x12ULL;
        return;
    }
    const uint32_t old = ctx.proc->umask;
    if (ctx.req.regs[2] != 0ULL)
        ctx.proc->umask = static_cast<uint32_t>(ctx.req.regs[1]) & 0x1FFU;
    ctx.rep.regs[0] = static_cast<uint64_t>(old);
}

/// @brief Handle `PosixOp::GetRlimit`.
/// @param ctx Active request context.
/// @satisfies VICTORIOS-SRV-POSIX-001-53
static void handleGetRlimit(RequestContext& ctx) noexcept
{
    const size_t resIdx = static_cast<size_t>(ctx.req.regs[1]);
    if ((ctx.proc == nullptr) || (resIdx >= victorios::sys::kMaxRlimitSlots)) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrInvalidArg);
        return;
    }
    ctx.rep.regs[0] = 0ULL;
    ctx.rep.regs[1] = ctx.proc->rlimCur[resIdx];
    ctx.rep.regs[2] = ctx.proc->rlimMax[resIdx];
}

/// @brief Handle `PosixOp::SetRlimit`.
/// @param ctx Active request context.
/// @satisfies VICTORIOS-SRV-POSIX-001-53
static void handleSetRlimit(RequestContext& ctx) noexcept
{
    const size_t resIdx = static_cast<size_t>(ctx.req.regs[1]);
    if ((ctx.proc == nullptr) || (resIdx >= victorios::sys::kMaxRlimitSlots)) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrInvalidArg);
        return;
    }
    if (!victorios::sys::canUpdateRlimit(
            ctx.req.regs[2], ctx.req.regs[3], ctx.proc->rlimMax[resIdx], ctx.proc->creds.isRoot())) {
        ctx.rep.regs[0] = static_cast<uint64_t>(
            ctx.req.regs[2] > ctx.req.regs[3] ? victorios::abi::kErrInvalidArg : victorios::abi::kErrPerm);
        return;
    }
    ctx.proc->rlimCur[resIdx] = ctx.req.regs[2];
    ctx.proc->rlimMax[resIdx] = ctx.req.regs[3];
    if ((ctx.proc->kernelTid != 0ULL) && (resIdx == 9U)) {
        // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best-effort IPC or syscall status ignored
        (void)victorios::user::rawSyscall3(static_cast<uint64_t>(victorios::abi::SyscallNumber::SetRlimitAs),
            ctx.req.regs[2], ctx.req.regs[3], ctx.proc->kernelTid);
    }
    if ((ctx.proc->kernelTid != 0ULL) && (resIdx == 8U)) {
        // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best-effort IPC or syscall status ignored
        (void)victorios::user::rawSyscall3(static_cast<uint64_t>(victorios::abi::SyscallNumber::SetRlimitMemlock),
            ctx.req.regs[2], ctx.req.regs[3], ctx.proc->kernelTid);
    }
    ctx.rep.regs[0] = 0ULL;
}

/// @brief Handle `PosixOp::GetPriority`.
/// @param ctx Active request context.
/// @satisfies VICTORIOS-SRV-POSIX-001-53
static void handleGetPriority(RequestContext& ctx) noexcept
{
    const int32_t who                    = static_cast<int32_t>(ctx.req.regs[2]);
    victorios::sys::ProcessEntry* target = (who == 0) ? ctx.proc : posixState().procs.findProcess(who);
    if (target == nullptr) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrSrch);
        return;
    }
    ctx.rep.regs[0] = 0ULL;
    ctx.rep.regs[1] = static_cast<uint64_t>(static_cast<int64_t>(target->niceValue));
}

/// @brief Handle `PosixOp::SetPriority`.
/// @param ctx Active request context.
/// @satisfies VICTORIOS-SRV-POSIX-001-53
static void handleSetPriority(RequestContext& ctx) noexcept
{
    const int32_t who                    = static_cast<int32_t>(ctx.req.regs[2]);
    victorios::sys::ProcessEntry* target = (who == 0) ? ctx.proc : posixState().procs.findProcess(who);
    if (target == nullptr) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrSrch);
        return;
    }
    if ((target != ctx.proc) && !ctx.proc->creds.isRoot() && (ctx.proc->creds.euid != target->creds.uid)
        && (ctx.proc->creds.uid != target->creds.uid)) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrPerm);
        return;
    }
    int32_t val = static_cast<int32_t>(static_cast<int64_t>(ctx.req.regs[3]));
    if (val < -20)
        val = -20;
    if (val > 19)
        val = 19;
    if (!ctx.proc->creds.isRoot() && (val < target->niceValue)) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrPerm);
        return;
    }
    target->niceValue = val;
    ctx.rep.regs[0]   = 0ULL;
}

/// @brief Handle `PosixOp::GetScheduler`.
/// @param ctx Active request context.
/// @satisfies VICTORIOS-SRV-POSIX-001-53
static void handleGetScheduler(RequestContext& ctx) noexcept
{
    const int32_t pidArg                 = static_cast<int32_t>(ctx.req.regs[1]);
    victorios::sys::ProcessEntry* target = (pidArg == 0) ? ctx.proc : posixState().procs.findProcess(pidArg);
    if (target == nullptr) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrSrch);
        return;
    }
    ctx.rep.regs[0] = static_cast<uint64_t>(static_cast<int64_t>(target->schedPolicy));
}

/// @brief Check whether `caller` can modify scheduling attributes of `target`.
/// @param caller Calling process entry.
/// @param target Target process entry.
/// @return True when caller is self, root, or shares user identifier with `target`.
/// @satisfies VICTORIOS-SRV-POSIX-001-53
static bool canModifySchedTarget(
    const victorios::sys::ProcessEntry* caller, const victorios::sys::ProcessEntry* target) noexcept
{
    return (target == caller) || caller->creds.isRoot() || (caller->creds.euid == target->creds.uid)
        || (caller->creds.uid == target->creds.uid);
}

/// @brief Check whether `policy` is a recognised POSIX scheduling policy value.
/// @param policy Candidate scheduling policy integer.
/// @return True for `SCHED_OTHER`, `SCHED_FIFO`, `SCHED_RR`, or `SCHED_SPORADIC`.
/// @satisfies VICTORIOS-SRV-POSIX-001-53
static bool isKnownSchedPolicy(int32_t policy) noexcept
{
    return (policy == 0) || (policy == 1) || (policy == 2) || (policy == 4);
}

/// @brief Handle `PosixOp::SetScheduler`.
/// @param ctx Active request context.
/// @satisfies VICTORIOS-SRV-POSIX-001-53
static void handleSetScheduler(RequestContext& ctx) noexcept
{
    const int32_t pidArg                 = static_cast<int32_t>(ctx.req.regs[1]);
    victorios::sys::ProcessEntry* target = (pidArg == 0) ? ctx.proc : posixState().procs.findProcess(pidArg);
    if (target == nullptr) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrSrch);
        return;
    }
    const int32_t policy = static_cast<int32_t>(ctx.req.regs[2]);
    const int32_t prio   = static_cast<int32_t>(static_cast<int64_t>(ctx.req.regs[3]));
    if (!isKnownSchedPolicy(policy) || (prio < 0) || (prio > 99)) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrInvalidArg);
        return;
    }
    if (!canModifySchedTarget(ctx.proc, target)
        || !victorios::sys::isValidSchedulerPolicy(static_cast<uint32_t>(policy), ctx.proc->creds.isRoot())) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrPerm);
        return;
    }
    target->schedPolicy   = policy;
    target->schedPriority = prio;
    if (target->kernelTid != 0ULL) {
        // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best-effort IPC or syscall status ignored
        (void)victorios::user::rawSyscall3(static_cast<uint64_t>(victorios::abi::SyscallNumber::SchedSetPolicy),
            target->kernelTid, static_cast<uint64_t>(policy), static_cast<uint64_t>(prio));
    }
    ctx.rep.regs[0] = 0ULL;
}

/// @brief Handle `PosixOp::GetParam`.
/// @param ctx Active request context.
/// @satisfies VICTORIOS-SRV-POSIX-001-53
static void handleGetParam(RequestContext& ctx) noexcept
{
    const int32_t pidArg                 = static_cast<int32_t>(ctx.req.regs[1]);
    victorios::sys::ProcessEntry* target = (pidArg == 0) ? ctx.proc : posixState().procs.findProcess(pidArg);
    if (target == nullptr) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrSrch);
        return;
    }
    ctx.rep.regs[0] = 0ULL;
    ctx.rep.regs[1] = static_cast<uint64_t>(static_cast<int64_t>(target->schedPriority));
}

/// @brief Handle `PosixOp::SetParam`.
/// @param ctx Active request context.
/// @satisfies VICTORIOS-SRV-POSIX-001-53
static void handleSetParam(RequestContext& ctx) noexcept
{
    const int32_t pidArg                 = static_cast<int32_t>(ctx.req.regs[1]);
    victorios::sys::ProcessEntry* target = (pidArg == 0) ? ctx.proc : posixState().procs.findProcess(pidArg);
    if (target == nullptr) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrSrch);
        return;
    }
    const int32_t prio = static_cast<int32_t>(static_cast<int64_t>(ctx.req.regs[2]));
    if ((prio < 0) || (prio > 99)) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrInvalidArg);
        return;
    }
    if (!canModifySchedTarget(ctx.proc, target) || ((target->schedPolicy != 0) && !ctx.proc->creds.isRoot())) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrPerm);
        return;
    }
    target->schedPriority = prio;
    if (target->kernelTid != 0ULL) {
        // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best-effort IPC or syscall status ignored
        (void)victorios::user::rawSyscall3(static_cast<uint64_t>(victorios::abi::SyscallNumber::SchedSetPolicy),
            target->kernelTid, static_cast<uint64_t>(target->schedPolicy), static_cast<uint64_t>(prio));
    }
    ctx.rep.regs[0] = 0ULL;
}

/// @brief Check whether another running process already owns kernel thread `tid`.
/// @param target Process entry being bound.
/// @param tid Candidate kernel thread identifier.
/// @return True when `tid` conflicts with another running process or `target`'s existing thread identifier.
/// @satisfies VICTORIOS-SRV-POSIX-001-54
static bool hasTidConflict(const victorios::sys::ProcessEntry* target, uint64_t tid) noexcept
{
    if ((target->kernelTid != 0ULL) && (target->kernelTid != tid))
        return true;
    PosixServerState& st = posixState();
    for (size_t i = 0U; i < victorios::sys::kMaxProcesses; ++i) {
        const victorios::sys::ProcessEntry* other = st.procs.entryAt(i);
        if ((other != nullptr) && (other != target) && (other->state == victorios::sys::ProcessState::Running)
            && (other->kernelTid == tid))
            return true;
    }
    return false;
}

/// @brief Bind an unbound forked child's client slot and kernel thread identifier.
/// @param ctx Active request context.
/// @satisfies VICTORIOS-SRV-POSIX-001-54
static void registerUnboundForkChild(RequestContext& ctx) noexcept
{
    const uint64_t requestedTid = ctx.req.regs[1];
    const int32_t targetPid     = static_cast<int32_t>(ctx.req.regs[2]);
    const uint64_t bindToken    = ctx.req.regs[3];
    const uint64_t authTid      = ctx.req.senderTgid != 0ULL ? ctx.req.senderTgid : ctx.req.senderTid;
    if ((authTid == 0ULL) || ((requestedTid != 0ULL) && (requestedTid != authTid))) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrPerm);
        return;
    }
    PosixServerState& st                 = posixState();
    victorios::sys::ProcessEntry* target = st.procs.findProcess(targetPid);
    if ((target == nullptr) || (target->state != victorios::sys::ProcessState::Running)
        || (target->clientSlot != victorios::sys::kUnboundClientSlot) || (target->forkBindToken == 0ULL)
        || (target->forkBindToken != bindToken) || hasTidConflict(target, authTid)) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrPerm);
        return;
    }
    (void)st.procs.setClientSlot(targetPid, static_cast<uint32_t>(ctx.req.badge - 0x100ULL));
    target->kernelTid     = authTid;
    target->forkBindToken = 0ULL;
    ctx.rep.regs[0]       = 0ULL;
}

/// @brief Verify Milestone 6 (`M6`) caller authorisation for binding `requestedTid` onto `target`.
/// @param ctx Active request context.
/// @param target Target process entry.
/// @param requestedTid Requested kernel thread identifier.
/// @param bindToken Fork bind authentication token.
/// @return True when `M6` binding rules allow the registration.
/// @satisfies VICTORIOS-SRV-POSIX-001-54
static bool authoriseM6ExplicitTid(const RequestContext& ctx, const victorios::sys::ProcessEntry* target,
    uint64_t requestedTid, uint64_t bindToken) noexcept
{
    if (target == ctx.proc) {
        const uint64_t authTid = ctx.req.senderTgid != 0ULL ? ctx.req.senderTgid : ctx.req.senderTid;
        return (authTid != 0ULL) && (requestedTid == authTid);
    }
    return (target->clientSlot == victorios::sys::kUnboundClientSlot) && (target->forkBindToken != 0ULL)
        && (target->forkBindToken == bindToken) && (ctx.req.senderTid != 0ULL)
        && (victorios::user::sysQueryParentTid(requestedTid) == static_cast<int64_t>(ctx.req.senderTid));
}

/// @brief Register a kernel thread identifier for an explicit target process (`targetPid != 0`).
/// @param ctx Active request context.
/// @satisfies VICTORIOS-SRV-POSIX-001-54
static void registerExplicitTargetTid(RequestContext& ctx) noexcept
{
    const uint64_t requestedTid = ctx.req.regs[1];
    if (requestedTid == 0ULL) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrInvalidArg);
        return;
    }
    victorios::sys::ProcessEntry* target = posixState().procs.findProcess(static_cast<int32_t>(ctx.req.regs[2]));
    if ((target == nullptr) || (target->state != victorios::sys::ProcessState::Running)
        || ((target != ctx.proc) && (target->ppid != ctx.proc->pid))) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrPerm);
        return;
    }
    if (ctx.isM6Caller && !authoriseM6ExplicitTid(ctx, target, requestedTid, ctx.req.regs[3])) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrPerm);
        return;
    }
    if (hasTidConflict(target, requestedTid)) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrPerm);
        return;
    }
    target->kernelTid = requestedTid;
    ctx.rep.regs[0]   = 0ULL;
}

/// @brief Apply or discard pending setuid/setgid credentials after kernel exec verification.
/// @param proc Active process entry.
/// @satisfies VICTORIOS-SRV-POSIX-001-54
static void resolvePendingSetIdCreds(victorios::sys::ProcessEntry& proc) noexcept
{
    if (!proc.pendingSetUidValid && !proc.pendingSetGidValid)
        return;
    const int64_t verified = victorios::user::rawSyscall4(
        static_cast<uint64_t>(victorios::abi::SyscallNumber::ExecImage), proc.kernelTid, UINT64_MAX - 1ULL, 0ULL, 0ULL);
    if (verified == 1LL) {
        if (proc.pendingSetUidValid) {
            proc.creds.euid = proc.pendingSetUid;
            proc.creds.suid = proc.pendingSetUid;
        }
        if (proc.pendingSetGidValid) {
            proc.creds.egid = proc.pendingSetGid;
            proc.creds.sgid = proc.pendingSetGid;
        }
    } else {
        proc.creds.suid = proc.creds.euid;
        proc.creds.sgid = proc.creds.egid;
    }
    proc.pendingSetUidValid = false;
    proc.pendingSetGidValid = false;
}

/// @brief Handle `PosixOp::RegisterTid`.
/// @param ctx Active request context.
/// @satisfies VICTORIOS-SRV-POSIX-001-54
static void handleRegisterTid(RequestContext& ctx) noexcept
{
    if (ctx.isM6Caller && (ctx.proc == nullptr)) {
        registerUnboundForkChild(ctx);
        return;
    }
    if (static_cast<int32_t>(ctx.req.regs[2]) != 0) {
        registerExplicitTargetTid(ctx);
        return;
    }
    const uint64_t requestedTid = ctx.req.regs[1];
    const uint64_t newTid       = ctx.isM6Caller ? ctx.req.senderTid : requestedTid;
    if ((newTid == 0ULL) || (ctx.isM6Caller && (requestedTid != 0ULL) && (requestedTid != newTid))) {
        ctx.rep.regs[0]
            = static_cast<uint64_t>(ctx.isM6Caller ? victorios::abi::kErrPerm : victorios::abi::kErrInvalidArg);
        return;
    }
    if (hasTidConflict(ctx.proc, newTid)) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrPerm);
        return;
    }
    ctx.proc->kernelTid = newTid;
    resolvePendingSetIdCreds(*ctx.proc);
    ctx.rep.regs[0] = 0ULL;
}

/// @brief Handle `PosixOp::GetCreds`.
/// @param ctx Active request context.
/// @satisfies VICTORIOS-SRV-POSIX-001-54
static void handleGetCreds(RequestContext& ctx) noexcept
{
    if (ctx.proc == nullptr) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrNoEnt);
        return;
    }
    const bool regsOnly = (ctx.isM6Caller && (ctx.req.regs[1] == 1ULL));
    if (!regsOnly) {
        if (ctx.clientBuf == nullptr) {
            ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrNoEnt);
            return;
        }
        copyFromObject(ctx.clientBuf->data, ctx.proc->creds);
    }
    ctx.rep.regs[0] = 0ULL;
    ctx.rep.regs[1] = static_cast<uint64_t>(sizeof(victorios::sys::ProcessCredentials));
    ctx.rep.regs[2] = (static_cast<uint64_t>(ctx.proc->creds.euid) << 32U) | static_cast<uint64_t>(ctx.proc->creds.uid);
    ctx.rep.regs[3] = (static_cast<uint64_t>(ctx.proc->creds.egid) << 32U) | static_cast<uint64_t>(ctx.proc->creds.gid);
}

/// @brief Handle `PosixOp::SetCreds`.
/// @param ctx Active request context.
/// @satisfies VICTORIOS-SRV-POSIX-001-54
static void handleSetCreds(RequestContext& ctx) noexcept
{
    if (ctx.proc == nullptr) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrNoEnt);
        return;
    }
    const size_t argBase                    = ctx.isM6Caller ? 1U : 0U;
    const victorios::sys::CredChange change = static_cast<victorios::sys::CredChange>(ctx.req.regs[argBase]);
    const uint32_t a                        = static_cast<uint32_t>(ctx.req.regs[argBase + 1U]);
    const uint32_t b                        = static_cast<uint32_t>(ctx.req.regs[argBase + 2U]);

    ctx.rep.regs[0] = static_cast<uint64_t>(victorios::sys::applyCredChange(ctx.proc->creds, change, a, b));
}

/// @brief Handle `PosixOp::GetGroups`.
/// @param ctx Active request context.
/// @satisfies VICTORIOS-SRV-POSIX-001-54
static void handleGetGroups(RequestContext& ctx) noexcept
{
    if ((ctx.proc == nullptr) || (ctx.clientBuf == nullptr)) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrNoEnt);
        return;
    }
    const uint32_t count
        = ctx.proc->creds.ngroups < victorios::sys::kMaxGroups ? ctx.proc->creds.ngroups : victorios::sys::kMaxGroups;
    if (count > 0U)
        __builtin_memcpy(ctx.clientBuf->data, ctx.proc->creds.groups, static_cast<size_t>(count) * sizeof(uint32_t));
    ctx.rep.regs[0] = static_cast<uint64_t>(count);
}

/// @brief Handle `PosixOp::SetGroups`.
/// @param ctx Active request context.
/// @satisfies VICTORIOS-SRV-POSIX-001-54
static void handleSetGroups(RequestContext& ctx) noexcept
{
    if ((ctx.proc == nullptr) || (ctx.clientBuf == nullptr)) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrNoEnt);
        return;
    }
    if (!ctx.proc->creds.isRoot()) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrPerm);
        return;
    }
    const uint32_t count = static_cast<uint32_t>(ctx.isM6Caller ? ctx.req.regs[1] : ctx.req.regs[0]);
    if (count > victorios::sys::kMaxGroups) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrInvalidArg);
        return;
    }
    if (count > 0U)
        __builtin_memcpy(ctx.proc->creds.groups, ctx.clientBuf->data, static_cast<size_t>(count) * sizeof(uint32_t));
    ctx.proc->creds.ngroups = count;
    ctx.rep.regs[0]         = 0ULL;
}

/// @brief Handle `PosixOp::GetHostname`.
/// @param ctx Active request context.
/// @satisfies VICTORIOS-SRV-POSIX-001-55
static void handleGetHostname(RequestContext& ctx) noexcept
{
    if (ctx.clientBuf == nullptr) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrInvalidArg);
        return;
    }
    PosixServerState& st = posixState();
    const size_t len     = boundedLength(st.hostname, sizeof(st.hostname));
    ctx.rep.regs[0]      = static_cast<uint64_t>(
        victorios::ipc::copyPathToBuffer(*ctx.clientBuf, victorios::types::StringView(st.hostname, len)));
}

/// @brief Handle `PosixOp::SetHostname`.
/// @param ctx Active request context.
/// @satisfies VICTORIOS-SRV-POSIX-001-55
static void handleSetHostname(RequestContext& ctx) noexcept
{
    if (ctx.proc == nullptr) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrNoEnt);
        return;
    }
    if (!ctx.proc->creds.isRoot()) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrPerm);
        return;
    }
    PosixServerState& st = posixState();
    const size_t len     = static_cast<size_t>(ctx.isM6Caller ? ctx.req.regs[1] : ctx.req.regs[0]);
    if ((ctx.clientBuf == nullptr) || (len == 0U) || (len >= sizeof(st.hostname))) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrInvalidArg);
        return;
    }
    const victorios::types::StringView name = victorios::ipc::readPathFromBuffer(*ctx.clientBuf, len);
    copySpan(asBytePtr(st.hostname), asConstBytePtr(name.data()), name.size());
    st.hostname[name.size()] = '\0';
    ctx.rep.regs[0]          = 0ULL;
}

/// @brief Dispatch process, signal, scheduling, and credential operations.
/// @satisfies VICTORIOS-SRV-POSIX-001-55
bool dispatchProcOp(victorios::ipc::PosixOp op, RequestContext& ctx) noexcept
{
    static constexpr PosixOpRoute kRoutes[] = {
        { victorios::ipc::PosixOp::Fork, &handleFork },
        { victorios::ipc::PosixOp::WaitPid, &handleWaitPid },
        { victorios::ipc::PosixOp::Kill, &handleKill },
        { victorios::ipc::PosixOp::SigQueueVal, &handleSigQueueVal },
        { victorios::ipc::PosixOp::SetNoCldWait, &handleSetNoCldWait },
        { victorios::ipc::PosixOp::ExitProc, &handleExitProc },
        { victorios::ipc::PosixOp::GetPid, &handleGetPid },
        { victorios::ipc::PosixOp::GetPpid, &handleGetPpid },
        { victorios::ipc::PosixOp::ExecNotify, &handleExecNotify },
        { victorios::ipc::PosixOp::ReportReaped, &handleReportReaped },
        { victorios::ipc::PosixOp::Umask, &handleUmask },
        { victorios::ipc::PosixOp::GetRlimit, &handleGetRlimit },
        { victorios::ipc::PosixOp::SetRlimit, &handleSetRlimit },
        { victorios::ipc::PosixOp::GetPriority, &handleGetPriority },
        { victorios::ipc::PosixOp::SetPriority, &handleSetPriority },
        { victorios::ipc::PosixOp::GetScheduler, &handleGetScheduler },
        { victorios::ipc::PosixOp::SetScheduler, &handleSetScheduler },
        { victorios::ipc::PosixOp::GetParam, &handleGetParam },
        { victorios::ipc::PosixOp::SetParam, &handleSetParam },
        { victorios::ipc::PosixOp::RegisterTid, &handleRegisterTid },
        { victorios::ipc::PosixOp::GetCreds, &handleGetCreds },
        { victorios::ipc::PosixOp::SetCreds, &handleSetCreds },
        { victorios::ipc::PosixOp::GetGroups, &handleGetGroups },
        { victorios::ipc::PosixOp::SetGroups, &handleSetGroups },
        { victorios::ipc::PosixOp::GetHostname, &handleGetHostname },
        { victorios::ipc::PosixOp::SetHostname, &handleSetHostname },
        { victorios::ipc::PosixOp::SetPgid, &handleSetPgid },
        { victorios::ipc::PosixOp::GetPgid, &handleGetPgid },
        { victorios::ipc::PosixOp::SetSid, &handleSetSid },
        { victorios::ipc::PosixOp::GetSid, &handleGetSid },
        { victorios::ipc::PosixOp::GetRusage, &handleGetRusage },
    };
    return dispatchOpTable(op, ctx, kRoutes, sizeof(kRoutes) / sizeof(kRoutes[0]));
}
