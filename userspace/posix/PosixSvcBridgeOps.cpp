#include "PosixSvcBridgeOps.hpp"
#include "victorios/sys/ManifestConfine.hpp"
#include "victorios/sys/ServiceProcFmt.hpp"

namespace {

/// @brief `CNode` slot in `posix.elf` holding the badged `svc.elf` control endpoint.
inline constexpr uint32_t kPosixSvcEpSlot = 8U;
/// @brief `CNode` slot in `posix.elf` holding the shared 8 kB `posix <-> svc` buffer frame.
inline constexpr uint32_t kPosixSvcBufSlot = 9U;
/// @brief POSIX `SIGTERM` signal number used during graceful service draining.
inline constexpr int32_t kSvcSigTerm = 15;
/// @brief POSIX `SIGKILL` signal number used on grace deadline expiry.
inline constexpr int32_t kSvcSigKill = 9;

/// @brief Mutable `posix.elf` state for communicating with `svc.elf`.
/// @satisfies VICTORIOS-SVC-003-05
struct PosixSvcChannel {
    /// @brief Mapped 8 kB shared `posix <-> svc` IPC buffer, or `nullptr` when absent.
    victorios::ipc::SharedIpcBuffer* buf { nullptr };
    /// @brief True once `kPosixSvcBufSlot` mapped cleanly at `kPosixSvcBufAddr`.
    bool ready { false };
};

/// @brief Singleton `posix <-> svc` bridge channel instance.
/// @return Mutable reference to `PosixSvcChannel`.
/// @satisfies VICTORIOS-SVC-003-05
PosixSvcChannel& svcChannel() noexcept
{
    static PosixSvcChannel ch {};
    return ch;
}

/// @brief Allocate an in-process anonymous pipe used for one-shot `notify_fd` readiness.
/// @param st Active POSIX server state.
/// @param proc Target spawned service process entry.
/// @param outReadFd Output read-end descriptor number, or `-1` on failure.
/// @return True when pipe descriptors installed cleanly.
/// @satisfies VICTORIOS-SVC-003-04
static bool installReadinessPipe(PosixServerState& st, victorios::sys::ProcessEntry& proc, int32_t& outReadFd) noexcept
{
    outReadFd = -1;
    for (size_t i = 0U; i < kMaxPosixLocalPipes; ++i) {
        if (st.localPipes[i].isActive()) {
            continue;
        }
        st.localPipes[i].openPair();
        const int32_t backend = kLocalPipeIdBase + static_cast<int32_t>(i);
        const int32_t rfd
            = proc.fds.allocate(victorios::sys::FdEntry { victorios::sys::FdKind::PipeRead, backend, 0ULL, 0U, false });
        const int32_t wfd = proc.fds.allocate(
            victorios::sys::FdEntry { victorios::sys::FdKind::PipeWrite, backend, 0ULL, 0U, false });
        if ((rfd < 0) || (wfd < 0)) {
            if (rfd >= 0) {
                (void)proc.fds.close(rfd);
            }
            if (wfd >= 0) {
                (void)proc.fds.close(wfd);
            }
            st.localPipes[i].reset();
            return false;
        }
        outReadFd = rfd;
        return true;
    }
    return false;
}

/// @brief Validate confinement attenuation for one `SvcSpawnRequest`.
/// @param req Wire spawn request received from `svc.elf`.
/// @return Zero on success, or negative errno on policy violation.
/// @satisfies VICTORIOS-SVC-003-04
static int64_t validateSpawnConfinement(const victorios::ipc::SvcSpawnRequest& req) noexcept
{
    if ((req.name[0] == '\0') || (req.binaryPath[0] != '/')) {
        return victorios::abi::kErrInvalidArg;
    }
    const victorios::sys::PosturePolicy posture = victorios::sys::SecurityPostureParser::compileTimePolicy();
    victorios::sys::AppManifest childManifest {};
    childManifest.version    = 1U;
    childManifest.pledgeMask = req.pledgeMask;
    victorios::sys::ConfinementBundle childBundle {};
    if (!victorios::sys::compileManifestConfinement(childManifest, posture, childBundle)) {
        return victorios::abi::kErrInvalidArg;
    }
    if (req.hasParentConfinement != 0U) {
        victorios::sys::AppManifest parentManifest {};
        parentManifest.version    = 1U;
        parentManifest.pledgeMask = req.parentPledgeMask;
        victorios::sys::ConfinementBundle parentBundle {};
        if (!victorios::sys::compileManifestConfinement(parentManifest, posture, parentBundle)
            || !victorios::sys::verifyConfinementAttenuates(parentBundle, childBundle)) {
            return victorios::abi::kErrPerm;
        }
    }
    return 0LL;
}

/// @brief Handle `PosixOp::SvcSpawnConfined` from badged `svc.elf`.
/// @param ctx Active POSIX request context.
/// @satisfies VICTORIOS-SVC-003-04
static void handleSvcSpawnConfined(RequestContext& ctx) noexcept
{
    victorios::ipc::SharedIpcBuffer* const buf = svcChannel().ready ? svcChannel().buf : ctx.clientBuf;
    if (buf == nullptr) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrInvalidArg);
        return;
    }
    victorios::ipc::SvcSpawnRequest spawnReq {};
    copyToObject(spawnReq, buf->data);
    spawnReq.name[victorios::ipc::kSvcWireNameLen - 1U]       = '\0';
    spawnReq.binaryPath[victorios::ipc::kSvcWirePathLen - 1U] = '\0';
    const int64_t confRc                                      = validateSpawnConfinement(spawnReq);
    if (confRc != 0LL) {
        ctx.rep.regs[0] = static_cast<uint64_t>(confRc);
        return;
    }
    PosixServerState& st  = posixState();
    const int32_t childId = st.procs.forkProcess(1);
    if (childId <= 1) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrAgain);
        return;
    }
    victorios::sys::ProcessEntry* const child = st.procs.findProcess(childId);
    if (child == nullptr) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrNoEnt);
        return;
    }
    const size_t pathLen = boundedLength(spawnReq.binaryPath, victorios::ipc::kSvcWirePathLen);
    // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best-effort process comm tag
    (void)st.procs.setComm(childId, spawnReq.binaryPath, pathLen);
    int32_t readyFd = -1;
    if ((spawnReq.readinessMode == 0U) && !installReadinessPipe(st, *child, readyFd)) {
        // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best-effort rollback on pipe exhaustion
        (void)st.procs.markExited(childId, 1);
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrAgain);
        return;
    }
    ctx.rep.regs[0] = static_cast<uint64_t>(childId);
    ctx.rep.regs[1] = static_cast<uint64_t>(readyFd);
}

