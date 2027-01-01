#include "lineedit/EnvGuard.hpp"

#include "lineedit/SafeIo.hpp"
#include "lineedit/Sha256.hpp"
#include "json/Parser.hpp"
#include "json/Schema.hpp"
#include "json/Serializer.hpp"

#include <cstdlib>
#include <filesystem>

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

/// @brief Normalise a directory path to canonical absolute form when possible.
/// @param[in] path Input path.
/// @return Canonical path string or lexically normal fallback.
/// @satisfies VICTORIOS-LINEEDIT-016
[[nodiscard]] std::string normalisePath(std::string_view path)
{
    std::error_code ec;
    const std::filesystem::path canon { std::filesystem::weakly_canonical(std::filesystem::path(path), ec) };
    return ec ? std::filesystem::path(path).lexically_normal().string() : canon.string();
}

/// @brief Canonicalise only the parent directory of a manifest path without following a leaf symlink.
/// @param[in] manifestPath Candidate manifest file path.
/// @return Canonical parent joined with leaf filename.
/// @satisfies VICTORIOS-LINEEDIT-016
[[nodiscard]] std::string canonicalManifestPath(std::string_view manifestPath)
{
    const std::filesystem::path p(manifestPath);
    const std::filesystem::path parent { p.parent_path() };
    if (parent.empty()) {
        return p.lexically_normal().string();
    }
    std::error_code ec;
    const std::filesystem::path canonParent { std::filesystem::weakly_canonical(parent, ec) };
    if (ec) {
        return p.lexically_normal().string();
    }
    return (canonParent / p.filename()).lexically_normal().string();
}

/// @brief Check whether `ch` can start a POSIX environment variable name.
/// @param[in] ch Character to inspect.
/// @return True for ASCII letters and underscore.
/// @satisfies VICTORIOS-LINEEDIT-026
[[nodiscard]] constexpr bool isEnvNameStart(char ch) noexcept
{
    return ((ch >= 'A') && (ch <= 'Z')) || ((ch >= 'a') && (ch <= 'z')) || (ch == '_');
}

/// @brief Check whether `ch` can appear after the first byte of a POSIX environment variable name.
/// @param[in] ch Character to inspect.
/// @return True for ASCII letters, digits, and underscore.
/// @satisfies VICTORIOS-LINEEDIT-026
[[nodiscard]] constexpr bool isEnvNameChar(char ch) noexcept
{
    return isEnvNameStart(ch) || ((ch >= '0') && (ch <= '9'));
}

/// @brief Check whether `name` is a valid POSIX environment variable identifier.
/// @param[in] name Candidate variable name.
/// @return True when non-empty, `<= 256` bytes, and matches `[A-Za-z_][A-Za-z0-9_]*`.
/// @satisfies VICTORIOS-LINEEDIT-016
[[nodiscard]] bool isValidEnvName(std::string_view name) noexcept
{
    if (name.empty() || (name.size() > 256U) || (!isEnvNameStart(name[0]))) {
        return false;
    }
    for (std::size_t i { 1U }; i < name.size(); ++i) {
        if (!isEnvNameChar(name[i])) {
            return false;
        }
    }
    return true;
}

/// @brief Check whether a `PATH` patch entry is non-empty and free of separators or `NUL` bytes.
/// @param[in] entry Candidate path entry.
/// @return True when safe to join into `PATH`.
/// @satisfies VICTORIOS-LINEEDIT-016
[[nodiscard]] bool isValidPathEntry(std::string_view entry) noexcept
{
    return (!entry.empty()) && (entry.find(':') == std::string_view::npos)
        && (entry.find('\0') == std::string_view::npos);
}

/// @brief Validate all `unset`, `path_prepend`, and `path_append` entries in a parsed patch.
/// @param[in] patch Parsed patch to check.
/// @return Empty expected on success, or diagnostic error string.
/// @satisfies VICTORIOS-LINEEDIT-026
[[nodiscard]] std::expected<void, std::string> validateEnvPatchLists(const EnvPatch& patch)
{
    for (const std::string& name : patch.unsetVars) {
        if (!isValidEnvName(name)) {
            return std::unexpected("invalid environment variable name in 'unset': " + name);
        }
    }
    for (const std::string& entry : patch.pathPrepend) {
        if (!isValidPathEntry(entry)) {
            return std::unexpected("invalid path_prepend entry");
        }
    }
    for (const std::string& entry : patch.pathAppend) {
        if (!isValidPathEntry(entry)) {
            return std::unexpected("invalid path_append entry");
        }
    }
    return {};
}

