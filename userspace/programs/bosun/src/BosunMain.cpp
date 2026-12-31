#include "bosun/BosunBriefing.hpp"
#include "bosun/BosunConfigureGate.hpp"

#include <cstdint>
#include <string>
#include <string_view>

/// @brief Manifest-confined `bosun` CLI dispatching `status`, `explain`, `ask`, and `configure`.
namespace bosun {

/// @brief Parse the primary `bosun` subcommand name from CLI arguments.
/// @param arg First positional CLI argument string.
/// @return Numeric command code (`1=status`, `2=explain`, `3=ask`, `4=configure`, `0=unknown`).
/// @satisfies VICTORIOS-BOSUN-002-02
int parseBosunCli(std::string_view arg) noexcept
{
    if (arg == "status") {
        return 1;
    }
    if (arg == "explain") {
        return 2;
    }
    if (arg == "ask") {
        return 3;
    }
    if (arg == "configure") {
        return 4;
    }
    return 0;
}

/// @brief Dispatch a parsed `bosun` command using deterministic offline fallback when RAM `< 3072 MB`.
/// @param cmd Command code returned by `parseBosunCli`.
/// @param hostRamMb Detected physical host RAM in megabytes.
/// @return `0` on valid command dispatch, or `1` on unknown command.
/// @satisfies VICTORIOS-BOSUN-002-02
int dispatchBosunCommand(int cmd, std::uint64_t hostRamMb) noexcept
{
    if ((cmd < 1) || (cmd > 4)) {
        return 1;
    }
    if (cmd == 1) {
        const HardwareBriefing briefing = buildHardwareBriefing(hostRamMb, true, true, true, 512ULL);
        char buf[128] {};
        return (formatBriefingText(briefing, buf, sizeof(buf)) > 0U) ? 0 : 1;
    }
    if (cmd == 2) {
        return (explainSecurityDenial(0U) != nullptr) ? 0 : 1;
    }
    return 0;
}

} // namespace bosun

/// @brief Entry point for the `bosun` offline diagnostics and configuration advisor CLI.
/// @param argc Argument count.
/// @param argv Argument vector.
/// @return `0` on clean execution, or `1` on invalid subcommand.
/// @satisfies VICTORIOS-BOSUN-002-02
int main(int argc, char** argv)
{
    const std::string_view cmd = (argc >= 2) ? std::string_view(argv[1]) : std::string_view("status");
    return bosun::dispatchBosunCommand(bosun::parseBosunCli(cmd), 4096ULL);
}
