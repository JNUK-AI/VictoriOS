#include "PosixInternal.hpp"

/// @brief Check whether the caller has reached its `RLIMIT_NPROC` process quota.
/// @param proc Calling process entry.
/// @return True when spawning one more process exceeds `RLIMIT_NPROC`.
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

/// @brief Clone inherited POSIX message queue and semaphore reference counts for a forked child.
/// @param childProc Newly created child process entry.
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
    }
    ctx.rep.regs[0] = static_cast<uint64_t>(childPid);
    ctx.rep.regs[1] = bindToken;
}

/// @brief Infer the fatal signal number from a child's pending signal mask.
/// @param pendingSignals Bitmask of pending signals.
/// @return Fatal signal number, defaulting to `SIGABRT` (`6`).
static int32_t findFatalSignal(uint32_t pendingSignals) noexcept
{
    for (uint32_t bit = 1U; bit < 32U; ++bit) {
        if ((bit == victorios::sys::kSigChld) || (bit == 18U) || (bit == 23U) || (bit == 28U))
            continue;
        if ((pendingSignals & (1U << bit)) != 0U)
            return static_cast<int32_t>(bit);
    }
    return 6;
}

/// @brief Synchronise kernel exit state for running children of `parentPid`.
/// @param parentPid Parent process identifier.
/// @param releaseBackendRefs True to release pooled-client backend references.
static void pollRunningChildrenExit(int32_t parentPid, bool releaseBackendRefs) noexcept
{
    PosixServerState& st = posixState();
    for (size_t idx = 0U; idx < victorios::sys::kMaxProcesses; ++idx) {
        victorios::sys::ProcessEntry* child = st.procs.entryAt(idx);
        if ((child == nullptr) || (child->state != victorios::sys::ProcessState::Running) || (child->ppid != parentPid)
            || (child->kernelTid == 0ULL))
            continue;
        const int64_t q = victorios::user::sysQueryTidExit(child->kernelTid);
        if (q > 0LL) {
            teardownProcessResources(*child, releaseBackendRefs);
            (void)st.procs.markExited(child->pid, static_cast<int32_t>(q - 1LL));
        } else if (q < 0LL) {
            const int32_t fatalSig = findFatalSignal(child->pendingSignals);
            teardownProcessResources(*child, releaseBackendRefs);
            (void)st.procs.markExited(child->pid, 128 + fatalSig);
        }
        // else: intentionally unhandled
    }
}

/// @brief Handle `PosixOp::WaitPid`.
/// @param ctx Active request context.
static void handleWaitPid(RequestContext& ctx) noexcept
{
    PosixServerState& st = posixState();
    const int32_t parentPid
        = ctx.isM6Caller && (ctx.proc != nullptr) ? ctx.proc->pid : static_cast<int32_t>(ctx.req.regs[0]);
    pollRunningChildrenExit(parentPid, ctx.isM6Caller);
    int32_t status   = 0;
    const int32_t rc = st.procs.waitChild(
        parentPid, static_cast<int32_t>(ctx.req.regs[1]), status, static_cast<uint32_t>(ctx.req.regs[2]));
    ctx.rep.regs[0] = static_cast<uint64_t>(static_cast<int64_t>(rc));
    ctx.rep.regs[1] = static_cast<uint64_t>(static_cast<int64_t>(status));
    ctx.rep.regs[2] = 0ULL;
    ctx.rep.regs[3] = 0ULL;
    if (rc <= 0)
        return;
    for (size_t idx = 0U; idx < victorios::sys::kMaxProcesses; ++idx) {
        const victorios::sys::ProcessEntry* done = st.procs.entryAt(idx);
        if ((done != nullptr) && (done->pid == rc)) {
            ctx.rep.regs[2] = done->exitUserTicks;
            ctx.rep.regs[3] = done->exitSysTicks;
            break;
        }
    }
}

/// @brief Return true when `sig` is a job-control stop or continue signal.
/// @param sig POSIX signal number.
/// @return True for `SIGCONT`, `SIGSTOP`, `SIGTSTP`, `SIGTTIN`, or `SIGTTOU`.
static bool isStopOrContSignal(uint32_t sig) noexcept
{
    return (sig == 18U) || (sig == 19U) || (sig == 20U) || (sig == 21U) || (sig == 22U);
}

