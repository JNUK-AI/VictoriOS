#include "vtop/CliOptions.hpp"

#include "tui/StyleEncoder.hpp"
#include "vtop/TelemetryParsers.hpp"

namespace vtop {

namespace {

/// @brief Internal helper bundle for strict CLI flag validation.
/// @satisfies VTOP-008-01
struct CliParserDetail final {
    /// @brief Parse a `--view` option string into `DashboardViewKind`.
    /// @param name View name token.
    /// @param out Destination view kind.
    /// @return True when recognised.
    static bool parseViewKind(std::string_view name, DashboardViewKind& out) noexcept
    {
        if (name == "overview")
            out = DashboardViewKind::Overview;
        else if (name == "cpu")
            out = DashboardViewKind::Cpu;
        else if (name == "gpu")
            out = DashboardViewKind::Gpu;
        else if (name == "storage")
            out = DashboardViewKind::Storage;
        else if (name == "network")
            out = DashboardViewKind::Network;
        else if (name == "processes")
            out = DashboardViewKind::Processes;
        else if (name == "reliability")
            out = DashboardViewKind::Reliability;
        else
            return false;
        return true;
    }

    /// @brief Construct a structured CLI error result with exit code `2`.
    /// @param msg Concise error description.
    /// @return Populated `CliParseResult`.
    static CliParseResult makeCliError(std::string msg)
    {
        CliParseResult res {};
        res.status       = CliParseStatus::Error;
        res.errorMessage = std::move(msg);
        res.exitCode     = 2;
        return res;
    }

    /// @brief Parse one value-bearing option (`--interval`, `--view`, `--format`, `--proc-root`).
    /// @param flag Flag name.
    /// @param value Next argument string.
    /// @param cfg Configuration updated in place.
    /// @param errOut Error message when false.
    /// @return True when valid.
    static bool parseValueOption(std::string_view flag, std::string_view value, CliConfig& cfg, std::string& errOut)
    {
        if (flag == "--interval") {
            std::uint64_t ms = 0ULL;
            if (!parseBoundedUint64(value, ms) || (ms < kMinIntervalMs) || (ms > kMaxIntervalMs)) {
                errOut = "Invalid --interval value (expected 100 to 10000 ms).";
                return false;
            }
            cfg.intervalMs = static_cast<std::uint32_t>(ms);
            return true;
        }
        if (flag == "--view") {
            if (!parseViewKind(value, cfg.view)) {
                errOut
                    = "Invalid --view value (expected overview, cpu, gpu, storage, network, processes, reliability).";
                return false;
            }
            return true;
        }
        if (flag == "--format") {
            if (value == "text") {
                cfg.format = SnapshotFormat::Text;
                return true;
            }
            if (value == "json") {
                cfg.format = SnapshotFormat::Json;
                return true;
            }
            errOut = "Invalid --format value (expected text or json).";
            return false;
        }
        if (flag == "--proc-root") {
            if (value.empty()) {
                errOut = "Empty --proc-root path.";
                return false;
            }
            cfg.procRoot = std::string(value);
            return true;
        }
        return false;
    }

    /// @brief Apply one zero-argument boolean flag into `cfg`.
    /// @param arg Option string.
    /// @param cfg Configuration updated in place.
    /// @return True when `arg` matched a boolean flag.
    static bool parseBoolFlag(std::string_view arg, CliConfig& cfg) noexcept
    {
        if (arg == "--once") {
            cfg.once = true;
        } else if (arg == "--interactive") {
            cfg.interactive = true;
        } else if ((arg == "--no-colour") || (arg == "--no-color")) {
            cfg.noColour = true;
        } else if (arg == "--ascii") {
            cfg.asciiOnly = true;
        } else {
            return false;
        }
        return true;
    }

    /// @brief Report whether `arg` requires a following value token.
    /// @param arg Option string.
    /// @return True for value-bearing flags.
    static bool isValueFlag(std::string_view arg) noexcept
    {
        return (arg == "--interval") || (arg == "--view") || (arg == "--format") || (arg == "--proc-root");
    }
};

} // namespace

/// @brief Validate command options and environment settings.
CliParseResult parseCliArgs(std::span<const std::string_view> args, const char* envNoColour)
{
    CliParseResult res {};
    res.config.noColour = tui::StyleEncoder::resolveNoColour(false, envNoColour);

    for (std::size_t i = 1U; i < args.size(); ++i) {
        const std::string_view arg = args[i];
        if ((arg == "--help") || (arg == "-h")) {
            res.status = CliParseStatus::ShowHelp;
            return res;
        }
        if ((arg == "--version") || (arg == "-V")) {
            res.status = CliParseStatus::ShowVersion;
            return res;
        }
        if (CliParserDetail::parseBoolFlag(arg, res.config))
            continue;
        if (!CliParserDetail::isValueFlag(arg))
            return CliParserDetail::makeCliError("Unknown option: " + std::string(arg) + ".");
        if ((i + 1U) >= args.size())
            return CliParserDetail::makeCliError("Missing argument for " + std::string(arg) + ".");
        std::string err {};
        if (!CliParserDetail::parseValueOption(arg, args[++i], res.config, err))
            return CliParserDetail::makeCliError(std::move(err));
    }
    return res;
}

/// @brief Return command usage help text.
std::string formatHelpText()
{
    return "Usage: vtop [OPTIONS]\n"
           "Visual VictoriOS host telemetry monitor (read-only by default).\n\n"
           "Options:\n"
           "  --interval <ms>     Refresh interval from 100 ms to 10000 ms (default 1000 ms)\n"
           "  --view <name>       Initial view: overview|cpu|gpu|storage|network|processes|reliability\n"
           "  --once              Print one snapshot and exit without raw terminal mode\n"
           "  --format <fmt>      Snapshot format for --once: text|json (default text)\n"
           "  --interactive       Start in interactive mode instead of default read-only mode\n"
           "  --no-colour         Disable ANSI colour escapes (also honours NO_COLOR)\n"
           "  --ascii             Use pure ASCII borders, bars, and sparklines\n"
           "  --proc-root <path>  Override procfs root directory (default /proc)\n"
           "  -h, --help          Show this help text and exit\n"
           "  -V, --version       Show version information and exit\n";
}

/// @brief Return program version identification text.
std::string formatVersionText()
{
    return "vtop 0.1.0 (VictoriOS C++23)\n";
}

} // namespace vtop
