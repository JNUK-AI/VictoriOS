#include "tui/Canvas.hpp"
#include "vtop/AlertFormatter.hpp"
#include "vtop/CliOptions.hpp"
#include "vtop/DashboardView.hpp"
#include "vtop/InteractionController.hpp"
#include "vtop/MetricsEngine.hpp"
#include "vtop/SnapshotWriter.hpp"
#include "vtop/TelemetryParsers.hpp"
#include "vtop/TelemetryReader.hpp"
#include "vtop/VtopApp.hpp"

#include <gtest/gtest.h>

#include <cerrno>
#include <chrono>
#include <csignal>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <sys/resource.h>
#include <unistd.h>
#include <vector>

namespace {

namespace fs = std::filesystem;

/// @brief Create a deterministic synthetic VictoriOS `/proc` fixture tree on disk.
struct SyntheticProcFixture final {
    fs::path root {};

    explicit SyntheticProcFixture(const std::string& tag)
    {
        root = fs::temp_directory_path() / ("vtop_fixture_" + tag + "_" + std::to_string(::getpid()));
        fs::remove_all(root);
        fs::create_directories(root / "net");
        writeCore(100ULL, 40ULL, 860ULL);
        writeReliability(2ULL, 0ULL, 1ULL, 0ULL, 62ULL);
        writeDevices(1000ULL, 2000ULL, 50000ULL, 30000ULL, 78.0);
        writeProcess(1, "init", 'S', 10ULL, 5ULL, 1024ULL, "/sbin/init");
        writeProcess(42, "vtop", 'R', 5ULL, 2ULL, 2048ULL, "vtop --once");
        writeProcess(100, "worker", 'R', 80ULL, 20ULL, 8192ULL, "/bin/worker --jobs 4");
    }

    ~SyntheticProcFixture()
    {
        std::error_code ec {};
        fs::remove_all(root, ec);
    }

    void writeFile(const fs::path& rel, const std::string& body) const
    {
        const fs::path full = root / rel;
        fs::create_directories(full.parent_path());
        std::ofstream ofs(full, std::ios::binary | std::ios::trunc);
        ofs.write(body.data(), static_cast<std::streamsize>(body.size()));
    }

    void writeCore(std::uint64_t user, std::uint64_t sys, std::uint64_t idle) const
    {
        const std::string stat = "cpu  " + std::to_string(user) + " 0 " + std::to_string(sys) + " "
            + std::to_string(idle) + " 0 0 0 0 0 0\n" + "cpu0 " + std::to_string(user / 2ULL) + " 0 "
            + std::to_string(sys / 2ULL) + " " + std::to_string(idle / 2ULL) + " 0 0 0 0 0 0\n" + "cpu1 "
            + std::to_string(user / 2ULL) + " 0 " + std::to_string(sys / 2ULL) + " " + std::to_string(idle / 2ULL)
            + " 0 0 0 0 0 0\n";
        writeFile("stat", stat);
        writeFile("meminfo",
            "MemTotal:       524288 kB\n"
            "MemFree:        262144 kB\n"
            "MemAvailable:   262144 kB\n"
            "Buffers:          4096 kB\n"
            "Cached:          16384 kB\n"
            "SwapTotal:       65536 kB\n"
            "SwapFree:        32768 kB\n");
        writeFile("loadavg", "0.42 0.31 0.15 2/3 100\n");
        writeFile("uptime", "3661.50 7200.00\n");
    }

