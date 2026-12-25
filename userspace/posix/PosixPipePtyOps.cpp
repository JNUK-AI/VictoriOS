#include "PosixInternal.hpp"

/// @brief Roll back partially allocated pipe descriptors on `EMFILE`.
/// @param proc Calling process entry.
/// @param pipeIdx Allocated local or VFS pipe identifier.
/// @param rfd Read descriptor number, or `-1`.
/// @param wfd Write descriptor number, or `-1`.
static void rollbackPipeAlloc(victorios::sys::ProcessEntry& proc, int32_t pipeIdx, int32_t rfd, int32_t wfd) noexcept
{
    if (rfd >= 0) {
        const victorios::sys::FdEntry* re = proc.fds.getConst(rfd);
        if (re != nullptr)
            updateVfsPipeRef(*re, false);
        (void)proc.fds.close(rfd);
    } else {
        victorios::fs::PipeBuffer* lp = getLocalPipe(pipeIdx);
        if (lp != nullptr)
            lp->closeReader();
    }
    if (wfd >= 0) {
        const victorios::sys::FdEntry* we = proc.fds.getConst(wfd);
        if (we != nullptr)
            updateVfsPipeRef(*we, false);
        (void)proc.fds.close(wfd);
    } else {
        victorios::fs::PipeBuffer* lp = getLocalPipe(pipeIdx);
        if (lp != nullptr)
            lp->closeWriter();
    }
}

/// @brief Handle `PosixOp::Pipe`.
/// @param ctx Active request context.
static void handlePipe(RequestContext& ctx) noexcept
{
    if (ctx.proc == nullptr) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrNoEnt);
        return;
    }
    if (ctx.proc->fds.openCount() + 2U > ctx.proc->rlimCur[victorios::sys::kRlimitNoFile]) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrMFile);
        return;
    }
    PosixServerState& st = posixState();
    int32_t pipeIdx      = -1;
    for (size_t i = 0U; i < kMaxPosixLocalPipes; ++i) {
        if (!st.localPipes[i].isActive()) {
            st.localPipes[i].openPair();
            pipeIdx = kLocalPipeIdBase + static_cast<int32_t>(i);
            break;
        }
    }
    if (pipeIdx < 0) {
        victorios::ipc::IpcMessage vReq { };
        victorios::ipc::IpcMessage vRep { };
        vReq.label = static_cast<uint64_t>(victorios::ipc::VfsOp::PipeCreate);
        if ((victorios::user::sysIpcCallFast(st.activeVfsEp, &vReq, &vRep) != 0LL)
            || (static_cast<int64_t>(vRep.regs[0]) != 0LL)) {
            ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrNoMem);
            return;
        }
        pipeIdx = static_cast<int32_t>(vRep.regs[1]);
    }
    const int32_t rfd = ctx.proc->fds.allocate(
        victorios::sys::FdEntry { victorios::sys::FdKind::PipeRead, pipeIdx, 0ULL, 0U, false });
    const int32_t wfd = ctx.proc->fds.allocate(
        victorios::sys::FdEntry { victorios::sys::FdKind::PipeWrite, pipeIdx, 0ULL, 1U, false });
    if ((rfd < 0) || (wfd < 0)) {
        rollbackPipeAlloc(*ctx.proc, pipeIdx, rfd, wfd);
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrMFile);
        return;
    }
    ctx.rep.regs[0] = 0ULL;
    ctx.rep.regs[1] = static_cast<uint64_t>(rfd);
    ctx.rep.regs[2] = static_cast<uint64_t>(wfd);
}

