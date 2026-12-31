#pragma once

#include "lineedit/PluginHost.hpp"

#include <cstddef>
#include <expected>
#include <string>
#include <string_view>
#include <vector>

namespace vsh {

/// @brief Schema-validated `vsh` configuration record loaded from `JSON`.
/// @satisfies VICTORIOS-VSH-022
struct ShellConfig final {
    /// @brief Default prompt prefix string.
    std::string prompt { "vsh> " };
    /// @brief Path to persistent history `JSON` file.
    std::string historyFile;
    /// @brief Maximum retained command history entries.
    std::size_t historyLimit { 4096U };
    /// @brief Path to persistent frecency `JSON` file.
    std::string frecencyFile;
    /// @brief Path to persistent `.vsh-env.json` digest allowlist.
    std::string allowlistFile;
    /// @brief Optional interactive startup script path.
    std::string rcFile;
    /// @brief Directories scanned for declarative completion schemas.
    std::vector<std::string> completionDirs;
    /// @brief Pinned `WSBC` plugin specifications.
    std::vector<lineedit::PluginSpec> plugins;
};

/// @brief Parse and validate a `vsh` `JSON` configuration document.
/// @param[in] jsonText Raw `JSON` configuration text.
/// @return Validated `ShellConfig` or diagnostic error string.
/// @satisfies VICTORIOS-VSH-022
[[nodiscard]] std::expected<ShellConfig, std::string> parseConfigJson(std::string_view jsonText);

/// @brief Load and validate configuration from disk, returning defaults when absent.
/// @param[in] path Configuration file path.
/// @return Validated `ShellConfig` or diagnostic error string.
/// @satisfies VICTORIOS-VSH-022
[[nodiscard]] std::expected<ShellConfig, std::string> loadConfigFile(std::string_view path);

/// @brief Build default paths rooted under `$HOME/.config/vsh`.
/// @return Default `ShellConfig`.
/// @satisfies VICTORIOS-VSH-022
[[nodiscard]] ShellConfig defaultConfig();

} // namespace vsh
