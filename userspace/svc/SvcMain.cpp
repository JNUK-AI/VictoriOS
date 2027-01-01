#include "SyscallStubs.hpp"
#include "victorios/ipc/SvcProtocol.hpp"
#include "victorios/sys/ServiceGenerationLoader.hpp"
#include "victorios/sys/ServiceLogRing.hpp"
#include "victorios/sys/ServiceProcFmt.hpp"

#include <stddef.h>
#include <stdint.h>

namespace {

/// @brief Receiving endpoint capability slot for `svc.elf`.
inline constexpr uint32_t kSvcSelfEpSlot = 1U;
/// @brief Shared 8 kB `posix <-> svc` IPC buffer capability slot.
inline constexpr uint32_t kSvcSharedBufSlot = 3U;
/// @brief Privileged supervisor caller badge accepted from `posix.elf` or `init.elf`.
inline constexpr uint64_t kSvcSupervisorBadge = 0x7FULL;
/// @brief Scheduler tick frequency in `Hz` used for timeouts and backoff conversion.
inline constexpr uint64_t kSvcTimerHz = 100ULL;

/// @brief Static BSS state owned by the Ring-3 userspace service manager (`svc.elf`).
/// @satisfies VICTORIOS-SVC-003-06
struct SvcServerState {
    /// @brief Reusable bounded service graph for manifest validation.
    victorios::sys::ServiceGraph graph {};
    /// @brief Active hierarchical service supervisor and generation history.
    victorios::sys::ServiceSupervisor supervisor {};
    /// @brief Bounded `4 kB` circular log buffers per supervised service slot.
    victorios::sys::ServiceLogRing logs[victorios::sys::kMaxServices] {};
    /// @brief Forward-secure ratcheting `BLAKE3` audit epoch state.
    victorios::sys::AuditEpochState audit {};
    /// @brief Mapped 8 kB `posix <-> svc` shared IPC buffer pointer.
    victorios::ipc::SharedIpcBuffer* sharedBuf { nullptr };
};

/// @brief Return singleton static BSS state for `svc.elf`.
/// @return Mutable reference to `SvcServerState`.
/// @satisfies VICTORIOS-SVC-003-06
static SvcServerState& svcState() noexcept
{
    static SvcServerState state {};
    return state;
}

/// @brief Seal one service lifecycle event into the forward-secure `BLAKE3` audit chain.
/// @param st Active service server state.
/// @param subjectId Service index or generation identifier.
/// @param ev Lifecycle event category.
/// @satisfies VICTORIOS-SVC-003-06
static void recordAudit(SvcServerState& st, uint32_t subjectId, victorios::sys::ServiceAuditEvent ev) noexcept
{
    uint8_t mac[32] {};
    // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best-effort audit chain sealing
    (void)victorios::sys::ServiceProcFmt::sealLifecycleAudit(st.audit, subjectId, ev, mac);
}

/// @brief Read current monotonic scheduler ticks safely as unsigned 64-bit count.
/// @return Non-negative tick count.
/// @satisfies VICTORIOS-SVC-003-06
static uint64_t currentTicks() noexcept
{
    const int64_t raw = victorios::user::sysGetTicks();
    return (raw > 0LL) ? static_cast<uint64_t>(raw) : 0ULL;
}

/// @brief Check whether incoming `IPC` badge is authorised for privileged `SvcOp` control.
/// @param badge Kernel-stamped immutable caller badge.
/// @return True when badge matches control or supervisor privileges.
/// @satisfies VICTORIOS-SVC-003-06
static bool isAuthorisedCaller(uint64_t badge) noexcept
{
    return (badge == victorios::ipc::kSvcControlBadge) || (badge == kSvcSupervisorBadge);
}

/// @brief Append a managed process identifier to `drained` when valid and space remains.
/// @param drained Output drain PID list.
/// @param pid Candidate process identifier.
/// @satisfies VICTORIOS-SVC-003-07
static void appendDrainedPid(victorios::ipc::SvcDrainList& drained, uint64_t pid) noexcept
{
    constexpr size_t kMaxPids = victorios::ipc::kSvcWireMaxServices * 2U;
    if ((pid > 1ULL) && (static_cast<size_t>(drained.count) < kMaxPids)) {
        drained.pids[drained.count++] = pid;
    }
}

/// @brief Drain every active service in reverse topological order and pack PIDs for `posix.elf`.
/// @param st Active service server state.
/// @param rep Outgoing shutdown reply (`regs[1]=drainedPidCount`).
/// @satisfies VICTORIOS-SVC-003-07
static void drainAllServicesReverseOrder(SvcServerState& st, victorios::ipc::IpcMessage& rep) noexcept
{
    rep.regs[1] = 0ULL;
    if (!st.supervisor.hasActiveGeneration()) {
        return;
    }
    const victorios::sys::ServiceGenerationSnapshot& snap = st.supervisor.activeSnapshot();
    const uint64_t now                                    = currentTicks();
    const uint64_t grace                                  = victorios::sys::kSvcDefaultGraceTicks;
    const uint64_t deadline                               = (now <= (UINT64_MAX - grace)) ? (now + grace) : UINT64_MAX;
    victorios::ipc::SvcDrainList drained {};
    for (size_t pos = 0U; pos < snap.serviceCount; ++pos) {
        const size_t idx                               = static_cast<size_t>(snap.shutdownOrder[pos]);
        const victorios::sys::ServiceRuntimeSlot& slot = st.supervisor.slotAt(idx);
        const uint64_t primaryPid                      = slot.primaryPid;
        const uint64_t standbyPid                      = slot.standbyPid;
        if (!st.supervisor.beginDraining(idx, now, grace)) {
            continue;
        }
        bool forceKill = false;
        // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best-effort reverse-order shutdown drain
        (void)st.supervisor.completeDrain(idx, deadline, false, forceKill);
        appendDrainedPid(drained, primaryPid);
        appendDrainedPid(drained, standbyPid);
    }
    if ((st.sharedBuf != nullptr) && (drained.count > 0U)) {
        __builtin_memcpy(st.sharedBuf->data, &drained, sizeof(drained));
        rep.regs[1] = static_cast<uint64_t>(drained.count);
    }
}

/// @brief Handle `SvcOp::CommitGeneration` by parsing one JSON manifest from `sharedBuf->data`.
/// @param st Active service server state.
/// @param req Incoming request (`regs[0]=generationId`, `regs[1]=jsonByteLen`).
/// @param rep Outgoing reply (`regs[0]=0` on success, negative errno on rejection).
/// @satisfies VICTORIOS-SVC-003-06
static void handleCommitGeneration(
    SvcServerState& st, const victorios::ipc::IpcMessage& req, victorios::ipc::IpcMessage& rep) noexcept
{
    if (req.regs[0] > 0xFFFFFFFFULL) {
        rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrInvalidArg);
        return;
    }
    uint32_t genId      = static_cast<uint32_t>(req.regs[0]);
    const size_t rawLen = static_cast<size_t>(req.regs[1]);
    if ((st.sharedBuf == nullptr) || (rawLen == 0U) || (rawLen > victorios::ipc::kIpcPayloadMax)) {
        rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrInvalidArg);
        return;
    }
    const victorios::types::Span<const uint8_t> raw(st.sharedBuf->data, rawLen);
    const victorios::sys::PosturePolicy posture = victorios::sys::SecurityPostureParser::compileTimePolicy();
    uint8_t digest[32] {};
    if (victorios::sys::ServiceGenerationLoader::loadBundle(raw, posture, st.graph, genId, digest)
        != victorios::sys::GenerationLoadError::Ok) {
        rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrInvalidArg);
        return;
    }
    if (!st.supervisor.commitGeneration(st.graph, genId, digest)) {
        rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrInvalidArg);
        return;
    }
    for (size_t i = 0U; i < victorios::sys::kMaxServices; ++i) {
        st.logs[i].reset();
    }
    recordAudit(st, genId, victorios::sys::ServiceAuditEvent::GenerationCommitted);
    rep.regs[0] = 0ULL;
    rep.regs[1] = static_cast<uint64_t>(genId);
}

