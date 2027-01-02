#include "lineedit/Frecency.hpp"

#include "lineedit/History.hpp"
#include "lineedit/SafeIo.hpp"
#include "json/Parser.hpp"
#include "json/Serializer.hpp"

#include <limits>

namespace lineedit {

namespace {

/// @brief Maximum visit count stored so signed serialisation and ranking stay bounded.
constexpr std::uint64_t kMaxVisits { static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max()) };

/// @brief Compute saturating non-negative age `nowSeconds - lastVisitSeconds`.
/// @param[in] nowSeconds Current epoch timestamp in seconds (`s`).
/// @param[in] lastVisitSeconds Stored visit timestamp in seconds (`s`).
/// @return Non-negative age clamped to `INT64_MAX`.
/// @satisfies VICTORIOS-LINEEDIT-013
[[nodiscard]] std::int64_t saturatingAge(std::int64_t nowSeconds, std::int64_t lastVisitSeconds) noexcept
{
    if (nowSeconds <= lastVisitSeconds) {
        return 0;
    }
    if ((lastVisitSeconds >= 0) || (nowSeconds < 0)) {
        return nowSeconds - lastVisitSeconds;
    }
    const std::int64_t shifted { -(lastVisitSeconds + std::int64_t { 1 }) };
    const std::uint64_t posPart { static_cast<std::uint64_t>(nowSeconds) };
    const std::uint64_t negPart { static_cast<std::uint64_t>(shifted) + std::uint64_t { 1 } };
    const std::uint64_t diff { posPart + negPart };
    return (diff > kMaxVisits) ? std::numeric_limits<std::int64_t>::max() : static_cast<std::int64_t>(diff);
}

/// @brief Compute saturating signed multiplication for frecency ranking.
/// @param[in] lhs Match score.
/// @param[in] rhs Positive decay multiplier (`1`, `2`, or `4`).
/// @return Product clamped to `[INT64_MIN, INT64_MAX]`.
/// @satisfies VICTORIOS-LINEEDIT-013
[[nodiscard]] std::int64_t saturatingMulPositive(std::int64_t lhs, std::int64_t rhs) noexcept
{
    constexpr std::int64_t kMax { std::numeric_limits<std::int64_t>::max() };
    constexpr std::int64_t kMin { std::numeric_limits<std::int64_t>::min() };
    if (rhs <= 0) {
        return 0;
    }
    if (lhs > (kMax / rhs)) {
        return kMax;
    }
    if (lhs < (kMin / rhs)) {
        return kMin;
    }
    return lhs * rhs;
}

/// @brief Compute saturating signed addition of a rank base and non-negative visits.
/// @param[in] base Weighted match score.
/// @param[in] visits Non-negative visit count (`<= INT64_MAX`).
/// @return Sum clamped to `INT64_MAX`.
/// @satisfies VICTORIOS-LINEEDIT-013
[[nodiscard]] std::int64_t saturatingAddVisits(std::int64_t base, std::uint64_t visits) noexcept
{
    constexpr std::int64_t kMax { std::numeric_limits<std::int64_t>::max() };
    const std::int64_t safeVisits { static_cast<std::int64_t>((visits > kMaxVisits) ? kMaxVisits : visits) };
    if (base > (kMax - safeVisits)) {
        return kMax;
    }
    return base + safeVisits;
}

/// @brief Compute a frecency decay multiplier based on age in seconds (`s`).
/// @param[in] ageSeconds Non-negative age since last visit.
/// @return Integer weight multiplier.
/// @satisfies VICTORIOS-LINEEDIT-013
[[nodiscard]] std::int64_t recencyMultiplier(std::int64_t ageSeconds) noexcept
{
    if (ageSeconds <= 3600) {
        return 4;
    }
    if (ageSeconds <= 86400) {
        return 2;
    }
    return 1;
}

} // namespace

/// @satisfies VICTORIOS-LINEEDIT-013
FrecencyStore::FrecencyStore(std::size_t maxEntries) noexcept
    : m_maxEntries((maxEntries == 0U) ? 1U : maxEntries)
{
}

