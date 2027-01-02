#include "vtop/TelemetryParsers.hpp"

#include <array>
#include <charconv>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <sstream>

namespace vtop {

namespace {

/// @brief Internal helper bundle for bounded `/proc` core counter parsing.
/// @satisfies VTOP-001-01
struct CoreParserDetail final {
    /// @brief Table-driven binding for `/proc/meminfo` fields.
    /// @satisfies VTOP-001-01
    struct MemFieldBinding final {
        /// @brief Key prefix before colon.
        std::string_view key;
        /// @brief Member pointer on `MemoryCounters`.
        std::uint64_t MemoryCounters::* member;
    };

    /// @brief Trim leading and trailing ASCII whitespace from `sv`.
    /// @param sv Source view.
    /// @return Trimmed view.
    static std::string_view trimView(std::string_view sv) noexcept
    {
        while (!sv.empty()
            && ((sv.front() == ' ') || (sv.front() == '\t') || (sv.front() == '\r') || (sv.front() == '\n'))) {
            sv.remove_prefix(1U);
        }
        while (
            !sv.empty() && ((sv.back() == ' ') || (sv.back() == '\t') || (sv.back() == '\r') || (sv.back() == '\n'))) {
            sv.remove_suffix(1U);
        }
        return sv;
    }

    /// @brief Check whether `sv` begins as a strict decimal number without hex prefixes.
    /// @param sv Token text.
    /// @return True when eligible for strict `strtod` parsing.
    static bool isStrictDecimalPrefix(std::string_view sv) noexcept
    {
        if (sv.empty() || (sv.size() >= 128U))
            return false;
        const unsigned char first = static_cast<unsigned char>(sv[0]);
        if (((first < '0') || (first > '9')) && (first != '-'))
            return false;
        return !((sv.size() >= 2U) && (sv[0] == '0') && ((sv[1] == 'x') || (sv[1] == 'X')));
    }

    /// @brief Parse one space-delimited decimal double safely.
    /// @param sv Token text.
    /// @param out Parsed finite double.
    /// @return True when valid and finite.
    static bool parseDoubleToken(std::string_view sv, double& out) noexcept
    {
        const std::string_view trimmed = trimView(sv);
        if (trimmed.empty())
            return false;
#if defined(_LIBCPP_VERSION)
        if (!isStrictDecimalPrefix(trimmed))
            return false;
        char buf[128] {};
        std::memcpy(buf, trimmed.data(), trimmed.size());
        char* ptr          = nullptr;
        const double value = std::strtod(buf, &ptr);
        if ((ptr != (buf + trimmed.size())) || !std::isfinite(value))
            return false;
        out = value;
        return true;
#else
        double value         = 0.0;
        const auto [ptr, ec] = std::from_chars(trimmed.data(), trimmed.data() + trimmed.size(), value);
        if ((ec != std::errc {}) || (ptr != (trimmed.data() + trimmed.size())) || !std::isfinite(value))
            return false;
        out = value;
        return true;
#endif
    }

    /// @brief Parse one `/proc/stat` `cpu` or `cpuN` row into `CpuCounterRow`.
    /// @param line Single text line.
    /// @param out Populated row.
    /// @return True when label and at least 4 counters parsed cleanly.
    static bool parseCpuLine(std::string_view line, CpuCounterRow& out)
    {
        std::istringstream iss { std::string(line) };
        std::string label {};
        if (!(iss >> label))
            return false;
        const bool isCoreLabel = (label.starts_with("cpu")) && (label.size() > 3U);
        if ((label != "cpu") && (!isCoreLabel))
            return false;

        std::uint64_t vals[8] {};
        std::size_t count = 0U;
        std::string tok {};
        while (count < 8U) {
            if (!(iss >> tok))
                break;
            if (!parseBoundedUint64(tok, vals[count]))
                return false;
            ++count;
        }
        if (count < 4U)
            return false;

        out.label   = label;
        out.user    = vals[0];
        out.nice    = vals[1];
        out.system  = vals[2];
        out.idle    = vals[3];
        out.iowait  = vals[4];
        out.irq     = vals[5];
        out.softirq = vals[6];
        out.steal   = vals[7];
        return true;
    }