/// @brief Handle `SvcOp::QueryStatus` packing `SvcTelemetrySnapshot` into `sharedBuf->data`.
/// @param st Active service server state.
/// @param rep Outgoing reply.
/// @satisfies VICTORIOS-SVC-003-06
static void handleQueryStatus(SvcServerState& st, victorios::ipc::IpcMessage& rep) noexcept
{
    if (st.sharedBuf == nullptr) {
        rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrInvalidArg);
        return;
    }
    victorios::ipc::SvcTelemetrySnapshot snap {};
    victorios::sys::ServiceProcFmt::populateSnapshot(st.supervisor, snap);
    __builtin_memcpy(st.sharedBuf->data, &snap, sizeof(snap));
    rep.regs[0] = 0ULL;
    rep.regs[1] = static_cast<uint64_t>(sizeof(snap));
}

/// @brief Handle `SvcOp::ReadLog` copying chronological bytes from `st.logs[idx]` into `sharedBuf->data`.
/// @param st Active service server state.
/// @param req Incoming request (`regs[0]=serviceIdx`, `regs[1]=maxBytes`).
/// @param rep Outgoing reply (`regs[0]=bytesRead`).
/// @satisfies VICTORIOS-SVC-003-06
static void handleReadLog(
    SvcServerState& st, const victorios::ipc::IpcMessage& req, victorios::ipc::IpcMessage& rep) noexcept
{
    const size_t idx = static_cast<size_t>(req.regs[0]);
    size_t want      = static_cast<size_t>(req.regs[1]);
    if ((st.sharedBuf == nullptr) || !st.supervisor.hasActiveGeneration()
        || (idx >= st.supervisor.activeSnapshot().serviceCount)) {
        rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrInvalidArg);
        return;
    }
    if (want > victorios::ipc::kIpcPayloadMax) {
        want = victorios::ipc::kIpcPayloadMax;
    }
    rep.regs[0] = static_cast<uint64_t>(st.logs[idx].read(st.sharedBuf->data, want));
}

