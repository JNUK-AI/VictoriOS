#include "vsh/Config.hpp"

#include "lineedit/SafeIo.hpp"
#include "json/Parser.hpp"
#include "json/Schema.hpp"

#include <cstdlib>

namespace vsh {

namespace {

/// @brief Draft-07 schema governing `vsh` JSON configuration files.
constexpr std::string_view kConfigSchemaJson { R"({
  "type": "object",
  "additionalProperties": false,
  "properties": {
    "prompt": { "type": "string" },
    "historyFile": { "type": "string" },
    "historyLimit": { "type": "integer", "minimum": 1, "maximum": 100000 },
    "frecencyFile": { "type": "string" },
    "allowlistFile": { "type": "string" },
    "rcFile": { "type": "string" },
    "completionDirs": { "type": "array", "items": { "type": "string" } },
    "plugins": {
      "type": "array",
      "items": {
        "type": "object",
        "additionalProperties": false,
        "required": ["name", "module", "sha256", "hooks"],
        "properties": {
          "name": { "type": "string", "minLength": 1 },
          "module": { "type": "string", "minLength": 1 },
          "sha256": { "type": "string", "minLength": 64 },
          "entry": { "type": "string" },
          "hooks": { "type": "array", "items": { "type": "string" } },
          "grants": { "type": "array", "items": { "type": "string" } }
        }
      }
    }
  }
})" };

/// @brief Map a string hook name from JSON config to `lineedit::PluginHook`.
/// @param[in] name Hook identifier string.
/// @return Mapped enumerator or `std::nullopt`.
/// @satisfies VICTORIOS-VSH-025
[[nodiscard]] std::optional<lineedit::PluginHook> parseHookName(std::string_view name) noexcept
{
    if (name == "on_prompt") {
        return lineedit::PluginHook::OnPrompt;
    }
    if (name == "on_chdir") {
        return lineedit::PluginHook::OnChdir;
    }
    if (name == "on_complete") {
        return lineedit::PluginHook::OnComplete;
    }
    if (name == "on_highlight") {
        return lineedit::PluginHook::OnHighlight;
    }
    if (name == "on_preexec") {
        return lineedit::PluginHook::OnPreexec;
    }
    if (name == "on_postexec") {
        return lineedit::PluginHook::OnPostexec;
    }
    return std::nullopt;
}

/// @brief Read an optional string field from a JSON object into `target`.
/// @param[in] root Root JSON object.
/// @param[in] key Field name.
/// @param[out] target Destination string updated when present.
/// @satisfies VICTORIOS-VSH-025
void assignStringIfPresent(const json::Value& root, std::string_view key, std::string& target)
{
    const json::Value* val { root.find(key) };
    if ((val != nullptr) && val->isString()) {
        target = val->asString();
    }
}

/// @brief Parse one validated plugin entry into a `lineedit::PluginSpec`.
/// @param[in] elem JSON plugin specification object.
/// @return Parsed `PluginSpec` or error string.
/// @satisfies VICTORIOS-VSH-025
[[nodiscard]] std::expected<lineedit::PluginSpec, std::string> parsePluginSpec(const json::Value& elem)
{
    lineedit::PluginSpec spec;
    spec.name           = elem.find("name")->asString();
    spec.modulePath     = elem.find("module")->asString();
    spec.expectedSha256 = elem.find("sha256")->asString();
    assignStringIfPresent(elem, "entry", spec.entryExport);
    for (const json::Value& hVal : elem.find("hooks")->asArray()) {
        const std::optional<lineedit::PluginHook> hook { parseHookName(hVal.asString()) };
        if (!hook.has_value()) {
            return std::unexpected("unknown plugin hook: " + hVal.asString());
        }
        spec.hooks.push_back(*hook);
    }
    const json::Value* grantsVal { elem.find("grants") };
    if ((grantsVal != nullptr) && grantsVal->isArray()) {
        for (const json::Value& gVal : grantsVal->asArray()) {
            spec.grants.insert(gVal.asString());
        }
    }
    return spec;
}

} // namespace

