#include "vtop/TelemetryReader.hpp"

#include "vtop/TelemetryParsers.hpp"

#include <algorithm>
#include <cerrno>
#include <ctime>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace vtop {

namespace {

/// @brief Close a POSIX file descriptor safely via RAII.
/// @satisfies VTOP-003-04
struct ScopedFd final {
    /// @brief Underlying POSIX file descriptor or `-1`.
    int fd { -1 };

    /// @brief Construct guard owning `rawFd`.
    /// @param rawFd Open file descriptor or `-1`.
    explicit ScopedFd(int rawFd) noexcept
        : fd(rawFd)
    {
    }

    /// @brief Close `fd` unconditionally on scope exit.
    ~ScopedFd() noexcept
    {
        if (fd >= 0) {
            if (::close(fd) != 0)
                return;
        }
    }

    ScopedFd(const ScopedFd&) = delete;
    /// @brief Disallow assignment for this resource guard.
    ScopedFd& operator=(const ScopedFd&) = delete;
    ScopedFd(ScopedFd&&)                 = delete;
    /// @brief Disallow assignment for this resource guard.
    ScopedFd& operator=(ScopedFd&&) = delete;
};

} // namespace

TelemetryReader::TelemetryReader(std::string procRoot)
    : m_procRoot(procRoot.empty() ? std::string("/proc") : std::move(procRoot))
{
}

/// @brief Return configured procfs root path.
const std::string& TelemetryReader::procRoot() const noexcept
{
    return m_procRoot;
}

/// @brief Read monotonic clock time in milliseconds.
std::uint64_t TelemetryReader::monotonicNowMs() noexcept
{
    timespec ts {};
    if (::clock_gettime(CLOCK_MONOTONIC, &ts) != 0)
        return 0ULL;
    const auto secMs  = static_cast<std::uint64_t>(ts.tv_sec) * 1000ULL;
    const auto nsecMs = static_cast<std::uint64_t>(ts.tv_nsec) / 1000000ULL;
    return secMs + nsecMs;
}

/// @brief Read one file within byte bounds.
FileReadStatus TelemetryReader::readBoundedFile(const std::string& path, std::size_t maxBytes, std::string& out)
{
    out.clear();
    const std::size_t cap = std::min(maxBytes, kMaxProcFileBytes);
    ScopedFd guard { ::open(path.c_str(), O_RDONLY | O_NONBLOCK | O_CLOEXEC) };
    if (guard.fd < 0)
        return ((errno == ENOENT) || (errno == EACCES) || (errno == ENOTDIR)) ? FileReadStatus::Missing
                                                                              : FileReadStatus::IoError;
    struct stat st {};
    if ((::fstat(guard.fd, &st) != 0) || S_ISFIFO(st.st_mode) || S_ISSOCK(st.st_mode))
        return FileReadStatus::IoError;

    char chunk[4096] {};
    while (out.size() < cap) {
        const std::size_t remain = cap - out.size();
        const std::size_t want   = std::min<std::size_t>(sizeof(chunk), remain);
        const ssize_t got        = ::read(guard.fd, chunk, want);
        if (got < 0) {
            if (errno == EINTR)
                continue;
            return FileReadStatus::IoError;
        }
        if (got == 0)
            break;
        out.append(chunk, static_cast<std::size_t>(got));
    }
    return FileReadStatus::Ok;
}

/// @brief Capture core processor, memory, and process telemetry.
void TelemetryReader::captureCore(HostSnapshot& snap) const
{
    std::string statText {};
    std::string memText {};
    std::string loadText {};
    std::string upText {};

    const FileReadStatus stStat = readBoundedFile(m_procRoot + "/stat", kMaxProcFileBytes, statText);
    const FileReadStatus stMem  = readBoundedFile(m_procRoot + "/meminfo", kMaxProcFileBytes, memText);

    if ((stStat != FileReadStatus::Ok) && (stMem != FileReadStatus::Ok)) {
        snap.coreStatus = DomainStatus::Unavailable;
        return;
    }

    const bool okStat = (stStat == FileReadStatus::Ok) && parseProcStat(statText, snap.aggregateCpu, snap.perCoreCpu);
    const bool okMem  = (stMem == FileReadStatus::Ok) && parseProcMemInfo(memText, snap.memory);
    if (readBoundedFile(m_procRoot + "/loadavg", kMaxProcFileBytes, loadText) == FileReadStatus::Ok) {
        if (!parseProcLoadAvg(loadText, snap.load))
            snap.load = LoadAverage {};
    }
    if (readBoundedFile(m_procRoot + "/uptime", kMaxProcFileBytes, upText) == FileReadStatus::Ok) {
        if (!parseProcUptime(upText, snap.uptimeSeconds))
            snap.uptimeSeconds = 0.0;
    }

    if (!scanProcesses(m_procRoot, snap.processes))
        snap.processes.clear();
    snap.coreStatus = (okStat || okMem) ? DomainStatus::Available : DomainStatus::ParseError;
}