/// @brief Compute `poll` readiness events for a pipe descriptor.
/// @param ctx Active request context.
/// @param entry Pipe file descriptor entry.
static void pollPipeFd(RequestContext& ctx, const victorios::sys::FdEntry& entry) noexcept
{
    const victorios::fs::PipeBuffer* lp = getLocalPipe(entry.backendId);
    if (lp != nullptr) {
        if (!lp->isActive()) {
            ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrBadCap);
            return;
        }
        uint32_t events = 0U;
        if (entry.kind == victorios::sys::FdKind::PipeWrite) {
            if (lp->readerCount() == 0U)
                events |= 0x08U;
            else if (lp->available() < victorios::fs::kPipeCapacity)
                events |= 0x04U;
        } else {
            // else: intentionally unhandled
            if (lp->available() > 0U)
                events |= 0x01U;
            if (lp->writerCount() == 0U)
                events |= 0x10U;
        }
        ctx.rep.regs[0] = 0ULL;
        ctx.rep.regs[1] = static_cast<uint64_t>(events);
        return;
    }
    victorios::ipc::IpcMessage vReq { };
    victorios::ipc::IpcMessage vRep { };
    vReq.label   = static_cast<uint64_t>(victorios::ipc::VfsOp::PipePoll);
    vReq.regs[0] = static_cast<uint64_t>(static_cast<int64_t>(entry.backendId));
    vReq.regs[1] = (entry.kind == victorios::sys::FdKind::PipeWrite) ? 1ULL : 0ULL;
    if (victorios::user::sysIpcCallFast(posixState().activeVfsEp, &vReq, &vRep) != 0LL) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrBadCap);
        return;
    }
    ctx.rep.regs[0] = vRep.regs[0];
    ctx.rep.regs[1] = vRep.regs[1];
}

/// @brief Check whether endpoint `end` of a local `AF_UNIX` socketpair is writable.
/// @param pair Active local socketpair.
/// @param end Endpoint index (`0` or `1`).
/// @return True when writes do not block and peer remains open.
static bool isLocalUnixTxReady(const LocalUnixPair& pair, size_t end) noexcept
{
    const size_t peer                      = 1U - end;
    const victorios::fs::PipeBuffer& txBuf = (end == 0U) ? pair.aToB : pair.bToA;
    return !pair.shutWr[end] && (pair.refs[peer] > 0U) && !pair.shutRd[peer]
        && (txBuf.available() < victorios::fs::kPipeCapacity);
}

/// @brief Compute `poll` readiness bitmask for one endpoint of a local `AF_UNIX` socketpair.
/// @param pair Active local socketpair.
/// @param end Endpoint index (`0` or `1`).
/// @return Readiness event bitmask.
static uint32_t pollLocalUnixPair(const LocalUnixPair& pair, size_t end) noexcept
{
    const size_t peer                      = 1U - end;
    const victorios::fs::PipeBuffer& rxBuf = (end == 0U) ? pair.bToA : pair.aToB;
    const bool peerClosed                  = pair.refs[peer] == 0U;
    uint32_t events                        = 0U;
    if ((rxBuf.available() > 0U) || pair.shutRd[end] || peerClosed || pair.shutWr[peer])
        events |= 0x01U;
    if (isLocalUnixTxReady(pair, end))
        events |= 0x04U;
    if (peerClosed || (pair.shutWr[peer] && pair.shutRd[peer]))
        events |= 0x10U;
    return events;
}

/// @brief Compute `poll` readiness events for a socket descriptor.
/// @param ctx Active request context.
/// @param entry Socket file descriptor entry.
static void pollSocketFd(RequestContext& ctx, const victorios::sys::FdEntry& entry) noexcept
{
    size_t end                = 0U;
    const LocalUnixPair* pair = getLocalUnixPair(entry.backendId, end);
    if (pair != nullptr) {
        ctx.rep.regs[0] = 0ULL;
        ctx.rep.regs[1] = static_cast<uint64_t>(pollLocalUnixPair(*pair, end));
        return;
    }
    victorios::ipc::IpcMessage nReq { };
    victorios::ipc::IpcMessage nRep { };
    nReq.label   = static_cast<uint64_t>(victorios::ipc::NetOp::PollFd);
    nReq.regs[0] = static_cast<uint64_t>(static_cast<int64_t>(entry.backendId));
    if (victorios::user::sysIpcCallFast(posixState().activeNetEp, &nReq, &nRep) != 0LL) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrBadCap);
        return;
    }
    ctx.rep.regs[0] = nRep.regs[0];
    ctx.rep.regs[1] = nRep.regs[1];
}

