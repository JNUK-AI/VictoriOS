#include "lineedit/PluginHost.hpp"

#include "lineedit/SafeIo.hpp"
#include "lineedit/Sha256.hpp"

#include <algorithm>
#include <exception>

namespace lineedit {

namespace {

/// @brief Read a `.wsbc` module file up to `kSha256MaxFileBytes` without blocking on special files.
/// @param[in] path Module path.
/// @return Raw module bytes or an error string.
/// @satisfies VICTORIOS-LINEEDIT-018
[[nodiscard]] std::expected<std::string, std::string> readModuleBytes(std::string_view path)
{
    const std::expected<std::string, std::string> bytes { readRegularFileBounded(path, kSha256MaxFileBytes) };
    if (!bytes.has_value()) {
        return std::unexpected("failed to read plugin module: " + bytes.error());
    }
    if (bytes->empty()) {
        return std::unexpected("invalid empty plugin module: " + std::string(path));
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
    if (!constantTimeEquals(actualDigest, spec.expectedSha256)) {
        return std::unexpected("plugin SHA-256 mismatch for " + spec.name + ": got " + actualDigest);
    }
#if defined(__cpp_exceptions)
    try {
        std::unique_ptr<wsbc::Runtime> runtime { std::make_unique<wsbc::Runtime>(*bytes) };
        m_plugins.push_back(LoadedPlugin { spec, std::move(runtime) });
    } catch (const std::exception& err) {
        return std::unexpected("WSBC admission rejected plugin " + spec.name + ": " + err.what());
    }
    return {};
#else
    return std::unexpected("WSBC plugins require C++ exception support");
#endif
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
#if defined(__cpp_exceptions)
        try {
            const wsbc::VmOutcome outcome { plugin.runtime->invoke(plugin.spec.entryExport, args, grants) };
            results.push_back(PluginCallResult {
                plugin.spec.name,
                std::get<0>(outcome.result),
                std::get<1>(outcome.result),
                std::get<2>(outcome.result),
                std::get<3>(outcome.result),
            });
        } catch (const std::exception&) {
            results.push_back(PluginCallResult { plugin.spec.name, false, "exception", wsbc::HostValue {}, 0 });
        }
#else
        (void)grants;
        (void)args;
#endif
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