/// @brief Capture memory error, redundancy, and platform telemetry.
void TelemetryReader::captureReliability(HostSnapshot& snap) const
{
    std::string buf {};
    const FileReadStatus stEdac = readBoundedFile(m_procRoot + "/edac", kMaxProcFileBytes, buf);
    if (stEdac == FileReadStatus::Ok) {
        snap.edacStatus = parseProcEdac(buf, snap.edac) ? DomainStatus::Available : DomainStatus::ParseError;
        std::string badRam {};
        if (readBoundedFile(m_procRoot + "/edac_badram", kMaxProcFileBytes, badRam) == FileReadStatus::Ok) {
            if (!parseProcEdacBadRam(badRam, snap.edac.badFrameAddresses))
                snap.edac.badFrameAddresses.clear();
        }
    } else {
        snap.edacStatus = DomainStatus::Unavailable;
    }

    const FileReadStatus stRed = readBoundedFile(m_procRoot + "/redundancy", kMaxProcFileBytes, buf);
    if (stRed == FileReadStatus::Ok)
        snap.redundancyStatus
            = parseProcRedundancy(buf, snap.redundancy) ? DomainStatus::Available : DomainStatus::ParseError;
    else
        snap.redundancyStatus = DomainStatus::Unavailable;

    const FileReadStatus stRas = readBoundedFile(m_procRoot + "/ras", kMaxProcFileBytes, buf);
    if (stRas == FileReadStatus::Ok)
        snap.rasStatus = parseProcRas(buf, snap.ras) ? DomainStatus::Available : DomainStatus::ParseError;
    else
        snap.rasStatus = DomainStatus::Unavailable;
}

/// @brief Capture optional storage, network, and graphics telemetry.
void TelemetryReader::captureDevices(HostSnapshot& snap) const
{
    std::string buf {};
    const FileReadStatus stDisk = readBoundedFile(m_procRoot + "/diskstats", kMaxProcFileBytes, buf);
    if (stDisk == FileReadStatus::Ok)
        snap.storageStatus = parseProcDiskStats(buf, snap.disks) ? DomainStatus::Available : DomainStatus::ParseError;
    else
        snap.storageStatus = DomainStatus::Unavailable;

    const FileReadStatus stNet = readBoundedFile(m_procRoot + "/net/dev", kMaxProcFileBytes, buf);
    if (stNet == FileReadStatus::Ok)
        snap.networkStatus
            = parseProcNetDev(buf, snap.netInterfaces) ? DomainStatus::Available : DomainStatus::ParseError;
    else
        snap.networkStatus = DomainStatus::Unavailable;

    const FileReadStatus stGpu = readBoundedFile(m_procRoot + "/gpu", kMaxProcFileBytes, buf);
    if (stGpu == FileReadStatus::Ok)
        snap.gpuStatus = parseProcGpu(buf, snap.gpus) ? DomainStatus::Available : DomainStatus::ParseError;
    else
        snap.gpuStatus = DomainStatus::Unavailable;
}

/// @brief Capture one complete host telemetry snapshot.
HostSnapshot TelemetryReader::captureSnapshot() const
{
    const std::uint64_t startMs = monotonicNowMs();
    HostSnapshot snap {};
    snap.timestampMs = startMs;
    captureCore(snap);
    captureReliability(snap);
    captureDevices(snap);
    const std::uint64_t endMs = monotonicNowMs();
    snap.acquireDurationMs    = endMs >= startMs ? (endMs - startMs) : 0ULL;
    return snap;
}

} // namespace vtop
