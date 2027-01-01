#include "vtop/TelemetryParsers.hpp"

#include <array>

namespace vtop {

namespace {

/// @brief Trim leading and trailing whitespace characters.
/// @param sv Source slice.
/// @return Trimmed view.
/// @satisfies VTOP-002-01
std::string_view trimWs(std::string_view sv) noexcept
{
    while (!sv.empty() && ((sv.front() == ' ') || (sv.front() == '\t') || (sv.front() == '\r') || (sv.front() == '\n')))
        sv.remove_prefix(1U);
    while (!sv.empty() && ((sv.back() == ' ') || (sv.back() == '\t') || (sv.back() == '\r') || (sv.back() == '\n')))
        sv.remove_suffix(1U);
    return sv;
}

/// @brief Table-driven binding for `uint64_t` fields on snapshot structs.
/// @tparam T Snapshot structure type.
/// @satisfies VTOP-002-01
template <typename T> struct CounterBinding final {
    /// @brief Key identifier before `:`.
    std::string_view key;
    /// @brief Target member pointer.
    std::uint64_t T::* member;
};

/// @brief Assign one `/proc/edac` key-value counter into `out`.
/// @param key Key name without trailing colon.
/// @param val Text value (hex or decimal).
/// @param out Destination EDAC snapshot.
/// @return True when key was recognised and parsed.
/// @satisfies VTOP-002-01
bool applyEdacField(std::string_view key, std::string_view val, EdacSnapshot& out) noexcept
{
    static constexpr std::array<CounterBinding<EdacSnapshot>, 9U> kBindings = { { { "CorrectedErrors",
                                                                                      &EdacSnapshot::correctedErrors },
        { "UncorrectableErrors", &EdacSnapshot::uncorrectableErrors },
        { "MigratedFrames", &EdacSnapshot::migratedFrames }, { "QuarantinedFrames", &EdacSnapshot::quarantinedFrames },
        { "ScrubbedPages", &EdacSnapshot::scrubbedPages }, { "TrackedPages", &EdacSnapshot::trackedPages },
        { "BootScreenedFrames", &EdacSnapshot::bootScreenedFrames }, { "BootBadFrames", &EdacSnapshot::bootBadFrames },
        { "StrictTrapSteps", &EdacSnapshot::strictTrapSteps } } };
    std::uint64_t num                                                       = 0ULL;
    if (key == "EdacFlags") {
        if (!parseHexUint64(val, num))
            return false;
        out.activeFlags = num;
        return true;
    }
    if (!parseBoundedUint64(val, num))
        return false;
    for (const CounterBinding<EdacSnapshot>& b : kBindings) {
        if (b.key == key) {
            out.*(b.member) = num;
            return true;
        }
    }
    return false;
}

/// @brief Assign one `/proc/redundancy` key-value counter into `out`.
/// @param key Key name without trailing colon.
/// @param val Text value (hex or decimal).
/// @param out Destination redundancy snapshot.
/// @return True when key was recognised and parsed.
/// @satisfies VTOP-002-01
bool applyRedundancyField(std::string_view key, std::string_view val, RedundancySnapshot& out) noexcept
{
    static constexpr std::array<CounterBinding<RedundancySnapshot>, 9U> kBindings = {
        { { "GroupCount", &RedundancySnapshot::groupCount }, { "ActiveReplicas", &RedundancySnapshot::activeReplicas },
            { "StandbyReplicas", &RedundancySnapshot::standbyReplicas },
            { "VotedCommits", &RedundancySnapshot::votedCommits },
            { "QuorumFailures", &RedundancySnapshot::quorumFailures },
            { "Divergences", &RedundancySnapshot::divergences }, { "Failovers", &RedundancySnapshot::failovers },
            { "EdacUeCutovers", &RedundancySnapshot::edacUeCutovers },
            { "SimplexFallbacks", &RedundancySnapshot::simplexFallbacks } }
    };
    std::uint64_t num = 0ULL;
    if (key == "RedundancyFlags") {
        if (!parseHexUint64(val, num))
            return false;
        out.activeFlags = num;
        return true;
    }
    if (!parseBoundedUint64(val, num))
        return false;
    for (const CounterBinding<RedundancySnapshot>& b : kBindings) {
        if (b.key == key) {
            out.*(b.member) = num;
            return true;
        }
    }
    return false;
}

} // namespace

/// @brief Parse one hexadecimal unsigned integer safely.
bool parseHexUint64(std::string_view text, std::uint64_t& out) noexcept
{
    std::string_view s = trimWs(text);
    if (s.starts_with("0x") || s.starts_with("0X"))
        s.remove_prefix(2U);
    if (s.empty() || (s.size() > 16U))
        return false;

    std::uint64_t acc = 0ULL;
    for (const char ch : s) {
        std::uint64_t nibble = 0ULL;
        if ((ch >= '0') && (ch <= '9'))
            nibble = static_cast<std::uint64_t>(ch - '0');
        else if ((ch >= 'a') && (ch <= 'f'))
            nibble = 10ULL + static_cast<std::uint64_t>(ch - 'a');
        else if ((ch >= 'A') && (ch <= 'F'))
            nibble = 10ULL + static_cast<std::uint64_t>(ch - 'A');
        else
            return false;
        acc = (acc << 4U) | nibble;
    }
    out = acc;
    return true;
}

/// @brief Parse software memory error counters.
bool parseProcEdac(std::string_view content, EdacSnapshot& out)
{
    out             = EdacSnapshot {};
    bool matched    = false;
    std::size_t pos = 0U;
    while (pos < content.size()) {
        const std::size_t nl        = content.find('\n', pos);
        const std::size_t end       = nl == std::string_view::npos ? content.size() : nl;
        const std::string_view line = trimWs(content.substr(pos, end - pos));
        pos                         = nl == std::string_view::npos ? content.size() : (nl + 1U);

        const std::size_t colon = line.find(':');
        if (colon == std::string_view::npos)
            continue;
        if (applyEdacField(trimWs(line.substr(0U, colon)), trimWs(line.substr(colon + 1U)), out))
            matched = true;
    }
    return matched;
}

/// @brief Parse quarantined memory frame addresses.
bool parseProcEdacBadRam(std::string_view content, std::vector<std::uint64_t>& out)
{
    out.clear();
    std::size_t pos = 0U;
    while (pos < content.size()) {
        const std::size_t nl        = content.find('\n', pos);
        const std::size_t end       = nl == std::string_view::npos ? content.size() : nl;
        const std::string_view line = trimWs(content.substr(pos, end - pos));
        pos                         = nl == std::string_view::npos ? content.size() : (nl + 1U);

        if (line.empty() || line.starts_with("#"))
            continue;
        const std::size_t eq = line.find('=');
        if (eq == std::string_view::npos)
            return false;
        if (trimWs(line.substr(0U, eq)) != "bad_frame")
            return false;
        std::uint64_t addr = 0ULL;
        if (!parseHexUint64(line.substr(eq + 1U), addr))
            return false;
        if (out.size() < 1024U)
            out.push_back(addr);
    }
    return true;
}

/// @brief Parse redundancy group telemetry counters.
bool parseProcRedundancy(std::string_view content, RedundancySnapshot& out)
{
    out             = RedundancySnapshot {};
    bool matched    = false;
    std::size_t pos = 0U;
    while (pos < content.size()) {
        const std::size_t nl        = content.find('\n', pos);
        const std::size_t end       = nl == std::string_view::npos ? content.size() : nl;
        const std::string_view line = trimWs(content.substr(pos, end - pos));
        pos                         = nl == std::string_view::npos ? content.size() : (nl + 1U);

        const std::size_t colon = line.find(':');
        if (colon == std::string_view::npos)
            continue;
        if (applyRedundancyField(trimWs(line.substr(0U, colon)), trimWs(line.substr(colon + 1U)), out))
            matched = true;
    }
    return matched;
}

} // namespace vtop
