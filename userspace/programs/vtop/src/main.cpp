#include "vtop/CliOptions.hpp"
#include "vtop/VtopApp.hpp"

#include <csignal>
#include <cstdlib>
#include <iostream>
#include <string_view>
#include <unistd.h>
#include <vector>

/// @brief Entry point for the VictoriOS `vtop` visual host telemetry monitor.
/// @param argc Argument count.
/// @param argv Argument vector.
/// @return `0` on clean exit, `2` on CLI validation error, `1` on terminal initialisation error.
/// @satisfies VTOP-010-02
int main(int argc, char** argv)
{
    (void)::signal(SIGPIPE, SIG_IGN);
    std::vector<std::string_view> args {};
    args.reserve(argc > 0 ? static_cast<std::size_t>(argc) : 0U);
    for (int i = 0; i < argc; ++i)
        args.emplace_back(argv[i] != nullptr ? argv[i] : "");

    const char* envNoColour           = std::getenv("NO_COLOR");
    const vtop::CliParseResult parsed = vtop::parseCliArgs(args, envNoColour);

    if (parsed.status == vtop::CliParseStatus::ShowHelp) {
        std::cout << vtop::formatHelpText();
        return 0;
    }
    if (parsed.status == vtop::CliParseStatus::ShowVersion) {
        std::cout << vtop::formatVersionText();
        return 0;
    }
    if (parsed.status == vtop::CliParseStatus::Error) {
        std::cerr << "vtop: " << parsed.errorMessage << "\n";
        return parsed.exitCode;
    }

    vtop::VtopApp app(parsed.config);
    if (parsed.config.once)
        return app.runOnce(std::cout);
    return app.runLoop(STDIN_FILENO, STDOUT_FILENO);
}