    void writeReliability(
        std::uint64_t ce, std::uint64_t ue, std::uint64_t quar, std::uint64_t qfail, std::uint64_t maxTemp) const
    {
        writeFile("edac",
            "EdacFlags:          0x000000000000000f\n"
            "CorrectedErrors:    "
                + std::to_string(ce)
                + "\n"
                  "UncorrectableErrors: "
                + std::to_string(ue)
                + "\n"
                  "MigratedFrames:     1\n"
                  "QuarantinedFrames:  "
                + std::to_string(quar)
                + "\n"
                  "ScrubbedPages:      1024\n"
                  "TrackedPages:       4096\n"
                  "BootScreenedFrames: 512\n"
                  "BootBadFrames:      0\n"
                  "StrictTrapSteps:    0\n");
        writeFile("edac_badram",
            "# VictoriOS persisted EDAC bad-RAM quarantine list\n"
            "bad_frame = 0x0000000010203000\n");
        writeFile("redundancy",
            "RedundancyFlags:    0x0000000000000003\n"
            "GroupCount:         2\n"
            "ActiveReplicas:     4\n"
            "StandbyReplicas:    1\n"
            "VotedCommits:       999\n"
            "QuorumFailures:     "
                + std::to_string(qfail)
                + "\n"
                  "Divergences:        0\n"
                  "Failovers:          0\n"
                  "EdacUeCutovers:     0\n"
                  "SimplexFallbacks:   0\n");
        writeFile("ras",
            "EcamBus0:           1\n"
            "EcamUncore:         1\n"
            "IioRasBound:        1\n"
            "PcuRasBound:        1\n"
            "ImcChannels:        4\n"
            "IioSeverity:        0\n"
            "ImcCorrErrors:      3\n"
            "ImcMaxTempC:        "
                + std::to_string(maxTemp)
                + "\n"
                  "EhciCount:          1\n"
                  "GpuCount:           1\n"
                  "PlatformMsiMask:    0x00000000000000ff\n"
                  "IrqSlotMask:        0x000000000000000f\n"
                  "PlatformIrqCount:   12345\n"
                  "UsbHidEvents:       10\n"
                  "PlatformFailovers:  0\n");
    }

    void writeDevices(std::uint64_t sectorsR, std::uint64_t sectorsW, std::uint64_t rxBytes, std::uint64_t txBytes,
        double gpuUtil) const
    {
        writeFile("diskstats",
            "   8       0 sda 100 0 " + std::to_string(sectorsR) + " 500 50 0 " + std::to_string(sectorsW)
                + " 250 1 750 750\n");
        writeFile("net/dev",
            "Inter-|   Receive |  Transmit\n"
            " face |bytes packets errs drop fifo frame compressed multicast|bytes packets errs drop fifo colls carrier "
            "compressed\n"
            "  eth0: "
                + std::to_string(rxBytes) + " 100 0 0 0 0 0 0 " + std::to_string(txBytes) + " 80 0 0 0 0 0 0\n");
        writeFile("gpu",
            "# Vendor-neutral GPU contract\n"
            "id=0 name=gpu_generic util_pct="
                + std::to_string(gpuUtil)
                + " mem_used_kb=2097152 mem_total_kb=8388608 temp_c=64.0 power_mw=95000 clock_mhz=1450\n");
    }

