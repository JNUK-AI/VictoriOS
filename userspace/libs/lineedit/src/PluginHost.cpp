#include "lineedit/PluginHost.hpp"

#include "lineedit/Sha256.hpp"

#include <algorithm>
#include <fstream>
#include <stdexcept>

namespace lineedit {

namespace {

/// @brief Read a `.wsbc` module file up to `kSha256MaxFileBytes`.
/// @param[in] path Module path.
/// @return Raw module bytes or an error string.
/// @satisfies VICTORIOS-LINEEDIT-018
[[nodiscard]] std::expected<std::string, std::string> readModuleBytes(std::string_view path)
{
    const std::string pathStr { path };
    std::ifstream file(pathStr, std::ios::binary | std::ios::ate);
    if (!file.is_open()) {
        return std::unexpected("failed to open plugin module: " + pathStr);
    }
    const std::streamoff size { file.tellg() };
    if ((size <= 0) || (static_cast<std::size_t>(size) > kSha256MaxFileBytes)) {
        return std::unexpected("invalid plugin module size: " + pathStr);
    }
    file.seekg(0, std::ios::beg);
    std::string bytes(static_cast<std::size_t>(size), '\0');
    file.read(bytes.data(), size);
    if (!file) {
        return std::unexpected("failed to read plugin module: " + pathStr);
    }
    return bytes;
}

} // namespace

/// @satisfies VICTORIOS-LINEEDIT-018
std::expected<void, std::string> PluginHost::loadPlugin(const PluginSpec& spec)
{
    if ((spec.name.empty()) || (spec.expectedSha256.size() != kSha256HexLength)) {
        return std::unexpected("plugin spec missing name or 64-character SHA-256 pin");
    }
    const std::expected<std::string, std::string> bytes { readModuleBytes(spec.modulePath) };
    if (!bytes.has_value()) {
        return std::unexpected(bytes.error());
    }
    const std::string actualDigest { sha256Hex(*bytes) };
    if (actualDigest != spec.expectedSha256) {
        return std::unexpected("plugin SHA-256 mismatch for " + spec.name + ": got " + actualDigest);
    }
    try {
        std::unique_ptr<wsbc::Runtime> runtime { std::make_unique<wsbc::Runtime>(*bytes) };
        m_plugins.push_back(LoadedPlugin { spec, std::move(runtime) });
    } catch (const std::runtime_error& err) {
        return std::unexpected("WSBC admission rejected plugin " + spec.name + ": " + err.what());
    }
    return {};
}

/// @satisfies VICTORIOS-LINEEDIT-018
void PluginHost::registerCapability(std::string_view grantId, const wsbc::HostCap& cap)
{
    m_capabilities[std::string(grantId)] = cap;
}

/// @satisfies VICTORIOS-LINEEDIT-018
std::map<std::string, wsbc::HostCap> PluginHost::filterGrants(const std::set<std::string>& allowedGrants) const
{
    std::map<std::string, wsbc::HostCap> narrowed;
    for (const std::string& id : allowedGrants) {
        const std::map<std::string, wsbc::HostCap>::const_iterator it { m_capabilities.find(id) };
        if (it != m_capabilities.end()) {
            narrowed.emplace(id, it->second);
        }
    }
    return narrowed;
}

/// @satisfies VICTORIOS-LINEEDIT-018
std::vector<PluginCallResult> PluginHost::invokeHook(PluginHook hook, std::span<const wsbc::HostValue> args) const
{
    std::vector<PluginCallResult> results;
    for (const LoadedPlugin& plugin : m_plugins) {
        const bool subscribed { std::find(plugin.spec.hooks.begin(), plugin.spec.hooks.end(), hook)
            != plugin.spec.hooks.end() };
        if (!subscribed || (plugin.runtime == nullptr)) {
            continue;
        }
        const std::map<std::string, wsbc::HostCap> grants { filterGrants(plugin.spec.grants) };
        const wsbc::VmOutcome outcome { plugin.runtime->invoke(plugin.spec.entryExport, args, grants) };
        results.push_back(PluginCallResult {
            plugin.spec.name,
            std::get<0>(outcome.result),
            std::get<1>(outcome.result),
            std::get<2>(outcome.result),
            std::get<3>(outcome.result),
        });
    }
    return results;
}

/// @satisfies VICTORIOS-LINEEDIT-018
const std::vector<LoadedPlugin>& PluginHost::plugins() const noexcept
{
    return m_plugins;
}

/// @satisfies VICTORIOS-LINEEDIT-018
void PluginHost::clear() noexcept
{
    m_plugins.clear();
}

} // namespace lineedit
