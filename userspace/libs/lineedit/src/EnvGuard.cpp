#include "lineedit/EnvGuard.hpp"

#include "lineedit/Sha256.hpp"
#include "json/Parser.hpp"
#include "json/Schema.hpp"
#include "json/Serializer.hpp"

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>

namespace lineedit {

namespace {

/// @brief Draft-07 schema strictly restricting `.vsh-env.json` to declarative mutations.
constexpr std::string_view kEnvPatchSchemaJson { R"({
  "type": "object",
  "additionalProperties": false,
  "properties": {
    "set": { "type": "object" },
    "unset": { "type": "array", "items": { "type": "string", "minLength": 1 } },
    "path_prepend": { "type": "array", "items": { "type": "string", "minLength": 1 } },
    "path_append": { "type": "array", "items": { "type": "string", "minLength": 1 } }
  }
})" };

/// @brief Read string elements from an optional JSON array field.
/// @param[in] root Root JSON object.
/// @param[in] key Field name.
/// @return Vector of extracted strings.
/// @satisfies VICTORIOS-LINEEDIT-016
[[nodiscard]] std::vector<std::string> readStringArray(const json::Value& root, std::string_view key)
{
    std::vector<std::string> out;
    const json::Value* val { root.find(key) };
    if ((val == nullptr) || !val->isArray()) {
        return out;
    }
    for (const json::Value& elem : val->asArray()) {
        if (elem.isString()) {
            out.push_back(elem.asString());
        }
    }
    return out;
}

/// @brief Record the original value of `name` once before the active patch mutates it.
/// @param[in] name Variable name.
/// @param[in,out] saved Snapshot vector.
/// @param[in] envOps Environment reader.
/// @satisfies VICTORIOS-LINEEDIT-016
void snapshotOnce(std::string_view name, std::vector<SavedEnvVar>& saved, const EnvOps& envOps)
{
    for (const SavedEnvVar& item : saved) {
        if (item.name == name) {
            return;
        }
    }
    const std::optional<std::string> current { envOps.getVar(name) };
    saved.push_back(SavedEnvVar { std::string(name), current.has_value(), current.value_or("") });
}

/// @brief Resolve relative `PATH` entries against `baseDir`.
/// @param[in] entry Raw path entry.
/// @param[in] baseDir Directory containing `.vsh-env.json`.
/// @return Resolved path string.
/// @satisfies VICTORIOS-LINEEDIT-016
[[nodiscard]] std::string resolveEntryPath(std::string_view entry, std::string_view baseDir)
{
    if (entry.starts_with('/')) {
        return std::string(entry);
    }
    return std::filesystem::path(baseDir).append(entry).lexically_normal().string();
}

/// @brief Normalise a manifest path to canonical absolute form when possible.
/// @param[in] path Input path.
/// @return Canonical path string or lexically normal fallback.
/// @satisfies VICTORIOS-LINEEDIT-016
[[nodiscard]] std::string normalisePath(std::string_view path)
{
    std::error_code ec;
    const std::filesystem::path canon { std::filesystem::weakly_canonical(std::filesystem::path(path), ec) };
    return ec ? std::filesystem::path(path).lexically_normal().string() : canon.string();
}

/// @brief Read a `.vsh-env.json` manifest within `kSha256MaxFileBytes`.
/// @param[in] path Normalised manifest path.
/// @return Optional file bytes (nullopt when absent), or error string.
/// @satisfies VICTORIOS-LINEEDIT-016
[[nodiscard]] std::expected<std::optional<std::string>, std::string> readManifestBounded(const std::string& path)
{
    std::ifstream file(path, std::ios::binary | std::ios::ate);
    if (!file.is_open()) {
        return std::optional<std::string> {};
    }
    const std::streamoff size { file.tellg() };
    if ((size < 0) || (static_cast<std::size_t>(size) > kSha256MaxFileBytes)) {
        return std::unexpected("manifest exceeds maximum size: " + path);
    }
    file.seekg(0, std::ios::beg);
    std::string content(static_cast<std::size_t>(size), '\0');
    if (size > 0) {
        file.read(content.data(), size);
        if (!file) {
            return std::unexpected("failed to read manifest: " + path);
        }
    }
    return std::optional<std::string> { std::move(content) };
}

} // namespace

/// @satisfies VICTORIOS-LINEEDIT-016
std::optional<std::string> PosixEnvOps::getVar(std::string_view name) const
{
    const std::string key { name };
    const char* val { std::getenv(key.c_str()) };
    if (val == nullptr) {
        return std::nullopt;
    }
    return std::string(val);
}

