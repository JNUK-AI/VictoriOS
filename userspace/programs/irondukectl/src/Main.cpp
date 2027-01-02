#include "irondukectl/IronDukeCtlClient.hpp"

#include <stdio.h>
#include <stdlib.h>

/// @brief VictoriOS operator command-line utility for live and offline Iron Duke volumes.
namespace irondukectl {

/// @brief Apply `pledge` and `unveil` confinement before opening any device or image path.
/// @param policy Confinement policy derived from parsed arguments.
/// @param hooks Optional injectable hooks used by unit and sanitiser tests.
/// @return True when confinement succeeded and `allowExec` remains false.
/// @satisfies VICTORIOS-IRONDUKE-005-03
bool applyCtlSandbox(const CtlSandboxPolicy& policy, const CtlSandboxHooks* hooks) noexcept
{
    if (policy.allowExec || (policy.pledgePromises == nullptr) || (policy.pledgePromises[0] == '\0')) {
        return false;
    }
    if (hooks != nullptr) {
        if ((hooks->unveilFn == nullptr) || (hooks->pledgeFn == nullptr)) {
            return false;
        }
        if ((policy.unveilPath != nullptr) && !hooks->unveilFn(hooks->ctx, policy.unveilPath, policy.unveilRights)) {
            return false;
        }
        if (!hooks->unveilFn(hooks->ctx, nullptr, nullptr)) {
            return false;
        }
        return hooks->pledgeFn(hooks->ctx, policy.pledgePromises);
    }
#if defined(VICTORIOS_RING3_USERLAND) && defined(__x86_64__)
    // Kernel SyscallNumber::Pledge = 64: lock Stdio|Compute|Ipc (+ FsRead|FsWrite for I/O); no Exec or network.
    constexpr uint64_t kSysPledge      = 64ULL;
    constexpr uint64_t kPromiseStdio   = 1ULL << 0U;
    constexpr uint64_t kPromiseCompute = 1ULL << 1U;
    constexpr uint64_t kPromiseFsRead  = 1ULL << 5U;
    constexpr uint64_t kPromiseFsWrite = 1ULL << 6U;
    constexpr uint64_t kPromiseIpc     = 1ULL << 8U;
    constexpr uint64_t kKeepCapCeiling = UINT64_MAX;
    uint64_t promises                  = kPromiseStdio | kPromiseCompute | kPromiseIpc;
    if (policy.mode != CtlTransportMode::InfoOnly) {
        promises |= (kPromiseFsRead | kPromiseFsWrite);
    }
    int64_t rc = 0LL;
    asm volatile("syscall" : "=a"(rc) : "a"(kSysPledge), "D"(promises), "S"(kKeepCapCeiling) : "rcx", "r11", "memory");
    return rc >= 0LL;
#else
    return true;
#endif
}

/// @brief Runtime environment and optional test hooks supplied to `runIronDukeCtl`.
/// @satisfies VICTORIOS-IRONDUKE-005-03
struct CtlRuntimeEnv {
    /// @brief Value of `NO_COLOR` environment variable (nullable).
    const char* noColorEnv { nullptr };
    /// @brief Optional injectable confinement hooks.
    const CtlSandboxHooks* sandboxHooks { nullptr };
    /// @brief Optional injectable live `/dev/ironduke` hooks.
    const LiveDeviceHooks* liveHooks { nullptr };
    /// @brief Output stream receiving rendered diagnostics or help text.
    FILE* outStream { nullptr };
};

/// @brief Execute one complete `irondukectl` invocation with confinement and accessible output.
/// @param argc Argument count including program name.
/// @param argv Argument string vector.
/// @param env Runtime environment, optional hooks, and output stream.
/// @return Structured exit code in `[0, 4]`.
/// @satisfies VICTORIOS-IRONDUKE-005-03
int runIronDukeCtl(int argc, const char* const* argv, const CtlRuntimeEnv& env) noexcept
{
    FILE* const out                      = (env.outStream != nullptr) ? env.outStream : stdout;
    const ironduke::cli::ParsedArgs args = ironduke::cli::parseArgs(argc, argv);
    const bool monochrome                = ironduke::cli::shouldDisableColour(env.noColorEnv, args.noColour);
    const CtlSandboxPolicy policy        = buildSandboxPolicy(args);
    ironduke::cli::DiagnosticRecord diag {};
    if (!applyCtlSandbox(policy, env.sandboxHooks)) {
        diag.code = ironduke::cli::IronDukeExitCode::ConflictError;
        char errBuf[ironduke::cli::kMaxDiagOutputBytes] {};
        size_t errLen = 0U;
        const bool ok = (args.mode == ironduke::cli::OutputMode::Json)
            ? ironduke::cli::renderJson(diag, errBuf, errLen)
            : ironduke::cli::renderPlainText(diag, errBuf, errLen, monochrome);
        if (ok) {
            // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best-effort diagnostic output write
            (void)fputs(errBuf, out);
        }
        return static_cast<int>(ironduke::cli::IronDukeExitCode::ConflictError);
    }
    if (args.command == ironduke::cli::CliCommand::Help) {
        // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best-effort help output write
        (void)fprintf(out, "%s\n", ironduke::cli::helpSummaryText());
        return 0;
    }
    if (args.command == ironduke::cli::CliCommand::Version) {
        // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best-effort version output write
        (void)fprintf(out, "%s\n", ironduke::cli::licenceNoticeText());
        return 0;
    }
    const ironduke::cli::IronDukeExitCode code = routeCommand(args, env.liveHooks, diag);
    char outBuf[ironduke::cli::kMaxDiagOutputBytes] {};
    size_t outLen = 0U;
    const bool ok = (args.mode == ironduke::cli::OutputMode::Json)
        ? ironduke::cli::renderJson(diag, outBuf, outLen)
        : ironduke::cli::renderPlainText(diag, outBuf, outLen, monochrome);
    if (!ok) {
        return static_cast<int>(ironduke::cli::IronDukeExitCode::StorageFault);
    }
    // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best-effort diagnostic output write
    (void)fputs(outBuf, out);
    // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best-effort diagnostic flush before exit
    (void)fflush(out);
    return static_cast<int>(code);
}

} // namespace irondukectl

#if !defined(IRONDUKECTL_TESTING)
#if defined(VICTORIOS_RING3_USERLAND)
/// @brief Process entrypoint for the VictoriOS `/usr/bin/irondukectl` utility.
/// @param argc Argument count passed by the runtime.
/// @param argv Argument vector passed by the runtime.
/// @return Structured exit code in `[0, 4]`.
/// @satisfies VICTORIOS-IRONDUKE-005-03
extern "C" int main(int argc, char** argv)
#else
/// @brief Process entrypoint for the VictoriOS `irondukectl` utility.
/// @param argc Argument count passed by the runtime.
/// @param argv Argument vector passed by the runtime.
/// @return Structured exit code in `[0, 4]`.
/// @satisfies VICTORIOS-IRONDUKE-005-03
int main(int argc, char** argv)
#endif
{
    const irondukectl::CtlRuntimeEnv env { getenv("NO_COLOR"), nullptr, nullptr, stdout };
    return irondukectl::runIronDukeCtl(argc, argv, env);
}
#endif
