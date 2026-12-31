#include "lineedit/Frecency.hpp"

#include "lineedit/History.hpp"
#include "json/Parser.hpp"
#include "json/Serializer.hpp"

#include <filesystem>
#include <fstream>
#include <iterator>

namespace lineedit {

namespace {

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
            ++entry.visits;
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
        const std::int64_t age { (nowSeconds > entry.lastVisitSeconds) ? (nowSeconds - entry.lastVisitSeconds) : 0 };
        const std::int64_t rank { (*match) * recencyMultiplier(age) + static_cast<std::int64_t>(entry.visits) };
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
    const std::string pathStr { path };
    std::ifstream file(pathStr);
    if (!file.is_open()) {
        return std::unexpected("failed to open frecency file: " + pathStr);
    }
    const std::string text((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
    const std::expected<json::Value, json::ParseError> parsed { json::parse(text) };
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
    const std::string pathStr { path };
    const std::filesystem::path parent { std::filesystem::path(pathStr).parent_path() };
    if (!parent.empty()) {
        std::error_code ec;
        std::filesystem::create_directories(parent, ec);
    }
    std::ofstream file(pathStr, std::ios::trunc);
    if (!file.is_open()) {
        return std::unexpected("failed to write frecency file: " + pathStr);
    }
    file << *text;
    return {};
}

} // namespace lineedit
