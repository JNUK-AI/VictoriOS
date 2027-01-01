#pragma once

#include "lineedit/EnvGuard.hpp"
#include "lineedit/Frecency.hpp"
#include "lineedit/History.hpp"
#include "lineedit/PluginHost.hpp"
#include "vsh/Evaluator.hpp"
#include "vsh/Value.hpp"

#include <expected>
#include <string>
#include <string_view>
#include <vector>

namespace vsh {

/// @brief Runtime services injected into builtin command handlers.
/// @satisfies VICTORIOS-VSH-016
struct BuiltinContext final {
    /// @brief Persistent command history store.
    lineedit::HistoryStore& history;
    /// @brief Directory jump frecency index.
    lineedit::FrecencyStore& frecency;
    /// @brief Approved `.vsh-env.json` digest allowlist.
    lineedit::EnvAllowlist& allowlist;
    /// @brief Active directory environment rollback guard.
    lineedit::EnvGuard& envGuard;
    /// @brief Sandboxed `WSBC` plugin host.
    lineedit::PluginHost& plugins;
    /// @brief Environment mutation adapter.
    lineedit::EnvOps& envOps;
    /// @brief Active evaluator pointer for exit requests.
    Evaluator* evaluator { nullptr };
    /// @brief Path where the allowlist persists changes.
    std::string allowlistFile;
    /// @brief Path where the frecency store persists changes.
    std::string frecencyFile;
};

/// @brief Return whether `name` identifies a built-in `vsh` command.
/// @param[in] name Command identifier to check.
/// @return True when handled in-process as a builtin.
/// @satisfies VICTORIOS-VSH-016
[[nodiscard]] bool isBuiltin(std::string_view name) noexcept;

/// @brief Return the canonical list of all built-in command names.
/// @return Ordered vector of builtin names.
/// @satisfies VICTORIOS-VSH-016
[[nodiscard]] std::vector<std::string> builtinNames();

/// @brief Execute one built-in command receiving structured `input` from upstream.
/// @param[in] stage Resolved stage name and expanded arguments.
/// @param[in] input Upstream pipeline value (or `Null` at stage zero).
/// @param[in,out] ctx Runtime services context.
/// @return Output `Value`, or a structured `ShellError`.
/// @satisfies VICTORIOS-VSH-016
[[nodiscard]] std::expected<Value, ShellError> runBuiltin(
    const ResolvedStage& stage, const Value& input, BuiltinContext& ctx);

} // namespace vsh