/// @brief Handle `PosixOp::PollFd`.
/// @param ctx Active request context.
static void handlePollFd(RequestContext& ctx) noexcept
{
    const victorios::sys::FdEntry* entry
        = ctx.proc != nullptr ? ctx.proc->fds.getConst(static_cast<int32_t>(ctx.req.regs[1])) : nullptr;
    if (entry == nullptr) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrBadCap);
        return;
    }
    if (entry->kind == victorios::sys::FdKind::Console) {
        const int64_t ready = victorios::user::rawSyscall3(
            static_cast<uint64_t>(victorios::abi::SyscallNumber::ReadConsole), 0ULL, 0ULL, 1ULL);
        ctx.rep.regs[0] = 0ULL;
        ctx.rep.regs[1] = ready > 0LL ? 0x101ULL : 0x100ULL;
        return;
    }
    if ((entry->kind == victorios::sys::FdKind::PipeRead) || (entry->kind == victorios::sys::FdKind::PipeWrite)) {
        pollPipeFd(ctx, *entry);
        return;
    }
    if (entry->kind == victorios::sys::FdKind::Socket) {
        pollSocketFd(ctx, *entry);
        return;
    }
    if ((entry->kind == victorios::sys::FdKind::PtyMaster) || (entry->kind == victorios::sys::FdKind::PtySlave)) {
        uint32_t events      = 0U;
        PosixServerState& st = posixState();
        const int64_t rc     = (entry->kind == victorios::sys::FdKind::PtyMaster)
            ? st.ptys.pollMaster(entry->backendId, events)
            : st.ptys.pollSlave(entry->backendId, events);
        ctx.rep.regs[0]      = static_cast<uint64_t>(rc);
        ctx.rep.regs[1]      = static_cast<uint64_t>(events);
        return;
    }
    ctx.rep.regs[0] = 0ULL;
    ctx.rep.regs[1] = 0x05ULL;
}

/// @brief Handler signature for one `PtyCtlOp` sub-operation.
using PtyCtlHandler = void (*)(RequestContext&, const victorios::sys::FdEntry&) noexcept;

/// @brief Route entry pairing one `PtyCtlOp` with its handler function.
struct PtyCtlRoute {
    /// @brief Target PTY control sub-operation.
    victorios::sys::PtyCtlOp op;
    /// @brief Handler function for `op`.
    PtyCtlHandler handler;
};

/// @brief Handle `PtyCtlOp::Ptsname`.
/// @param ctx Active request context.
/// @param entry Open terminal descriptor entry.
static void handlePtyPtsname(RequestContext& ctx, const victorios::sys::FdEntry& entry) noexcept
{
    if ((entry.kind != victorios::sys::FdKind::PtyMaster) || !posixState().ptys.isActive(entry.backendId)) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrNotTty);
        return;
    }
    char pBuf[32] { };
    const size_t pLen = victorios::sys::PtyTable::formatPtsPath(entry.backendId, pBuf, sizeof(pBuf));
    if (pLen == 0U) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrInvalidArg);
        return;
    }
    copySpan(ctx.clientBuf->data, asConstBytePtr(pBuf), pLen + 1U);
    ctx.rep.regs[0] = 0ULL;
    ctx.rep.regs[1] = static_cast<uint64_t>(pLen);
}

/// @brief Handle `PtyCtlOp::Unlockpt`.
/// @param ctx Active request context.
/// @param entry Open terminal descriptor entry.
static void handlePtyUnlockpt(RequestContext& ctx, const victorios::sys::FdEntry& entry) noexcept
{
    if (entry.kind != victorios::sys::FdKind::PtyMaster) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrNotTty);
        return;
    }
    ctx.rep.regs[0] = static_cast<uint64_t>(posixState().ptys.unlock(entry.backendId));
}

/// @brief Handle `PtyCtlOp::GetPtn`.
/// @param ctx Active request context.
/// @param entry Open terminal descriptor entry.
static void handlePtyGetPtn(RequestContext& ctx, const victorios::sys::FdEntry& entry) noexcept
{
    if ((entry.kind != victorios::sys::FdKind::PtyMaster) || !posixState().ptys.isActive(entry.backendId)) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrNotTty);
        return;
    }
    ctx.rep.regs[0] = 0ULL;
    ctx.rep.regs[1] = static_cast<uint64_t>(static_cast<uint32_t>(entry.backendId));
}

