#include "PosixInternal.hpp"

/// @brief Child reaping, process-group, session, and inter-process signal handlers.
/// @brief Infer the fatal signal number from a child's pending signal mask.
/// @param pendingSignals Bitmask of pending signals.
/// @return Fatal signal number, defaulting to `SIGABRT` (`6`).
/// @satisfies VICTORIOS-SRV-POSIX-001-61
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

/// @brief Poll running children for kernel-reported exit transitions.
/// @satisfies VICTORIOS-SRV-POSIX-001-61
void pollRunningChildrenExit(int32_t parentPid, bool releaseBackendRefs) noexcept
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

/// @brief Handle POSIX `waitpid`.
/// @satisfies VICTORIOS-SRV-POSIX-001-61
void handleWaitPid(RequestContext& ctx) noexcept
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
/// @satisfies VICTORIOS-SRV-POSIX-001-61
static bool isStopOrContSignal(uint32_t sig) noexcept
{
    return (sig == 18U) || (sig == 19U) || (sig == 20U) || (sig == 21U) || (sig == 22U);
}

/// @brief Deliver `sig` to `targetProc` in both kernel and `ProcessTable`.
/// @param targetProc Running target process entry.
/// @param sig Non-zero POSIX signal number.
/// @param releaseBackendRefs True to tear down backend references on `SIGKILL`.
/// @return Zero on success, or negative errno.
/// @satisfies VICTORIOS-SRV-POSIX-001-23
static int64_t deliverSignalToProc(
    victorios::sys::ProcessEntry& targetProc, uint32_t sig, bool releaseBackendRefs) noexcept
{
    const int32_t pid = targetProc.pid;
    if (targetProc.kernelTid != 0ULL)
        // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best-effort signal or scheduler notification
        (void)victorios::user::sysKillTid(targetProc.kernelTid, sig);
    if (sig == victorios::sys::kSigKill)
        teardownProcessResources(targetProc, releaseBackendRefs);
    return sig < 32U ? posixState().procs.sendSignal(pid, sig) : 0LL;
}

/// @brief Deliver a signal to a single target process identifier (`targetPid > 0`).
/// @param ctx Active request context.
/// @param targetPid Positive target process identifier.
/// @param sig Validated POSIX signal number.
/// @satisfies VICTORIOS-SRV-POSIX-001-23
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
            // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best-effort signal or scheduler notification
            (void)victorios::user::sysSigQueue(
                parent->kernelTid, victorios::sys::kSigChld, cldCode, static_cast<uint32_t>(targetPid));
        }
    }
}

/// @brief Check whether a running process matches a process-group or broadcast kill selector.
/// @param target Candidate process entry.
/// @param groupSel `-1` for broadcast excluding process `1`, or target process group identifier.
/// @return True when `target` is selected.
/// @satisfies VICTORIOS-SRV-POSIX-001-23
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
/// @satisfies VICTORIOS-SRV-POSIX-001-23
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
            // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best-effort signal or scheduler notification
            (void)deliverSignalToProc(*target, sig, ctx.isM6Caller);
    }
    ctx.rep.regs[0] = !found ? static_cast<uint64_t>(victorios::abi::kErrSrch)
                             : (denied ? static_cast<uint64_t>(victorios::abi::kErrPerm) : 0ULL);
}

/// @brief Handle POSIX `kill`.
/// @satisfies VICTORIOS-SRV-POSIX-001-23
void handleKill(RequestContext& ctx) noexcept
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

/// @brief Handle POSIX `sigqueue`.
/// @satisfies VICTORIOS-SRV-POSIX-001-23
void handleSigQueueVal(RequestContext& ctx) noexcept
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

/// @brief Handle `SA_NOCLDWAIT` update.
/// @satisfies VICTORIOS-SRV-POSIX-001-75
void handleSetNoCldWait(RequestContext& ctx) noexcept
{
    if (ctx.proc != nullptr)
        ctx.proc->noCldWait = (ctx.req.regs[1] != 0ULL);
    ctx.rep.regs[0] = 0ULL;
}

/// @brief Handle process exit notification.
/// @satisfies VICTORIOS-SRV-POSIX-001-75
void handleExitProc(RequestContext& ctx) noexcept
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

/// @brief Handle POSIX `getpid`.
/// @satisfies VICTORIOS-SRV-POSIX-001-75
void handleGetPid(RequestContext& ctx) noexcept
{
    ctx.rep.regs[0]
        = ctx.proc != nullptr ? static_cast<uint64_t>(ctx.proc->pid) : static_cast<uint64_t>(victorios::abi::kErrNoEnt);
}

/// @brief Handle POSIX `getppid`.
/// @satisfies VICTORIOS-SRV-POSIX-001-75
void handleGetPpid(RequestContext& ctx) noexcept
{
    ctx.rep.regs[0] = ctx.proc != nullptr ? static_cast<uint64_t>(ctx.proc->ppid)
                                          : static_cast<uint64_t>(victorios::abi::kErrNoEnt);
}

/// @brief Handle kernel-reported child reap status.
/// @satisfies VICTORIOS-SRV-POSIX-001-70
void handleReportReaped(RequestContext& ctx) noexcept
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

/// @brief Handle POSIX `setpgid`.
/// @satisfies VICTORIOS-SRV-POSIX-001-70
void handleSetPgid(RequestContext& ctx) noexcept
{
    if (ctx.proc == nullptr) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrNoEnt);
        return;
    }
    const int32_t pid  = static_cast<int32_t>(ctx.isM6Caller ? ctx.req.regs[1] : ctx.req.regs[0]);
    const int32_t pgid = static_cast<int32_t>(ctx.isM6Caller ? ctx.req.regs[2] : ctx.req.regs[1]);
    ctx.rep.regs[0]    = static_cast<uint64_t>(posixState().procs.setPgid(pid, pgid, ctx.proc->pid));
}

/// @brief Handle POSIX `getpgid`.
/// @satisfies VICTORIOS-SRV-POSIX-001-70
void handleGetPgid(RequestContext& ctx) noexcept
{
    if (ctx.proc == nullptr) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrNoEnt);
        return;
    }
    const int32_t pid = static_cast<int32_t>(ctx.isM6Caller ? ctx.req.regs[1] : ctx.req.regs[0]);
    ctx.rep.regs[0]   = static_cast<uint64_t>(posixState().procs.getPgidOf(pid, ctx.proc->pid));
}

/// @brief Handle POSIX `setsid`.
/// @satisfies VICTORIOS-SRV-POSIX-001-70
void handleSetSid(RequestContext& ctx) noexcept
{
    if (ctx.proc == nullptr) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrNoEnt);
        return;
    }
    ctx.rep.regs[0] = static_cast<uint64_t>(posixState().procs.setSid(ctx.proc->pid));
}

/// @brief Handle POSIX `getsid`.
/// @satisfies VICTORIOS-SRV-POSIX-001-70
void handleGetSid(RequestContext& ctx) noexcept
{
    if (ctx.proc == nullptr) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrNoEnt);
        return;
    }
    const int32_t pid = static_cast<int32_t>(ctx.isM6Caller ? ctx.req.regs[1] : ctx.req.regs[0]);
    ctx.rep.regs[0]   = static_cast<uint64_t>(posixState().procs.getSidOf(pid, ctx.proc->pid));
}

/// @brief Handle POSIX `getrusage`.
/// @satisfies VICTORIOS-SRV-POSIX-001-71
void handleGetRusage(RequestContext& ctx) noexcept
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
