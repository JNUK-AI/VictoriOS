#include "vtop/TelemetryParsers.hpp"

#include <sstream>

namespace vtop {

namespace {

/// @brief Parse one `/proc/diskstats` line into `DiskRawSample`.
/// @param line Single text line.
/// @param out Populated block device sample.
/// @return True when major, minor, device name, and 11 counter columns parsed cleanly.
/// @satisfies VTOP-003-01
bool parseDiskLine(std::string_view line, DiskRawSample& out)
{
    std::istringstream iss { std::string(line) };
    std::string majorTok {};
    std::string minorTok {};
    std::string nameTok {};
    if (!(iss >> majorTok >> minorTok >> nameTok))
        return false;

    std::uint64_t dummy = 0ULL;
    if (!parseBoundedUint64(majorTok, dummy) || !parseBoundedUint64(minorTok, dummy) || nameTok.empty())
        return false;

    std::uint64_t cols[11] {};
    std::string tok {};
    for (std::size_t i = 0U; i < 11U; ++i) {
        const bool readOk = static_cast<bool>(iss >> tok);
        if (!readOk || !parseBoundedUint64(tok, cols[i]))
            return false;
    }

    out.deviceName = sanitiseCmdline(nameTok.substr(0U, 32U));
    if (out.deviceName.empty())
        return false;
    out.readsCompleted   = cols[0];
    out.sectorsRead      = cols[2];
    out.readTimeMs       = cols[3];
    out.writesCompleted  = cols[4];
    out.sectorsWritten   = cols[6];
    out.writeTimeMs      = cols[7];
    out.inFlightOps      = cols[8];
    out.ioTimeMs         = cols[9];
    out.weightedIoTimeMs = cols[10];
    return true;
}

} // namespace

/// @brief Parse block storage device records.
bool parseProcDiskStats(std::string_view content, std::vector<DiskRawSample>& out)
{
    out.clear();
    std::size_t pos = 0U;
    while ((pos < content.size()) && (out.size() < kMaxBlockDevices)) {
        const std::size_t nl        = content.find('\n', pos);
        const std::size_t end       = nl == std::string_view::npos ? content.size() : nl;
        const std::string_view line = content.substr(pos, end - pos);
        pos                         = nl == std::string_view::npos ? content.size() : (nl + 1U);

        DiskRawSample sample {};
        if (parseDiskLine(line, sample))
            out.push_back(std::move(sample));
    }
    return !out.empty();
}

} // namespace vtop
