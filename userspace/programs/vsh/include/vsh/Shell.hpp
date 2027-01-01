#pragma once

#include "lineedit/Completion.hpp"
#include "lineedit/Editor.hpp"
#include "lineedit/EnvGuard.hpp"
#include "lineedit/Frecency.hpp"
#include "lineedit/History.hpp"
#include "lineedit/PluginHost.hpp"
#include "vsh/Builtins.hpp"
#include "vsh/Config.hpp"
#include "vsh/Evaluator.hpp"

#include <expected>
#include <string>
#include <string_view>

namespace vsh {

/// @brief Complete interactive and scripted `vsh` session owning runtime subsystems.
/// @satisfies VICTORIOS-VSH-023
class Shell final {
public:
    /// @brief Construct a shell session from validated configuration.
    /// @param[in] config Initial validated configuration.
    explicit Shell(ShellConfig config);

    /// @brief Load persisted history, frecency, allowlist, completions, and plugins.
    void initialise();

    /// @brief Execute one source string and return its typed value or error.
    /// @param[in] source Script or command line text.
    /// @return Evaluated `Value` or structured `ShellError`.
    [[nodiscard]] std::expected<Value, ShellError> executeString(std::string_view source);

    /// @brief Execute a script file on disk and return the process exit status.
    /// @param[in] path Script path.
    /// @return Zero on success, or non-zero exit status on failure.
    [[nodiscard]] int runScriptFile(std::string_view path);

    /// @brief Run the interactive line-editing read-evaluate-print loop.
    /// @return Process exit status code.
    [[nodiscard]] int runInteractive();

    /// @brief Build the rendered prompt string including `OnPrompt` plugin segments.
    /// @return Rendered prompt text.
    [[nodiscard]] std::string renderPrompt() const;

    /// @brief Load one optional JSON state file when present on disk.
    /// @param[in] path Filesystem path to check.
    /// @param[in] label Short diagnostic label for errors.
    /// @param[in] loader Callback loading the existing file.
    void loadOptionalFile(std::string_view path, std::string_view label,
        const std::function<std::expected<void, std::string>(std::string_view)>& loader) const;

    /// @brief Load completion schemas and pinned plugins during startup.
    void initialiseExtensions();

    /// @brief Persist history and frecency state to configured files.
    void saveState() const;

    /// @brief Access the active environment guard for testing and inspection.
    /// @return Const reference to the `EnvGuard`.
    [[nodiscard]] const lineedit::EnvGuard& envGuard() const noexcept;

    /// @brief Access the active allowlist for testing and configuration.
    /// @return Mutable reference to the `EnvAllowlist`.
    [[nodiscard]] lineedit::EnvAllowlist& allowlist() noexcept;

    /// @brief Return the exit code requested by the `exit` builtin.
    /// @return Requested exit status or `std::nullopt`.
    [[nodiscard]] std::optional<int> exitRequest() const noexcept;

private:
    /// @brief Active shell configuration.
    ShellConfig m_config;
    /// @brief Command history store.
    lineedit::HistoryStore m_history;
    /// @brief Declarative completion schema registry.
    lineedit::CompletionRegistry m_completions;
    /// @brief Directory frecency index.
    lineedit::FrecencyStore m_frecency;
    /// @brief Allowlist pinning `.vsh-env.json` digests.
    lineedit::EnvAllowlist m_allowlist;
    /// @brief Rollback-safe directory environment guard.
    lineedit::EnvGuard m_envGuard;
    /// @brief Sandboxed `WSBC` plugin host.
    lineedit::PluginHost m_plugins;
    /// @brief POSIX environment mutation adapter.
    lineedit::PosixEnvOps m_envOps;
    /// @brief Runtime builtin context.
    BuiltinContext m_ctx;
    /// @brief Iterative AST evaluator.
    Evaluator m_evaluator;
    /// @brief Interactive line editor wired to history, completions, and lexer highlighting.
    lineedit::LineEditor m_editor;
    /// @brief Lazily cached sorted command names for interactive completion and highlighting.
    std::vector<std::string> m_knownCommands;
    /// @brief Snapshot of `PATH` used to invalidate `m_knownCommands`.
    std::string m_cachedPath;
    /// @brief True while executing interactive commands attached to a terminal.
    bool m_interactiveTty { false };
};

} // namespace vsh