/// @satisfies VICTORIOS-LINEEDIT-013
void FrecencyStore::recordVisit(std::string_view path, std::int64_t nowSeconds)
{
    if (path.empty()) {
        return;
    }
    for (FrecencyEntry& entry : m_entries) {
        if (entry.path == path) {
            if (entry.visits < kMaxVisits) {
                ++entry.visits;
            }
            entry.lastVisitSeconds = nowSeconds;
            return;
        }
    }
    if (m_entries.size() >= m_maxEntries) {
        m_entries.erase(m_entries.begin());
    }
    m_entries.push_back(FrecencyEntry { std::string(path), 1U, nowSeconds });
}

/// @satisfies VICTORIOS-LINEEDIT-013
std::optional<std::string_view> FrecencyStore::queryBest(std::string_view query, std::int64_t nowSeconds) const
{
    std::int64_t bestRank { -1 };
    const FrecencyEntry* bestEntry { nullptr };
    for (const FrecencyEntry& entry : m_entries) {
        const std::optional<std::int64_t> match { fuzzyScore(query, entry.path) };
        if (!match.has_value()) {
            continue;
        }
        const std::int64_t age { saturatingAge(nowSeconds, entry.lastVisitSeconds) };
        const std::int64_t weighted { saturatingMulPositive(*match, recencyMultiplier(age)) };
        const std::int64_t rank { saturatingAddVisits(weighted, entry.visits) };
        if (rank > bestRank) {
            bestRank  = rank;
            bestEntry = &entry;
        }
    }
    if (bestEntry == nullptr) {
        return std::nullopt;
    }
    return std::string_view { bestEntry->path };
}

/// @satisfies VICTORIOS-LINEEDIT-013
const std::vector<FrecencyEntry>& FrecencyStore::entries() const noexcept
{
    return m_entries;
}

/// @satisfies VICTORIOS-LINEEDIT-013
std::expected<void, std::string> FrecencyStore::loadFromFile(std::string_view path)
{
    const std::expected<std::string, std::string> text { readRegularFileBounded(path, kDefaultMaxFileBytes) };
    if (!text.has_value()) {
        return std::unexpected("failed to load frecency file: " + text.error());
    }
    const std::expected<json::Value, json::ParseError> parsed { json::parse(*text) };
    if (!parsed.has_value() || !parsed->isArray()) {
        return std::unexpected("invalid frecency JSON array");
    }
    m_entries.clear();
    for (const json::Value& elem : parsed->asArray()) {
        const json::Value* pVal { elem.find("path") };
        const json::Value* vVal { elem.find("visits") };
        const json::Value* tVal { elem.find("lastVisitSeconds") };
        if ((pVal != nullptr) && pVal->isString() && (vVal != nullptr) && (vVal->kind() == json::ValueKind::Integer)
            && (tVal != nullptr) && (tVal->kind() == json::ValueKind::Integer)) {
            const std::int64_t visits { vVal->asInt64() };
            const std::uint64_t safeVisits { (visits > 0) ? static_cast<std::uint64_t>(visits) : 1U };
            m_entries.push_back(FrecencyEntry { pVal->asString(), safeVisits, tVal->asInt64() });
        }
    }
    return {};
}

/// @satisfies VICTORIOS-LINEEDIT-013
std::expected<void, std::string> FrecencyStore::saveToFile(std::string_view path) const
{
    json::Value::Array arr;
    arr.reserve(m_entries.size());
    for (const FrecencyEntry& entry : m_entries) {
        json::Value::Object obj;
        obj.emplace_back("path", json::Value(entry.path));
        obj.emplace_back("visits", json::Value(static_cast<std::int64_t>(entry.visits)));
        obj.emplace_back("lastVisitSeconds", json::Value(entry.lastVisitSeconds));
        arr.emplace_back(std::move(obj));
    }
    const std::expected<std::string, json::SerializeErrorCode> text { json::serialize(json::Value(std::move(arr))) };
    if (!text.has_value()) {
        return std::unexpected("failed to serialise frecency JSON");
    }
    return writeFileAtomicPrivate(path, *text);
}

} // namespace lineedit
