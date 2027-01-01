#include "vsh/Shell.hpp"

#include "lineedit/SafeIo.hpp"
#include "vsh/Lexer.hpp"
#include "vsh/Parser.hpp"
#include "vsh/Pipeline.hpp"

#include <dirent.h>
#include <fcntl.h>
#include <signal.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <array>
#include <cerrno>
#include <cstdlib>
#include <filesystem>
#include <iostream>

namespace vsh {

namespace {

/// @brief Sanitise diagnostic bytes emitted to an interactive terminal `stderr`.
/// @param[in] text Raw error diagnostic string.
/// @return Printable string with control characters replaced by `'?'`.
/// @satisfies VICTORIOS-VSH-026
[[nodiscard]] std::string sanitiseDiag(std::string_view text)
{
    if (::isatty(STDERR_FILENO) == 0) {
        return std::string(text);
    }
    return lineedit::sanitiseTerminalText(text);
}

/// @brief Verify run-command file metadata describes a private regular file owned by the effective user identifier.
/// @param[in] st File status returned by `fstat`.
/// @return True when regular, owned, private, and within size cap.
/// @satisfies VICTORIOS-VSH-033
[[nodiscard]] bool isSafeRcStat(const struct stat& st) noexcept
{
    const bool regular { S_ISREG(st.st_mode) };
    const bool owned { st.st_uid == ::geteuid() };
    const bool privatePerms { (static_cast<unsigned int>(st.st_mode) & static_cast<unsigned int>(S_IWGRP | S_IWOTH))
        == 0U };
    return regular && owned && privatePerms && (st.st_size >= 0)
        && (static_cast<std::size_t>(st.st_size) <= lineedit::kDefaultMaxFileBytes);
}

/// @brief Open and read a run-command script safely from a single descriptor (`O_NOFOLLOW` + `fstat`).
/// @param[in] path Candidate run-command file path.
/// @return File contents when safe to execute, or `std::nullopt` when unsafe or absent.
/// @satisfies VICTORIOS-VSH-033
[[nodiscard]] std::optional<std::string> readSafeRcFile(std::string_view path)
{
    const std::string pathStr { path };
    const int flags { static_cast<int>(static_cast<unsigned int>(O_RDONLY) | static_cast<unsigned int>(O_NOFOLLOW)
        | static_cast<unsigned int>(O_NONBLOCK) | static_cast<unsigned int>(O_CLOEXEC)) };
    FdGuard fd(::open(pathStr.c_str(), flags));
    if (fd.get() < 0) {
        return std::nullopt;
    }
    struct stat st {};
    if ((::fstat(fd.get(), &st) != 0) || (!isSafeRcStat(st))) {
        return std::nullopt;
    }
    std::string out;
    std::array<char, 4096U> buf {};
    for (;;) {
        const ssize_t n { ::read(fd.get(), buf.data(), buf.size()) };
        if (n == 0) {
            return out;
        }
        if (n < 0) {
            if (errno == EINTR) {
                continue;
            }
            return std::nullopt;
        }
        if ((out.size() + static_cast<std::size_t>(n)) > lineedit::kDefaultMaxFileBytes) {
            return std::nullopt;
        }
        out.append(buf.data(), static_cast<std::size_t>(n));
    }
}

/// @brief Ignore terminal job-control and broken-pipe signals for interactive `vsh`.
/// @satisfies VICTORIOS-VSH-026
void ignoreInteractiveSignals() noexcept
{
    signal(SIGINT, SIG_IGN);
    signal(SIGQUIT, SIG_IGN);
    signal(SIGTSTP, SIG_IGN);
    signal(SIGTTIN, SIG_IGN);
    signal(SIGTTOU, SIG_IGN);
    signal(SIGPIPE, SIG_IGN);
}

/// @brief Check path existence without throwing filesystem exceptions.
/// @param[in] path Filesystem path to query.
/// @return True when the path exists and is accessible.
/// @satisfies VICTORIOS-VSH-026
[[nodiscard]] bool pathExistsSafe(std::string_view path) noexcept
{
    if (path.empty()) {
        return false;
    }
    std::error_code ec;
    return std::filesystem::exists(std::filesystem::path(path), ec) && (!ec);
}

/// @brief Scan one directory for regular executable files up to the cap.
/// @param[in] dirStr Directory path to scan.
/// @param[in,out] names Destination command name vector.
/// @satisfies VICTORIOS-VSH-026
void scanExecutableDir(const std::string& dirStr, std::vector<std::string>& names)
{
    DIR* dir { opendir(dirStr.c_str()) };
    if (dir == nullptr) {
        return;
    }
    std::string full;
    full.reserve(dirStr.size() + 64U);
    for (std::size_t i { 0U }; (i < 4096U) && (names.size() < 4096U); ++i) {
        const struct dirent* entry { readdir(dir) };
        if (entry == nullptr) {
            break;
        }
        const std::string_view entryName { entry->d_name };
        if ((entry->d_type == DT_DIR) || (entryName == ".") || (entryName == "..")) {
            continue;
        }
        full.assign(dirStr);
        full.push_back('/');
        full.append(entryName);
        bool isRegular { entry->d_type == DT_REG };
        if (isRegular ? (access(full.c_str(), X_OK) == 0) : commandExists(full)) {
            names.emplace_back(entryName);
        }
    }
    const int closed { closedir(dir) };
    if (closed != 0) {
        // Ignore close errors while enumerating completion candidates.
    }
}

/// @brief Collect sorted unique builtin names and regular executable files on `PATH`.
/// @return Sorted unique command name vector.
/// @satisfies VICTORIOS-VSH-026
[[nodiscard]] std::vector<std::string> collectKnownCommands()
{
    std::vector<std::string> names { builtinNames() };
    names.reserve(512U);
    const char* pathEnv { std::getenv("PATH") };
    if (pathEnv != nullptr) {
        const std::string_view paths { pathEnv };
        std::vector<std::string_view> seenDirs;
        std::size_t start { 0U };
        while ((start <= paths.size()) && (names.size() < 4096U)) {
            const std::size_t colon { paths.find(':', start) };
            const std::string_view dirView { (colon == std::string_view::npos) ? paths.substr(start)
                                                                               : paths.substr(start, colon - start) };
            const bool duplicate { std::find(seenDirs.begin(), seenDirs.end(), dirView) != seenDirs.end() };
            if (!dirView.empty() && (!duplicate)) {
                seenDirs.push_back(dirView);
                scanExecutableDir(std::string(dirView), names);
            }
            if (colon == std::string_view::npos) {
                break;
            }
            start = colon + 1U;
        }
    }
    std::sort(names.begin(), names.end());
    names.erase(std::unique(names.begin(), names.end()), names.end());
    return names;
}

/// @brief Refresh the cached command list when `PATH` changes or cache is empty.
/// @param[in,out] cachedPath Last observed `PATH` value.
/// @param[in,out] knownCommands Cached sorted command names.
/// @param[in,out] editor Line editor receiving updated command names.
/// @satisfies VICTORIOS-VSH-026
void syncCommandCache(std::string& cachedPath, std::vector<std::string>& knownCommands, lineedit::LineEditor& editor)
{
    const char* pathEnv { std::getenv("PATH") };
    const std::string_view currentPath { (pathEnv != nullptr) ? pathEnv : "" };
    if ((!knownCommands.empty()) && (currentPath == cachedPath)) {
        return;
    }
    cachedPath.assign(currentPath);
    knownCommands = collectKnownCommands();
    editor.setKnownCommands(knownCommands);
}

/// @brief Print one interactive command result or structured error message.
/// @param[in] res Command evaluation outcome.
/// @param[in] tty Terminal adapter used to query column width.
/// @param[in] isTty True when connected to an interactive terminal.
/// @satisfies VICTORIOS-VSH-026
void printInteractiveResult(
    const std::expected<Value, ShellError>& res, const lineedit::PosixTerminalIo& tty, bool isTty)
{
    if (!res.has_value()) {
        std::cerr << "vsh: " << sanitiseDiag(res.error().message) << '\n';
        return;
    }
    if (res->isNull()) {
        return;
    }
    const std::size_t cols { isTty ? tty.querySize().cols : 80U };
    std::cout << formatValueForTty(*res, cols, isTty);
    std::cout.flush();
}

/// @brief Run one interactive command line with pre-execution and post-execution plugin hooks.
/// @param[in] shell Active shell session.
/// @param[in] plugins Plugin host dispatching lifecycle hooks.
/// @param[in] line Input command line to run.
/// @param[in] tty Terminal adapter for output width queries.
/// @param[in] isTty True when connected to an interactive terminal.
/// @satisfies VICTORIOS-VSH-026
void executeInteractiveLine(Shell& shell, const lineedit::PluginHost& plugins, const std::string& line,
    const lineedit::PosixTerminalIo& tty, bool isTty)
{
    const std::vector<lineedit::PluginCallResult> preIgnored { plugins.invokeHook(
        lineedit::PluginHook::OnPreexec, {}) };
    const std::expected<Value, ShellError> res { shell.executeString(line) };
    const std::int32_t postStatus { res.has_value() ? 0 : static_cast<std::int32_t>(res.error().status) };
    const std::array<wsbc::HostValue, 1U> postArgs { wsbc::makeHostInt(postStatus) };
    const std::vector<lineedit::PluginCallResult> postIgnored { plugins.invokeHook(
        lineedit::PluginHook::OnPostexec, postArgs) };
    if ((!preIgnored.empty()) && (!postIgnored.empty())) {
        printInteractiveResult(res, tty, isTty);
        return;
    }
    printInteractiveResult(res, tty, isTty);
}

} // namespace

/// @satisfies VICTORIOS-VSH-023
Shell::Shell(ShellConfig config)
    : m_config(std::move(config))
    , m_history(m_config.historyLimit)
    , m_frecency(512U)
    , m_ctx { m_history, m_frecency, m_allowlist, m_envGuard, m_plugins, m_envOps, nullptr, m_config.allowlistFile,
        m_config.frecencyFile }
    , m_evaluator([this](const std::vector<ResolvedStage>& stages, const Value& input) {
        return executePipeline(stages, input, m_ctx, m_interactiveTty);
    })
    , m_editor(m_history, m_completions)
{
    m_ctx.evaluator = &m_evaluator;
    m_editor.setKnownCommands(builtinNames());
    m_editor.setHighlighter([this](std::string_view text) {
        const std::vector<lineedit::PluginCallResult> ignored { m_plugins.invokeHook(
            lineedit::PluginHook::OnHighlight, {}) };
        const CommandResolverFn resolver { [this](std::string_view cmd) {
            if (m_evaluator.hasFunction(cmd)) {
                return true;
            }
            if ((!m_knownCommands.empty()) && (cmd.find('/') == std::string_view::npos)) {
                return std::binary_search(m_knownCommands.begin(), m_knownCommands.end(), cmd);
            }
            return commandExists(cmd);
        } };
        if (!ignored.empty()) {
            return classifyForHighlight(text, resolver);
        }
        return classifyForHighlight(text, resolver);
    });
    m_editor.setExtraCompleter([this](std::string_view text) {
        const std::vector<lineedit::PluginCallResult> ignored { m_plugins.invokeHook(
            lineedit::PluginHook::OnComplete, {}) };
        if (ignored.empty() || text.empty()) {
            return std::vector<lineedit::CompletionItem> {};
        }
        return std::vector<lineedit::CompletionItem> {};
    });
}

/// @satisfies VICTORIOS-VSH-026
void Shell::initialiseExtensions()
{
    for (const std::string& dir : m_config.completionDirs) {
        if (!pathExistsSafe(dir)) {
            continue;
        }
        const std::expected<std::size_t, std::string> loaded { m_completions.loadDirectory(dir) };
        if (!loaded.has_value()) {
            std::cerr << "vsh: completions error: " << sanitiseDiag(loaded.error()) << '\n';
        }
    }
    for (const lineedit::PluginSpec& spec : m_config.plugins) {
        const std::expected<void, std::string> loaded { m_plugins.loadPlugin(spec) };
        if (!loaded.has_value()) {
            std::cerr << "vsh: plugin rejected: " << sanitiseDiag(loaded.error()) << '\n';
        }
    }
}

/// @satisfies VICTORIOS-VSH-026
void Shell::loadOptionalFile(std::string_view path, std::string_view label,
    const std::function<std::expected<void, std::string>(std::string_view)>& loader) const
{
    if (path.empty() || (!pathExistsSafe(path))) {
        return;
    }
    const std::expected<void, std::string> res { loader(path) };
    if (!res.has_value()) {
        std::cerr << "vsh: " << sanitiseDiag(label) << " error: " << sanitiseDiag(res.error()) << '\n';
    }
}

/// @satisfies VICTORIOS-VSH-026
void Shell::initialise()
{
    loadOptionalFile(m_config.historyFile, "history", [this](std::string_view p) { return m_history.loadFromFile(p); });
    loadOptionalFile(
        m_config.frecencyFile, "frecency", [this](std::string_view p) { return m_frecency.loadFromFile(p); });
    loadOptionalFile(
        m_config.allowlistFile, "allowlist", [this](std::string_view p) { return m_allowlist.loadFromFile(p); });
    initialiseExtensions();
}

/// @satisfies VICTORIOS-VSH-023
std::expected<Value, ShellError> Shell::executeString(std::string_view source)
{
    const std::expected<AstProgram, ParseError> parsed { parse(source) };
    if (!parsed.has_value()) {
        return std::unexpected(ShellError { 2, "syntax", parsed.error().message });
    }
    return m_evaluator.evalProgram(*parsed);
}

/// @satisfies VICTORIOS-VSH-023
int Shell::runScriptFile(std::string_view path)
{
    const std::expected<std::string, std::string> content { lineedit::readRegularFileBounded(
        path, lineedit::kDefaultMaxFileBytes) };
    if (!content.has_value()) {
        std::cerr << "vsh: cannot read script: " << sanitiseDiag(content.error()) << '\n';
        return 127;
    }
    const std::expected<Value, ShellError> res { executeString(*content) };
    if (!res.has_value()) {
        std::cerr << "vsh: " << sanitiseDiag(res.error().message) << '\n';
        return static_cast<int>(res.error().status);
    }
    return m_evaluator.exitRequest().value_or(0);
}

/// @satisfies VICTORIOS-VSH-023
std::string Shell::renderPrompt() const
{
    std::string prompt { m_config.prompt };
    const std::vector<lineedit::PluginCallResult> results { m_plugins.invokeHook(lineedit::PluginHook::OnPrompt, {}) };
    for (const lineedit::PluginCallResult& call : results) {
        if (call.ok && (std::get<0>(call.value.storage()) == 0)) {
            prompt.append("[" + call.pluginName + ":" + std::to_string(std::get<1>(call.value.storage())) + "] ");
        }
    }
    return prompt;
}

/// @satisfies VICTORIOS-VSH-023
void Shell::saveState() const
{
    if (!m_config.historyFile.empty()) {
        const std::expected<void, std::string> res { m_history.saveToFile(m_config.historyFile) };
        if (!res.has_value()) {
            std::cerr << "vsh: " << res.error() << '\n';
        }
    }
    if (!m_config.frecencyFile.empty()) {
        const std::expected<void, std::string> res { m_frecency.saveToFile(m_config.frecencyFile) };
        if (!res.has_value()) {
            std::cerr << "vsh: " << res.error() << '\n';
        }
    }
}

/// @brief Execute the startup run-command file when present and safe.
/// @param[in,out] shell Active shell session.
/// @param[in] rcPath Configured run-command file path.
/// @satisfies VICTORIOS-VSH-033
void runInteractiveStartupRc(Shell& shell, std::string_view rcPath)
{
    if (rcPath.empty() || (!pathExistsSafe(rcPath))) {
        return;
    }
    const std::optional<std::string> rcBody { readSafeRcFile(rcPath) };
    if (!rcBody.has_value()) {
        std::cerr << "vsh: skipping insecure rc file: " << sanitiseDiag(rcPath) << '\n';
        return;
    }
    const std::expected<Value, ShellError> rcRes { shell.executeString(*rcBody) };
    if (!rcRes.has_value()) {
        std::cerr << "vsh: " << sanitiseDiag(rcRes.error().message) << '\n';
    }
}

/// @satisfies VICTORIOS-VSH-023
int Shell::runInteractive()
{
    ignoreInteractiveSignals();
    runInteractiveStartupRc(*this, m_config.rcFile);
    const bool isTty { (isatty(STDIN_FILENO) != 0) && (isatty(STDOUT_FILENO) != 0) };
    m_interactiveTty = isTty;
    lineedit::PosixTerminalIo tty(STDIN_FILENO, STDOUT_FILENO);
    for (;;) {
        syncCommandCache(m_cachedPath, m_knownCommands, m_editor);
        std::string line;
        if (isTty && tty.enterRawMode()) {
            const lineedit::ReadResult readRes { m_editor.readLine(renderPrompt(), tty) };
            tty.leaveRawMode();
            if (readRes.status == lineedit::ReadStatus::EndOfFile) {
                break;
            }
            if (readRes.status == lineedit::ReadStatus::Interrupted) {
                continue;
            }
            line = readRes.line;
        } else {
            if (!std::getline(std::cin, line)) {
                break;
            }
        }
        if (line.empty()) {
            continue;
        }
        m_history.add(line);
        executeInteractiveLine(*this, m_plugins, line, tty, isTty);
        if (m_evaluator.exitRequest().has_value()) {
            break;
        }
    }
    m_interactiveTty = false;
    saveState();
    return m_evaluator.exitRequest().value_or(0);
}

/// @satisfies VICTORIOS-VSH-023
const lineedit::EnvGuard& Shell::envGuard() const noexcept
{
    return m_envGuard;
}

/// @satisfies VICTORIOS-VSH-023
lineedit::EnvAllowlist& Shell::allowlist() noexcept
{
    return m_allowlist;
}

/// @satisfies VICTORIOS-VSH-023
std::optional<int> Shell::exitRequest() const noexcept
{
    return m_evaluator.exitRequest();
}

} // namespace vsh