/// @brief Handle `PosixOp::SvcSignalReap` from badged `svc.elf`.
/// @param ctx Active POSIX request context.
/// @satisfies VICTORIOS-SVC-003-04
static void handleSvcSignalReap(RequestContext& ctx) noexcept
{
    if ((ctx.req.regs[1] > 0x7FFFFFFFULL) || (ctx.req.regs[2] > 0x7FFFFFFFULL)) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrInvalidArg);
        return;
    }
    const int32_t targetPid = static_cast<int32_t>(ctx.req.regs[1]);
    const int32_t sig       = static_cast<int32_t>(ctx.req.regs[2]);
    if (targetPid <= 1) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrPerm);
        return;
    }
    PosixServerState& st                       = posixState();
    victorios::sys::ProcessEntry* const target = st.procs.findProcess(targetPid);
    if (target == nullptr) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrNoEnt);
        return;
    }
    if (sig == 0) {
        int32_t exitStatus = 0;
        const int32_t rc   = st.procs.waitChild(1, targetPid, exitStatus);
        ctx.rep.regs[0]    = (rc == targetPid) ? 1ULL : 0ULL;
        ctx.rep.regs[1]    = static_cast<uint64_t>(exitStatus);
        return;
    }
    if ((sig != kSvcSigTerm) && (sig != kSvcSigKill)) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrInvalidArg);
        return;
    }
    ctx.rep.regs[0] = static_cast<uint64_t>(st.procs.sendSignal(targetPid, static_cast<uint32_t>(sig)));
}

/// @brief Allocate a local `AF_UNIX` stream socketpair for capability activation.
/// @param st Active POSIX server state.
/// @return Non-negative backend handle, or negative errno on exhaustion.
/// @satisfies VICTORIOS-SVC-003-04
static int64_t preBindLocalUnix(PosixServerState& st) noexcept
{
    for (size_t i = 0U; i < kMaxLocalUnixPairs; ++i) {
        if (!st.localUnixPairs[i].active) {
            st.localUnixPairs[i].open();
            return static_cast<int64_t>(kLocalUnixSockIdBase + static_cast<int32_t>(i));
        }
    }
    return victorios::abi::kErrAgain;
}

