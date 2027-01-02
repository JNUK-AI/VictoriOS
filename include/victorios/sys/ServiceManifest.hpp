#pragma once

#include "victorios/sys/AppManifest.hpp"
#include "victorios/sys/ManifestConfine.hpp"
#include "victorios/types/Freestanding.hpp"

#include <stddef.h>
#include <stdint.h>

/// @brief Bounded version-two userspace service manifest schema and posture-enforced confinement helpers.
namespace victorios::sys {

/// @brief Maximum capability exports declared by one service manifest.
inline constexpr size_t kMaxServiceProvides = 4U;
/// @brief Maximum capability imports declared by one service manifest.
inline constexpr size_t kMaxServiceRequires = 8U;
/// @brief Maximum null-terminated capability name byte capacity.
inline constexpr size_t kMaxServiceCapNameLen = 33U;
/// @brief Maximum null-terminated binary path byte capacity.
inline constexpr size_t kMaxServiceBinaryPathLen = 129U;
/// @brief Byte length of a pinned binary cryptographic digest (`256` bits).
inline constexpr size_t kServiceDigestBytes = 32U;

/// @brief Resilience tier governing service restart and replication behaviour.
/// @satisfies VICTORIOS-SVC-001-01
enum class ServiceTier : uint8_t {
    /// @brief Run-to-completion task holding ready status after exit zero.
    Oneshot = 0U,
    /// @brief Single foreground instance restarted with bounded backoff.
    Supervised = 1U,
    /// @brief Active-standby pair with warm standby cutover (`(1, 0, 1)`).
    Standby = 2U,
    /// @brief Replicated voter group reserved for phase-two `TMR` voting.
    Voted = 3U
};

/// @brief Failure impact classification controlling escalation on restart exhaustion.
/// @satisfies VICTORIOS-SVC-001-01
enum class ServiceCriticality : uint8_t {
    /// @brief Non-essential service isolating into `Failed` on exhaustion.
    Optional = 0U,
    /// @brief Important service isolating into `Failed` and pausing dependents.
    Important = 1U,
    /// @brief Critical service triggering generation rollback or emergency shell.
    Critical = 2U
};

/// @brief Hierarchical supervision tree restart escalation strategy.
/// @satisfies VICTORIOS-SVC-001-01
enum class SupervisionStrategy : uint8_t {
    /// @brief Restart only the faulted child service.
    OneForOne = 0U,
    /// @brief Restart all sibling services sharing the same supervisor.
    OneForAll = 1U,
    /// @brief Restart the faulted child and siblings started after it.
    RestForOne = 2U
};

/// @brief Mechanism used by a service to signal startup readiness.
/// @satisfies VICTORIOS-SVC-001-01
enum class ServiceReadinessMode : uint8_t {
    /// @brief One-shot inherited readiness pipe descriptor closed after notification.
    NotifyFd = 0U,
    /// @brief Readiness triggered once the declared socket completes binding.
    SocketBind = 1U,
    /// @brief Immediate readiness on spawn for unmodified binaries and consoles.
    Immediate = 2U
};

/// @brief Standard input and output routing mode for a supervised process.
/// @satisfies VICTORIOS-SVC-001-01
enum class ServiceStdioMode : uint8_t {
    /// @brief Background daemon routed into a bounded `4 kB` log ring buffer.
    RingBuffer = 0U,
    /// @brief Foreground interactive console bound directly to the system VTY.
    Console = 1U
};

/// @brief Typed capability channel exported or imported by a service.
/// @satisfies VICTORIOS-SVC-001-01
enum class ServiceCapKind : uint8_t {
    /// @brief Pre-bound `TCP` listening socket capability.
    TcpSocket = 0U,
    /// @brief Pre-bound `UDP` listening socket capability.
    UdpSocket = 1U,
    /// @brief Pre-bound `AF_UNIX` stream socket capability.
    UnixSocket = 2U,
    /// @brief Capability-gated kernel `IPC` endpoint.
    IpcEndpoint = 3U,
    /// @brief Required `VFS` mount or directory path.
    VfsPath = 4U
};

/// @brief Bounded descriptor for one provided or required service capability.
/// @satisfies VICTORIOS-SVC-001-01
struct ServiceCapability {
    /// @brief Capability transport or resource category.
    ServiceCapKind kind { ServiceCapKind::IpcEndpoint };
    /// @brief Logical capability identifier for `IPC` or socket matching.
    char name[kMaxServiceCapNameLen] {};
    /// @brief Canonical absolute path for `UnixSocket` or `VfsPath` capabilities.
    char path[kMaxManifestPathLen] {};
    /// @brief Bound port number (`1..65535`) for `TCP` or `UDP` capabilities.
    uint16_t port { 0U };
    /// @brief True when network binding restricts traffic strictly to `127.0.0.1`.
    bool loopbackOnly { true };
};

/// @brief Unified bounded service and confinement manifest parsed from JSON.
/// @satisfies VICTORIOS-SVC-001-01
struct ServiceManifest {
    /// @brief Embedded version-one application confinement manifest.
    AppManifest base {};
    /// @brief Declared source schema version (`2` for service manifests).
    uint32_t manifestVersion { 0U };
    /// @brief Canonical absolute path to the service executable.
    char binaryPath[kMaxServiceBinaryPathLen] {};
    /// @brief Pinned `256`-bit binary digest (`SHA-256` or `BLAKE3`).
    uint8_t binaryDigest[kServiceDigestBytes] {};
    /// @brief True when `binaryDigest` carried a valid 64-hex-digit digest.
    bool hasDigest { false };
    /// @brief Logical parent supervisor name (`"root"` for top-level services).
    char supervisorName[kMaxManifestNameLen] {};
    /// @brief Resilience tier governing restart or standby behaviour.
    ServiceTier tier { ServiceTier::Supervised };
    /// @brief Criticality tier governing failure escalation.
    ServiceCriticality criticality { ServiceCriticality::Important };
    /// @brief Supervision tree restart strategy applied to children.
    SupervisionStrategy strategy { SupervisionStrategy::OneForOne };
    /// @brief Readiness notification mechanism expected during startup.
    ServiceReadinessMode readinessMode { ServiceReadinessMode::NotifyFd };
    /// @brief Maximum startup readiness timeout in `ms` (`100..60000`).
    uint32_t readinessTimeoutMs { 5000U };
    /// @brief Standard I/O routing mode (`RingBuffer` or `Console`).
    ServiceStdioMode stdioMode { ServiceStdioMode::RingBuffer };
    /// @brief Maximum abnormal restarts permitted before latching `Failed`.
    uint32_t maxRestarts { 3U };
    /// @brief Initial exponential restart backoff delay in `ms` (`50..30000`).
    uint32_t baseBackoffMs { 200U };
    /// @brief Bounded array of capabilities exported by this service.
    ServiceCapability provides[kMaxServiceProvides] {};
    /// @brief Number of valid entries in `provides`.
    size_t provideCount { 0U };
    /// @brief Bounded array of capabilities imported by this service.
    ServiceCapability requiredCaps[kMaxServiceRequires] {};
    /// @brief Number of valid entries in `requiredCaps`.
    size_t requireCount { 0U };
};

/// @brief Error codes returned when parsing or validating service manifests.
/// @satisfies VICTORIOS-SVC-001-01
enum class ServiceManifestError : uint8_t {
    /// @brief Manifest parsed and validated cleanly.
    Ok = 0U,
    /// @brief Input byte span was empty.
    EmptyInput = 1U,
    /// @brief Input JSON syntax was malformed.
    SyntaxError = 2U,
    /// @brief Input contained an unsupported field name.
    UnsupportedKeyword = 3U,
    /// @brief String, integer, or array exceeded static bounds.
    BoundsExceeded = 4U,
    /// @brief One or more mandatory fields were absent.
    MissingRequired = 5U,
    /// @brief Field value violated its allowed domain or format.
    InvalidValue = 6U,
    /// @brief Hardened posture required a pinned digest that was absent.
    DigestRequired = 7U,
    /// @brief Computed executable digest disagreed with the pinned manifest digest.
    DigestMismatch = 8U
};

} // namespace victorios::sys
