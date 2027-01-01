#include "SyscallStubs.hpp"
#include "victorios/sys/InitSupervision.hpp"
#include "victorios/sys/ManifestConfine.hpp"
#include "victorios/sys/RedundancyGroup.hpp"

#include <stdint.h>

/// @brief Constant expected request label sent by client.elf during Milestone 4 (M4) self-test.
inline constexpr uint64_t kExpectedRequestLabel = 0x1001ULL;

/// @brief Constant expected request argument word sent by client.elf.
inline constexpr uint64_t kExpectedRequestArg = 0x1234ULL;

/// @brief Constant expected immutable client capability badge stamped by the kernel.
inline constexpr uint64_t kExpectedClientBadge = 0x10ULL;

/// @brief Reply operation label sent back to client.elf.
inline constexpr uint64_t kReplyLabel = 0x2001ULL;

/// @brief Supervision control opcode marking all core servers active (`Running`).
inline constexpr uint64_t kInitOpMarkStarted = 0x1100ULL;

/// @brief Supervision control opcode reporting a core server exit event.
inline constexpr uint64_t kInitOpReportExit = 0x1101ULL;

/// @brief Supervision control opcode querying a core server state.
inline constexpr uint64_t kInitOpQueryStatus = 0x1102ULL;

/// @brief Supervision control opcode requesting graceful supervisor exit.
inline constexpr uint64_t kInitOpShutdown = 0x1103ULL;

/// @brief Supervision control opcode recording a redundancy replica heartbeat.
inline constexpr uint64_t kInitOpRedundancyHeartbeat = 0x1104ULL;

/// @brief Supervision control opcode reporting a redundancy replica fault.
inline constexpr uint64_t kInitOpRedundancyFault = 0x1105ULL;

/// @brief Supervision control opcode querying open output gates for a service group.
inline constexpr uint64_t kInitOpRedundancyQuery = 0x1106ULL;

/// @brief Immutable badge authenticating privileged supervisor requests from `posix.elf`.
inline constexpr uint64_t kSupervisorCallerBadge = 0x7FULL;

/// @brief Maximum abnormal restarts permitted for each core Ring-3 server.
inline constexpr uint32_t kDefaultMaxRestarts = 3U;

/// @brief Count of core Ring-3 services tracked by the supervisor (`drv`, `blk`, `vfs`, `net`, `posix`, `svc`).
inline constexpr uint32_t kCoreServiceCount = 6U;

/// @brief Optional supervisor service identifier assigned to `ironduke.elf`.
/// @satisfies VICTORIOS-IRONDUKE-002-04
inline constexpr uint32_t kIronDukeServiceId = 7U;

/// @brief Supervision control opcode registering an optional Ring-3 server such as `ironduke.elf`.
/// @satisfies VICTORIOS-IRONDUKE-002-04
inline constexpr uint64_t kInitOpRegisterOptional = 0x1107ULL;

/// @brief Register and start the optional `ironduke.elf` service inside `init.elf`.
/// @param supervisor Target supervisor registry instance.
/// @param serviceId Requested optional service identifier (must equal `kIronDukeServiceId`).
/// @return Zero on success, or minus one cast to `uint64_t` when rejected.
/// @satisfies VICTORIOS-IRONDUKE-002-04
static uint64_t registerOptionalIronDukeService(victorios::sys::InitSupervisor& supervisor, uint32_t serviceId) noexcept
{
    if (serviceId != kIronDukeServiceId) {
        return static_cast<uint64_t>(-1LL);
    }
    if (!supervisor.registerService(serviceId, serviceId, kDefaultMaxRestarts)) {
        return static_cast<uint64_t>(-1LL);
    }
    return supervisor.markStarted(serviceId, static_cast<uint64_t>(serviceId)) ? 0ULL : static_cast<uint64_t>(-1LL);
}

/// @brief Write the init server failure banner to the debug console.
/// @satisfies VICTORIOS-SRV-INIT-001
static void logInitFailure() noexcept
{
    static const char kFailMsg[] = "[VICTORIOS] Init server: FAIL\n";
    // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best-effort notification or hardware register write
    (void)victorios::user::sysWriteDebug(kFailMsg, sizeof(kFailMsg) - 1U);
}

/// @brief Register all core Ring-3 services with the init supervisor.
/// @param supervisor Target supervisor registry instance.
/// @return True when all core services register successfully.
/// @satisfies VICTORIOS-SRV-INIT-001
static bool registerCoreServices(victorios::sys::InitSupervisor& supervisor) noexcept
{
    for (uint32_t id = 1U; id <= kCoreServiceCount; ++id) {
        if (!supervisor.registerService(id, id, kDefaultMaxRestarts))
            return false;
    }
    return true;
}