/// @brief Bind and optionally listen on an allocated `net.elf` socket, closing on failure.
/// @param ctx Active POSIX request context.
/// @param sockId Allocated `net.elf` socket identifier.
/// @param proto Transport protocol (`1=tcp`, `2=udp`).
/// @param port Bound port number (`1..65535`).
/// @return Zero on success, or negative errno on bind/listen failure.
/// @satisfies VICTORIOS-SVC-003-04
static int64_t bindAndListenInetSocket(RequestContext& ctx, int64_t sockId, uint32_t proto, uint16_t port) noexcept
{
    victorios::net::NetEndpointAddr addr {};
    addr.family = static_cast<uint16_t>(victorios::net::kAfInet);
    addr.ipv4   = (ctx.req.regs[3] != 0ULL) ? victorios::net::kLoopbackIp : 0U;
    addr.port   = port;
    copyFromObject(ctx.netBuf->path, addr);
    victorios::ipc::IpcMessage nReq {};
    victorios::ipc::IpcMessage nRep {};
    nReq.label   = static_cast<uint64_t>(victorios::ipc::NetOp::Bind);
    nReq.regs[0] = static_cast<uint64_t>(sockId);
    int64_t err  = 0LL;
    if ((victorios::user::sysIpcCallFast(posixState().activeNetEp, &nReq, &nRep) != 0LL)
        || (static_cast<int64_t>(nRep.regs[0]) != 0LL)) {
        err = victorios::abi::kErrBusy;
    } else if (proto == 1U) {
        nReq         = victorios::ipc::IpcMessage {};
        nReq.label   = static_cast<uint64_t>(victorios::ipc::NetOp::Listen);
        nReq.regs[0] = static_cast<uint64_t>(sockId);
        nReq.regs[1] = 8ULL;
        if ((victorios::user::sysIpcCallFast(posixState().activeNetEp, &nReq, &nRep) != 0LL)
            || (static_cast<int64_t>(nRep.regs[0]) != 0LL)) {
            err = victorios::abi::kErrAgain;
        }
    } else {
        // UDP sockets do not require passive listen mode.
    }
    if (err != 0LL) {
        nReq         = victorios::ipc::IpcMessage {};
        nReq.label   = static_cast<uint64_t>(victorios::ipc::NetOp::Close);
        nReq.regs[0] = static_cast<uint64_t>(sockId);
        // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best-effort socket close on rollback
        (void)victorios::user::sysIpcCallFast(posixState().activeNetEp, &nReq, &nRep);
    }
    return err;
}

/// @brief Handle `PosixOp::SvcPreBindSocket` from badged `svc.elf`.
/// @param ctx Active POSIX request context.
/// @satisfies VICTORIOS-SVC-003-04
static void handleSvcPreBindSocket(RequestContext& ctx) noexcept
{
    if (ctx.req.regs[1] > 3ULL) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrInvalidArg);
        return;
    }
    const uint32_t proto = static_cast<uint32_t>(ctx.req.regs[1]);
    if (proto == 3U) {
        ctx.rep.regs[0] = static_cast<uint64_t>(preBindLocalUnix(posixState()));
        return;
    }
    if (((proto != 1U) && (proto != 2U)) || (ctx.req.regs[2] == 0ULL) || (ctx.req.regs[2] > 65535ULL)) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrInvalidArg);
        return;
    }
    victorios::ipc::IpcMessage nReq {};
    victorios::ipc::IpcMessage nRep {};
    nReq.label   = static_cast<uint64_t>(victorios::ipc::NetOp::Socket);
    nReq.regs[0] = static_cast<uint64_t>(victorios::net::kAfInet);
    nReq.regs[1] = static_cast<uint64_t>((proto == 1U) ? victorios::net::kSockStream : victorios::net::kSockDgram);
    if ((victorios::user::sysIpcCallFast(posixState().activeNetEp, &nReq, &nRep) != 0LL)
        || (static_cast<int64_t>(nRep.regs[0]) < 0LL)) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrAgain);
        return;
    }
    const int64_t sockId = static_cast<int64_t>(nRep.regs[0]);
    const int64_t bindRc = bindAndListenInetSocket(ctx, sockId, proto, static_cast<uint16_t>(ctx.req.regs[2]));
    ctx.rep.regs[0]      = (bindRc == 0LL) ? static_cast<uint64_t>(sockId) : static_cast<uint64_t>(bindRc);
}