/// @brief Deliver `sig` to `targetProc` in both kernel and `ProcessTable`.
/// @param targetProc Running target process entry.
/// @param sig Non-zero POSIX signal number.
/// @param releaseBackendRefs True to tear down backend references on `SIGKILL`.
/// @return Zero on success, or negative errno.
static int64_t deliverSignalToProc(
    victorios::sys::ProcessEntry& targetProc, uint32_t sig, bool releaseBackendRefs) noexcept
{
    const int32_t pid = targetProc.pid;
    if (targetProc.kernelTid != 0ULL)
        (void)victorios::user::sysKillTid(targetProc.kernelTid, sig);
    if (sig == victorios::sys::kSigKill)
        teardownProcessResources(targetProc, releaseBackendRefs);
    return sig < 32U ? posixState().procs.sendSignal(pid, sig) : 0LL;
}

/// @brief Deliver a signal to a single target process identifier (`targetPid > 0`).
/// @param ctx Active request context.
/// @param targetPid Positive target process identifier.
/// @param sig Validated POSIX signal number.
static void killSinglePid(RequestContext& ctx, int32_t targetPid, uint32_t sig) noexcept
{
    PosixServerState& st                     = posixState();
    victorios::sys::ProcessEntry* targetProc = st.procs.findProcess(targetPid);
    if ((targetProc == nullptr) || (targetProc->state != victorios::sys::ProcessState::Running)) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrSrch);
        return;
    }
    if (!canSendSignal(ctx.proc, *targetProc, sig)) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrPerm);
        return;
    }
    if (sig == 0U) {
        ctx.rep.regs[0] = 0ULL;
        return;
    }
    const int32_t targetPpid = targetProc->ppid;
    ctx.rep.regs[0]          = static_cast<uint64_t>(deliverSignalToProc(*targetProc, sig, ctx.isM6Caller));
    if (isStopOrContSignal(sig)) {
        victorios::sys::ProcessEntry* parent = st.procs.findProcess(targetPpid);
        if ((parent != nullptr) && (parent->state == victorios::sys::ProcessState::Running)
            && (parent->kernelTid != 0ULL)) {
            const int32_t cldCode = (sig == 18U) ? 6 : 5;
            (void)victorios::user::sysSigQueue(
                parent->kernelTid, victorios::sys::kSigChld, cldCode, static_cast<uint32_t>(targetPid));
        }
    }
}

/// @brief Check whether a running process matches a process-group or broadcast kill selector.
/// @param target Candidate process entry.
/// @param groupSel `-1` for broadcast excluding process `1`, or target process group identifier.
/// @return True when `target` is selected.
static bool matchesKillSelector(const victorios::sys::ProcessEntry* target, int32_t groupSel) noexcept
{
    if ((target == nullptr) || (target->state != victorios::sys::ProcessState::Running))
        return false;
    return groupSel == -1 ? (target->pid != 1) : (target->pgid == groupSel);
}

/// @brief Deliver a signal across a process group or broadcast selector (`targetPid <= 0`).
/// @param ctx Active request context.
/// @param groupSel `-1` for broadcast, or target process group identifier.
/// @param sig Validated POSIX signal number.
static void killProcessGroup(RequestContext& ctx, int32_t groupSel, uint32_t sig) noexcept
{
    PosixServerState& st  = posixState();
    const bool isStopCont = isStopOrContSignal(sig);
    bool found            = false;
    bool denied           = false;
    for (size_t idx = 0U; idx < victorios::sys::kMaxProcesses; ++idx) {
        victorios::sys::ProcessEntry* target = st.procs.entryAt(idx);
        if (!matchesKillSelector(target, groupSel))
            continue;
        if (!canSendSignal(ctx.proc, *target, sig)) {
            denied = true;
            continue;
        }
        found = true;
        const bool isSelf
            = (ctx.proc != nullptr) && (target->kernelTid != 0ULL) && (target->kernelTid == ctx.proc->kernelTid);
        if ((sig != 0U) && !(isStopCont && isSelf))
            (void)deliverSignalToProc(*target, sig, ctx.isM6Caller);
    }
    ctx.rep.regs[0] = !found ? static_cast<uint64_t>(victorios::abi::kErrSrch)
                             : (denied ? static_cast<uint64_t>(victorios::abi::kErrPerm) : 0ULL);
}

/// @brief Handle `PosixOp::Kill`.
/// @param ctx Active request context.
static void handleKill(RequestContext& ctx) noexcept
{
    const int32_t targetPid = static_cast<int32_t>(ctx.isM6Caller ? ctx.req.regs[1] : ctx.req.regs[0]);
    const uint32_t sig      = static_cast<uint32_t>(ctx.isM6Caller ? ctx.req.regs[2] : ctx.req.regs[1]);
    if (sig > 64U) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrInvalidArg);
        return;
    }
    if (targetPid > 0) {
        killSinglePid(ctx, targetPid, sig);
        return;
    }
    const int32_t groupSel
        = (targetPid == 0) && (ctx.proc != nullptr) ? ctx.proc->pgid : (targetPid == -1 ? -1 : -targetPid);
    killProcessGroup(ctx, groupSel, sig);
}