    /// @brief Apply one parsed `/proc/meminfo` key-value pair into `out`.
    /// @param key Key name.
    /// @param valKb Kilobyte count.
    /// @param out Destination memory structure.
    /// @return True when `key` was `MemTotal`.
    static bool applyMemInfoField(std::string_view key, std::uint64_t valKb, MemoryCounters& out) noexcept
    {
        static constexpr std::array<MemFieldBinding, 7U> kBindings = { {
            { "MemTotal", &MemoryCounters::memTotalKb },
            { "MemFree", &MemoryCounters::memFreeKb },
            { "MemAvailable", &MemoryCounters::memAvailableKb },
            { "Buffers", &MemoryCounters::buffersKb },
            { "Cached", &MemoryCounters::cachedKb },
            { "SwapTotal", &MemoryCounters::swapTotalKb },
            { "SwapFree", &MemoryCounters::swapFreeKb },
        } };
        for (const MemFieldBinding& binding : kBindings) {
            if (binding.key == key) {
                out.*(binding.member) = valKb;
                return key == "MemTotal";
            }
        }
        return false;
    }

    /// @brief Split up to 5 whitespace-delimited tokens from `line`.
    /// @param line Trimmed input line.
    /// @param tokens Output token array.
    /// @return Number of tokens extracted.
    static std::size_t splitWhitespaceTokens(std::string_view line, std::array<std::string_view, 5U>& tokens) noexcept
    {
        std::size_t count = 0U;
        std::size_t pos   = 0U;
        while ((pos < line.size()) && (count < tokens.size())) {
            while ((pos < line.size()) && ((line[pos] == ' ') || (line[pos] == '\t')))
                ++pos;
            const std::size_t start = pos;
            while ((pos < line.size()) && (line[pos] != ' ') && (line[pos] != '\t'))
                ++pos;
            if (pos > start)
                tokens[count++] = line.substr(start, pos - start);
        }
        return count;
    }