/// @brief Read a `.vsh-env.json` manifest within `kSha256MaxFileBytes` without blocking on FIFOs.
/// @param[in] path Normalised manifest path.
/// @return Optional file bytes (nullopt when absent), or error string.
/// @satisfies VICTORIOS-LINEEDIT-016
[[nodiscard]] std::expected<std::optional<std::string>, std::string> readManifestBounded(const std::string& path)
{
    return readOptionalRegularFileBounded(path, kSha256MaxFileBytes);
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
            if (!isValidEnvName(pair.first)) {
                return std::unexpected("invalid environment variable name in 'set': " + pair.first);
            }
            if (!pair.second.isString()) {
                return std::unexpected("env 'set' values must be strings");
            }
            patch.setVars.emplace_back(pair.first, pair.second.asString());
        }
    }
    patch.unsetVars   = readStringArray(*parsed, "unset");
    patch.pathPrepend = readStringArray(*parsed, "path_prepend");
    patch.pathAppend  = readStringArray(*parsed, "path_append");
    const std::expected<void, std::string> listOk { validateEnvPatchLists(patch) };
    if (!listOk.has_value()) {
        return std::unexpected(listOk.error());
    }
    return patch;
}

/// @satisfies VICTORIOS-LINEEDIT-016
std::expected<std::string, std::string> EnvAllowlist::allowFile(std::string_view manifestPath)
{
    const std::string norm { canonicalManifestPath(manifestPath) };
    std::error_code ec;
    if (std::filesystem::is_symlink(norm, ec)) {
        return std::unexpected("refusing symlinked .vsh-env.json: " + norm);
    }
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
    m_entries[canonicalManifestPath(manifestPath)] = std::string(sha256);
}

/// @satisfies VICTORIOS-LINEEDIT-016
bool EnvAllowlist::revoke(std::string_view manifestPath)
{
    return m_entries.erase(canonicalManifestPath(manifestPath)) > 0U;
}

/// @satisfies VICTORIOS-LINEEDIT-016
bool EnvAllowlist::isAllowed(std::string_view manifestPath, std::string_view actualSha256) const noexcept
{
    const std::map<std::string, std::string>::const_iterator it { m_entries.find(canonicalManifestPath(manifestPath)) };
    if (it == m_entries.end()) {
        return false;
    }
    return constantTimeEquals(it->second, actualSha256);
}

/// @satisfies VICTORIOS-LINEEDIT-016
std::expected<void, std::string> EnvAllowlist::loadFromFile(std::string_view path)
{
    const std::expected<std::string, std::string> text { readRegularFileBounded(path, kDefaultMaxFileBytes) };
    if (!text.has_value()) {
        return std::unexpected("failed to load env allowlist: " + text.error());
    }
    const std::expected<json::Value, json::ParseError> parsed { json::parse(*text) };
    if (!parsed.has_value() || !parsed->isObject()) {
        return std::unexpected("invalid env allowlist JSON object");
    }
    m_entries.clear();
    for (const std::pair<std::string, json::Value>& pair : parsed->asObject()) {
        if (pair.second.isString()) {
            m_entries[canonicalManifestPath(pair.first)] = pair.second.asString();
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
    return writeFileAtomicPrivate(path, *text);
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
    const std::string canonDir { normalisePath(directory) };
    const std::string manifestPath { canonicalManifestPath(canonDir + "/.vsh-env.json") };
    std::error_code symEc;
    if (std::filesystem::is_symlink(manifestPath, symEc)) {
        onLeaveDirectory(envOps);
        return std::unexpected("refusing symlinked .vsh-env.json: " + manifestPath);
    }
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
    if (!applyPatch(*patch, canonDir, envOps)) {
        return std::unexpected("failed to apply environment patch: " + manifestPath);
    }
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
bool EnvGuard::applyPatch(const EnvPatch& patch, std::string_view baseDir, EnvOps& envOps)
{
    for (const std::pair<std::string, std::string>& pair : patch.setVars) {
        snapshotOnce(pair.first, m_savedVars, envOps);
        if (!envOps.setVar(pair.first, pair.second)) {
            onLeaveDirectory(envOps);
            return false;
        }
    }
    for (const std::string& name : patch.unsetVars) {
        snapshotOnce(name, m_savedVars, envOps);
        if (!envOps.unsetVar(name)) {
            onLeaveDirectory(envOps);
            return false;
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
        if (!envOps.setVar("PATH", pathVal)) {
            onLeaveDirectory(envOps);
            return false;
        }
    }
    return true;
}

} // namespace lineedit
