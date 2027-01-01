#include "vtop/TelemetryParsers.hpp"
#include "vtop/TelemetryReader.hpp"

#include <algorithm>
#include <dirent.h>
#include <limits>
#include <sstream>

namespace vtop {

namespace {

/// @brief Sanitise one text string to safe printable ASCII bounded to `maxLen`.
/// @param raw Input string view.
/// @param maxLen Maximum output byte length.
/// @return Printable ASCII string.
/// @satisfies VTOP-001-02
std::string sanitisePrintable(std::string_view raw, std::size_t maxLen)
{
    std::string out {};
    const std::size_t limit = std::min(raw.size(), maxLen);
    out.reserve(limit);
    for (std::size_t i = 0U; i < limit; ++i) {
        const auto byte = static_cast<unsigned char>(raw[i]);
        if (byte == 0U)
            out.push_back(' ');
        else if ((byte < 0x20U) || (byte >= 0x7FU))
            out.push_back(' ');
        else
            out.push_back(static_cast<char>(byte));
    }
    while (!out.empty() && (out.back() == ' '))
        out.pop_back();
    return out;
}

/// @brief Read one process directory `<procRoot>/<pid>` into `sample`.
/// @param procDir Directory path for a single process.
/// @param sample Destination sample.
/// @return True when `/proc/<pid>/stat` parsed cleanly.
/// @satisfies VTOP-001-02
bool readSingleProcess(const std::string& procDir, ProcessSample& sample)
{
    std::string statText {};
    if (TelemetryReader::readBoundedFile(procDir + "/stat", kMaxProcFileBytes, statText) != FileReadStatus::Ok)
        return false;
    if (!parsePidStat(statText, sample))
        return false;

    std::string statusText {};
    if (TelemetryReader::readBoundedFile(procDir + "/status", kMaxProcFileBytes, statusText) == FileReadStatus::Ok) {
        const bool parsedStatus = parsePidStatus(statusText, sample);
        if (!parsedStatus && sample.name.empty())
            sample.name = "unknown";
    }

    std::string cmdText {};
    if (TelemetryReader::readBoundedFile(procDir + "/cmdline", kMaxProcFileBytes, cmdText) == FileReadStatus::Ok)
        sample.cmdline = sanitiseCmdline(cmdText);
    if (sample.cmdline.empty())
        sample.cmdline = sample.name;
    return true;
}

/// @brief Apply one numbered `/proc/<pid>/stat` column into `out`.
/// @param idx 1-based column index (`4`..`24`).
/// @param parsed Numeric field value.
/// @param out Destination process sample.
/// @satisfies VTOP-001-02
void applyPidStatField(int idx, std::uint64_t parsed, ProcessSample& out) noexcept
{
    const auto maxPid = static_cast<std::uint64_t>(std::numeric_limits<std::int32_t>::max());
    if ((idx == 4) && (parsed <= maxPid)) {
        out.ppid = static_cast<std::int32_t>(parsed);
    } else if (idx == 14) {
        out.userTicks = parsed;
    } else if (idx == 15) {
        out.sysTicks = parsed;
    } else if ((idx == 24) && (out.rssKb == 0ULL)) {
        out.rssKb = parsed * 4ULL;
    } else {
        // Other stat columns are not used by vtop.
    }
}

/// @brief Apply one `Key: Value` line from `/proc/<pid>/status` into `out`.
/// @param key Status field name.
/// @param value Trimmed value slice.
/// @param out Destination process sample.
/// @return True when a recognised field updated `out`.
/// @satisfies VTOP-001-02
bool applyPidStatusField(std::string_view key, std::string_view value, ProcessSample& out)
{
    if (key == "Name") {
        const std::string clean = sanitisePrintable(value, 64U);
        if (!clean.empty()) {
            out.name = clean;
            return true;
        }
        return false;
    }
    if (key == "VmRSS") {
        const std::size_t sp = value.find_first_of(" \t\r");
        std::uint64_t rssKb  = 0ULL;
        if (parseBoundedUint64(sp == std::string_view::npos ? value : value.substr(0U, sp), rssKb)) {
            out.rssKb = rssKb;
            return true;
        }
    }
    return false;
}

} // namespace

/// @brief Sanitise raw process command bytes.
std::string sanitiseCmdline(std::string_view raw)
{
    return sanitisePrintable(raw, 256U);
}

/// @brief Parse numeric accounting fields `4..24` from `/proc/<pid>/stat`.
/// @param iss Stream positioned immediately after the process state token.
/// @param out Sample record updated in place.
/// @satisfies VTOP-003-01
void scanPidStatNumericFields(std::istringstream& iss, ProcessSample& out)
{
    std::string field {};
    for (int idx = 4; idx <= 24; ++idx) {
        if (!(iss >> field))
            break;
        std::uint64_t parsed = 0ULL;
        if (parseBoundedUint64(field, parsed))
            applyPidStatField(idx, parsed, out);
    }
}

/// @brief Parse one process accounting record.
bool parsePidStat(std::string_view content, ProcessSample& out)
{
    const std::size_t openParen  = content.find('(');
    const std::size_t closeParen = content.rfind(')');
    if ((openParen == std::string_view::npos) || (closeParen == std::string_view::npos) || (closeParen <= openParen))
        return false;

    std::uint64_t pidVal = 0ULL;
    const auto maxPid    = static_cast<std::uint64_t>(std::numeric_limits<std::int32_t>::max());
    if (!parseBoundedUint64(content.substr(0U, openParen), pidVal) || (pidVal > maxPid))
        return false;

    out.pid  = static_cast<std::int32_t>(pidVal);
    out.name = sanitisePrintable(content.substr(openParen + 1U, closeParen - openParen - 1U), 64U);
    if ((closeParen + 1U) >= content.size())
        return false;

    std::istringstream iss { std::string(content.substr(closeParen + 1U)) };
    std::string stateTok {};
    const bool gotState = static_cast<bool>(iss >> stateTok);
    if (!gotState || stateTok.empty())
        return false;
    const auto stateByte = static_cast<unsigned char>(stateTok[0]);
    out.state            = ((stateByte >= 0x20U) && (stateByte < 0x7FU)) ? stateTok[0] : '?';

    scanPidStatNumericFields(iss, out);
    return true;
}

/// @brief Parse one process status record.
bool parsePidStatus(std::string_view content, ProcessSample& out)
{
    bool matched    = false;
    std::size_t pos = 0U;
    while (pos < content.size()) {
        const std::size_t nl        = content.find('\n', pos);
        const std::size_t end       = nl == std::string_view::npos ? content.size() : nl;
        const std::string_view line = content.substr(pos, end - pos);
        pos                         = nl == std::string_view::npos ? content.size() : (nl + 1U);

        const std::size_t colon = line.find(':');
        if (colon == std::string_view::npos)
            continue;
        std::string_view value = line.substr(colon + 1U);
        while (!value.empty() && ((value.front() == ' ') || (value.front() == '\t')))
            value.remove_prefix(1U);

        if (applyPidStatusField(line.substr(0U, colon), value, out))
            matched = true;
    }
    return matched;
}

/// @brief Scan bounded active process directories.
bool scanProcesses(std::string_view procRoot, std::vector<ProcessSample>& out)
{
    out.clear();
    const std::string rootStr(procRoot);
    DIR* dir = ::opendir(rootStr.c_str());
    if (dir == nullptr)
        return false;

    while (out.size() < kMaxProcesses) {
        const dirent* ent = ::readdir(dir);
        if (ent == nullptr)
            break;
        const std::string_view entryName(ent->d_name);
        std::uint64_t pidNum = 0ULL;
        if (!parseBoundedUint64(entryName, pidNum) || (pidNum == 0ULL))
            continue;

        ProcessSample sample {};
        if (readSingleProcess(rootStr + "/" + std::string(entryName), sample))
            out.push_back(std::move(sample));
    }

    if (::closedir(dir) != 0)
        return true;
    return true;
}

} // namespace vtop
