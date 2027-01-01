#include "vtop/MetricsEngine.hpp"

#include <algorithm>
#include <cmath>

namespace vtop {

namespace {

/// @brief Lowercase one ASCII character without locale dependence.
/// @param ch Input ASCII byte.
/// @return Lowercase ASCII byte.
/// @satisfies VTOP-005-01
char toLowerAscii(char ch) noexcept
{
    if ((ch >= 'A') && (ch <= 'Z'))
        return static_cast<char>(ch + ('a' - 'A'));
    return ch;
}

/// @brief Compare two ordered scalar values into `-1`, `0`, or `1`.
/// @tparam T Ordered value type.
/// @param lhs Left operand.
/// @param rhs Right operand.
/// @return `-1` when `lhs < rhs`, `1` when `lhs > rhs`, else `0`.
/// @satisfies VTOP-005-01
template <typename T> int compareOrdered(const T& lhs, const T& rhs) noexcept
{
    if (lhs < rhs)
        return -1;
    if (lhs > rhs)
        return 1;
    return 0;
}

/// @brief Compare two process rows according to `query.sortKey` and `query.descending`.
/// @param lhs Left process row.
/// @param rhs Right process row.
/// @param query Active sort key and direction.
/// @return True when `lhs` precedes `rhs`.
/// @satisfies VTOP-005-01
bool compareProcessRows(const ProcessViewRow& lhs, const ProcessViewRow& rhs, const ProcessQuery& query) noexcept
{
    int cmp = 0;
    switch (query.sortKey) {
    case ProcessSortKey::Cpu: {
        const double lCpu = std::isfinite(lhs.cpuPct) ? lhs.cpuPct : 0.0;
        const double rCpu = std::isfinite(rhs.cpuPct) ? rhs.cpuPct : 0.0;
        cmp               = compareOrdered(lCpu, rCpu);
        break;
    }
    case ProcessSortKey::Memory:
        cmp = compareOrdered(lhs.rssKb, rhs.rssKb);
        break;
    case ProcessSortKey::Pid:
        cmp = compareOrdered(lhs.pid, rhs.pid);
        break;
    case ProcessSortKey::Name:
        cmp = compareOrdered(lhs.name, rhs.name);
        break;
    default:
        cmp = 0;
        break;
    }

    if (cmp == 0)
        return lhs.pid < rhs.pid;
    return query.descending ? (cmp > 0) : (cmp < 0);
}

} // namespace

/// @brief Check case-insensitive substring membership.
bool ProcessModel::matchesFilter(std::string_view haystack, std::string_view needle) noexcept
{
    if (needle.empty())
        return true;
    if (needle.size() > haystack.size())
        return false;

    const std::size_t limit = haystack.size() - needle.size();
    for (std::size_t i = 0U; i <= limit; ++i) {
        bool equal = true;
        for (std::size_t j = 0U; j < needle.size(); ++j) {
            if (toLowerAscii(haystack[i + j]) != toLowerAscii(needle[j])) {
                equal = false;
                break;
            }
        }
        if (equal)
            return true;
    }
    return false;
}

/// @brief Compute per-process tick deltas for one cycle.
std::vector<ProcessViewRow> ProcessModel::sampleTick(const HostSnapshot& current, std::uint64_t totalCpuDeltaTicks)
{
    std::unordered_map<std::int32_t, std::uint64_t> nextTicks {};
    nextTicks.reserve(current.processes.size());

    std::vector<ProcessViewRow> rows {};
    rows.reserve(current.processes.size());

    for (const ProcessSample& proc : current.processes) {
        const std::uint64_t currTicks = proc.userTicks + proc.sysTicks;
        nextTicks[proc.pid]           = currTicks;

        double cpuPct                                                            = 0.0;
        const std::unordered_map<std::int32_t, std::uint64_t>::const_iterator it = m_prevPidTicks.find(proc.pid);
        if ((it != m_prevPidTicks.end()) && (totalCpuDeltaTicks > 0ULL)) {
            const std::uint64_t dProc = safeCounterDelta(it->second, currTicks);
            cpuPct = clampPercent((static_cast<double>(dProc) * 100.0) / static_cast<double>(totalCpuDeltaTicks));
        }

        ProcessViewRow row {};
        row.pid     = proc.pid;
        row.state   = proc.state;
        row.cpuPct  = cpuPct;
        row.rssKb   = proc.rssKb;
        row.name    = proc.name;
        row.cmdline = proc.cmdline.empty() ? proc.name : proc.cmdline;
        rows.push_back(std::move(row));
    }

    m_prevPidTicks = std::move(nextTicks);
    return rows;
}

/// @brief Filter and sort process rows deterministically.
std::vector<ProcessViewRow> ProcessModel::applyQuery(
    const std::vector<ProcessViewRow>& allRows, const ProcessQuery& query)
{
    std::vector<ProcessViewRow> rows {};
    rows.reserve(allRows.size());
    for (const ProcessViewRow& row : allRows) {
        if (matchesFilter(row.name, query.filter) || matchesFilter(row.cmdline, query.filter))
            rows.push_back(row);
    }

    std::stable_sort(rows.begin(), rows.end(),
        [&query](const ProcessViewRow& a, const ProcessViewRow& b) { return compareProcessRows(a, b, query); });
    return rows;
}

/// @brief Sample, filter, and sort active process rows.
std::vector<ProcessViewRow> ProcessModel::buildRows(
    const HostSnapshot& current, std::uint64_t totalCpuDeltaTicks, const ProcessQuery& query)
{
    const std::vector<ProcessViewRow> sampled = sampleTick(current, totalCpuDeltaTicks);
    return applyQuery(sampled, query);
}

/// @brief Reset internal state cleanly.
void ProcessModel::reset()
{
    m_prevPidTicks.clear();
}

} // namespace vtop