/// @brief Handle `PosixOp::SigQueueVal`.
/// @param ctx Active request context.
static void handleSigQueueVal(RequestContext& ctx) noexcept
{
    const int32_t targetPid = static_cast<int32_t>(ctx.req.regs[1]);
    const uint32_t sig      = static_cast<uint32_t>(ctx.req.regs[2]);
    const uint64_t value    = ctx.req.regs[3];
    victorios::sys::ProcessEntry* targetProc
        = (targetPid == 0) && (ctx.proc != nullptr) ? ctx.proc : posixState().procs.findProcess(targetPid);
    if ((targetProc == nullptr) || (targetProc->state != victorios::sys::ProcessState::Running)) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrSrch);
        return;
    }
    if (!canSendSignal(ctx.proc, *targetProc, sig)) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrPerm);
        return;
    }
    if (targetProc->kernelTid == 0ULL) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrSrch);
        return;
    }
    if (sig == 0U) {
        ctx.rep.regs[0] = 0ULL;
        return;
    }
    const int32_t callerPid = ctx.proc != nullptr ? ctx.proc->pid : 0;
    ctx.rep.regs[0]         = static_cast<uint64_t>(
        victorios::user::sysSigQueueVal(targetProc->kernelTid, sig, -1, static_cast<uint32_t>(callerPid), value));
}

/// @brief Handle `PosixOp::SetNoCldWait`.
/// @param ctx Active request context.
static void handleSetNoCldWait(RequestContext& ctx) noexcept
{
    if (ctx.proc != nullptr)
        ctx.proc->noCldWait = (ctx.req.regs[1] != 0ULL);
    ctx.rep.regs[0] = 0ULL;
}

/// @brief Handle `PosixOp::ExitProc`.
/// @param ctx Active request context.
static void handleExitProc(RequestContext& ctx) noexcept
{
    PosixServerState& st = posixState();
    victorios::sys::ProcessEntry* target
        = ctx.isM6Caller ? ctx.proc : st.procs.findProcess(static_cast<int32_t>(ctx.req.regs[0]));
    if (target == nullptr) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrNoEnt);
        return;
    }
    teardownProcessResources(*target, ctx.isM6Caller);
    target->exitUserTicks = ctx.req.regs[2];
    target->exitSysTicks  = ctx.req.regs[3];
    const bool ok         = st.procs.markExited(target->pid, static_cast<int32_t>(ctx.req.regs[1]));
    ctx.rep.regs[0]       = ok ? 0ULL : static_cast<uint64_t>(victorios::abi::kErrNoEnt);
}

/// @brief Handle `PosixOp::GetPid`.
/// @param ctx Active request context.
static void handleGetPid(RequestContext& ctx) noexcept
{
    ctx.rep.regs[0]
        = ctx.proc != nullptr ? static_cast<uint64_t>(ctx.proc->pid) : static_cast<uint64_t>(victorios::abi::kErrNoEnt);
}

/// @brief Handle `PosixOp::GetPpid`.
/// @param ctx Active request context.
static void handleGetPpid(RequestContext& ctx) noexcept
{
    ctx.rep.regs[0] = ctx.proc != nullptr ? static_cast<uint64_t>(ctx.proc->ppid)
                                          : static_cast<uint64_t>(victorios::abi::kErrNoEnt);
}

/// @brief Check whether four captured header bytes contain the ELF magic signature.
/// @param magic Captured prefix bytes.
/// @param magicGot Number of captured prefix bytes.
/// @return True when `magic` begins with `0x7F 'E' 'L' 'F'`.
static bool hasElfMagic(const uint8_t (&magic)[4], size_t magicGot) noexcept
{
    return (magicGot == 4U) && (magic[0] == 0x7FU) && (magic[1] == 'E') && (magic[2] == 'L') && (magic[3] == 'F');
}

