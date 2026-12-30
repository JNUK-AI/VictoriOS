#include "PosixInternal.hpp"

/// @brief Evaluate `poll()` wire readiness for `/dev/fb0` and `/dev/input0`.
/// @satisfies VICTORIOS-SRV-POSIX-001-48
uint64_t pollDevFbInputFd(const victorios::sys::FdEntry& entry, bool& outExternal, int64_t& outRc) noexcept;
/// @brief Evaluate `poll()` wire readiness for a `MountProvider` descriptor.
/// @satisfies VICTORIOS-SRV-POSIX-001-15
uint64_t pollMountProviderFd(const victorios::sys::FdEntry& entry, bool& outExternal, int64_t& outRc) noexcept;

/// @brief Roll back partially allocated pipe descriptors on `EMFILE`.
/// @param proc Calling process entry.
/// @param pipeIdx Allocated local or VFS pipe identifier.
/// @param rfd Read descriptor number, or `-1`.
/// @param wfd Write descriptor number, or `-1`.
/// @satisfies VICTORIOS-SRV-POSIX-001-15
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
/// @satisfies VICTORIOS-SRV-POSIX-001-15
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
        victorios::ipc::IpcMessage vReq {};
        victorios::ipc::IpcMessage vRep {};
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
/// @satisfies VICTORIOS-SRV-POSIX-001-15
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
    victorios::ipc::IpcMessage vReq {};
    victorios::ipc::IpcMessage vRep {};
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
/// @satisfies VICTORIOS-SRV-POSIX-001-15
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
/// @satisfies VICTORIOS-SRV-POSIX-001-15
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
/// @satisfies VICTORIOS-SRV-POSIX-001-15
static void pollSocketFd(RequestContext& ctx, const victorios::sys::FdEntry& entry) noexcept
{
    size_t end                = 0U;
    const LocalUnixPair* pair = getLocalUnixPair(entry.backendId, end);
    if (pair != nullptr) {
        uint32_t ev = pollLocalUnixPair(*pair, end);
        if (hasPendingUnixScmRights(entry.backendId))
            ev |= 0x01U;
        ctx.rep.regs[0] = 0ULL;
        ctx.rep.regs[1] = static_cast<uint64_t>(ev);
        return;
    }
    victorios::ipc::IpcMessage nReq {};
    victorios::ipc::IpcMessage nRep {};
    nReq.label   = static_cast<uint64_t>(victorios::ipc::NetOp::PollFd);
    nReq.regs[0] = static_cast<uint64_t>(static_cast<int64_t>(entry.backendId));
    if (victorios::user::sysIpcCallFast(posixState().activeNetEp, &nReq, &nRep) != 0LL) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrBadCap);
        return;
    }
    ctx.rep.regs[0] = nRep.regs[0];
    ctx.rep.regs[1] = nRep.regs[1];
    if ((static_cast<int64_t>(nRep.regs[0]) == 0LL) && hasPendingUnixScmRights(entry.backendId))
        ctx.rep.regs[1] |= 0x01ULL;
}

/// @brief Poll a console or pipe descriptor for wire readiness.
/// @param ctx Active request context.
/// @param entry Open descriptor entry.
/// @param outExternal Set true when external polling is required.
/// @param outRc Receives status code (`0` or negative errno).
/// @param outHandled Set true when `entry.kind` matched console or pipe.
/// @return Wire readiness mask.
/// @satisfies VICTORIOS-SRV-POSIX-001-15
static uint64_t pollConsoleOrPipe(RequestContext& ctx, const victorios::sys::FdEntry& entry, bool& outExternal,
    int64_t& outRc, bool& outHandled) noexcept
{
    outHandled = true;
    if (entry.kind == victorios::sys::FdKind::Console) {
        outExternal = true;
        victorios::ipc::IpcMessage vReq {};
        victorios::ipc::IpcMessage vRep {};
        vReq.label          = static_cast<uint64_t>(victorios::ipc::VfsOp::ConsolePoll);
        const bool ok       = (victorios::user::sysIpcCallFast(posixState().activeVfsEp, &vReq, &vRep) == 0LL);
        const int64_t ready = ok ? static_cast<int64_t>(vRep.regs[0]) : 0LL;
        return ready > 0LL ? 0x101ULL : 0x100ULL;
    }
    if ((entry.kind == victorios::sys::FdKind::PipeRead) || (entry.kind == victorios::sys::FdKind::PipeWrite)) {
        if (getLocalPipe(entry.backendId) == nullptr)
            outExternal = true;
        pollPipeFd(ctx, entry);
        outRc = static_cast<int64_t>(ctx.rep.regs[0]);
        return ctx.rep.regs[1];
    }
    outHandled = false;
    return 0ULL;
}