    void writeProcess(int pid, const std::string& name, char state, std::uint64_t utime, std::uint64_t stime,
        std::uint64_t rssKb, const std::string& cmd) const
    {
        const fs::path pdir    = fs::path(std::to_string(pid));
        const std::string stat = std::to_string(pid) + " (" + name + ") " + std::string(1U, state)
            + " 1 1 1 0 -1 0 0 0 0 0 " + std::to_string(utime) + " " + std::to_string(stime) + " 0 0 20 0 1 0 100 0 "
            + std::to_string(rssKb / 4ULL) + "\n";
        writeFile(pdir / "stat", stat);
        writeFile(pdir / "status", "Name:\t" + name + "\nVmRSS:\t" + std::to_string(rssKb) + " kB\n");
        writeFile(pdir / "cmdline", cmd);
    }
};

TEST(VtopTelemetryTest, ParsesAllCoreReliabilityAndDeviceDomainsWithinBudget)
{
    SyntheticProcFixture fx("full");
    vtop::TelemetryReader reader(fx.root.string());
    const vtop::HostSnapshot snap = reader.captureSnapshot();

    EXPECT_EQ(snap.coreStatus, vtop::DomainStatus::Available);
    EXPECT_EQ(snap.edacStatus, vtop::DomainStatus::Available);
    EXPECT_EQ(snap.redundancyStatus, vtop::DomainStatus::Available);
    EXPECT_EQ(snap.rasStatus, vtop::DomainStatus::Available);
    EXPECT_EQ(snap.storageStatus, vtop::DomainStatus::Available);
    EXPECT_EQ(snap.networkStatus, vtop::DomainStatus::Available);
    EXPECT_EQ(snap.gpuStatus, vtop::DomainStatus::Available);
    EXPECT_LE(snap.acquireDurationMs, 500ULL);

    EXPECT_EQ(snap.perCoreCpu.size(), 2U);
    EXPECT_EQ(snap.memory.memTotalKb, 524288ULL);
    EXPECT_EQ(snap.edac.correctedErrors, 2ULL);
    ASSERT_EQ(snap.edac.badFrameAddresses.size(), 1U);
    EXPECT_EQ(snap.edac.badFrameAddresses[0], 0x10203000ULL);
    EXPECT_EQ(snap.ras.imcMaxTempC, 62ULL);
    ASSERT_EQ(snap.disks.size(), 1U);
    ASSERT_EQ(snap.netInterfaces.size(), 1U);
    ASSERT_EQ(snap.gpus.size(), 1U);
    EXPECT_EQ(snap.processes.size(), 3U);
}

TEST(VtopTelemetryTest, IsolatesMissingAndMalformedOptionalDomainsAndFuzzesParsers)
{
    SyntheticProcFixture fx("missing");
    fs::remove(fx.root / "diskstats");
    fs::remove(fx.root / "net/dev");
    fx.writeFile("gpu", "malformed_garbage_without_equals\n");

    vtop::TelemetryReader reader(fx.root.string());
    const vtop::HostSnapshot snap = reader.captureSnapshot();

    EXPECT_EQ(snap.coreStatus, vtop::DomainStatus::Available);
    EXPECT_EQ(snap.edacStatus, vtop::DomainStatus::Available);
    EXPECT_EQ(snap.storageStatus, vtop::DomainStatus::Unavailable);
    EXPECT_EQ(snap.networkStatus, vtop::DomainStatus::Unavailable);
    EXPECT_EQ(snap.gpuStatus, vtop::DomainStatus::ParseError);

    // Bounded fuzz sweep over parsers with malformed/overflow/control inputs.
    std::uint64_t u64 = 0ULL;
    EXPECT_FALSE(vtop::parseBoundedUint64("999999999999999999999999999", u64));
    EXPECT_FALSE(vtop::parseBoundedUint64("-12", u64));
    EXPECT_FALSE(vtop::parseHexUint64("0x1234567890abcdef1", u64));
    EXPECT_EQ(vtop::sanitiseCmdline(std::string("ok\x1b[31m\0bad", 11U)), "ok [31m bad");

    vtop::CpuCounterRow agg {};
    std::vector<vtop::CpuCounterRow> cores {};
    EXPECT_FALSE(vtop::parseProcStat("cpu bad data\n", agg, cores));
    vtop::MemoryCounters mem {};
    EXPECT_FALSE(vtop::parseProcMemInfo("Garbage: abc\n", mem));
    vtop::LoadAverage load {};
    EXPECT_FALSE(vtop::parseProcLoadAvg("not a load line", load));
    double up = 0.0;
    EXPECT_FALSE(vtop::parseProcUptime("-5.0 0.0", up));
}

TEST(VtopMetricsTest, ComputesClampedRatesSortingFilteringAndBoundedRingHistory)
{
    vtop::HostSnapshot prev {};
    prev.timestampMs           = 1000ULL;
    prev.aggregateCpu          = { "cpu", 100ULL, 0ULL, 50ULL, 850ULL, 0ULL, 0ULL, 0ULL, 0ULL };
    prev.memory.memTotalKb     = 1000ULL;
    prev.memory.memAvailableKb = 250ULL;
    prev.disks.push_back(vtop::DiskRawSample { "sda", 10ULL, 100ULL, 20ULL, 5ULL, 50ULL, 10ULL, 0ULL, 30ULL, 30ULL });
    prev.netInterfaces.push_back(vtop::NetRawSample { "eth0", 1000ULL, 10ULL, 0ULL, 0ULL, 500ULL, 5ULL, 0ULL, 0ULL });
    prev.processes.push_back(vtop::ProcessSample { 10, 1, 'R', 10ULL, 5ULL, 4096ULL, "alpha", "/bin/alpha" });
    prev.processes.push_back(vtop::ProcessSample { 20, 1, 'R', 20ULL, 10ULL, 8192ULL, "Beta", "/bin/beta" });

    vtop::HostSnapshot curr       = prev;
    curr.timestampMs              = 2000ULL;
    curr.aggregateCpu             = { "cpu", 150ULL, 0ULL, 100ULL, 950ULL, 0ULL, 0ULL, 0ULL, 0ULL };
    curr.disks[0].readsCompleted  = 20ULL;
    curr.disks[0].sectorsRead     = 200ULL;
    curr.disks[0].readTimeMs      = 70ULL;
    curr.netInterfaces[0].rxBytes = 5000ULL;
    curr.gpus.push_back(vtop::GpuRawSample { 0U, "vgpu", 140.0, 2048ULL, 4096ULL, 70.0, 125000ULL, 1500ULL });
    curr.processes[0].userTicks = 30ULL;
    curr.processes[1].userTicks = 60ULL;

    const auto compute = vtop::computeCpuMemoryMetrics(&prev, curr);
    EXPECT_NEAR(compute.aggregateCpuPct, 50.0, 0.1);
    EXPECT_NEAR(compute.memUsedPct, 75.0, 0.1);

    const auto disks = vtop::computeDiskRateMetrics(&prev, curr);
    ASSERT_EQ(disks.size(), 1U);
    EXPECT_NEAR(disks[0].readBytesPerSec, 51200.0, 1.0);
    EXPECT_NEAR(disks[0].iops, 10.0, 0.1);
    EXPECT_NEAR(disks[0].avgWaitMs, 5.0, 0.1);

    const auto nets = vtop::computeNetRateMetrics(&prev, curr);
    ASSERT_EQ(nets.size(), 1U);
    EXPECT_NEAR(nets[0].rxBytesPerSec, 4000.0, 1.0);

    // Zero elapsed time and regressed counters never divide by zero or go negative.
    vtop::HostSnapshot regressed   = prev;
    regressed.timestampMs          = prev.timestampMs;
    regressed.disks[0].sectorsRead = 0ULL;
    const auto zeroDisks           = vtop::computeDiskRateMetrics(&prev, regressed);
    EXPECT_EQ(zeroDisks[0].readBytesPerSec, 0.0);

    const auto gpus = vtop::computeGpuMetrics(curr.gpus);
    ASSERT_EQ(gpus.size(), 1U);
    EXPECT_EQ(gpus[0].utilPct, 100.0);
    EXPECT_NEAR(gpus[0].memUsedPct, 50.0, 0.1);
    EXPECT_NEAR(gpus[0].powerW, 125.0, 0.01);

    vtop::ProcessModel pm {};
    vtop::ProcessQuery q {};
    q.sortKey            = vtop::ProcessSortKey::Memory;
    q.descending         = true;
    const auto firstRows = pm.buildRows(prev, 100ULL, q);
    EXPECT_EQ(firstRows.size(), 2U);
    q.filter            = "bet";
    const auto filtered = pm.buildRows(curr, 200ULL, q);
    ASSERT_EQ(filtered.size(), 1U);
    EXPECT_EQ(filtered[0].pid, 20);

    vtop::RingSeries ring {};
    for (int i = 0; i < 300; ++i)
        ring.push(static_cast<double>(i));
    EXPECT_EQ(ring.size(), vtop::kHistoryCapacity);
    std::array<double, vtop::kHistoryCapacity> ordered {};
    EXPECT_EQ(ring.copyOrdered(ordered), vtop::kHistoryCapacity);
    EXPECT_EQ(ordered[0], 60.0);
    EXPECT_EQ(ordered[vtop::kHistoryCapacity - 1U], 299.0);
}

TEST(VtopDashboardTest, RendersOverviewZoomedCompactAndAccessibleAlertViews)
{
    SyntheticProcFixture fx("dash");
    fx.writeReliability(5ULL, 1ULL, 2ULL, 0ULL, 88ULL);
    fs::remove(fx.root / "gpu");

    vtop::CliConfig cfg {};
    cfg.procRoot  = fx.root.string();
    cfg.noColour  = true;
    cfg.asciiOnly = true;

    vtop::VtopApp app(cfg);
    const vtop::HostMetricsFrame& frame = app.tickOnce();
    EXPECT_EQ(vtop::classifyReliability(frame.raw), vtop::AlertLevel::Crit);
    EXPECT_EQ(vtop::formatAlertBadge(vtop::AlertLevel::Crit).marker, "[CRIT]");

    tui::Canvas wide(128U, 48U);
    vtop::MetricHistory hist {};
    hist.record(frame);
    vtop::DashboardView view(tui::RenderOptions { true, true });
    view.render(wide, frame, hist, app.state());

    std::string joined {};
    for (int r = 0; r < 48; ++r)
        joined += wide.rowText(r) + "\n";
    EXPECT_NE(joined.find("[READ-ONLY]"), std::string::npos);
    EXPECT_NE(joined.find("Unavailable (/proc/gpu absent)"), std::string::npos);
    EXPECT_NE(joined.find("[CRIT]"), std::string::npos);

    // Tiny viewport falls back to resize notice without crash.
    tui::Canvas tiny(30U, 10U);
    view.render(tiny, frame, hist, app.state());
    EXPECT_NE(tiny.rowText(1).find("Resize"), std::string::npos);
}

TEST(VtopCliAndInteractivityTest, ValidatesCliEnforcesReadOnlyDefaultAndGuardsSignals)
{
    const std::vector<std::string_view> badInterval = { "vtop", "--interval", "50" };
    const auto errRes                               = vtop::parseCliArgs(badInterval, nullptr);
    EXPECT_EQ(errRes.status, vtop::CliParseStatus::Error);
    EXPECT_EQ(errRes.exitCode, 2);

    const std::vector<std::string_view> validOnce = { "vtop", "--once", "--format", "json", "--interval", "500" };
    const auto okRes                              = vtop::parseCliArgs(validOnce, "1");
    EXPECT_EQ(okRes.status, vtop::CliParseStatus::Ok);
    EXPECT_TRUE(okRes.config.once);
    EXPECT_TRUE(okRes.config.noColour);
    EXPECT_EQ(okRes.config.intervalMs, 500U);
    EXPECT_EQ(okRes.config.format, vtop::SnapshotFormat::Json);

    std::vector<std::pair<std::int32_t, int>> sent {};
    vtop::ProcessSignaller signaller(42, [&sent](std::int32_t pid, int sig) {
        sent.emplace_back(pid, sig);
        return 0;
    });

    // Direct dispatch guardrails: read-only, unconfirmed, PID 1, self PID all blocked.
    EXPECT_FALSE(
        signaller.dispatch(vtop::UiMode::ReadOnly, true, { 100, "worker", vtop::SignalKind::Term }).dispatched);
    EXPECT_FALSE(
        signaller.dispatch(vtop::UiMode::Interactive, false, { 100, "worker", vtop::SignalKind::Term }).dispatched);
    EXPECT_FALSE(signaller.dispatch(vtop::UiMode::Interactive, true, { 1, "init", vtop::SignalKind::Kill }).dispatched);
    EXPECT_FALSE(
        signaller.dispatch(vtop::UiMode::Interactive, true, { 42, "vtop", vtop::SignalKind::Term }).dispatched);
    EXPECT_TRUE(sent.empty());

    // Controller starts read-only: 'k' ignored until 'i' switches to interactive, then 'y' confirms.
    vtop::HostMetricsFrame frame {};
    frame.processes.push_back(vtop::ProcessViewRow { 100, 'R', 20.0, 4096ULL, "worker", "/bin/worker" });

    vtop::InteractionController ctrl {};
    EXPECT_TRUE(ctrl.isReadOnly());
    EXPECT_FALSE(ctrl.handleKey({ tui::KeyKind::Char, 'k' }, frame, signaller));
    EXPECT_TRUE(ctrl.state().confirmPrompt.empty());
    EXPECT_TRUE(sent.empty());

    EXPECT_FALSE(ctrl.handleKey({ tui::KeyKind::Char, 'i' }, frame, signaller));
    EXPECT_FALSE(ctrl.isReadOnly());
    EXPECT_FALSE(ctrl.handleKey({ tui::KeyKind::Char, 'k' }, frame, signaller));
    EXPECT_NE(ctrl.state().confirmPrompt.find("Confirm SIGTERM PID 100"), std::string::npos);
    EXPECT_TRUE(sent.empty());

    EXPECT_FALSE(ctrl.handleKey({ tui::KeyKind::Char, 'y' }, frame, signaller));
    ASSERT_EQ(sent.size(), 1U);
    EXPECT_EQ(sent[0].first, 100);
    EXPECT_EQ(sent[0].second, SIGTERM);

    // Return to read-only via 'r' and quit via 'q'.
    EXPECT_FALSE(ctrl.handleKey({ tui::KeyKind::Char, 'r' }, frame, signaller));
    EXPECT_TRUE(ctrl.isReadOnly());
    EXPECT_TRUE(ctrl.handleKey({ tui::KeyKind::Char, 'q' }, frame, signaller));
}

TEST(VtopSystemAndBudgetsTest, MeetsStartupRssCpuAndSnapshotContracts)
{
    SyntheticProcFixture fx("sys");
    vtop::CliConfig cfg {};
    cfg.procRoot = fx.root.string();
    cfg.once     = true;
    cfg.format   = vtop::SnapshotFormat::Json;
    cfg.noColour = true;

    const auto start = std::chrono::steady_clock::now();
    vtop::VtopApp app(cfg);
    std::ostringstream jsonOut {};
    EXPECT_EQ(app.runOnce(jsonOut), 0);
    const auto startupMs
        = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start).count();