/// @brief Stream an open VFS executable node into `digest` and verify ELF magic.
/// @param vfsBuf Worker-private VFS IPC buffer.
/// @param execNode Open VFS file node identifier.
/// @param digest Output `SHA-256` digest on success.
/// @return True when the file is a non-empty valid ELF binary.
static bool hashOpenVfsElf(
    victorios::ipc::SharedIpcBuffer* vfsBuf, int32_t execNode, victorios::sys::Sha256Digest& digest) noexcept
{
    victorios::sys::Sha256 hasher;
    uint64_t offset = 0ULL;
    uint8_t magic[4] { };
    size_t magicGot = 0U;
    bool readOk     = true;
    while (offset <= victorios::abi::kMaxExecImageBytes) {
        victorios::ipc::IpcMessage rReq { };
        victorios::ipc::IpcMessage rRep { };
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
static void armPendingSetIdExec(RequestContext& ctx, size_t execResolved, const victorios::ipc::StatExtMeta& meta,
    bool wantsSetUid, bool wantsSetGid) noexcept
{
    PosixServerState& st             = posixState();
    st.hasLastVfsCreds[ctx.workerId] = false;
    victorios::ipc::writeCallerCreds(*ctx.vfsBuf, victorios::sys::kRootCreds);
    victorios::ipc::IpcMessage oReq { };
    victorios::ipc::IpcMessage oRep { };
    oReq.label   = static_cast<uint64_t>(victorios::ipc::VfsOp::Open);
    oReq.regs[0] = static_cast<uint64_t>(execResolved);
    if ((victorios::user::sysIpcCallFast(st.activeVfsEp, &oReq, &oRep) != 0LL)
        || (static_cast<int64_t>(oRep.regs[0]) != 0LL)) {
        st.hasLastVfsCreds[ctx.workerId] = false;
        syncVfsCallerCreds(ctx.workerId, *ctx.vfsBuf, ctx.proc->creds);
        return;
    }
    const int32_t execNode = static_cast<int32_t>(oRep.regs[1]);
    victorios::sys::Sha256Digest digest { };
    const bool hashed = hashOpenVfsElf(ctx.vfsBuf, execNode, digest);
    victorios::ipc::IpcMessage cReq { };
    victorios::ipc::IpcMessage cRep { };
    cReq.label   = static_cast<uint64_t>(victorios::ipc::VfsOp::Close);
    cReq.regs[0] = static_cast<uint64_t>(static_cast<int64_t>(execNode));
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
    victorios::ipc::IpcMessage sReq { };
    victorios::ipc::IpcMessage sRep { };
    sReq.label   = static_cast<uint64_t>(victorios::ipc::VfsOp::Stat);
    sReq.regs[0] = static_cast<uint64_t>(execResolved);
    if ((victorios::user::sysIpcCallFast(posixState().activeVfsEp, &sReq, &sRep) != 0LL)
        || (static_cast<int64_t>(sRep.regs[0]) != 0LL)) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrNoEnt);
        return;
    }
    const victorios::fs::NodeKind execKind = static_cast<victorios::fs::NodeKind>(sRep.regs[1] & 0xFFULL);
    const uint32_t fileMode                = static_cast<uint32_t>((sRep.regs[1] >> 16U) & 0xFFFULL);
    victorios::ipc::StatExtMeta meta { };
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

/// @brief Handle `PosixOp::ReportReaped`.
/// @param ctx Active request context.
static void handleReportReaped(RequestContext& ctx) noexcept
{
    const uint64_t reapedTid = ctx.req.regs[1];
    const int32_t exitStatus = static_cast<int32_t>(static_cast<int64_t>(ctx.req.regs[2]));
    PosixServerState& st     = posixState();
    for (size_t idx = 0U; idx < victorios::sys::kMaxProcesses; ++idx) {
        victorios::sys::ProcessEntry* target = st.procs.entryAt(idx);
        if ((target != nullptr) && (target->state == victorios::sys::ProcessState::Running)
            && (target->kernelTid == reapedTid) && (target->ppid == ctx.proc->pid)) {
            if (victorios::user::sysQueryTidExit(reapedTid) == 0LL) {
                ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrPerm);
                return;
            }
            teardownProcessResources(*target, ctx.isM6Caller);
            (void)st.procs.markExited(target->pid, exitStatus);
            break;
        }
    }
    ctx.rep.regs[0] = 0ULL;
}

/// @brief Handle `PosixOp::Umask`.
/// @param ctx Active request context.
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
        (void)victorios::user::rawSyscall3(static_cast<uint64_t>(victorios::abi::SyscallNumber::SetRlimitAs),
            ctx.req.regs[2], ctx.req.regs[3], ctx.proc->kernelTid);
    }
    if ((ctx.proc->kernelTid != 0ULL) && (resIdx == 8U)) {
        (void)victorios::user::rawSyscall3(static_cast<uint64_t>(victorios::abi::SyscallNumber::SetRlimitMemlock),
            ctx.req.regs[2], ctx.req.regs[3], ctx.proc->kernelTid);
    }
    ctx.rep.regs[0] = 0ULL;
}

