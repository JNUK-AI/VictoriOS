#include "vtop/InteractionController.hpp"

#include "vtop/TelemetryParsers.hpp"
#include "vtop/TelemetryReader.hpp"

#include <cerrno>
#include <csignal>
#include <sstream>
#include <unistd.h>

namespace vtop {

namespace {

/// @brief Read `/proc/<pid>/stat` field 22 (`starttime` ticks) to guard against PID reuse.
/// @param pid Target process identifier.
/// @param outStartTicks Parsed start time ticks when available.
/// @return True when field 22 parsed cleanly.
/// @satisfies VTOP-009-03
bool readProcStartTicks(std::int32_t pid, std::uint64_t& outStartTicks)
{
    std::string statText {};
    const std::string path = "/proc/" + std::to_string(pid) + "/stat";
    if (TelemetryReader::readBoundedFile(path, kMaxProcFileBytes, statText) != FileReadStatus::Ok)
        return false;
    const std::size_t closeParen = statText.rfind(')');
    if ((closeParen == std::string::npos) || ((closeParen + 1U) >= statText.size()))
        return false;
    std::istringstream iss { statText.substr(closeParen + 1U) };
    std::string field {};
    for (int idx = 3; idx <= 22; ++idx) {
        if (!(iss >> field))
            return false;
    }
    return parseBoundedUint64(field, outStartTicks);
}

/// @brief Default POSIX `kill` dispatcher returning `0` on success or `errno`.
/// @param pid Target process identifier.
/// @param signo POSIX signal number.
/// @return `0` on success or positive `errno` value.
/// @satisfies VTOP-009-03
int defaultPosixKill(std::int32_t pid, int signo) noexcept
{
    if (::kill(static_cast<pid_t>(pid), signo) == 0)
        return 0;
    return errno != 0 ? errno : EPERM;
}

} // namespace

ProcessSignaller::ProcessSignaller(std::int32_t selfPid, SignalDispatchFn dispatcher)
    : m_selfPid(selfPid > 0 ? selfPid : static_cast<std::int32_t>(::getpid()))
    , m_dispatcher(dispatcher ? std::move(dispatcher) : SignalDispatchFn(&defaultPosixKill))
{
}

/// @brief Return protected monitor process identifier.
std::int32_t ProcessSignaller::selfPid() const noexcept
{
    return m_selfPid;
}

/// @brief Validate whether a target process allows signalling.
bool ProcessSignaller::canSignalTarget(std::int32_t targetPid, std::string& reason) const
{
    if (targetPid <= 1) {
        reason = "Refused: PID <= 1 is protected.";
        return false;
    }
    if (targetPid == m_selfPid) {
        reason = "Refused: cannot signal vtop itself.";
        return false;
    }
    return true;
}

/// @brief Dispatch one confirmed termination signal safely.
SignalOutcome ProcessSignaller::dispatch(UiMode mode, bool confirmed, const SignalRequest& request) const
{
    SignalOutcome outcome {};
    if (mode != UiMode::Interactive) {
        outcome.message = "Blocked: switch to interactive mode before signalling.";
        return outcome;
    }
    if (!confirmed) {
        outcome.message = "Blocked: explicit confirmation required.";
        return outcome;
    }

    std::string reason {};
    if (!canSignalTarget(request.targetPid, reason)) {
        outcome.message = std::move(reason);
        return outcome;
    }

    if (request.expectedStartTicks != 0ULL) {
        std::uint64_t liveTicks = 0ULL;
        if (!readProcStartTicks(request.targetPid, liveTicks) || (liveTicks != request.expectedStartTicks)) {
            outcome.message = "Aborted: target PID identity changed before signal dispatch.";
            return outcome;
        }
    }

    const int signo      = (request.signal == SignalKind::Kill) ? SIGKILL : SIGTERM;
    const char* sigLabel = (request.signal == SignalKind::Kill) ? "SIGKILL" : "SIGTERM";
    const int err        = m_dispatcher(request.targetPid, signo);
    if (err == 0) {
        outcome.dispatched = true;
        outcome.message    = std::string("Sent ") + sigLabel + " to PID " + std::to_string(request.targetPid) + ".";
    } else if (err == EPERM) {
        outcome.message = "Permission denied (EPERM) signalling PID " + std::to_string(request.targetPid) + ".";
    } else if (err == ESRCH) {
        outcome.message = "Process vanished (ESRCH) for PID " + std::to_string(request.targetPid) + ".";
    } else {
        outcome.message
            = "Signal failed (errno=" + std::to_string(err) + ") for PID " + std::to_string(request.targetPid) + ".";
    }
    return outcome;
}

} // namespace vtop