    /// @brief Parse `<running>/<total>` task counts into `out`.
    /// @param token Slash-delimited fraction token.
    /// @param out Destination load average structure.
    static void parseTaskFraction(std::string_view token, LoadAverage& out) noexcept
    {
        const std::size_t slash = token.find('/');
        if (slash == std::string_view::npos)
            return;
        std::uint64_t run = 0ULL;
        std::uint64_t tot = 0ULL;
        if (parseBoundedUint64(token.substr(0U, slash), run))
            out.runningTasks = run;
        if (parseBoundedUint64(token.substr(slash + 1U), tot))
            out.totalTasks = tot;
    }
};

} // namespace

/// @brief Parse one unsigned decimal integer safely.
bool parseBoundedUint64(std::string_view text, std::uint64_t& out) noexcept
{
    const std::string_view trimmed = CoreParserDetail::trimView(text);
    if (trimmed.empty())
        return false;

    std::uint64_t acc = 0ULL;
    for (const char ch : trimmed) {
        if ((ch < '0') || (ch > '9'))
            return false;
        const auto digit = static_cast<std::uint64_t>(ch - '0');
        if (acc > ((std::numeric_limits<std::uint64_t>::max() - digit) / 10ULL))
            return false;
        acc = (acc * 10ULL) + digit;
    }
    out = acc;
    return true;
}

/// @brief Parse processor tick counters safely.
bool parseProcStat(std::string_view content, CpuCounterRow& aggregate, std::vector<CpuCounterRow>& perCore)
{
    perCore.clear();
    bool sawAggregate = false;

    std::size_t pos = 0U;
    while (pos < content.size()) {
        const std::size_t nl       = content.find('\n', pos);
        const std::size_t end      = nl == std::string_view::npos ? content.size() : nl;
        const std::string_view row = CoreParserDetail::trimView(content.substr(pos, end - pos));
        pos                        = nl == std::string_view::npos ? content.size() : (nl + 1U);

        if (!row.starts_with("cpu"))
            continue;
        CpuCounterRow parsed {};
        if (!CoreParserDetail::parseCpuLine(row, parsed))
            continue;
        if (parsed.label == "cpu") {
            aggregate    = parsed;
            sawAggregate = true;
        } else if (perCore.size() < kMaxCpuCores) {
            perCore.push_back(parsed);
        } else {
            // Core rows above kMaxCpuCores are bounded and ignored.
        }
    }
    return sawAggregate;
}

/// @brief Parse memory counters in kilobytes.
bool parseProcMemInfo(std::string_view content, MemoryCounters& out) noexcept
{
    out           = MemoryCounters {};
    bool sawTotal = false;

    std::size_t pos = 0U;
    while (pos < content.size()) {
        const std::size_t nl        = content.find('\n', pos);
        const std::size_t end       = nl == std::string_view::npos ? content.size() : nl;
        const std::string_view line = CoreParserDetail::trimView(content.substr(pos, end - pos));
        pos                         = nl == std::string_view::npos ? content.size() : (nl + 1U);

        const std::size_t colon = line.find(':');
        if (colon == std::string_view::npos)
            continue;
        const std::string_view key = CoreParserDetail::trimView(line.substr(0U, colon));
        std::string_view rest      = CoreParserDetail::trimView(line.substr(colon + 1U));
        const std::size_t sp       = rest.find(' ');
        if (sp != std::string_view::npos)
            rest = rest.substr(0U, sp);

        std::uint64_t valKb = 0ULL;
        if (parseBoundedUint64(rest, valKb) && CoreParserDetail::applyMemInfoField(key, valKb, out))
            sawTotal = true;
    }
    return sawTotal;
}

/// @brief Parse system load average counters.
bool parseProcLoadAvg(std::string_view content, LoadAverage& out) noexcept
{
    out                         = LoadAverage {};
    const std::string_view line = CoreParserDetail::trimView(content);
    if (line.empty())
        return false;

    std::array<std::string_view, 5U> tokens {};
    const std::size_t count = CoreParserDetail::splitWhitespaceTokens(line, tokens);
    if (count < 3U)
        return false;
    if (!CoreParserDetail::parseDoubleToken(tokens[0], out.load1m)
        || !CoreParserDetail::parseDoubleToken(tokens[1], out.load5m)
        || !CoreParserDetail::parseDoubleToken(tokens[2], out.load15m)) {
        return false;
    }

    if (count >= 4U)
        CoreParserDetail::parseTaskFraction(tokens[3], out);
    if (count >= 5U) {
        std::uint64_t pidVal = 0ULL;
        const auto maxPid    = static_cast<std::uint64_t>(std::numeric_limits<std::int32_t>::max());
        if (parseBoundedUint64(tokens[4], pidVal) && (pidVal <= maxPid))
            out.lastPid = static_cast<std::int32_t>(pidVal);
    }
    return true;
}

/// @brief Parse system uptime in seconds.
bool parseProcUptime(std::string_view content, double& uptimeSeconds) noexcept
{
    uptimeSeconds               = 0.0;
    const std::string_view line = CoreParserDetail::trimView(content);
    if (line.empty())
        return false;
    const std::size_t sp         = line.find_first_of(" \t\r\n");
    const std::string_view first = sp == std::string_view::npos ? line : line.substr(0U, sp);
    double parsed                = 0.0;
    if (!CoreParserDetail::parseDoubleToken(first, parsed) || (parsed < 0.0))
        return false;
    uptimeSeconds = parsed;
    return true;
}

} // namespace vtop