/// @brief Evaluate wire `pollKind` readiness for one open descriptor entry.
/// @satisfies VICTORIOS-SRV-POSIX-001-15
uint64_t evaluateFdPollKind(
    RequestContext& ctx, const victorios::sys::FdEntry& entry, bool& outExternal, int64_t& outRc) noexcept
{
    outExternal      = false;
    outRc            = 0LL;
    bool handled     = false;
    const uint64_t r = pollConsoleOrPipe(ctx, entry, outExternal, outRc, handled);
    if (handled)
        return r;
    if (entry.kind == victorios::sys::FdKind::Socket) {
        size_t end = 0U;
        if (getLocalUnixPair(entry.backendId, end) == nullptr)
            outExternal = true;
        pollSocketFd(ctx, entry);
        outRc = static_cast<int64_t>(ctx.rep.regs[0]);
        return ctx.rep.regs[1];
    }
    if ((entry.kind == victorios::sys::FdKind::PtyMaster) || (entry.kind == victorios::sys::FdKind::PtySlave)) {
        uint32_t events = 0U;
        if (entry.kind == victorios::sys::FdKind::PtyMaster)
            outRc = posixState().ptys.pollMaster(entry.backendId, events);
        else
            outRc = posixState().ptys.pollSlave(entry.backendId, events);
        return static_cast<uint64_t>(events);
    }
    if ((entry.kind == victorios::sys::FdKind::Framebuffer) || (entry.kind == victorios::sys::FdKind::InputDevice)
        || (entry.kind == victorios::sys::FdKind::AudioDevice) || (entry.kind == victorios::sys::FdKind::GpuDevice)) {
        return pollDevFbInputFd(entry, outExternal, outRc);
    }
    if (entry.kind == victorios::sys::FdKind::MountProvider)
        return pollMountProviderFd(entry, outExternal, outRc);
    return 0x05ULL;
}

/// @brief Handle `PosixOp::PollFd`.
/// @param ctx Active request context.
/// @satisfies VICTORIOS-VTY-004-03
static void handlePollFd(RequestContext& ctx) noexcept
{
    const victorios::sys::FdEntry* entry
        = ctx.proc != nullptr ? ctx.proc->fds.getConst(static_cast<int32_t>(ctx.req.regs[1])) : nullptr;
    if (entry == nullptr) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrBadCap);
        return;
    }
    bool external       = false;
    int64_t rc          = 0LL;
    const uint64_t kind = evaluateFdPollKind(ctx, *entry, external, rc);
    ctx.rep.regs[0]     = static_cast<uint64_t>(rc);
    ctx.rep.regs[1]     = kind;
}

/// @brief Handler signature for one `PtyCtlOp` sub-operation.
using PtyCtlHandler = void (*)(RequestContext&, const victorios::sys::FdEntry&) noexcept;

/// @brief Route entry pairing one `PtyCtlOp` with its handler function.
/// @satisfies VICTORIOS-VTY-004-03
struct PtyCtlRoute {
    /// @brief Target PTY control sub-operation.
    victorios::sys::PtyCtlOp op;
    /// @brief Handler function for `op`.
    PtyCtlHandler handler;
};