/// @brief Handle `PtyCtlOp::Tcgetattr`.
/// @param ctx Active request context.
/// @param entry Open terminal descriptor entry.
static void handlePtyTcgetattr(RequestContext& ctx, const victorios::sys::FdEntry& entry) noexcept
{
    PosixServerState& st = posixState();
    victorios::sys::PtyTermios t { };
    int64_t rc = 0LL;
    if (entry.kind == victorios::sys::FdKind::Console)
        t = st.consoleTermios;
    else
        rc = st.ptys.getTermios(entry.backendId, t);
    if (rc == 0LL)
        copyFromObject(ctx.clientBuf->data, t);
    ctx.rep.regs[0] = static_cast<uint64_t>(rc);
}

/// @brief Handle `PtyCtlOp::Tcsetattr`.
/// @param ctx Active request context.
/// @param entry Open terminal descriptor entry.
static void handlePtyTcsetattr(RequestContext& ctx, const victorios::sys::FdEntry& entry) noexcept
{
    PosixServerState& st = posixState();
    victorios::sys::PtyTermios t { };
    copyToObject(t, ctx.clientBuf->data);
    if (entry.kind == victorios::sys::FdKind::Console) {
        st.consoleTermios      = t;
        const uint64_t modeCmd = (t.c_lflag & victorios::sys::kICanon) != 0U ? 3ULL : 2ULL;
        (void)victorios::user::rawSyscall3(
            static_cast<uint64_t>(victorios::abi::SyscallNumber::ReadConsole), 0ULL, 0ULL, modeCmd);
        ctx.rep.regs[0] = 0ULL;
        ctx.rep.regs[1] = 1ULL;
        return;
    }
    const bool flushIn = (ctx.req.regs[3] != 0ULL);
    ctx.rep.regs[0]    = static_cast<uint64_t>(st.ptys.setTermios(entry.backendId, t, flushIn));
    ctx.rep.regs[1]    = 0ULL;
}

/// @brief Handle `PtyCtlOp::Tcgetwinsize`.
/// @param ctx Active request context.
/// @param entry Open terminal descriptor entry.
static void handlePtyTcgetwinsize(RequestContext& ctx, const victorios::sys::FdEntry& entry) noexcept
{
    PosixServerState& st = posixState();
    victorios::sys::PtyWinsize ws { };
    int64_t rc = 0LL;
    if (entry.kind == victorios::sys::FdKind::Console)
        ws = st.consoleWinsize;
    else
        rc = st.ptys.getWinsize(entry.backendId, ws);
    if (rc == 0LL)
        copyFromObject(ctx.clientBuf->data, ws);
    ctx.rep.regs[0] = static_cast<uint64_t>(rc);
}

/// @brief Handle `PtyCtlOp::Tcsetwinsize`.
/// @param ctx Active request context.
/// @param entry Open terminal descriptor entry.
static void handlePtyTcsetwinsize(RequestContext& ctx, const victorios::sys::FdEntry& entry) noexcept
{
    PosixServerState& st = posixState();
    victorios::sys::PtyWinsize ws { };
    copyToObject(ws, ctx.clientBuf->data);
    if (entry.kind == victorios::sys::FdKind::Console) {
        st.consoleWinsize = ws;
        ctx.rep.regs[0]   = 0ULL;
        return;
    }
    const int64_t rc = st.ptys.setWinsize(entry.backendId, ws);
    if (rc == 0LL)
        deliverPtySignal(entry.backendId, st.ptys.fgPgid(entry.backendId), 28U);
    ctx.rep.regs[0] = static_cast<uint64_t>(rc);
}

