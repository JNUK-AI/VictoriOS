#pragma once

#include "victorios/ipc/ServiceProtocol.hpp"

#include <stddef.h>
#include <stdint.h>

/// @brief Badged IPC protocol and fixed-size wire snapshots for the Ring-3 service manager (`svc.elf`).
namespace victorios::ipc {

/// @brief Immutable kernel badge authenticating `svc.elf` bridge requests to `posix.elf`.
inline constexpr uint64_t kSvcCallerBadge = 0x7EULL;
/// @brief Immutable kernel badge authenticating privileged operator/POSIX calls to `svc.elf`.
inline constexpr uint64_t kSvcControlBadge = 0x7DULL;
/// @brief Fixed Ring-3 virtual address mapping the 8 kB `posix <-> svc` shared buffer.
inline constexpr uint64_t kPosixSvcBufAddr = 0x0000700002020000ULL;
/// @brief Maximum service status rows transported in one `SvcTelemetrySnapshot`.
inline constexpr size_t kSvcWireMaxServices = 32U;
/// @brief Null-terminated service name byte capacity in wire records.
inline constexpr size_t kSvcWireNameLen = 33U;
/// @brief Null-terminated executable path byte capacity in wire records.
inline constexpr size_t kSvcWirePathLen = 129U;

/// @brief Operation labels handled by the Ring-3 userspace service manager (`svc.elf`).
/// @satisfies VICTORIOS-SVC-003-01
enum class SvcOp : uint64_t {
    /// @brief Parse, validate, and commit a service generation from `SharedIpcBuffer::data`.
    CommitGeneration = 0x601ULL,
    /// @brief Roll back to the most recent prior committed service generation.
    RollbackGeneration = 0x602ULL,
    /// @brief Start one registered service by index (`regs[0]`) and assign PID (`regs[1]`).
    StartService = 0x603ULL,
    /// @brief Initiate graceful draining of one registered service by index (`regs[0]`).
    StopService = 0x604ULL,
    /// @brief Restart one registered service by index (`regs[0]`).
    RestartService = 0x605ULL,
    /// @brief Populate `SvcTelemetrySnapshot` into `SharedIpcBuffer::data` for `/proc/services`.
    QueryStatus = 0x606ULL,
    /// @brief Copy up to `regs[1]` bytes from service `regs[0]` log ring into `SharedIpcBuffer::data`.
    ReadLog = 0x607ULL,
    /// @brief Report process exit status (`regs[1]`) for service index `regs[0]`.
    ReportExit = 0x608ULL,
    /// @brief Mark starting service index `regs[0]` ready after readiness FD or bind signal.
    MarkReady = 0x609ULL,
    /// @brief Drain all active services in reverse topological order and stop `svc.elf`.
    Shutdown = 0x6FFULL
};

/// @brief Fixed-size per-service status row packed inside `SvcTelemetrySnapshot`.
/// @satisfies VICTORIOS-SVC-003-01
struct SvcStatusRow {
    /// @brief Null-terminated logical service name.
    char name[kSvcWireNameLen] {};
    /// @brief Encoded `ManagedServiceState` value.
    uint8_t state { 0U };
    /// @brief Encoded `ServiceTier` value.
    uint8_t tier { 0U };
    /// @brief Encoded `ServiceCriticality` value.
    uint8_t criticality { 0U };
    /// @brief Cumulative abnormal restart count in this generation.
    uint32_t restarts { 0U };
    /// @brief Active primary process identifier, or zero when stopped.
    uint64_t primaryPid { 0ULL };
    /// @brief Active warm standby process identifier, or zero when absent.
    uint64_t standbyPid { 0ULL };
};

static_assert(sizeof(SvcStatusRow) == 56U, "SvcStatusRow wire size must stay fixed at 56 bytes");

/// @brief Fixed-size service manager telemetry snapshot transferred over `SharedIpcBuffer::data`.
/// @satisfies VICTORIOS-SVC-003-01
struct SvcTelemetrySnapshot {
    /// @brief Active generation identifier, or zero when uncommitted.
    uint32_t generationId { 0U };
    /// @brief Number of populated entries in `rows` (`<= kSvcWireMaxServices`).
    uint32_t serviceCount { 0U };
    /// @brief Cumulative automatic or operator rollback count.
    uint32_t rollbackCount { 0U };
    /// @brief Non-zero once all critical services in the active generation reached `Ready`.
    uint8_t knownGood { 0U };
    /// @brief Non-zero when critical failure exhausted rollback targets.
    uint8_t emergencyShell { 0U };
    /// @brief Explicit alignment padding bytes.
    uint8_t pad[2] {};
    /// @brief `BLAKE3` digest of the active committed generation.
    uint8_t generationDigest[32] {};
    /// @brief Per-service runtime status rows in active generation order.
    SvcStatusRow rows[kSvcWireMaxServices] {};
};

static_assert(sizeof(SvcTelemetrySnapshot) <= kIpcPayloadMax, "SvcTelemetrySnapshot must fit in SharedIpcBuffer");

/// @brief Wire payload sent by `svc.elf` to `posix.elf` for `PosixOp::SvcSpawnConfined`.
/// @satisfies VICTORIOS-SVC-003-01
struct SvcSpawnRequest {
    /// @brief Null-terminated service name.
    char name[kSvcWireNameLen] {};
    /// @brief Canonical absolute path to the target executable.
    char binaryPath[kSvcWirePathLen] {};
    /// @brief Encoded `ServiceStdioMode` (`0=ring`, `1=console`).
    uint8_t stdioMode { 0U };
    /// @brief Encoded `ServiceReadinessMode` (`0=notify_fd`, `1=socket_bind`, `2=immediate`).
    uint8_t readinessMode { 0U };
    /// @brief Non-zero when the parent supervisor confinement mask is supplied.
    uint8_t hasParentConfinement { 0U };
    /// @brief Non-zero when `preBindPort` requests a pre-bound loopback socket.
    uint8_t preBindLoopbackOnly { 1U };
    /// @brief Requested `pledge` promise bitmask for the spawned service.
    uint32_t pledgeMask { 0U };
    /// @brief Parent supervisor `pledge` ceiling enforced monotonically.
    uint32_t parentPledgeMask { 0U };
    /// @brief Optional pre-bound port (`0` when no socket pre-bind is needed).
    uint16_t preBindPort { 0U };
    /// @brief Optional transport protocol (`1=tcp`, `2=udp`, `3=unix`, `0=none`).
    uint8_t preBindProto { 0U };
    /// @brief Explicit alignment padding byte.
    uint8_t pad { 0U };
};

static_assert(sizeof(SvcSpawnRequest) <= kIpcPayloadMax, "SvcSpawnRequest must fit in SharedIpcBuffer");

/// @brief Reverse-topological list of drained PIDs returned by `SvcOp::Shutdown`.
/// @satisfies VICTORIOS-SVC-003-01
struct SvcDrainList {
    /// @brief Number of valid non-zero PIDs recorded in `pids` (`<= kSvcWireMaxServices * 2`).
    uint32_t count { 0U };
    /// @brief Explicit alignment padding field.
    uint32_t pad { 0U };
    /// @brief Primary and warm standby PIDs drained in reverse-topological order.
    uint64_t pids[kSvcWireMaxServices * 2U] {};
};

static_assert(sizeof(SvcDrainList) <= kIpcPayloadMax, "SvcDrainList must fit in SharedIpcBuffer");

} // namespace victorios::ipc