/// @brief Mark all core Ring-3 services as started in the supervisor.
/// @param supervisor Target supervisor registry instance.
/// @return Zero on success, or minus one on error.
/// @satisfies VICTORIOS-SRV-INIT-001
static uint64_t markAllServicesStarted(victorios::sys::InitSupervisor& supervisor) noexcept
{
    bool ok = true;
    for (uint32_t id = 1U; id <= kCoreServiceCount; ++id)
        ok = ok && supervisor.markStarted(id, static_cast<uint64_t>(id));
    return ok ? 0ULL : static_cast<uint64_t>(-1LL);
}

/// @brief Process the Milestone 4 self-test request and exit.
/// @param req Received Inter-Process Communication (`IPC`) request message.
/// @satisfies VICTORIOS-SRV-INIT-001
[[noreturn]] static void handleSelfTestRequest(const victorios::ipc::IpcMessage& req) noexcept
{
    if ((req.badge != kExpectedClientBadge) || (req.regs[0] != kExpectedRequestArg)) {
        logInitFailure();
        victorios::user::sysExit(2LL);
    }

    victorios::ipc::IpcMessage rep {};
    rep.label   = kReplyLabel;
    rep.regs[0] = req.regs[0] + 1ULL;
    rep.regs[1] = req.badge;
    if (victorios::user::sysIpcReply(&rep) != 0LL) {
        logInitFailure();
        victorios::user::sysExit(3LL);
    }

    static const char kOkMsg[] = "[VICTORIOS] Init server: OK\n";
    // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best-effort notification or hardware register write
    (void)victorios::user::sysWriteDebug(kOkMsg, sizeof(kOkMsg) - 1U);
    victorios::user::sysExit(0LL);
}

/// @brief Compile baseline manifest confinement ceilings for supervised Ring-3 servers.
/// @return True when every core server manifest compiled under active posture policy.
/// @satisfies VICTORIOS-MAC-003-02
static bool applyServerManifestCeilings() noexcept
{
    const victorios::sys::PosturePolicy posture = victorios::sys::SecurityPostureParser::compileTimePolicy();
    victorios::sys::AppManifest baseline {};
    baseline.version    = 1U;
    baseline.pledgeMask = static_cast<uint32_t>(victorios::sys::ManifestPledgeFlag::Stdio)
        | static_cast<uint32_t>(victorios::sys::ManifestPledgeFlag::Compute)
        | static_cast<uint32_t>(victorios::sys::ManifestPledgeFlag::Ipc)
        | static_cast<uint32_t>(victorios::sys::ManifestPledgeFlag::Clock);
    victorios::sys::ConfinementBundle bundle {};
    if (!victorios::sys::compileManifestConfinement(baseline, posture, bundle)) {
        return false;
    }
    if (victorios::user::sysPledge(bundle.pledge.allowedMask, bundle.pledge.capRightsCeiling) != 0LL) {
        return false;
    }
    static const char kConfineMsg[] = "[VICTORIOS] Init manifest ceilings: OK\n";
    // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best-effort boot status banner
    (void)victorios::user::sysWriteDebug(kConfineMsg, sizeof(kConfineMsg) - 1U);
    return true;
}

/// @brief Register default `(V, K, S)` redundancy groups inside `init.elf`.
/// @param table Target redundancy group table.
/// @return True when default groups registered cleanly.
/// @satisfies VICTORIOS-REDUND-002-02
static bool registerDefaultRedundancyGroups(victorios::sys::RedundancyGroupTable<4U>& table) noexcept
{
    const victorios::sys::RedundancyRuntimeConfig cfg
        = victorios::sys::RedundancyConfigParser::defaultConfig(victorios::sys::defaultRedundancyBuildCaps());
    for (size_t i = 0U; (i < cfg.groupCount) && (i < 4U); ++i) {
        if (!table.configureGroup(cfg.groups[i], 4U))
            return false;
    }
    return true;
}