/// @brief Complete a relayed `SvcOp` reply by copying output payloads or signalling stopped PIDs.
/// @param ctx Active POSIX request context.
/// @param svcOp Completed `SvcOp` opcode.
/// @param readOnly True when `svcOp` returns bulk output into `clientBuf->data`.
/// @param sRep Reply returned by `svc.elf`.
/// @satisfies VICTORIOS-SVC-003-04
static void finishSvcCtlReply(
    RequestContext& ctx, victorios::ipc::SvcOp svcOp, bool readOnly, const victorios::ipc::IpcMessage& sRep) noexcept
{
    if (readOnly && (static_cast<int64_t>(sRep.regs[0]) >= 0LL)) {
        const size_t copyBytes = (svcOp == victorios::ipc::SvcOp::QueryStatus)
            ? sizeof(victorios::ipc::SvcTelemetrySnapshot)
            : static_cast<size_t>(sRep.regs[0]);
        const size_t bounded
            = (copyBytes <= victorios::ipc::kIpcPayloadMax) ? copyBytes : victorios::ipc::kIpcPayloadMax;
        copySpan(ctx.clientBuf->data, svcChannel().buf->data, bounded);
        return;
    }
    const bool isStopLike
        = (svcOp == victorios::ipc::SvcOp::StopService) || (svcOp == victorios::ipc::SvcOp::RestartService);
    if (isStopLike && (sRep.regs[0] == 0ULL) && (sRep.regs[1] > 1ULL) && (sRep.regs[1] <= 0x7FFFFFFFULL)) {
        // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best-effort managed service stop signal
        (void)posixState().procs.sendSignal(static_cast<int32_t>(sRep.regs[1]), static_cast<uint32_t>(kSvcSigTerm));
    }
}

/// @brief Forward an authorised `SvcOp` payload through `svcChannel()` and copy replies back.
/// @param ctx Active POSIX request context.
/// @param svcOp Validated target `SvcOp`.
/// @param readOnly True when `svcOp` returns bulk output into `clientBuf->data`.
/// @satisfies VICTORIOS-SVC-003-04
static void relaySvcCtlPayload(RequestContext& ctx, victorios::ipc::SvcOp svcOp, bool readOnly) noexcept
{
    const PosixSvcChannel& ch = svcChannel();
    if (svcOp == victorios::ipc::SvcOp::CommitGeneration) {
        if ((ctx.req.regs[3] == 0ULL) || (ctx.req.regs[3] > victorios::ipc::kIpcPayloadMax)) {
            ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrInvalidArg);
            return;
        }
        copySpan(ch.buf->data, ctx.clientBuf->data, static_cast<size_t>(ctx.req.regs[3]));
    }
    victorios::ipc::IpcMessage sReq {};
    victorios::ipc::IpcMessage sRep {};
    sReq.label   = static_cast<uint64_t>(svcOp);
    sReq.regs[0] = ctx.req.regs[2];
    sReq.regs[1] = ctx.req.regs[3];
    if (victorios::user::sysIpcCallFast(kPosixSvcEpSlot, &sReq, &sRep) != 0LL) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrInvalidArg);
        return;
    }
    finishSvcCtlReply(ctx, svcOp, readOnly, sRep);
    ctx.rep.regs[0] = sRep.regs[0];
    ctx.rep.regs[1] = sRep.regs[1];
}

/// @brief Relay a userland `PosixOp::SvcCtl` request to `svc.elf` with credential checks.
/// @param ctx Active POSIX request context.
/// @satisfies VICTORIOS-SVC-003-04
static void handlePosixSvcCtl(RequestContext& ctx) noexcept
{
    const PosixSvcChannel& ch = svcChannel();
    if (!ch.ready || (ch.buf == nullptr) || (ctx.proc == nullptr) || (ctx.clientBuf == nullptr)) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrNoSys);
        return;
    }
    const victorios::ipc::SvcOp svcOp = static_cast<victorios::ipc::SvcOp>(ctx.req.regs[1]);
    if (svcOp == victorios::ipc::SvcOp::Shutdown) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrPerm);
        return;
    }
    const bool readOnly = (svcOp == victorios::ipc::SvcOp::QueryStatus) || (svcOp == victorios::ipc::SvcOp::ReadLog);
    if (!readOnly && !ctx.proc->creds.isRoot()) {
        ctx.rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrPerm);
        return;
    }
    relaySvcCtlPayload(ctx, svcOp, readOnly);
}

} // namespace

