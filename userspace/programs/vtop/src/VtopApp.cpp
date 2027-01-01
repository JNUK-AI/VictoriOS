#include "vtop/VtopApp.hpp"

#include "vtop/SnapshotWriter.hpp"

#include <algorithm>
#include <cerrno>
#include <poll.h>
#include <unistd.h>

namespace vtop {

namespace {

/// @brief Write a complete buffer to `fd` retrying on `EINTR`.
/// @param fd Output file descriptor.
/// @param data Frame bytes to write.
/// @satisfies VTOP-010-01
void writeAllToFd(int fd, std::string_view data) noexcept
{
    if ((fd < 0) || data.empty())
        return;
    std::size_t offset = 0U;
    while (offset < data.size()) {
        const ssize_t wrote = ::write(fd, data.data() + offset, data.size() - offset);
        if (wrote < 0) {
            if (errno == EINTR)
                continue;
            return;
        }
        if (wrote == 0)
            return;
        offset += static_cast<std::size_t>(wrote);
    }
}

} // namespace

VtopApp::VtopApp(CliConfig config, ProcessSignaller signaller)
    : m_config(std::move(config))
    , m_reader(m_config.procRoot)
    , m_view(tui::RenderOptions { m_config.noColour, m_config.asciiOnly })
    , m_emitter(tui::RenderOptions { m_config.noColour, m_config.asciiOnly })
    , m_controller(m_config.view, m_config.intervalMs, m_config.interactive)
    , m_signaller(std::move(signaller))
{
}

/// @brief Acquire telemetry and compute one metrics frame.
const HostMetricsFrame& VtopApp::tickOnce()
{
    const HostSnapshot snap     = m_reader.captureSnapshot();
    const HostSnapshot* prevPtr = m_hasPrevSnapshot ? &m_prevSnapshot : nullptr;

    HostMetricsFrame next {};
    next.raw       = snap;
    next.compute   = computeCpuMemoryMetrics(prevPtr, snap);
    next.diskRates = computeDiskRateMetrics(prevPtr, snap);
    next.netRates  = computeNetRateMetrics(prevPtr, snap);
    next.gpus      = computeGpuMetrics(snap.gpus);

    const std::uint64_t totalCpuDelta = m_hasPrevSnapshot
        ? safeCounterDelta(m_prevSnapshot.aggregateCpu.totalTicks(), snap.aggregateCpu.totalTicks())
        : snap.aggregateCpu.totalTicks();
    m_allProcesses                    = m_processModel.sampleTick(snap, totalCpuDelta);
    next.processes                    = ProcessModel::applyQuery(m_allProcesses, m_controller.state().processQuery);

    for (const DiskRateSample& d : next.diskRates)
        next.totalDiskBytesPerSec += d.readBytesPerSec + d.writeBytesPerSec;
    for (const NetRateSample& n : next.netRates)
        next.totalNetBytesPerSec += n.rxBytesPerSec + n.txBytesPerSec;
    for (const GpuSummary& g : next.gpus)
        next.peakGpuUtilPct = std::max(next.peakGpuUtilPct, g.utilPct);

    m_prevSnapshot    = snap;
    m_hasPrevSnapshot = true;
    m_frame           = std::move(next);
    m_history.record(m_frame);
    return m_frame;
}

/// @brief Emit one snapshot without entering raw mode.
int VtopApp::runOnce(std::ostream& out)
{
    const HostMetricsFrame& frame = tickOnce();
    if (m_config.format == SnapshotFormat::Json)
        out << SnapshotWriter::writeJson(frame);
    else
        out << SnapshotWriter::writeText(frame);
    return 0;
}

/// @brief Render one differential terminal frame.
std::string VtopApp::renderFrame(std::uint16_t cols, std::uint16_t rows)
{
    if ((m_currCanvas.cols() != cols) || (m_currCanvas.rows() != rows)) {
        m_currCanvas.resize(cols, rows);
        m_firstFrame = true;
    }

    m_view.render(m_currCanvas, m_frame, m_history, m_controller.state());

    std::string payload {};
    if (m_firstFrame) {
        payload      = m_emitter.fullFrame(m_currCanvas);
        m_firstFrame = false;
    } else {
        payload = m_emitter.diffFrame(m_prevCanvas, m_currCanvas);
    }
    m_prevCanvas = m_currCanvas;
    return payload;
}

/// @brief Process one keyboard event and refresh rows.
bool VtopApp::processKeyEvent(const tui::KeyEvent& ev)
{
    const bool quit = m_controller.handleKey(ev, m_frame, m_signaller);
    if (!quit)
        m_frame.processes = ProcessModel::applyQuery(m_allProcesses, m_controller.state().processQuery);
    return quit;
}

/// @brief Return current dashboard state.
const DashboardState& VtopApp::state() const noexcept
{
    return m_controller.state();
}

/// @brief Poll terminal input until timeout expires.
bool VtopApp::pollInput(int inputFd, int timeoutMs)
{
    pollfd pfd {};
    pfd.fd     = inputFd;
    pfd.events = POLLIN;

    const int rc              = ::poll(&pfd, 1U, timeoutMs);
    const std::uint64_t nowMs = TelemetryReader::monotonicNowMs();
    if (rc > 0) {
        const auto revents      = static_cast<unsigned int>(pfd.revents);
        const auto pollInMask   = static_cast<unsigned int>(POLLIN);
        const auto pollExitMask = static_cast<unsigned int>(POLLHUP | POLLERR | POLLNVAL);
        if ((revents & pollInMask) != 0U) {
            std::uint8_t buf[32] {};
            const ssize_t got = ::read(inputFd, buf, sizeof(buf));
            if (got == 0)
                return true;
            for (ssize_t i = 0; i < got; ++i) {
                const std::optional<tui::KeyEvent> ev = m_keyDecoder.feedByte(buf[i], nowMs);
                if (ev.has_value() && processKeyEvent(*ev))
                    return true;
            }
        } else if ((revents & pollExitMask) != 0U) {
            return true;
        } else {
            // No actionable poll revents bit set on this wake.
        }
    }
    const std::optional<tui::KeyEvent> flushed = m_keyDecoder.flushTimeout(nowMs);
    if (flushed.has_value() && processKeyEvent(*flushed))
        return true;
    return false;
}

/// @brief Run the live terminal monitoring loop.
int VtopApp::runLoop(int inputFd, int outputFd)
{
    tui::TerminalSession session(inputFd, outputFd);
    if (!session.enter())
        return 1;

    std::uint64_t nextTickMs = 0ULL;
    while (!tui::TerminalSession::terminationRequested()) {
        const std::uint64_t nowMs = TelemetryReader::monotonicNowMs();
        if (tui::TerminalSession::consumeResize())
            m_firstFrame = true;

        if ((nowMs >= nextTickMs) && !m_controller.state().paused) {
            const HostMetricsFrame& sampled = tickOnce();
            nextTickMs                      = sampled.raw.timestampMs + static_cast<std::uint64_t>(m_config.intervalMs);
        } else if (nextTickMs == 0ULL) {
            const HostMetricsFrame& sampled = tickOnce();
            nextTickMs                      = sampled.raw.timestampMs + static_cast<std::uint64_t>(m_config.intervalMs);
        } else {
            // Sampling paused or interval not yet elapsed.
        }

        const tui::TerminalSize sz = session.querySize();
        writeAllToFd(outputFd, renderFrame(sz.cols, sz.rows));

        const std::uint64_t afterMs = TelemetryReader::monotonicNowMs();
        const std::uint64_t waitMs  = nextTickMs > afterMs ? (nextTickMs - afterMs) : 0ULL;
        const int pollTimeout       = m_keyDecoder.hasPendingEscape()
            ? static_cast<int>(std::min<std::uint64_t>(waitMs, tui::KeyDecoder::kEscapeTimeoutMs))
            : static_cast<int>(std::min<std::uint64_t>(waitMs, 250ULL));

        if (pollInput(inputFd, pollTimeout))
            break;
    }

    session.restore();
    return 0;
}

} // namespace vtop
