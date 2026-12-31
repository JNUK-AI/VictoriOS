#pragma once

#include <cstdint>
#include <expected>
#include <map>
#include <memory>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <vector>
#include <wsbc/Runtime.hpp>

namespace lineedit {

/// @brief Typed lifecycle hooks supported by sandboxed `WSBC` plugins.
/// @satisfies VICTORIOS-LINEEDIT-017
enum class PluginHook : std::uint8_t {
    OnPrompt, ///< Produce an optional status prompt segment.
    OnChdir, ///< Observe a directory change event.
    OnComplete, ///< Provide supplemental completion suggestions.
    OnHighlight, ///< Observe line text during syntax highlighting.
    OnPreexec, ///< Observe a command before execution.
    OnPostexec ///< Observe a command exit status after execution.
};

/// @brief Configuration record pinning one `WSBC` plugin module, hooks, and grants.
/// @satisfies VICTORIOS-LINEEDIT-017
struct PluginSpec final {
    /// @brief Human-readable unique plugin name.
    std::string name;
    /// @brief Filesystem path to the compiled `.wsbc` module.
    std::string modulePath;
    /// @brief Expected lowercase 64-character `SHA-256` digest.
    std::string expectedSha256;
    /// @brief Exported function name invoked when dispatching a hook.
    std::string entryExport { "main" };
    /// @brief Hooks subscribed by this plugin.
    std::vector<PluginHook> hooks;
    /// @brief Explicit capability identifiers authorised for this plugin.
    std::set<std::string> grants;
};

/// @brief Outcome returned by one plugin hook invocation.
/// @satisfies VICTORIOS-LINEEDIT-017
struct PluginCallResult final {
    /// @brief Plugin name that produced the result.
    std::string pluginName;
    /// @brief True when execution succeeded within budget.
    bool ok { false };
    /// @brief Error category when `ok == false`.
    std::string errorCategory;
    /// @brief Integer or text return payload from the plugin.
    wsbc::HostValue value;
    /// @brief Gas budget units consumed by this invocation.
    std::int64_t budgetUsed { 0 };
};

/// @brief Loaded `WSBC` plugin instance bound to a verified digest and grant allowlist.
/// @satisfies VICTORIOS-LINEEDIT-017
struct LoadedPlugin final {
    /// @brief Immutable specification accepted at load time.
    PluginSpec spec;
    /// @brief Admitted bytecode runtime instance.
    std::unique_ptr<wsbc::Runtime> runtime;
};

/// @brief Fail-closed host admitting only Secure Hash Algorithm (`SHA-256`) pinned `WSBC` modules.
/// @satisfies VICTORIOS-LINEEDIT-017
class PluginHost final {
public:
    /// @brief Load and verify a `WSBC` plugin file against its pinned `SHA-256` digest.
    /// @param[in] spec Plugin specification with expected hash and grants.
    /// @return Empty expected on admission, or a diagnostic rejection message.
    [[nodiscard]] std::expected<void, std::string> loadPlugin(const PluginSpec& spec);

    /// @brief Register a host capability callback exposed only to plugins holding the matching grant.
    /// @param[in] grantId Capability identifier checked against `PluginSpec::grants`.
    /// @param[in] cap Capability descriptor and callback handler.
    void registerCapability(std::string_view grantId, const wsbc::HostCap& cap);

    /// @brief Dispatch one hook to every loaded plugin subscribed to that hook.
    /// @param[in] hook Lifecycle hook to invoke.
    /// @param[in] args Positional bytecode arguments passed to the plugin export.
    /// @return Ordered vector of invocation outcomes.
    [[nodiscard]] std::vector<PluginCallResult> invokeHook(
        PluginHook hook, std::span<const wsbc::HostValue> args) const;

    /// @brief Return read-only metadata for all loaded plugins.
    /// @return Const reference to loaded plugin entries.
    [[nodiscard]] const std::vector<LoadedPlugin>& plugins() const noexcept;

    /// @brief Remove all loaded plugins.
    void clear() noexcept;

private:
    /// @brief Build the intersection of registered capabilities and `spec.grants`.
    /// @param[in] allowedGrants Grant identifiers authorised for one plugin.
    /// @return Narrowed capability map passed to `wsbc::Runtime::invoke`.
    [[nodiscard]] std::map<std::string, wsbc::HostCap> filterGrants(const std::set<std::string>& allowedGrants) const;

    /// @brief Admitted plugins in load order.
    std::vector<LoadedPlugin> m_plugins;
    /// @brief Registered host capabilities indexed by grant identifier.
    std::map<std::string, wsbc::HostCap> m_capabilities;
};

} // namespace lineedit