/// @brief Handle `PtyCtlOp::Ptsname`.
/// @param ctx Active request context.
/// @param entry Open terminal descriptor entry.
/// @satisfies VICTORIOS-VTY-004-03
static void handlePtyPtsname(RequestContext& ctx, const victorios::sys::FdEntry& entry) noexcept
{
    if ((entry.kind != victorios::sys::FdKind::PtyMaster) || !posixState().ptys.isActive(entry.backendId)) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrNotTty);
        return;
    }
    char pBuf[32] {};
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
/// @satisfies VICTORIOS-VTY-004-03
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
/// @satisfies VICTORIOS-VTY-004-03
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
/// @satisfies VICTORIOS-VTY-004-03
static void handlePtyTcgetattr(RequestContext& ctx, const victorios::sys::FdEntry& entry) noexcept
{
    PosixServerState& st = posixState();
    victorios::sys::PtyTermios t {};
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
/// @satisfies VICTORIOS-VTY-004-03
static void handlePtyTcsetattr(RequestContext& ctx, const victorios::sys::FdEntry& entry) noexcept
{
    PosixServerState& st = posixState();
    victorios::sys::PtyTermios t {};
    copyToObject(t, ctx.clientBuf->data);
    if (entry.kind == victorios::sys::FdKind::Console) {
        st.consoleTermios = t;
        victorios::ipc::IpcMessage vReq {};
        victorios::ipc::IpcMessage vRep {};
        vReq.label   = static_cast<uint64_t>(victorios::ipc::VfsOp::ConsoleSetMode);
        vReq.regs[0] = (t.c_lflag & victorios::sys::kICanon) != 0U ? 1ULL : 0ULL;
        // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best-effort IPC or syscall status ignored
        (void)victorios::user::sysIpcCallFast(st.activeVfsEp, &vReq, &vRep);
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
/// @satisfies VICTORIOS-VTY-004-03
static void handlePtyTcgetwinsize(RequestContext& ctx, const victorios::sys::FdEntry& entry) noexcept
{
    PosixServerState& st = posixState();
    victorios::sys::PtyWinsize ws {};
    int64_t rc = 0LL;
    if (entry.kind == victorios::sys::FdKind::Console) {
        ws = st.consoleWinsize;
        if (!st.consoleWinsizeOverridden) {
            victorios::ipc::IpcMessage vReq {};
            victorios::ipc::IpcMessage vRep {};
            vReq.label = static_cast<uint64_t>(victorios::ipc::VfsOp::ConsoleGetWinsize);
            if ((victorios::user::sysIpcCallFast(st.activeVfsEp, &vReq, &vRep) == 0LL) && (vRep.regs[0] > 0ULL)) {
                ws.ws_col = static_cast<uint16_t>(vRep.regs[0] & 0xFFFFULL);
                ws.ws_row = static_cast<uint16_t>((vRep.regs[0] >> 16U) & 0xFFFFULL);
            }
        }
    } else {
        rc = st.ptys.getWinsize(entry.backendId, ws);
    }
    if (rc == 0LL)
        copyFromObject(ctx.clientBuf->data, ws);
    ctx.rep.regs[0] = static_cast<uint64_t>(rc);
}

/// @brief Handle `PtyCtlOp::Tcsetwinsize`.
/// @param ctx Active request context.
/// @param entry Open terminal descriptor entry.
/// @satisfies VICTORIOS-VTY-004-03
static void handlePtyTcsetwinsize(RequestContext& ctx, const victorios::sys::FdEntry& entry) noexcept
{
    PosixServerState& st = posixState();
    victorios::sys::PtyWinsize ws {};
    copyToObject(ws, ctx.clientBuf->data);
    if (entry.kind == victorios::sys::FdKind::Console) {
        st.consoleWinsize           = ws;
        st.consoleWinsizeOverridden = true;
        ctx.rep.regs[0]             = 0ULL;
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
/// @satisfies VICTORIOS-VTY-004-03
static void handlePtyTiocsctty(RequestContext& ctx, const victorios::sys::FdEntry& entry) noexcept
{
    if (entry.kind == victorios::sys::FdKind::Console) {
        if (ctx.proc != nullptr)
            ctx.proc->cttyPtyId = -2;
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
/// @satisfies VICTORIOS-SRV-POSIX-001-48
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
/// @satisfies VICTORIOS-SRV-POSIX-001-48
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
/// @satisfies VICTORIOS-SRV-POSIX-001-48
static void handlePtyTcsetpgrp(RequestContext& ctx, const victorios::sys::FdEntry& entry) noexcept
{
    if (entry.kind == victorios::sys::FdKind::Console) {
        if (ctx.proc != nullptr)
            ctx.proc->cttyPtyId = -2;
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
/// @satisfies VICTORIOS-SRV-POSIX-001-48
static void handlePtyTtyname(RequestContext& ctx, const victorios::sys::FdEntry& entry) noexcept
{
    char nBuf[32] {};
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
/// @satisfies VICTORIOS-SRV-POSIX-001-48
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
/// @satisfies VICTORIOS-SRV-POSIX-001-48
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
    if (ptyId == -1) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrNotTty);
        return;
    }
    // else: intentionally unhandled
    ctx.rep.regs[0] = static_cast<uint64_t>(posixState().procs.sidForPty(ptyId));
}

/// @brief Dispatch pipe, polling, and pseudo-terminal operations.
/// @satisfies VICTORIOS-SRV-POSIX-001-48
bool dispatchPipePtyOp(victorios::ipc::PosixOp op, RequestContext& ctx) noexcept
{
    static constexpr PosixOpRoute kRoutes[] = {
        { victorios::ipc::PosixOp::Pipe, &handlePipe },
        { victorios::ipc::PosixOp::PollFd, &handlePollFd },
        { victorios::ipc::PosixOp::PollBatch, &handlePollBatch },
        { victorios::ipc::PosixOp::PollEpochMap, &handlePollEpochMap },
        { victorios::ipc::PosixOp::PtyCtl, &handlePtyCtl },
        { victorios::ipc::PosixOp::Tcgetsid, &handleTcgetsid },
    };
    return dispatchOpTable(op, ctx, kRoutes, sizeof(kRoutes) / sizeof(kRoutes[0]));
}
