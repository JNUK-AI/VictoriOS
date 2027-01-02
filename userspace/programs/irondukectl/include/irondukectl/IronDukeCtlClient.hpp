#pragma once

#include "ironduke/cli/AccessibleDiagnostics.hpp"
#include "ironduke/cli/CommandRouter.hpp"
#include "ironduke/ipc/IronDukeProtocol.hpp"

#include <stddef.h>
#include <stdint.h>

/// @brief VictoriOS operator command-line utility for live and offline Iron Duke volumes.
namespace irondukectl {

/// @brief Execution transport selected for one `irondukectl` invocation.
/// @satisfies VICTORIOS-IRONDUKE-005-03
enum class CtlTransportMode : uint8_t {
    /// @brief Metadata or syntax-error command requiring zero device or file opens.
    InfoOnly = 0U,
    /// @brief Live control command routed through `/dev/ironduke`.
    LiveDevice = 1U,
    /// @brief Offline volume command operating on a single image path or built-in conformance.
    OfflineImage = 2U,
};

/// @brief Immediate `pledge` and `unveil` confinement policy applied before opening targets.
/// @satisfies VICTORIOS-IRONDUKE-005-03
struct CtlSandboxPolicy {
    /// @brief Active transport mode driving confinement scope.
    CtlTransportMode mode { CtlTransportMode::InfoOnly };
    /// @brief Single path granted through `unveil`, or `nullptr` for `InfoOnly`.
    const char* unveilPath { nullptr };
    /// @brief Permission string (`"rw"` or `"rwc"`) paired with `unveilPath`.
    const char* unveilRights { "" };
    /// @brief Irrevocable `pledge` promise string applied before I/O.
    const char* pledgePromises { "stdio" };
    /// @brief Always false; `irondukectl` never executes child binaries.
    bool allowExec { false };
};

/// @brief Injectable confinement callbacks used to enforce and verify `pledge`/`unveil` ordering.
/// @satisfies VICTORIOS-IRONDUKE-005-03
struct CtlSandboxHooks {
    /// @brief Opaque caller context pointer passed to both callbacks.
    void* ctx { nullptr };
    /// @brief Callback applying one `unveil(path, rights)` rule or locking with `(nullptr, nullptr)`.
    bool (*unveilFn)(void* ctx, const char* path, const char* rights) noexcept { nullptr };
    /// @brief Callback applying `pledge(promises)`.
    bool (*pledgeFn)(void* ctx, const char* promises) noexcept { nullptr };
};

/// @brief Injectable live `/dev/ironduke` dispatch hook used by tests and platform adapters.
/// @satisfies VICTORIOS-IRONDUKE-005-02
struct LiveDeviceHooks {
    /// @brief Opaque caller context pointer passed to `ioctlFn`.
    void* ctx { nullptr };
    /// @brief Callback forwarding one `IronDukeOp` request against `/dev/ironduke`.
    int64_t (*ioctlFn)(
        void* ctx, uint64_t opcode, const char* targetPath, uint8_t* payload, size_t payloadLen) noexcept { nullptr };
};

/// @brief Select `InfoOnly`, `LiveDevice`, or `OfflineImage` mode for parsed arguments.
/// @param args Parsed operator command-line descriptor.
/// @return Resolved `CtlTransportMode`.
/// @satisfies VICTORIOS-IRONDUKE-005-02
CtlTransportMode selectTransportMode(const ironduke::cli::ParsedArgs& args) noexcept;

/// @brief Derive the minimal `pledge` and `unveil` confinement policy for parsed arguments.
/// @param args Parsed operator command-line descriptor.
/// @return Minimal `CtlSandboxPolicy` enforcing single-target confinement and zero `exec`.
/// @satisfies VICTORIOS-IRONDUKE-005-02
CtlSandboxPolicy buildSandboxPolicy(const ironduke::cli::ParsedArgs& args) noexcept;

/// @brief Map a kernel or `ioctl` status code into `IronDukeExitCode` (`0..4`).
/// @param rc Zero on success, or negative POSIX errno value on failure.
/// @return Deterministic `IronDukeExitCode` in `[0, 4]`.
/// @satisfies VICTORIOS-IRONDUKE-005-02
ironduke::cli::IronDukeExitCode classifyExitCode(int64_t rc) noexcept;

/// @brief Translate a live `irondukectl` subcommand into its native `IronDukeOp` opcode.
/// @param cmd Parsed CLI command enum value.
/// @param outOp Output `IronDukeOp` populated when `cmd` supports live dispatch.
/// @return True when `cmd` maps to a live `/dev/ironduke` opcode.
/// @satisfies VICTORIOS-IRONDUKE-005-02
bool mapCliCommandToLiveOp(ironduke::cli::CliCommand cmd, ironduke::ipc::IronDukeOp& outOp) noexcept;

/// @brief Execute one live `/dev/ironduke` command via hooks or `open`/`ioctl`/`close`.
/// @param args Parsed operator command-line descriptor.
/// @param hooks Optional injectable dispatch hooks (`nullptr` opens `/dev/ironduke`).
/// @param outDiag Destination diagnostic record receiving message and exit code.
/// @return Classified `IronDukeExitCode` (`0..4`).
/// @satisfies VICTORIOS-IRONDUKE-005-02
ironduke::cli::IronDukeExitCode executeLiveCommand(const ironduke::cli::ParsedArgs& args, const LiveDeviceHooks* hooks,
    ironduke::cli::DiagnosticRecord& outDiag) noexcept;

/// @brief Execute an offline `mkfs`, image-inspection, or `conformance` command.
/// @param args Parsed operator command-line descriptor.
/// @param outDiag Destination diagnostic record receiving message and exit code.
/// @return Classified `IronDukeExitCode` (`0..4`).
/// @satisfies VICTORIOS-IRONDUKE-005-02
ironduke::cli::IronDukeExitCode executeOfflineCommand(
    const ironduke::cli::ParsedArgs& args, ironduke::cli::DiagnosticRecord& outDiag) noexcept;

/// @brief Route one parsed `irondukectl` command across info, live, or offline handlers.
/// @param args Parsed operator command-line descriptor.
/// @param liveHooks Optional injectable live device hooks.
/// @param outDiag Destination diagnostic record receiving message and exit code.
/// @return Classified `IronDukeExitCode` (`0..4`).
/// @satisfies VICTORIOS-IRONDUKE-005-02
ironduke::cli::IronDukeExitCode routeCommand(const ironduke::cli::ParsedArgs& args, const LiveDeviceHooks* liveHooks,
    ironduke::cli::DiagnosticRecord& outDiag) noexcept;

} // namespace irondukectl