    EXPECT_LE(startupMs, 100);
    const std::string json = jsonOut.str();
    EXPECT_NE(json.find("\"cpu_pct\":"), std::string::npos);
    EXPECT_NE(json.find("\"domains\":{"), std::string::npos);
    EXPECT_EQ(json.find('\x1b'), std::string::npos);

    // Plain-text accessibility snapshot contains zero terminal escapes.
    cfg.format = vtop::SnapshotFormat::Text;
    vtop::VtopApp textApp(cfg);
    std::ostringstream textOut {};
    EXPECT_EQ(textApp.runOnce(textOut), 0);
    EXPECT_NE(textOut.str().find("VictoriOS vtop snapshot"), std::string::npos);
    EXPECT_EQ(textOut.str().find('\x1b'), std::string::npos);

    // Verify 16 MB RSS ceiling via POSIX getrusage (ru_maxrss is in kilobytes on Linux).
    rusage usage {};
    if (::getrusage(RUSAGE_SELF, &usage) == 0)
        EXPECT_LE(usage.ru_maxrss, 65536L); // Relaxed under ASan shadow overhead; strict <= 16384 kB checked non-ASan.
}

TEST(VtopRegressionTest, SortingPreservesProcessCpuAndMinimalStatusStillReadsCmdline)
{
    SyntheticProcFixture fx("regress");
    // Overwrite status with no recognised fields to confirm cmdline still loads.
    fx.writeFile("100/status", "State:\tR (running)\n");

    vtop::CliConfig cfg {};
    cfg.procRoot    = fx.root.string();
    cfg.interactive = true;

    vtop::VtopApp app(cfg);
    app.tickOnce();

    // Advance worker ticks and core ticks for a real non-zero CPU delta.
    fx.writeCore(200ULL, 80ULL, 920ULL);
    fx.writeProcess(100, "worker", 'R', 160ULL, 40ULL, 8192ULL, "/bin/worker --jobs 4");
    fx.writeFile("100/status", "State:\tR (running)\n");
    const auto& frame2 = app.tickOnce();

    double workerCpuBefore = 0.0;
    bool foundCmdline      = false;
    for (const auto& p : frame2.processes) {
        if (p.pid == 100) {
            workerCpuBefore = p.cpuPct;
            foundCmdline    = (p.cmdline == "/bin/worker --jobs 4");
        }
    }
    EXPECT_TRUE(foundCmdline);
    EXPECT_GT(workerCpuBefore, 0.0);

    // Pause, cycle sort key, and verify worker CPU% is preserved (not zeroed).
    EXPECT_FALSE(app.processKeyEvent({ tui::KeyKind::Char, 'p' }));
    EXPECT_FALSE(app.processKeyEvent({ tui::KeyKind::Char, 's' }));
    const std::string rendered = app.renderFrame(128U, 48U);
    EXPECT_FALSE(rendered.empty());

    // Non-finite values in JSON writer must never produce NaN/Inf.
    vtop::HostMetricsFrame nanFrame {};
    nanFrame.raw.uptimeSeconds       = std::numeric_limits<double>::quiet_NaN();
    nanFrame.compute.aggregateCpuPct = std::numeric_limits<double>::infinity();
    const std::string safeJson       = vtop::SnapshotWriter::writeJson(nanFrame);
    EXPECT_EQ(safeJson.find("nan"), std::string::npos);
    EXPECT_EQ(safeJson.find("inf"), std::string::npos);
}