/// @brief Dispatch one privileged redundancy control opcode inside `init.elf`.
/// @param table Redundancy group table owned by `init.elf`.
/// @param req Received `IPC` request message.
/// @param rep Output `IPC` reply message.
/// @return True when `req.label` matched a redundancy opcode.
/// @satisfies VICTORIOS-REDUND-002-02
static bool handleRedundancyOp(victorios::sys::RedundancyGroupTable<4U>& table, const victorios::ipc::IpcMessage& req,
    victorios::ipc::IpcMessage& rep) noexcept
{
    const uint32_t serviceId  = static_cast<uint32_t>(req.regs[0]);
    const uint32_t replicaIdx = static_cast<uint32_t>(req.regs[1]);
    if (req.label == kInitOpRedundancyHeartbeat) {
        rep.regs[0] = table.recordHeartbeat(serviceId, replicaIdx, req.regs[2]) ? 0ULL : static_cast<uint64_t>(-1LL);
        return true;
    }
    if (req.label == kInitOpRedundancyFault) {
        const auto reason = static_cast<victorios::sys::FaultReason>(req.regs[2] & 0xFFULL);
        rep.regs[0]
            = table.reportReplicaFault(serviceId, replicaIdx, reason, req.regs[3]) ? 0ULL : static_cast<uint64_t>(-1LL);
        return true;
    }
    if (req.label == kInitOpRedundancyQuery) {
        rep.regs[0] = static_cast<uint64_t>(table.countOpenOutputGates(serviceId));
        rep.regs[1] = table.telemetry(0ULL).failovers;
        return true;
    }
    return false;
}

/// @brief Dispatch one privileged supervision control request and send a reply.
/// @param supervisor Supervisor state instance.
/// @param groups Redundancy group table owned by `init.elf`.
/// @param req Received `IPC` request message.
/// @satisfies VICTORIOS-SRV-INIT-001
static void handleSupervisorOp(victorios::sys::InitSupervisor& supervisor,
    victorios::sys::RedundancyGroupTable<4U>& groups, const victorios::ipc::IpcMessage& req) noexcept
{
    victorios::ipc::IpcMessage rep {};
    rep.label = req.label;
    if (req.badge != kSupervisorCallerBadge) {
        rep.regs[0] = static_cast<uint64_t>(-1LL);
        // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best-effort notification or hardware register write
        (void)victorios::user::sysIpcReply(&rep);
        return;
    }

    if (handleRedundancyOp(groups, req, rep)) {
        // Handled by redundancy control dispatcher.
    } else if (req.label == kInitOpMarkStarted) {
        rep.regs[0] = markAllServicesStarted(supervisor);
    } else if (req.label == kInitOpRegisterOptional) {
        rep.regs[0] = registerOptionalIronDukeService(supervisor, static_cast<uint32_t>(req.regs[0]));
    } else if (req.label == kInitOpReportExit) {
        bool shouldRestart = false;
        uint64_t nextTick  = 0ULL;

        const bool ok = supervisor.recordExit(static_cast<uint32_t>(req.regs[0]), static_cast<int64_t>(req.regs[1]),
            req.regs[2], shouldRestart, nextTick);
        rep.regs[0]   = ok ? (shouldRestart ? 1ULL : 0ULL) : static_cast<uint64_t>(-1LL);
        rep.regs[1]   = nextTick;
    } else if (req.label == kInitOpQueryStatus) {
        const uint32_t serviceId = static_cast<uint32_t>(req.regs[0]);
        rep.regs[0]              = static_cast<uint64_t>(supervisor.stateOf(serviceId));
        rep.regs[1]              = static_cast<uint64_t>(supervisor.restartCountOf(serviceId));
    } else if (req.label == kInitOpShutdown) {
        rep.regs[0] = 0ULL;
        // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best-effort notification or hardware register write
        (void)victorios::user::sysIpcReply(&rep);
        victorios::user::sysExit(0LL);
    } else {
        rep.regs[0] = static_cast<uint64_t>(-1LL);
    }
    // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best-effort notification or hardware register write
    (void)victorios::user::sysIpcReply(&rep);
}

/// @brief Ring-3 entry point for the initial bootstrap and supervision server (`init.elf`).
/// @satisfies VICTORIOS-SRV-INIT-001
extern "C" __attribute__((no_stack_protector)) [[noreturn]] void initServerEntry()
{
    victorios::user::initServerStackGuard();

    victorios::sys::InitSupervisor supervisor;
    static victorios::sys::RedundancyGroupTable<4U> groups {};
    groups.reset();
    if (!applyServerManifestCeilings() || !registerCoreServices(supervisor)
        || !registerDefaultRedundancyGroups(groups)) {
        logInitFailure();
        victorios::user::sysExit(4LL);
    }

    for (;;) {
        victorios::ipc::IpcMessage req {};
        if (victorios::user::sysIpcReceive(1U, &req) != 0LL) {
            logInitFailure();
            victorios::user::sysExit(1LL);
        }

        if (req.label == kExpectedRequestLabel)
            handleSelfTestRequest(req);

        handleSupervisorOp(supervisor, groups, req);
    }
}