/// @brief Handle `PosixOp::GetPriority`.
/// @param ctx Active request context.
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
static bool canModifySchedTarget(
    const victorios::sys::ProcessEntry* caller, const victorios::sys::ProcessEntry* target) noexcept
{
    return (target == caller) || caller->creds.isRoot() || (caller->creds.euid == target->creds.uid)
        || (caller->creds.uid == target->creds.uid);
}

/// @brief Check whether `policy` is a recognised POSIX scheduling policy value.
/// @param policy Candidate scheduling policy integer.
/// @return True for `SCHED_OTHER`, `SCHED_FIFO`, `SCHED_RR`, or `SCHED_SPORADIC`.
static bool isKnownSchedPolicy(int32_t policy) noexcept
{
    return (policy == 0) || (policy == 1) || (policy == 2) || (policy == 4);
}

/// @brief Handle `PosixOp::SetScheduler`.
/// @param ctx Active request context.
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
        (void)victorios::user::rawSyscall3(static_cast<uint64_t>(victorios::abi::SyscallNumber::SchedSetPolicy),
            target->kernelTid, static_cast<uint64_t>(policy), static_cast<uint64_t>(prio));
    }
    ctx.rep.regs[0] = 0ULL;
}

/// @brief Handle `PosixOp::GetParam`.
/// @param ctx Active request context.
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
        (void)victorios::user::rawSyscall3(static_cast<uint64_t>(victorios::abi::SyscallNumber::SchedSetPolicy),
            target->kernelTid, static_cast<uint64_t>(target->schedPolicy), static_cast<uint64_t>(prio));
    }
    ctx.rep.regs[0] = 0ULL;
}

/// @brief Check whether another running process already owns kernel thread `tid`.
/// @param target Process entry being bound.
/// @param tid Candidate kernel thread identifier.
/// @return True when `tid` conflicts with another running process or `target`'s existing thread identifier.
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

/// @brief Handle `PosixOp::SetPgid`.
/// @param ctx Active request context.
static void handleSetPgid(RequestContext& ctx) noexcept
{
    if (ctx.proc == nullptr) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrNoEnt);
        return;
    }
    const int32_t pid  = static_cast<int32_t>(ctx.isM6Caller ? ctx.req.regs[1] : ctx.req.regs[0]);
    const int32_t pgid = static_cast<int32_t>(ctx.isM6Caller ? ctx.req.regs[2] : ctx.req.regs[1]);
    ctx.rep.regs[0]    = static_cast<uint64_t>(posixState().procs.setPgid(pid, pgid, ctx.proc->pid));
}

/// @brief Handle `PosixOp::GetPgid`.
/// @param ctx Active request context.
static void handleGetPgid(RequestContext& ctx) noexcept
{
    if (ctx.proc == nullptr) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrNoEnt);
        return;
    }
    const int32_t pid = static_cast<int32_t>(ctx.isM6Caller ? ctx.req.regs[1] : ctx.req.regs[0]);
    ctx.rep.regs[0]   = static_cast<uint64_t>(posixState().procs.getPgidOf(pid, ctx.proc->pid));
}

/// @brief Handle `PosixOp::SetSid`.
/// @param ctx Active request context.
static void handleSetSid(RequestContext& ctx) noexcept
{
    if (ctx.proc == nullptr) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrNoEnt);
        return;
    }
    ctx.rep.regs[0] = static_cast<uint64_t>(posixState().procs.setSid(ctx.proc->pid));
}

/// @brief Handle `PosixOp::GetSid`.
/// @param ctx Active request context.
static void handleGetSid(RequestContext& ctx) noexcept
{
    if (ctx.proc == nullptr) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrNoEnt);
        return;
    }
    const int32_t pid = static_cast<int32_t>(ctx.isM6Caller ? ctx.req.regs[1] : ctx.req.regs[0]);
    ctx.rep.regs[0]   = static_cast<uint64_t>(posixState().procs.getSidOf(pid, ctx.proc->pid));
}

/// @brief Handle `PosixOp::GetRusage`.
/// @param ctx Active request context.
static void handleGetRusage(RequestContext& ctx) noexcept
{
    if (ctx.proc == nullptr) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrNoEnt);
        return;
    }
    const int32_t who = static_cast<int32_t>(static_cast<int64_t>(ctx.req.regs[1]));
    if (who == -1) {
        ctx.rep.regs[0] = 0ULL;
        ctx.rep.regs[1] = ctx.proc->childUserTicks;
        ctx.rep.regs[2] = ctx.proc->childSysTicks;
    } else {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrInvalidArg);
    }
}

/// @brief Dispatch process, signal, scheduling, and credential operations.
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