/// @brief Handle `PtyCtlOp::Tiocsctty`.
/// @param ctx Active request context.
/// @param entry Open terminal descriptor entry.
static void handlePtyTiocsctty(RequestContext& ctx, const victorios::sys::FdEntry& entry) noexcept
{
    if (entry.kind == victorios::sys::FdKind::Console) {
        ctx.rep.regs[0] = 0ULL;
        return;
    }
    if (ctx.proc == nullptr) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrPerm);
        return;
    }
    PosixServerState& st = posixState();
    const int32_t curSid = st.ptys.sessionId(entry.backendId);
    if ((ctx.proc->sid != ctx.proc->pid) || ((ctx.proc->cttyPtyId >= 0) && (ctx.proc->cttyPtyId != entry.backendId))
        || ((curSid != 0) && (curSid != ctx.proc->sid) && !ctx.proc->creds.isRoot())) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrPerm);
        return;
    }
    const int64_t rc = st.ptys.setControllingSession(entry.backendId, ctx.proc->sid, ctx.proc->pgid);
    ctx.rep.regs[0]  = static_cast<uint64_t>(rc);
    if (rc == 0LL)
        ctx.proc->cttyPtyId = entry.backendId;
}

/// @brief Handle `PtyCtlOp::Tcgetpgrp`.
/// @param ctx Active request context.
/// @param entry Open terminal descriptor entry.
static void handlePtyTcgetpgrp(RequestContext& ctx, const victorios::sys::FdEntry& entry) noexcept
{
    const int32_t fallback = ctx.proc != nullptr ? ctx.proc->pid : 1;
    if (entry.kind == victorios::sys::FdKind::Console) {
        ctx.rep.regs[0] = 0ULL;
        ctx.rep.regs[1] = static_cast<uint64_t>(fallback);
        return;
    }
    const int32_t pgrp = posixState().ptys.fgPgid(entry.backendId);
    ctx.rep.regs[0]    = 0ULL;
    ctx.rep.regs[1]    = static_cast<uint64_t>(pgrp > 0 ? pgrp : fallback);
}

/// @brief Check whether any live or zombie process in session `sid` belongs to `pgrp`.
/// @param pgrp Target process group identifier.
/// @param sid Session identifier.
/// @return True when `pgrp` exists inside session `sid`.
static bool hasProcessGroupInSession(int32_t pgrp, int32_t sid) noexcept
{
    PosixServerState& st = posixState();
    for (size_t i = 0U; i < victorios::sys::kMaxProcesses; ++i) {
        const victorios::sys::ProcessEntry* p = st.procs.entryAt(i);
        if ((p != nullptr)
            && ((p->state == victorios::sys::ProcessState::Running)
                || (p->state == victorios::sys::ProcessState::Zombie))
            && (p->pgid == pgrp) && (p->sid == sid)) {
            return true;
        }
    }
    return false;
}

/// @brief Handle `PtyCtlOp::Tcsetpgrp`.
/// @param ctx Active request context.
/// @param entry Open terminal descriptor entry.
static void handlePtyTcsetpgrp(RequestContext& ctx, const victorios::sys::FdEntry& entry) noexcept
{
    if (entry.kind == victorios::sys::FdKind::Console) {
        ctx.rep.regs[0] = 0ULL;
        return;
    }
    const int32_t pgrp = static_cast<int32_t>(static_cast<int64_t>(ctx.req.regs[3]));
    if (pgrp <= 0) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrInvalidArg);
        return;
    }
    PosixServerState& st = posixState();
    const int32_t ptySid = st.ptys.sessionId(entry.backendId);
    if ((ctx.proc == nullptr) || (ptySid == 0) || (ptySid != ctx.proc->sid)) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrNotTty);
        return;
    }
    if (!hasProcessGroupInSession(pgrp, ctx.proc->sid)) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrPerm);
        return;
    }
    ctx.rep.regs[0] = static_cast<uint64_t>(st.ptys.setFgPgid(entry.backendId, pgrp));
}

/// @brief Handle `PtyCtlOp::Ttyname`.
/// @param ctx Active request context.
/// @param entry Open terminal descriptor entry.
static void handlePtyTtyname(RequestContext& ctx, const victorios::sys::FdEntry& entry) noexcept
{
    char nBuf[32] { };
    size_t nLen = 0U;
    if (entry.kind == victorios::sys::FdKind::Console) {
        victorios::sys::ProcFs::appendText(nBuf, sizeof(nBuf), nLen, "/dev/console");
    } else if (entry.kind == victorios::sys::FdKind::PtyMaster) {
        victorios::sys::ProcFs::appendText(nBuf, sizeof(nBuf), nLen, "/dev/ptmx");
    } else {
        nLen = victorios::sys::PtyTable::formatPtsPath(entry.backendId, nBuf, sizeof(nBuf));
    }
    if (nLen == 0U) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrNotTty);
        return;
    }
    copySpan(ctx.clientBuf->data, asConstBytePtr(nBuf), nLen + 1U);
    ctx.rep.regs[0] = 0ULL;
    ctx.rep.regs[1] = static_cast<uint64_t>(nLen);
}

