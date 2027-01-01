#include "vtop/TelemetryParsers.hpp"

#include <sstream>

namespace vtop {

namespace {

/// @brief Parse one `/proc/net/dev` interface line into `NetRawSample`.
/// @param line Single text line containing `<iface>: <16 counters>`.
/// @param out Populated interface sample.
/// @return True when interface name and 16 unsigned counters parsed cleanly.
/// @satisfies VTOP-003-02
bool parseNetLine(std::string_view line, NetRawSample& out)
{
    const std::size_t colon = line.find(':');
    if (colon == std::string_view::npos)
        return false;

    std::string_view iface = line.substr(0U, colon);
    while (!iface.empty() && ((iface.front() == ' ') || (iface.front() == '\t')))
        iface.remove_prefix(1U);
    while (!iface.empty() && ((iface.back() == ' ') || (iface.back() == '\t')))
        iface.remove_suffix(1U);
    if (iface.empty())
        return false;

    std::istringstream iss { std::string(line.substr(colon + 1U)) };
    std::uint64_t cols[16] {};
    std::string tok {};
    for (std::size_t i = 0U; i < 16U; ++i) {
        const bool readOk = static_cast<bool>(iss >> tok);
        if (!readOk || !parseBoundedUint64(tok, cols[i]))
            return false;
    }

    out.interfaceName = std::string(iface.substr(0U, 32U));
    out.rxBytes       = cols[0];
    out.rxPackets     = cols[1];
    out.rxErrors      = cols[2];
    out.rxDrops       = cols[3];
    out.txBytes       = cols[8];
    out.txPackets     = cols[9];
    out.txErrors      = cols[10];
    out.txDrops       = cols[11];
    return true;
}

} // namespace

/// @brief Parse network interface counter records.
bool parseProcNetDev(std::string_view content, std::vector<NetRawSample>& out)
{
    out.clear();
    std::size_t pos = 0U;
    while ((pos < content.size()) && (out.size() < kMaxNetInterfaces)) {
        const std::size_t nl        = content.find('\n', pos);
        const std::size_t end       = nl == std::string_view::npos ? content.size() : nl;
        const std::string_view line = content.substr(pos, end - pos);
        pos                         = nl == std::string_view::npos ? content.size() : (nl + 1U);

        NetRawSample sample {};
        if (parseNetLine(line, sample))
            out.push_back(std::move(sample));
    }
    return !out.empty();
}

} // namespace vtop