/// @brief Handle `SvcOp::ReportExit` lifecycle escalation and audit recording.
/// @param st Active service server state.
/// @param idx Target service index.
/// @param exitCode Process exit status.
/// @param now Current monotonic scheduler tick.
/// @param rep Outgoing reply.
/// @satisfies VICTORIOS-SVC-003-07
static void handleReportExit(
    SvcServerState& st, size_t idx, int64_t exitCode, uint64_t now, victorios::ipc::IpcMessage& rep) noexcept
{
    victorios::sys::SupervisorActionKind act = victorios::sys::SupervisorActionKind::None;
    const bool ok                            = st.supervisor.recordExit(idx, exitCode, now, kSvcTimerHz, act);
    if (ok && (act == victorios::sys::SupervisorActionKind::CutoverStandby)) {
        recordAudit(st, static_cast<uint32_t>(idx), victorios::sys::ServiceAuditEvent::StandbyCutover);
    } else if (ok && (act == victorios::sys::SupervisorActionKind::RollbackGeneration)) {
        recordAudit(st, static_cast<uint32_t>(idx), victorios::sys::ServiceAuditEvent::GenerationRolledBack);
    } else if (ok && (st.supervisor.slotAt(idx).state == victorios::sys::ManagedServiceState::Failed)) {
        recordAudit(st, static_cast<uint32_t>(idx), victorios::sys::ServiceAuditEvent::ServiceFailed);
    }
    rep.regs[0] = ok ? static_cast<uint64_t>(act) : static_cast<uint64_t>(victorios::abi::kErrInvalidArg);
}

/// @brief Handle lifecycle state transitions (`Start`, `Stop`, `Restart`, `MarkReady`, `ReportExit`).
/// @param st Active service server state.
/// @param op Incoming `SvcOp` opcode.
/// @param req Incoming request.
/// @param rep Outgoing reply.
/// @satisfies VICTORIOS-SVC-003-07
static void handleLifecycleOp(SvcServerState& st, victorios::ipc::SvcOp op, const victorios::ipc::IpcMessage& req,
    victorios::ipc::IpcMessage& rep) noexcept
{
    const size_t idx   = static_cast<size_t>(req.regs[0]);
    const uint64_t now = currentTicks();
    const uint64_t priorPid
        = (st.supervisor.hasActiveGeneration() && (idx < st.supervisor.activeSnapshot().serviceCount))
        ? st.supervisor.slotAt(idx).primaryPid
        : 0ULL;
    if (op == victorios::ipc::SvcOp::StartService) {
        const bool ok = st.supervisor.requestStart(idx, req.regs[1], now);
        if (ok) {
            recordAudit(st, static_cast<uint32_t>(idx), victorios::sys::ServiceAuditEvent::ServiceStarted);
        }
        rep.regs[0] = ok ? 0ULL : static_cast<uint64_t>(victorios::abi::kErrInvalidArg);
        return;
    }
    if (op == victorios::ipc::SvcOp::StopService) {
        const bool ok = st.supervisor.beginDraining(idx, now);
        rep.regs[0]   = ok ? 0ULL : static_cast<uint64_t>(victorios::abi::kErrInvalidArg);
        rep.regs[1]   = ok ? priorPid : 0ULL;
        return;
    }
    if (op == victorios::ipc::SvcOp::RestartService) {
        const bool ok = st.supervisor.requestRestart(idx, now);
        if (ok) {
            recordAudit(st, static_cast<uint32_t>(idx), victorios::sys::ServiceAuditEvent::ServiceStarted);
        }
        rep.regs[0] = ok ? 0ULL : static_cast<uint64_t>(victorios::abi::kErrInvalidArg);
        rep.regs[1] = ok ? priorPid : 0ULL;
        return;
    }
    if (op == victorios::ipc::SvcOp::MarkReady) {
        const bool ok = st.supervisor.markReady(idx);
        if (ok) {
            recordAudit(st, static_cast<uint32_t>(idx), victorios::sys::ServiceAuditEvent::ServiceReady);
            // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best-effort generation promotion
            (void)st.supervisor.markActiveGenerationGood();
        }
        rep.regs[0] = ok ? 0ULL : static_cast<uint64_t>(victorios::abi::kErrInvalidArg);
        return;
    }
    handleReportExit(st, idx, static_cast<int64_t>(req.regs[1]), now, rep);
}