/// @brief Handle `PosixOp::PtyCtl`.
/// @param ctx Active request context.
static void handlePtyCtl(RequestContext& ctx) noexcept
{
    const victorios::sys::FdEntry* entry
        = ctx.proc != nullptr ? ctx.proc->fds.getConst(static_cast<int32_t>(ctx.req.regs[1])) : nullptr;
    if (entry == nullptr) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrBadCap);
        return;
    }
    const bool isTty = ((entry->kind == victorios::sys::FdKind::Console)
        || (entry->kind == victorios::sys::FdKind::PtyMaster) || (entry->kind == victorios::sys::FdKind::PtySlave));
    if (!isTty) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrNotTty);
        return;
    }
    static constexpr PtyCtlRoute kPtyRoutes[] = {
        { victorios::sys::PtyCtlOp::Ptsname, &handlePtyPtsname },
        { victorios::sys::PtyCtlOp::Unlockpt, &handlePtyUnlockpt },
        { victorios::sys::PtyCtlOp::GetPtn, &handlePtyGetPtn },
        { victorios::sys::PtyCtlOp::Tcgetattr, &handlePtyTcgetattr },
        { victorios::sys::PtyCtlOp::Tcsetattr, &handlePtyTcsetattr },
        { victorios::sys::PtyCtlOp::Tcgetwinsize, &handlePtyTcgetwinsize },
        { victorios::sys::PtyCtlOp::Tcsetwinsize, &handlePtyTcsetwinsize },
        { victorios::sys::PtyCtlOp::Tiocsctty, &handlePtyTiocsctty },
        { victorios::sys::PtyCtlOp::Tcgetpgrp, &handlePtyTcgetpgrp },
        { victorios::sys::PtyCtlOp::Tcsetpgrp, &handlePtyTcsetpgrp },
        { victorios::sys::PtyCtlOp::Ttyname, &handlePtyTtyname },
    };
    const victorios::sys::PtyCtlOp ctl = static_cast<victorios::sys::PtyCtlOp>(ctx.req.regs[2]);
    for (size_t i = 0U; i < sizeof(kPtyRoutes) / sizeof(kPtyRoutes[0]); ++i) {
        if (kPtyRoutes[i].op == ctl) {
            kPtyRoutes[i].handler(ctx, *entry);
            return;
        }
    }
    ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrInvalidArg);
}

/// @brief Handle `PosixOp::Tcgetsid`.
/// @param ctx Active request context.
static void handleTcgetsid(RequestContext& ctx) noexcept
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
    int32_t ptyId = -1;
    if (entry->kind == victorios::sys::FdKind::Console)
        ptyId = -2;
    else if ((entry->kind == victorios::sys::FdKind::PtyMaster) || (entry->kind == victorios::sys::FdKind::PtySlave))
        ptyId = entry->backendId;
    if (ptyId < 0) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrNotTty);
        return;
    }
    // else: intentionally unhandled
    ctx.rep.regs[0] = static_cast<uint64_t>(posixState().procs.sidForPty(ptyId));
}

/// @brief Dispatch pipe, polling, and pseudo-terminal operations.
bool dispatchPipePtyOp(victorios::ipc::PosixOp op, RequestContext& ctx) noexcept
{
    static constexpr PosixOpRoute kRoutes[] = {
        { victorios::ipc::PosixOp::Pipe, &handlePipe },
        { victorios::ipc::PosixOp::PollFd, &handlePollFd },
        { victorios::ipc::PosixOp::PtyCtl, &handlePtyCtl },
        { victorios::ipc::PosixOp::Tcgetsid, &handleTcgetsid },
    };
    return dispatchOpTable(op, ctx, kRoutes, sizeof(kRoutes) / sizeof(kRoutes[0]));
}
