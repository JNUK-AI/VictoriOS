#include "vsh/Pipeline.hpp"

#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#include <array>
#include <cerrno>
#include <cstdint>
#include <cstdlib>
#include <cstring>

namespace vsh {

namespace {

/// @brief Write all bytes from `data` to a POSIX file descriptor retrying `EINTR`.
/// @param[in] fd Open writable descriptor.
/// @param[in] data Byte view to emit.
/// @return True when all bytes were written cleanly.
/// @satisfies VICTORIOS-VSH-020
[[nodiscard]] bool writeAllFd(int fd, std::string_view data) noexcept
{
    std::size_t written { 0U };
    while (written < data.size()) {
        const ssize_t n { ::write(fd, data.data() + written, data.size() - written) };
        if (n < 0) {
            if (errno == EINTR) {
                continue;
            }
            return false;
        }
        if (n == 0) {
            return false;
        }
        written += static_cast<std::size_t>(n);
    }
    return true;
}

/// @brief Read all bytes from `fd` into a bounded string buffer (`16 MB` ceiling) retrying `EINTR`.
/// @param[in] fd Open readable descriptor.
/// @param[out] outOverflow Set true when input exceeds `16 MB`.
/// @return Captured output bytes.
/// @satisfies VICTORIOS-VSH-020
[[nodiscard]] std::string readAllFd(int fd, bool& outOverflow)
{
    static constexpr std::size_t kMaxCaptureBytes { 16U * 1024U * 1024U };
    outOverflow = false;
    std::string out;
    std::array<char, 4096U> buf {};
    for (;;) {
        const ssize_t n { ::read(fd, buf.data(), buf.size()) };
        if (n == 0) {
            break;
        }
        if (n < 0) {
            if (errno == EINTR) {
                continue;
            }
            break;
        }
        if ((out.size() + static_cast<std::size_t>(n)) > kMaxCaptureBytes) {
            outOverflow = true;
            break;
        }
        out.append(buf.data(), static_cast<std::size_t>(n));
    }
    return out;
}

/// @brief Set `FD_CLOEXEC` on an open file descriptor when valid.
/// @param[in] fd Open descriptor integer.
/// @satisfies VICTORIOS-VSH-020
void setCloseOnExec(int fd) noexcept
{
    if (fd < 0) {
        return;
    }
    const int flags { fcntl(fd, F_GETFD, 0) };
    if (flags >= 0) {
        const unsigned int next { static_cast<unsigned int>(flags) | static_cast<unsigned int>(FD_CLOEXEC) };
        const int rc { fcntl(fd, F_SETFD, static_cast<int>(next)) };
        if (rc < 0) {
            // Leave descriptor flags unchanged if host rejects FD_CLOEXEC.
        }
    }
}

/// @brief Apply file redirections inside a forked child process.
/// @param[in] redirs Redirection specifications for the stage.
/// @return True on success, or false on any open/dup failure.
/// @satisfies VICTORIOS-VSH-020
[[nodiscard]] bool applyChildRedirs(const std::vector<Redirection>& redirs) noexcept
{
    for (const Redirection& redir : redirs) {
        if (redir.kind == RedirKind::ErrToOut) {
            if (dup2(STDOUT_FILENO, STDERR_FILENO) < 0) {
                return false;
            }
            continue;
        }
        unsigned int flags { static_cast<unsigned int>(O_RDONLY) };
        int targetFd { STDIN_FILENO };
        if (redir.kind == RedirKind::OutTrunc) {
            flags    = static_cast<unsigned int>(O_WRONLY | O_CREAT | O_TRUNC);
            targetFd = STDOUT_FILENO;
        } else if (redir.kind == RedirKind::OutAppend) {
            flags    = static_cast<unsigned int>(O_WRONLY | O_CREAT | O_APPEND);
            targetFd = STDOUT_FILENO;
        } else if (redir.kind == RedirKind::ErrTrunc) {
            flags    = static_cast<unsigned int>(O_WRONLY | O_CREAT | O_TRUNC);
            targetFd = STDERR_FILENO;
        } else {
            // Keep default stdin read-only flags for RedirKind::In.
        }
        flags |= static_cast<unsigned int>(O_CLOEXEC);
        FdGuard opened(open(redir.target.c_str(), static_cast<int>(flags), 0x1A4));
        if (opened.get() < 0) {
            return false;
        }
        if (opened.get() == targetFd) {
            const int rc { fcntl(targetFd, F_SETFD, 0) };
            if (rc < 0) {
                return false;
            }
            const int keptFd { opened.release() };
            if (keptFd < 0) {
                return false;
            }
            continue;
        }
        if (dup2(opened.get(), targetFd) < 0) {
            return false;
        }
    }
    return true;
}

/// @brief Terminal inheritance and job-control mode for one external stage.
/// @satisfies VICTORIOS-VSH-021
struct StageIoMode final {
    /// @brief True when child inherits parent standard input directly.
    bool inheritStdin { false };
    /// @brief True when child inherits parent standard output directly.
    bool inheritStdout { false };
    /// @brief True when child receives foreground controlling-terminal ownership.
    bool foregroundTty { false };
};

/// @brief Compute direct terminal inheritance and foreground job-control flags for a stage.
/// @param[in] hasUpstreamInput True when preceded by a pipe stage or non-null input.
/// @param[in] isLastStage True when no downstream pipe stage follows.
/// @param[in] interactiveTty True during interactive terminal execution.
/// @return Computed `StageIoMode`.
/// @satisfies VICTORIOS-VSH-021
[[nodiscard]] StageIoMode computeStageIoMode(bool hasUpstreamInput, bool isLastStage, bool interactiveTty) noexcept
{
    StageIoMode mode;
    mode.inheritStdin  = !hasUpstreamInput;
    mode.inheritStdout = interactiveTty && isLastStage;
    mode.foregroundTty = interactiveTty && (isatty(STDIN_FILENO) != 0);
    return mode;
}

/// @brief Open stdin and stdout pipes only for ends not inherited directly.
/// @param[in] mode Stage I/O inheritance settings.
/// @param[out] fds Array storing `[inRead, inWrite, outRead, outWrite]`.
/// @return True when all required pipes open cleanly.
/// @satisfies VICTORIOS-VSH-021
[[nodiscard]] bool openStagePipes(const StageIoMode& mode, std::array<FdGuard, 4U>& fds) noexcept
{
    if (!mode.inheritStdin) {
        int raw[2] { -1, -1 };
        if (pipe(raw) != 0) {
            return false;
        }
        setCloseOnExec(raw[0]);
        setCloseOnExec(raw[1]);
        fds[0].reset(raw[0]);
        fds[1].reset(raw[1]);
    }
    if (!mode.inheritStdout) {
        int raw[2] { -1, -1 };
        if (pipe(raw) != 0) {
            fds[0].reset();
            fds[1].reset();
            return false;
        }
        setCloseOnExec(raw[0]);
        setCloseOnExec(raw[1]);
        fds[2].reset(raw[0]);
        fds[3].reset(raw[1]);
    }
    return true;
}

/// @brief Duplicate `srcFd` onto `dstFd` when piped, closing `srcFd` deterministically.
/// @param[in] srcFd Pipe end descriptor or `-1` when inheriting.
/// @param[in] dstFd Standard descriptor target (`STDIN_FILENO` or `STDOUT_FILENO`).
/// @return True on success or inheritance, false on `dup2` failure.
/// @satisfies VICTORIOS-VSH-021
[[nodiscard]] bool attachChildFd(int srcFd, int dstFd) noexcept
{
    if ((srcFd < 0) || (srcFd == dstFd)) {
        return true;
    }
    FdGuard guard(srcFd);
    return dup2(guard.get(), dstFd) >= 0;
}

/// @brief Execute child process redirections and `execvp` without returning.
/// @param[in] stage Resolved external stage.
/// @param[in] inRead Child stdin pipe descriptor or `-1` when inherited.
/// @param[in] outWrite Child stdout pipe descriptor or `-1` when inherited.
/// @param[in] foregroundTty True to isolate process group and acquire foreground terminal.
/// @satisfies VICTORIOS-VSH-021
[[noreturn]] void execChildProcess(const ResolvedStage& stage, int inRead, int outWrite, bool foregroundTty) noexcept
{
    if (foregroundTty && (setpgid(0, 0) == 0)) {
        const int fgRc { tcsetpgrp(STDIN_FILENO, getpid()) };
        if (fgRc < 0) {
            // Ignore when no controlling terminal is attached.
        }
    }
    signal(SIGINT, SIG_DFL);
    signal(SIGQUIT, SIG_DFL);
    signal(SIGTTIN, SIG_DFL);
    signal(SIGTTOU, SIG_DFL);
    if ((!attachChildFd(inRead, STDIN_FILENO)) || (!attachChildFd(outWrite, STDOUT_FILENO))) {
        _exit(126);
    }
    if (!applyChildRedirs(stage.redirs)) {
        _exit(126);
    }
    std::vector<char*> argv;
    argv.reserve(stage.args.size() + 2U);
    std::string prog { stage.name };
    argv.push_back(prog.data());
    std::vector<std::string> mutableArgs { stage.args };
    for (std::string& arg : mutableArgs) {
        argv.push_back(arg.data());
    }
    argv.push_back(nullptr);
    execvp(prog.c_str(), argv.data());
    const int execErr { errno };
    _exit(((execErr == ENOENT) || (execErr == ENOTDIR)) ? 127 : 126);
}

/// @brief Wait for a forked child process and translate status into a `ShellError`.
/// @param[in] pid Child process identifier.
/// @param[in] name Command name for diagnostics.
/// @param[in] captured Captured stdout payload.
/// @param[in] inheritStdout True when stdout went directly to the terminal.
/// @return Captured value, null value when inherited, or fail-closed `ShellError`.
/// @satisfies VICTORIOS-VSH-021
[[nodiscard]] std::expected<Value, ShellError> waitChildStatus(
    pid_t pid, std::string_view name, std::string captured, bool inheritStdout)
{
    int waitStatus { 0 };
    pid_t rc { -1 };
    for (std::size_t attempt { 0U }; attempt < 64U; ++attempt) {
        rc = waitpid(pid, &waitStatus, 0);
        if ((rc >= 0) || (errno != EINTR)) {
            break;
        }
    }
    if (rc < 0) {
        return std::unexpected(ShellError { 1, "runtime", "waitpid failed for: " + std::string(name) });
    }
    if (WIFEXITED(waitStatus)) {
        const int code { WEXITSTATUS(waitStatus) };
        if (code != 0) {
            return std::unexpected(
                ShellError { code, "exit", std::string(name) + " exited with status " + std::to_string(code) });
        }
        return inheritStdout ? Value {} : Value(std::move(captured));
    }
    if (WIFSIGNALED(waitStatus)) {
        const int sig { WTERMSIG(waitStatus) };
        return std::unexpected(
            ShellError { 128 + sig, "signal", std::string(name) + " terminated by signal " + std::to_string(sig) });
    }
    return inheritStdout ? Value {} : Value(std::move(captured));
}

/// @brief Move a child to its own process group optionally and assign foreground control.
/// @param[in] pgrp Target process group identifier.
/// @param[in] isolateChild True when assigning a newly forked child process.
/// @satisfies VICTORIOS-VSH-021
void setForegroundGroup(pid_t pgrp, bool isolateChild) noexcept
{
    if (pgrp <= 0) {
        return;
    }
    if (isolateChild && (setpgid(pgrp, pgrp) < 0)) {
        return;
    }
    const int fgRc { tcsetpgrp(STDIN_FILENO, pgrp) };
    if (fgRc < 0) {
        // Ignore when no controlling terminal is attached.
    }
}

/// @brief Set non-blocking mode on a pipe descriptor when valid.
/// @param[in] fd Open pipe file descriptor.
/// @satisfies VICTORIOS-VSH-030
void setNonBlocking(int fd) noexcept
{
    if (fd < 0) {
        return;
    }
    const int flags { fcntl(fd, F_GETFL, 0) };
    if (flags >= 0) {
        const unsigned int next { static_cast<unsigned int>(flags) | static_cast<unsigned int>(O_NONBLOCK) };
        const int rc { fcntl(fd, F_SETFL, static_cast<int>(next)) };
        if (rc < 0) {
            // Leave blocking mode if descriptor rejects non-blocking flag.
        }
    }
}

/// @brief Check whether any requested `poll` event bits are active.
/// @param[in] revents Returned event bitmask.
/// @param[in] mask Requested event bitmask.
/// @return True when at least one requested event fired.
/// @satisfies VICTORIOS-VSH-030
[[nodiscard]] bool hasPollEvent(short revents, short mask) noexcept
{
    const unsigned int lhs { static_cast<unsigned int>(revents) };
    const unsigned int rhs { static_cast<unsigned int>(mask) };
    return (lhs & rhs) != 0U;
}

/// @brief Write one non-blocking chunk into the child stdin pipe.
/// @param[in,out] inWrite Child stdin write pipe guard.
/// @param[in] inputData Serialised upstream bytes.
/// @param[in,out] written Bytes already written.
/// @satisfies VICTORIOS-VSH-030
void writePipeChunk(FdGuard& inWrite, std::string_view inputData, std::size_t& written) noexcept
{
    const ssize_t n { ::write(inWrite.get(), inputData.data() + written, inputData.size() - written) };
    if (n > 0) {
        written += static_cast<std::size_t>(n);
        if (written >= inputData.size()) {
            inWrite.reset();
        }
        return;
    }
    if ((n < 0) && ((errno == EAGAIN) || (errno == EWOULDBLOCK) || (errno == EINTR))) {
        return;
    }
    inWrite.reset();
}

/// @brief Read one non-blocking chunk from the child stdout pipe.
/// @param[in,out] outRead Child stdout read pipe guard.
/// @param[out] captured Destination stdout capture string.
/// @param[out] outOverflow Set true when captured output exceeds `16 MB`.
/// @satisfies VICTORIOS-VSH-030
void readPipeChunk(FdGuard& outRead, std::string& captured, bool& outOverflow)
{
    static constexpr std::size_t kMaxCaptureBytes { 16U * 1024U * 1024U };
    std::array<char, 4096U> buf {};
    const ssize_t n { ::read(outRead.get(), buf.data(), buf.size()) };
    if (n > 0) {
        if ((captured.size() + static_cast<std::size_t>(n)) <= kMaxCaptureBytes) {
            captured.append(buf.data(), static_cast<std::size_t>(n));
        } else {
            outOverflow = true;
            outRead.reset();
        }
        return;
    }
    if ((n < 0) && ((errno == EAGAIN) || (errno == EWOULDBLOCK) || (errno == EINTR))) {
        return;
    }
    outRead.reset();
}

/// @brief Multiplex writing upstream input and draining stdout without pipe deadlocks.
/// @param[in,out] inWrite Child stdin write pipe guard.
/// @param[in] inputData Serialised upstream bytes.
/// @param[in,out] outRead Child stdout read pipe guard.
/// @param[out] captured Destination stdout capture string.
/// @return True when all output fit within the `16 MB` ceiling, false on overflow.
/// @satisfies VICTORIOS-VSH-030
[[nodiscard]] bool pumpStagePipes(FdGuard& inWrite, std::string_view inputData, FdGuard& outRead, std::string& captured)
{
    setNonBlocking(inWrite.get());
    setNonBlocking(outRead.get());
    std::size_t written { 0U };
    bool overflowed { false };
    if (inputData.empty()) {
        inWrite.reset();
    }
    const short outMask { static_cast<short>(
        static_cast<unsigned int>(POLLOUT) | static_cast<unsigned int>(POLLERR) | static_cast<unsigned int>(POLLHUP)) };
    const short inMask { static_cast<short>(
        static_cast<unsigned int>(POLLIN) | static_cast<unsigned int>(POLLERR) | static_cast<unsigned int>(POLLHUP)) };
    while ((inWrite.get() >= 0) || (outRead.get() >= 0)) {
        std::array<struct pollfd, 2U> pfds {};
        pfds[0] = { inWrite.get(), POLLOUT, 0 };
        pfds[1] = { outRead.get(), POLLIN, 0 };
        const int ready { ::poll(pfds.data(), 2U, -1) };
        if (ready < 0) {
            if (errno == EINTR) {
                continue;
            }
            break;
        }
        if ((inWrite.get() >= 0) && hasPollEvent(pfds[0].revents, outMask)) {
            writePipeChunk(inWrite, inputData, written);
        }
        if ((outRead.get() >= 0) && hasPollEvent(pfds[1].revents, inMask)) {
            readPipeChunk(outRead, captured, overflowed);
        }
    }
    return !overflowed;
}

/// @brief Result of probing a candidate external command path.
/// @satisfies VICTORIOS-VSH-030
enum class CommandProbe : std::uint8_t {
    Executable, ///< Regular executable file.
    NotFound, ///< Path or parent directory does not exist.
    IsDirectory, ///< Path refers to a directory.
    PermissionDenied ///< File is not regular, lacks execute permission, or failed stat.
};

/// @brief Probe whether `path` refers to a regular executable file.
/// @param[in] path Filesystem path to inspect.
/// @return Classification describing whether `path` can run.
/// @satisfies VICTORIOS-VSH-030
[[nodiscard]] CommandProbe probeExecutablePath(const std::string& path) noexcept
{
    struct stat st {};
    if (stat(path.c_str(), &st) != 0) {
        return ((errno == ENOENT) || (errno == ENOTDIR)) ? CommandProbe::NotFound : CommandProbe::PermissionDenied;
    }
    if (S_ISDIR(st.st_mode)) {
        return CommandProbe::IsDirectory;
    }
    if ((!S_ISREG(st.st_mode)) || (access(path.c_str(), X_OK) != 0)) {
        return CommandProbe::PermissionDenied;
    }
    return CommandProbe::Executable;
}

/// @brief Convert a `CommandProbe` outcome into an empty expected or `ShellError`.
/// @param[in] name Command name for diagnostics.
/// @param[in] probe Probe outcome.
/// @return Empty expected on `Executable`, or structured `ShellError`.
/// @satisfies VICTORIOS-VSH-030
[[nodiscard]] std::expected<void, ShellError> makeProbeError(std::string_view name, CommandProbe probe)
{
    if (probe == CommandProbe::Executable) {
        return {};
    }
    if (probe == CommandProbe::IsDirectory) {
        return std::unexpected(ShellError { 126, "permission", std::string(name) + ": is a directory" });
    }
    if (probe == CommandProbe::PermissionDenied) {
        return std::unexpected(ShellError { 126, "permission", std::string(name) + ": permission denied" });
    }
    return std::unexpected(ShellError { 127, "not_found", std::string(name) + ": command not found" });
}

/// @brief Validate that an external command name resolves to an executable file.
/// @param[in] name Command name or path.
/// @return Empty expected when executable, or structured `ShellError`.
/// @satisfies VICTORIOS-VSH-030
[[nodiscard]] std::expected<void, ShellError> validateExternalCommand(std::string_view name)
{
    if (name.empty()) {
        return std::unexpected(ShellError { 127, "not_found", "command not found" });
    }
    if (name.find('/') != std::string_view::npos) {
        return makeProbeError(name, probeExecutablePath(std::string(name)));
    }
    const char* pathEnv { std::getenv("PATH") };
    if (pathEnv == nullptr) {
        return makeProbeError(name, CommandProbe::NotFound);
    }
    const std::string_view paths { pathEnv };
    CommandProbe bestErr { CommandProbe::NotFound };
    std::size_t start { 0U };
    while (start <= paths.size()) {
        const std::size_t colon { paths.find(':', start) };
        const std::string_view dir { (colon == std::string_view::npos) ? paths.substr(start)
                                                                       : paths.substr(start, colon - start) };
        if (!dir.empty()) {
            const CommandProbe probe { probeExecutablePath(std::string(dir) + "/" + std::string(name)) };
            if (probe == CommandProbe::Executable) {
                return {};
            }
            if ((probe == CommandProbe::PermissionDenied)
                || ((probe == CommandProbe::IsDirectory) && (bestErr == CommandProbe::NotFound))) {
                bestErr = probe;
            }
        }
        if (colon == std::string_view::npos) {
            break;
        }
        start = colon + 1U;
    }
    return makeProbeError(name, bestErr);
}

/// @brief Run one external POSIX command with optional direct terminal inheritance.
/// @param[in] stage Resolved external command stage.
/// @param[in] input Upstream typed value (serialised to lines when piped).
/// @param[in] mode Terminal inheritance and foreground job-control mode.
/// @return Captured stdout, null value when inherited, or `ShellError` on failure.
/// @satisfies VICTORIOS-VSH-021
[[nodiscard]] std::expected<Value, ShellError> runExternalStage(
    const ResolvedStage& stage, const Value& input, const StageIoMode& mode)
{
    const std::expected<void, ShellError> cmdCheck { validateExternalCommand(stage.name) };
    if (!cmdCheck.has_value()) {
        return std::unexpected(cmdCheck.error());
    }
    std::array<FdGuard, 4U> fds;
    if (!openStagePipes(mode, fds)) {
        return std::unexpected(ShellError { 1, "runtime", "failed to create pipeline descriptors" });
    }
    const pid_t shellPgrp { mode.foregroundTty ? getpgrp() : static_cast<pid_t>(-1) };
    const pid_t pid { fork() };
    if (pid < 0) {
        return std::unexpected(ShellError { 1, "runtime", "failed to fork process for: " + stage.name });
    }
    if (pid == 0) {
        const int inFd { fds[0].release() };
        const int outFd { fds[3].release() };
        fds[1].reset();
        fds[2].reset();
        execChildProcess(stage, inFd, outFd, mode.foregroundTty);
    }
    if (mode.foregroundTty) {
        setForegroundGroup(pid, true);
    }
    fds[0].reset();
    fds[3].reset();
    const std::string inputPayload { ((!mode.inheritStdin) && (!input.isNull())) ? valueToLines(input)
                                                                                 : std::string {} };
    std::string captured;
    const bool fitInLimit { pumpStagePipes(fds[1], inputPayload, fds[2], captured) };
    fds[1].reset();
    fds[2].reset();
    const std::expected<Value, ShellError> result { waitChildStatus(
        pid, stage.name, std::move(captured), mode.inheritStdout) };
    if (mode.foregroundTty) {
        setForegroundGroup(shellPgrp, false);
    }
    if (!fitInLimit) {
        return std::unexpected(ShellError { 1, "limit", "pipeline output exceeded 16 MB limit" });
    }
    return result;
}

/// @brief Load input redirection bytes for a builtin stage when `<` is present.
/// @param[in] redirs Redirection specifications for the builtin stage.
/// @return Optional replacement input `Value`, or fail-closed `ShellError`.
/// @satisfies VICTORIOS-VSH-020
[[nodiscard]] std::expected<std::optional<Value>, ShellError> readBuiltinInputRedir(
    const std::vector<Redirection>& redirs)
{
    std::optional<Value> loaded;
    for (const Redirection& redir : redirs) {
        if (redir.kind == RedirKind::In) {
            const int flags { static_cast<int>(static_cast<unsigned int>(O_RDONLY)
                | static_cast<unsigned int>(O_NONBLOCK) | static_cast<unsigned int>(O_CLOEXEC)) };
            FdGuard fd(open(redir.target.c_str(), flags));
            if (fd.get() < 0) {
                return std::unexpected(ShellError { 1, "runtime", "cannot open input file: " + redir.target });
            }
            struct stat st {};
            if ((::fstat(fd.get(), &st) != 0) || S_ISFIFO(st.st_mode) || S_ISSOCK(st.st_mode)) {
                return std::unexpected(
                    ShellError { 1, "runtime", "refusing blocking input redirection for builtin: " + redir.target });
            }
            bool overflowed { false };
            std::string body { readAllFd(fd.get(), overflowed) };
            if (overflowed) {
                return std::unexpected(ShellError { 1, "limit", "input redirection exceeded 16 MB limit" });
            }
            loaded = Value(std::move(body));
        }
    }
    return loaded;
}

/// @brief Apply stdout redirection for a builtin stage, failing closed on open, write, or stderr redirection errors.
/// @param[in] redirs Redirection specifications.
/// @param[in] value Output value to write.
/// @return True when written to a redirected file, or fail-closed `ShellError`.
/// @satisfies VICTORIOS-VSH-020
[[nodiscard]] std::expected<bool, ShellError> writeBuiltinRedir(
    const std::vector<Redirection>& redirs, const Value& value)
{
    bool redirected { false };
    for (const Redirection& redir : redirs) {
        if ((redir.kind == RedirKind::ErrTrunc) || (redir.kind == RedirKind::ErrToOut)) {
            return std::unexpected(ShellError { 2, "runtime", "stderr redirection is not supported for builtins" });
        }
        if ((redir.kind == RedirKind::OutTrunc) || (redir.kind == RedirKind::OutAppend)) {
            const unsigned int modeFlags { static_cast<unsigned int>(
                O_WRONLY | O_CREAT | ((redir.kind == RedirKind::OutAppend) ? O_APPEND : O_TRUNC)) };
            const int flags { static_cast<int>(modeFlags | static_cast<unsigned int>(O_CLOEXEC)) };
            FdGuard fd(open(redir.target.c_str(), flags, 0x1A4));
            if (fd.get() < 0) {
                return std::unexpected(ShellError { 1, "runtime", "cannot open output file: " + redir.target });
            }
            if (!writeAllFd(fd.get(), valueToLines(value))) {
                return std::unexpected(ShellError { 1, "runtime", "failed to write output file: " + redir.target });
            }
            redirected = true;
        }
    }
    return redirected;
}

} // namespace

/// @satisfies VICTORIOS-VSH-020
FdGuard::FdGuard(int fd) noexcept
    : m_fd(fd)
{
}

/// @satisfies VICTORIOS-VSH-020
FdGuard::~FdGuard() noexcept
{
    reset();
}

/// @satisfies VICTORIOS-VSH-020
FdGuard::FdGuard(FdGuard&& other) noexcept
    : m_fd(other.release())
{
}

/// @satisfies VICTORIOS-VSH-020
FdGuard& FdGuard::operator=(FdGuard&& other) noexcept
{
    if (this != &other) {
        reset(other.release());
    }
    return *this;
}

/// @satisfies VICTORIOS-VSH-020
int FdGuard::get() const noexcept
{
    return m_fd;
}

/// @satisfies VICTORIOS-VSH-020
void FdGuard::reset(int nextFd) noexcept
{
    if (m_fd >= 0) {
        const int rc { ::close(m_fd) };
        if (rc != 0) {
            m_fd = nextFd;
            return;
        }
    }
    m_fd = nextFd;
}

/// @satisfies VICTORIOS-VSH-020
int FdGuard::release() noexcept
{
    const int fd { m_fd };
    m_fd = -1;
    return fd;
}

/// @satisfies VICTORIOS-VSH-021
std::expected<Value, ShellError> executePipeline(
    const std::vector<ResolvedStage>& stages, const Value& initialInput, BuiltinContext& ctx, bool interactiveTty)
{
    Value current { initialInput };
    for (std::size_t i { 0U }; i < stages.size(); ++i) {
        const ResolvedStage& stage { stages[i] };
        std::expected<Value, ShellError> stageResult { std::unexpected(ShellError { 1, "runtime", "unexecuted" }) };
        if (isBuiltin(stage.name)) {
            const std::expected<std::optional<Value>, ShellError> inRedir { readBuiltinInputRedir(stage.redirs) };
            if (!inRedir.has_value()) {
                return std::unexpected(inRedir.error());
            }
            stageResult = runBuiltin(stage, inRedir->has_value() ? (**inRedir) : current, ctx);
        } else {
            const bool hasUpstream { (i > 0U) || (!initialInput.isNull()) };
            const bool isLast { (i + 1U) == stages.size() };
            const StageIoMode mode { computeStageIoMode(hasUpstream, isLast, interactiveTty) };
            stageResult = runExternalStage(stage, current, mode);
        }
        if (!stageResult.has_value()) {
            return std::unexpected(stageResult.error());
        }
        if (isBuiltin(stage.name)) {
            const std::expected<bool, ShellError> redirOut { writeBuiltinRedir(stage.redirs, *stageResult) };
            if (!redirOut.has_value()) {
                return std::unexpected(redirOut.error());
            }
            current = (*redirOut) ? Value {} : std::move(*stageResult);
        } else {
            current = std::move(*stageResult);
        }
    }
    return current;
}

/// @satisfies VICTORIOS-VSH-020
bool commandExists(std::string_view name)
{
    if (name.empty()) {
        return false;
    }
    if (isBuiltin(name)) {
        return true;
    }
    return validateExternalCommand(name).has_value();
}

} // namespace vsh