/// @brief Map the optional `posix <-> svc` shared 8 kB IPC buffer when `svc.elf` is present.
/// @satisfies VICTORIOS-SVC-003-05
void initPosixSvcChannel() noexcept
{
    PosixSvcChannel& ch = svcChannel();
    if (victorios::user::sysMapFrame(kPosixSvcBufSlot, victorios::ipc::kPosixSvcBufAddr, true) == 0LL) {
        ch.buf = __builtin_bit_cast(
            victorios::ipc::SharedIpcBuffer*, static_cast<uintptr_t>(victorios::ipc::kPosixSvcBufAddr));
        ch.ready = true;
    }
}

/// @brief Dispatch badged `svc.elf -> posix.elf` execution bridge opcodes.
/// @satisfies VICTORIOS-SVC-003-05
bool dispatchSvcBridgeOp(victorios::ipc::PosixOp op, RequestContext& ctx) noexcept
{
    static constexpr PosixOpRoute kRoutes[] = {
        { victorios::ipc::PosixOp::SvcSpawnConfined, &handleSvcSpawnConfined },
        { victorios::ipc::PosixOp::SvcSignalReap, &handleSvcSignalReap },
        { victorios::ipc::PosixOp::SvcPreBindSocket, &handleSvcPreBindSocket },
        { victorios::ipc::PosixOp::SvcCtl, &handlePosixSvcCtl },
    };
    return dispatchOpTable(op, ctx, kRoutes, sizeof(kRoutes) / sizeof(kRoutes[0]));
}

/// @brief Query `svc.elf` telemetry and format `/proc/services` into `out`.
/// @satisfies VICTORIOS-SVC-003-05
size_t renderServicesProcFile(char* out, size_t cap) noexcept
{
    victorios::ipc::SvcTelemetrySnapshot snap {};
    const PosixSvcChannel& ch = svcChannel();
    if (ch.ready && (ch.buf != nullptr)) {
        victorios::ipc::IpcMessage sReq {};
        victorios::ipc::IpcMessage sRep {};
        sReq.label = static_cast<uint64_t>(victorios::ipc::SvcOp::QueryStatus);
        if ((victorios::user::sysIpcCallFast(kPosixSvcEpSlot, &sReq, &sRep) == 0LL)
            && (static_cast<int64_t>(sRep.regs[0]) == 0LL)) {
            copyToObject(snap, ch.buf->data);
        }
    }
    return victorios::sys::ServiceProcFmt::formatServicesTable(snap, out, cap);
}

/// @brief Forward graceful reverse-topological shutdown to `svc.elf` and signal drained PIDs.
/// @satisfies VICTORIOS-SVC-003-05
void shutdownSvcServer() noexcept
{
    const PosixSvcChannel& ch = svcChannel();
    if (!ch.ready) {
        return;
    }
    victorios::ipc::IpcMessage sReq {};
    victorios::ipc::IpcMessage sRep {};
    sReq.label = static_cast<uint64_t>(victorios::ipc::SvcOp::Shutdown);
    if ((victorios::user::sysIpcCallFast(kPosixSvcEpSlot, &sReq, &sRep) != 0LL) || (sRep.regs[0] != 0ULL)
        || (sRep.regs[1] == 0ULL) || (ch.buf == nullptr)) {
        return;
    }
    victorios::ipc::SvcDrainList drained {};
    copyToObject(drained, ch.buf->data);
    constexpr size_t kMaxPids = victorios::ipc::kSvcWireMaxServices * 2U;
    const size_t count
        = (static_cast<size_t>(drained.count) <= kMaxPids) ? static_cast<size_t>(drained.count) : kMaxPids;
    PosixServerState& st = posixState();
    for (size_t i = 0U; i < count; ++i) {
        if ((drained.pids[i] > 1ULL) && (drained.pids[i] <= 0x7FFFFFFFULL)) {
            const int32_t pid = static_cast<int32_t>(drained.pids[i]);
            // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best-effort shutdown signal delivery
            (void)st.procs.sendSignal(pid, static_cast<uint32_t>(kSvcSigTerm));
            // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best-effort shutdown kill delivery
            (void)st.procs.sendSignal(pid, static_cast<uint32_t>(kSvcSigKill));
        }
    }
}
