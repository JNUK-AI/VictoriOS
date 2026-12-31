#include "vsh/Config.hpp"
#include "vsh/Shell.hpp"
#include "vsh/Value.hpp"

#include <signal.h>
#include <unistd.h>

#include <iostream>
#include <string>
#include <string_view>

/// @brief Print concise command-line usage instructions for `vsh`.
/// @satisfies VICTORIOS-VSH-024
static void printUsage()
{
    std::cout << "Usage: vsh [--config path] [-c command | script] [--version] [--help]\n";
}

/// @brief Parsed command-line options for `vsh`.
/// @satisfies VICTORIOS-VSH-024
struct CliArgs final {
    /// @brief Optional JSON configuration path.
    std::string configPath;
    /// @brief Inline command passed via `-c`.
    std::string commandStr;
    /// @brief Script file path argument.
    std::string scriptPath;
    /// @brief True when `-c` was supplied.
    bool hasCommand { false };
    /// @brief True when `--version` or `--help` already handled output.
    bool exitEarly { false };
    /// @brief True when command-line parsing failed.
    bool parseError { false };
};

/// @brief Parse command-line flags into a structured `CliArgs` record.
/// @param[in] argc Argument count.
/// @param[in] argv Argument vector.
/// @return Parsed `CliArgs`.
/// @satisfies VICTORIOS-VSH-024
[[nodiscard]] CliArgs parseCliArgs(int argc, char** argv)
{
    CliArgs args;
    for (int i { 1 }; i < argc; ++i) {
        const std::string_view arg { argv[i] };
        if ((arg == "--version") || (arg == "--help")) {
            if (arg == "--version") {
                std::cout << "vsh 0.1.0 (VictoriOS)\n";
            } else {
                printUsage();
            }
            args.exitEarly = true;
            return args;
        }
        if ((arg == "--config") || (arg == "-c")) {
            if ((i + 1) >= argc) {
                std::cerr << "vsh: option requires an argument: " << arg << '\n';
                args.parseError = true;
                return args;
            }
            ++i;
            if (arg == "--config") {
                args.configPath = argv[i];
            } else {
                args.commandStr = argv[i];
                args.hasCommand = true;
            }
            continue;
        }
        args.scriptPath = arg;
        break;
    }
    return args;
}

/// @brief Process entry point for the `vsh` modern shell.
/// @param[in] argc Argument count.
/// @param[in] argv Argument vector.
/// @return Exit status code (`0` on success).
/// @satisfies VICTORIOS-VSH-024
int main(int argc, char** argv)
{
    signal(SIGPIPE, SIG_IGN);
    const CliArgs args { parseCliArgs(argc, argv) };
    if (args.parseError) {
        return 2;
    }
    if (args.exitEarly) {
        return 0;
    }
    const std::expected<vsh::ShellConfig, std::string> cfgRes { args.configPath.empty()
            ? std::expected<vsh::ShellConfig, std::string>(vsh::defaultConfig())
            : vsh::loadConfigFile(args.configPath) };
    if (!cfgRes.has_value()) {
        std::cerr << "vsh: config error: " << cfgRes.error() << '\n';
        return 2;
    }
    vsh::Shell shell(*cfgRes);
    shell.initialise();
    if (args.hasCommand) {
        const std::expected<vsh::Value, vsh::ShellError> res { shell.executeString(args.commandStr) };
        if (!res.has_value()) {
            std::cerr << "vsh: " << res.error().message << '\n';
            return static_cast<int>(res.error().status);
        }
        if (!res->isNull()) {
            std::cout << vsh::formatValueForTty(*res, 120U, isatty(STDOUT_FILENO) != 0);
        }
        return shell.exitRequest().value_or(0);
    }
    if (!args.scriptPath.empty()) {
        return shell.runScriptFile(args.scriptPath);
    }
    return shell.runInteractive();
}