/// @satisfies VICTORIOS-LINEEDIT-016
bool PosixEnvOps::setVar(std::string_view name, std::string_view value)
{
    const std::string key { name };
    const std::string val { value };
    return setenv(key.c_str(), val.c_str(), 1) == 0;
}

/// @satisfies VICTORIOS-LINEEDIT-016
bool PosixEnvOps::unsetVar(std::string_view name)
{
    const std::string key { name };
    return unsetenv(key.c_str()) == 0;
}

/// @satisfies VICTORIOS-LINEEDIT-016
std::expected<EnvPatch, std::string> parseEnvPatchJson(std::string_view jsonText)
{
    const std::expected<json::Value, json::ParseError> schema { json::parse(kEnvPatchSchemaJson) };
    const std::expected<json::Value, json::ParseError> parsed { json::parse(jsonText) };
    if (!schema.has_value() || !parsed.has_value()) {
        return std::unexpected("failed to parse .vsh-env.json");
    }
    const std::expected<void, json::ValidationError> valid { json::validate(*parsed, *schema) };
    if (!valid.has_value()) {
        return std::unexpected("invalid .vsh-env.json schema: " + valid.error().detail);
    }
    EnvPatch patch;
    const json::Value* setVal { parsed->find("set") };
    if ((setVal != nullptr) && setVal->isObject()) {
        for (const std::pair<std::string, json::Value>& pair : setVal->asObject()) {
            if (!pair.second.isString()) {
                return std::unexpected("env 'set' values must be strings");
            }
            patch.setVars.emplace_back(pair.first, pair.second.asString());
        }
    }
    patch.unsetVars   = readStringArray(*parsed, "unset");
    patch.pathPrepend = readStringArray(*parsed, "path_prepend");
    patch.pathAppend  = readStringArray(*parsed, "path_append");
    return patch;
}

/// @satisfies VICTORIOS-LINEEDIT-016
std::expected<std::string, std::string> EnvAllowlist::allowFile(std::string_view manifestPath)
{
    const std::string norm { normalisePath(manifestPath) };
    const std::expected<std::string, std::string> digest { sha256FileHex(norm) };
    if (!digest.has_value()) {
        return std::unexpected(digest.error());
    }
    allowDigest(norm, *digest);
    return *digest;
}

/// @satisfies VICTORIOS-LINEEDIT-016
void EnvAllowlist::allowDigest(std::string_view manifestPath, std::string_view sha256)
{
    m_entries[normalisePath(manifestPath)] = std::string(sha256);
}

/// @satisfies VICTORIOS-LINEEDIT-016
bool EnvAllowlist::revoke(std::string_view manifestPath)
{
    return m_entries.erase(normalisePath(manifestPath)) > 0U;
}

/// @satisfies VICTORIOS-LINEEDIT-016
bool EnvAllowlist::isAllowed(std::string_view manifestPath, std::string_view actualSha256) const noexcept
{
    const std::map<std::string, std::string>::const_iterator it { m_entries.find(normalisePath(manifestPath)) };
    if (it == m_entries.end()) {
        return false;
    }
    return it->second == actualSha256;
}