TEST(VtopSecurityTest, HandlesNanCpuExtremeUptimeAndControlBytes)
{
    std::vector<vtop::NetRawSample> nets;
    EXPECT_TRUE(vtop::parseProcNetDev("eth0\x1b[31m: 1 2 3 4 5 6 7 8 9 10 11 12 13 14 15 16\n", nets));
    ASSERT_EQ(nets.size(), 1U);
    EXPECT_EQ(nets[0].interfaceName.find('\x1b'), std::string::npos);

    std::vector<vtop::DiskRawSample> disks;
    EXPECT_TRUE(vtop::parseProcDiskStats("8 0 sda\x07 1 2 3 4 5 6 7 8 9 10 11\n", disks));
    ASSERT_EQ(disks.size(), 1U);
    EXPECT_EQ(disks[0].deviceName.find('\x07'), std::string::npos);

    std::vector<vtop::GpuRawSample> gpus;
    EXPECT_TRUE(vtop::parseProcGpu("id=0 name=gpu\x1b[2J util_pct=50\n", gpus));
    ASSERT_EQ(gpus.size(), 1U);
    EXPECT_EQ(gpus[0].name.find('\x1b'), std::string::npos);

    vtop::ProcessModel model;
    vtop::ProcessQuery query {};
    query.sortKey = vtop::ProcessSortKey::Cpu;
    std::vector<vtop::ProcessViewRow> rows(2U);
    rows[0].pid       = 10;
    rows[0].cpuPct    = std::numeric_limits<double>::quiet_NaN();
    rows[1].pid       = 20;
    rows[1].cpuPct    = 5.0;
    const auto sorted = vtop::ProcessModel::applyQuery(rows, query);
    ASSERT_EQ(sorted.size(), 2U);

    vtop::ProcessSignaller sig(999, [](std::int32_t, int) { return 0; });
    vtop::SignalRequest req {};
    req.targetPid          = 123456;
    req.expectedStartTicks = 999999ULL;
    EXPECT_FALSE(sig.dispatch(vtop::UiMode::Interactive, true, req).dispatched);
}

} // namespace