/// @brief Dispatch one incoming `SvcOp` IPC request.
/// @param st Active service server state.
/// @param req Incoming IPC request.
/// @param rep Outgoing IPC reply.
/// @return True when `svc.elf` continues serving; false after `Shutdown`.
/// @satisfies VICTORIOS-SVC-003-07
static bool dispatchSvcRequest(
    SvcServerState& st, const victorios::ipc::IpcMessage& req, victorios::ipc::IpcMessage& rep) noexcept
{
    rep.label = req.label;
    if (!isAuthorisedCaller(req.badge)) {
        rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrPerm);
        return true;
    }
    const victorios::ipc::SvcOp op = static_cast<victorios::ipc::SvcOp>(req.label);
    if (op == victorios::ipc::SvcOp::CommitGeneration) {
        handleCommitGeneration(st, req, rep);
    } else if (op == victorios::ipc::SvcOp::RollbackGeneration) {
        const bool ok = st.supervisor.rollbackGeneration();
        if (ok) {
            recordAudit(st, st.supervisor.activeSnapshot().generationId,
                victorios::sys::ServiceAuditEvent::GenerationRolledBack);
        }
        rep.regs[0] = ok ? 0ULL : static_cast<uint64_t>(victorios::abi::kErrNoEnt);
    } else if (op == victorios::ipc::SvcOp::QueryStatus) {
        handleQueryStatus(st, rep);
    } else if (op == victorios::ipc::SvcOp::ReadLog) {
        handleReadLog(st, req, rep);
    } else if ((op == victorios::ipc::SvcOp::StartService) || (op == victorios::ipc::SvcOp::StopService)
        || (op == victorios::ipc::SvcOp::RestartService) || (op == victorios::ipc::SvcOp::MarkReady)
        || (op == victorios::ipc::SvcOp::ReportExit)) {
        handleLifecycleOp(st, op, req, rep);
    } else if (op == victorios::ipc::SvcOp::Shutdown) {
        drainAllServicesReverseOrder(st, rep);
        recordAudit(st, 0U, victorios::sys::ServiceAuditEvent::ManagerShutdown);
        rep.regs[0] = 0ULL;
        return false;
    } else {
        rep.regs[0] = static_cast<uint64_t>(victorios::abi::kErrNoSys);
    }
    return true;
}

} // namespace

/// @brief Ring-3 entry point for the capability-routed userspace service manager (`svc.elf`).
/// @satisfies VICTORIOS-SVC-003-07
extern "C" __attribute__((no_stack_protector)) [[noreturn]] void svcServerEntry()
{
    victorios::user::initServerStackGuard();
    SvcServerState& st = svcState();
    st.graph.reset();
    st.supervisor.reset();
    if (victorios::user::sysMapFrame(kSvcSharedBufSlot, victorios::ipc::kPosixSvcBufAddr, true) == 0LL) {
        st.sharedBuf = __builtin_bit_cast(
            victorios::ipc::SharedIpcBuffer*, static_cast<uintptr_t>(victorios::ipc::kPosixSvcBufAddr));
    }
    const uint64_t seed = currentTicks() ^ 0x5356434155444954ULL;
    for (size_t i = 0U; i < 32U; ++i) {
        st.audit.epochKey[i] = static_cast<uint8_t>((seed >> ((i & 7U) * 8U)) ^ static_cast<uint64_t>(i * 17U));
    }

    static const char kSvcReady[] = "[VICTORIOS] Svc server ready: OK\n";
    // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best-effort boot status banner
    (void)victorios::user::sysWriteDebug(kSvcReady, sizeof(kSvcReady) - 1U);

    bool hasPendingReply = false;
    victorios::ipc::IpcMessage pendingRep {};
    for (;;) {
        victorios::ipc::IpcMessage req {};
        const int64_t rc = hasPendingReply ? victorios::user::sysIpcReplyRecvFast(kSvcSelfEpSlot, &pendingRep, &req)
                                           : victorios::user::sysIpcReceive(kSvcSelfEpSlot, &req);
        if (rc != 0LL) {
            victorios::user::sysExit(1LL);
        }
        victorios::ipc::IpcMessage rep {};
        const bool keepRunning = dispatchSvcRequest(st, req, rep);
        if (!keepRunning) {
            // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best-effort final shutdown reply
            (void)victorios::user::sysIpcReply(&rep);
            victorios::user::sysExit(0LL);
        }
        pendingRep      = rep;
        hasPendingReply = true;
    }
}