/// @satisfies VICTORIOS-LINEEDIT-016
std::expected<void, std::string> EnvAllowlist::loadFromFile(std::string_view path)
{
    const std::string pathStr { path };
    std::ifstream file(pathStr);
    if (!file.is_open()) {
        return std::unexpected("failed to open env allowlist: " + pathStr);
    }
    const std::string text((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
    const std::expected<json::Value, json::ParseError> parsed { json::parse(text) };
    if (!parsed.has_value() || !parsed->isObject()) {
        return std::unexpected("invalid env allowlist JSON object");
    }
    m_entries.clear();
    for (const std::pair<std::string, json::Value>& pair : parsed->asObject()) {
        if (pair.second.isString()) {
            m_entries[normalisePath(pair.first)] = pair.second.asString();
        }
    }
    return {};
}

/// @satisfies VICTORIOS-LINEEDIT-016
std::expected<void, std::string> EnvAllowlist::saveToFile(std::string_view path) const
{
    json::Value::Object obj;
    for (const std::pair<const std::string, std::string>& pair : m_entries) {
        obj.emplace_back(pair.first, json::Value(pair.second));
    }
    const std::expected<std::string, json::SerializeErrorCode> text { json::serialize(json::Value(std::move(obj))) };
    if (!text.has_value()) {
        return std::unexpected("failed to serialise env allowlist JSON");
    }
    const std::string pathStr { path };
    const std::filesystem::path parent { std::filesystem::path(pathStr).parent_path() };
    if (!parent.empty()) {
        std::error_code ec;
        std::filesystem::create_directories(parent, ec);
    }
    std::ofstream file(pathStr, std::ios::trunc);
    if (!file.is_open()) {
        return std::unexpected("failed to write env allowlist: " + pathStr);
    }
    file << *text;
    return {};
}

/// @satisfies VICTORIOS-LINEEDIT-016
const std::map<std::string, std::string>& EnvAllowlist::entries() const noexcept
{
    return m_entries;
}

/// @satisfies VICTORIOS-LINEEDIT-016
std::expected<bool, std::string> EnvGuard::onEnterDirectory(
    std::string_view directory, const EnvAllowlist& allowlist, EnvOps& envOps)
{
    const std::string manifestPath { normalisePath(std::string(directory) + "/.vsh-env.json") };
    const std::expected<std::optional<std::string>, std::string> readRes { readManifestBounded(manifestPath) };
    if (!readRes.has_value()) {
        onLeaveDirectory(envOps);
        return std::unexpected(readRes.error());
    }
    if (!readRes->has_value()) {
        onLeaveDirectory(envOps);
        return false;
    }
    const std::string& content { **readRes };
    const std::string digest { sha256Hex(content) };
    if ((manifestPath == m_activeManifest) && (digest == m_activeDigest) && allowlist.isAllowed(manifestPath, digest)) {
        return true;
    }
    onLeaveDirectory(envOps);
    if (!allowlist.isAllowed(manifestPath, digest)) {
        return std::unexpected("blocked unapproved .vsh-env.json: " + manifestPath);
    }
    const std::expected<EnvPatch, std::string> patch { parseEnvPatchJson(content) };
    if (!patch.has_value()) {
        return std::unexpected(patch.error());
    }
    applyPatch(*patch, directory, envOps);
    m_activeManifest = manifestPath;
    m_activeDigest   = digest;
    return true;
}

/// @satisfies VICTORIOS-LINEEDIT-016
void EnvGuard::onLeaveDirectory(EnvOps& envOps)
{
    for (std::size_t i { m_savedVars.size() }; i > 0U; --i) {
        const SavedEnvVar& item { m_savedVars[i - 1U] };
        const bool ok { item.existed ? envOps.setVar(item.name, item.value) : envOps.unsetVar(item.name) };
        if (!ok) {
            continue;
        }
    }
    m_savedVars.clear();
    m_activeManifest.clear();
    m_activeDigest.clear();
}

/// @satisfies VICTORIOS-LINEEDIT-016
std::string_view EnvGuard::activeManifest() const noexcept
{
    return m_activeManifest;
}

/// @satisfies VICTORIOS-LINEEDIT-016
void EnvGuard::applyPatch(const EnvPatch& patch, std::string_view baseDir, EnvOps& envOps)
{
    for (const std::pair<std::string, std::string>& pair : patch.setVars) {
        snapshotOnce(pair.first, m_savedVars, envOps);
        const bool ok { envOps.setVar(pair.first, pair.second) };
        if (!ok) {
            continue;
        }
    }
    for (const std::string& name : patch.unsetVars) {
        snapshotOnce(name, m_savedVars, envOps);
        const bool ok { envOps.unsetVar(name) };
        if (!ok) {
            continue;
        }
    }
    if (!patch.pathPrepend.empty() || !patch.pathAppend.empty()) {
        snapshotOnce("PATH", m_savedVars, envOps);
        std::string pathVal { envOps.getVar("PATH").value_or("") };
        for (std::size_t i { patch.pathPrepend.size() }; i > 0U; --i) {
            const std::string resolved { resolveEntryPath(patch.pathPrepend[i - 1U], baseDir) };
            pathVal = pathVal.empty() ? resolved : (resolved + ":" + pathVal);
        }
        for (const std::string& item : patch.pathAppend) {
            const std::string resolved { resolveEntryPath(item, baseDir) };
            pathVal = pathVal.empty() ? resolved : (pathVal + ":" + resolved);
        }
        const bool ok { envOps.setVar("PATH", pathVal) };
        if (!ok) {
            return;
        }
    }
}

} // namespace lineedit