/// @satisfies VICTORIOS-VSH-022
ShellConfig defaultConfig()
{
    const char* homeEnv { std::getenv("HOME") };
    ShellConfig cfg;
    cfg.prompt       = "vsh> ";
    cfg.historyLimit = 4096U;
    if ((homeEnv == nullptr) || (homeEnv[0] == '\0')) {
        return cfg;
    }
    const std::string base { std::string(homeEnv) + "/.config/vsh" };
    cfg.historyFile   = base + "/history.json";
    cfg.frecencyFile  = base + "/frecency.json";
    cfg.allowlistFile = base + "/env_allowlist.json";
    cfg.rcFile        = std::string(homeEnv) + "/.vshrc";
    cfg.completionDirs.push_back(base + "/completions");
    return cfg;
}

/// @brief Populate completion directories and plugins from a validated config object.
/// @param[in] root Validated JSON configuration object.
/// @param[in,out] cfg Destination configuration record.
/// @return Empty expected on success, or an error string.
/// @satisfies VICTORIOS-VSH-025
[[nodiscard]] std::expected<void, std::string> applyConfigCollections(const json::Value& root, ShellConfig& cfg)
{
    const json::Value* dirsVal { root.find("completionDirs") };
    if ((dirsVal != nullptr) && dirsVal->isArray()) {
        cfg.completionDirs.clear();
        for (const json::Value& dVal : dirsVal->asArray()) {
            cfg.completionDirs.push_back(dVal.asString());
        }
    }
    const json::Value* pluginsVal { root.find("plugins") };
    if ((pluginsVal != nullptr) && pluginsVal->isArray()) {
        for (const json::Value& pVal : pluginsVal->asArray()) {
            const std::expected<lineedit::PluginSpec, std::string> spec { parsePluginSpec(pVal) };
            if (!spec.has_value()) {
                return std::unexpected(spec.error());
            }
            cfg.plugins.push_back(*spec);
        }
    }
    return {};
}

/// @satisfies VICTORIOS-VSH-022
std::expected<ShellConfig, std::string> parseConfigJson(std::string_view jsonText)
{
    const std::expected<json::Value, json::ParseError> schema { json::parse(kConfigSchemaJson) };
    const std::expected<json::Value, json::ParseError> parsed { json::parse(jsonText) };
    if (!schema.has_value() || !parsed.has_value()) {
        return std::unexpected("failed to parse vsh config JSON");
    }
    const std::expected<void, json::ValidationError> valid { json::validate(*parsed, *schema) };
    if (!valid.has_value()) {
        return std::unexpected("invalid vsh config: " + valid.error().detail);
    }
    ShellConfig cfg { defaultConfig() };
    assignStringIfPresent(*parsed, "prompt", cfg.prompt);
    assignStringIfPresent(*parsed, "historyFile", cfg.historyFile);
    assignStringIfPresent(*parsed, "frecencyFile", cfg.frecencyFile);
    assignStringIfPresent(*parsed, "allowlistFile", cfg.allowlistFile);
    assignStringIfPresent(*parsed, "rcFile", cfg.rcFile);
    const json::Value* limitVal { parsed->find("historyLimit") };
    if ((limitVal != nullptr) && (limitVal->kind() == json::ValueKind::Integer)) {
        static constexpr std::int64_t kMaxHistoryLimit { 100000 };
        const std::int64_t raw { limitVal->asInt64() };
        if ((raw < 1) || (raw > kMaxHistoryLimit)) {
            return std::unexpected("historyLimit must be between 1 and 100000");
        }
        cfg.historyLimit = static_cast<std::size_t>(raw);
    }
    const std::expected<void, std::string> extra { applyConfigCollections(*parsed, cfg) };
    if (!extra.has_value()) {
        return std::unexpected(extra.error());
    }
    return cfg;
}

/// @satisfies VICTORIOS-VSH-022
std::expected<ShellConfig, std::string> loadConfigFile(std::string_view path)
{
    const std::expected<std::string, std::string> text { lineedit::readRegularFileBounded(path, 256U * 1024U) };
    if (!text.has_value()) {
        return std::unexpected("cannot load config file: " + text.error());
    }
    return parseConfigJson(*text);
}

} // namespace vsh
