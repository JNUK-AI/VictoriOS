#include "lineedit/History.hpp"

#include "json/Parser.hpp"
#include "json/Serializer.hpp"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iterator>

namespace lineedit {

namespace {

/// @brief Convert an ASCII byte to lowercase without calling libc locale routines.
/// @param[in] ch Input byte.
/// @return Lowercase byte value.
/// @satisfies VICTORIOS-LINEEDIT-008
[[nodiscard]] constexpr unsigned char asciiLower(char ch) noexcept
{
    const unsigned char byte { static_cast<unsigned char>(ch) };
    return ((byte >= static_cast<unsigned char>('A')) && (byte <= static_cast<unsigned char>('Z')))
        ? static_cast<unsigned char>(byte + 32U)
        : byte;
}

} // namespace

/// @satisfies VICTORIOS-LINEEDIT-008
std::optional<std::int64_t> fuzzyScore(std::string_view query, std::string_view candidate) noexcept
{
    if (query.empty()) {
        return 1;
    }
    std::size_t qIdx { 0U };
    std::int64_t score { 0 };
    std::size_t streak { 0U };
    for (std::size_t cIdx { 0U }; (cIdx < candidate.size()) && (qIdx < query.size()); ++cIdx) {
        if (asciiLower(query[qIdx]) == asciiLower(candidate[cIdx])) {
            ++streak;
            const bool boundary { (cIdx == 0U) || (candidate[cIdx - 1U] == ' ') || (candidate[cIdx - 1U] == '/')
                || (candidate[cIdx - 1U] == '-') || (candidate[cIdx - 1U] == '_') };
            score += 10 + static_cast<std::int64_t>(streak * 4U) + (boundary ? 8 : 0);
            ++qIdx;
        } else {
            streak = 0U;
            score -= 1;
        }
    }
    if (qIdx != query.size()) {
        return std::nullopt;
    }
    return (score > 0) ? score : 1;
}

/// @satisfies VICTORIOS-LINEEDIT-008
HistoryStore::HistoryStore(std::size_t maxEntries) noexcept
    : m_maxEntries((maxEntries == 0U) ? 1U : maxEntries)
{
}

/// @satisfies VICTORIOS-LINEEDIT-008
void HistoryStore::add(std::string_view line)
{
    if (line.empty()) {
        return;
    }
    if (!m_entries.empty() && (m_entries.back() == line)) {
        return;
    }
    if (m_entries.size() >= m_maxEntries) {
        m_entries.erase(m_entries.begin());
    }
    m_entries.emplace_back(line);
}

/// @satisfies VICTORIOS-LINEEDIT-008
const std::vector<std::string>& HistoryStore::entries() const noexcept
{
    return m_entries;
}

/// @satisfies VICTORIOS-LINEEDIT-008
std::optional<std::string_view> HistoryStore::suggestPrefix(std::string_view prefix) const noexcept
{
    if (prefix.empty()) {
        return std::nullopt;
    }
    for (std::size_t i { m_entries.size() }; i > 0U; --i) {
        const std::string& item { m_entries[i - 1U] };
        if ((item.size() > prefix.size()) && item.starts_with(prefix)) {
            return std::string_view { item };
        }
    }
    return std::nullopt;
}

/// @satisfies VICTORIOS-LINEEDIT-008
std::vector<FuzzyMatch> HistoryStore::fuzzySearch(std::string_view query, std::size_t maxResults) const
{
    std::vector<FuzzyMatch> matches;
    if ((maxResults == 0U) || m_entries.empty()) {
        return matches;
    }
    std::vector<std::pair<std::int64_t, std::size_t>> ranked;
    ranked.reserve(m_entries.size());
    for (std::size_t i { m_entries.size() }; i > 0U; --i) {
        const std::size_t idx { i - 1U };
        const std::optional<std::int64_t> score { fuzzyScore(query, m_entries[idx]) };
        if (score.has_value()) {
            const std::int64_t recencyBonus { static_cast<std::int64_t>(i) };
            ranked.emplace_back(*score + recencyBonus, idx);
        }
    }
    const std::size_t keep { (ranked.size() < maxResults) ? ranked.size() : maxResults };
    std::partial_sort(ranked.begin(), ranked.begin() + static_cast<std::ptrdiff_t>(keep), ranked.end(),
        [](const std::pair<std::int64_t, std::size_t>& lhs, const std::pair<std::int64_t, std::size_t>& rhs) {
            return (lhs.first != rhs.first) ? (lhs.first > rhs.first) : (lhs.second > rhs.second);
        });
    matches.reserve(keep);
    for (std::size_t k { 0U }; k < keep; ++k) {
        matches.push_back(FuzzyMatch { m_entries[ranked[k].second], ranked[k].first });
    }
    return matches;
}

/// @satisfies VICTORIOS-LINEEDIT-008
std::expected<void, std::string> HistoryStore::loadFromFile(std::string_view path)
{
    const std::string pathStr { path };
    std::ifstream file(pathStr);
    if (!file.is_open()) {
        return std::unexpected("failed to open history file: " + pathStr);
    }
    const std::string content((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
    const std::expected<json::Value, json::ParseError> parsed { json::parse(content) };
    if (!parsed.has_value()) {
        return std::unexpected("invalid history JSON: " + std::string(json::describeParseError(parsed.error().code)));
    }
    if (!parsed->isArray()) {
        return std::unexpected("history JSON root must be an array");
    }
    m_entries.clear();
    for (const json::Value& elem : parsed->asArray()) {
        if (elem.isString()) {
            add(elem.asString());
        }
    }
    return {};
}

/// @satisfies VICTORIOS-LINEEDIT-008
std::expected<void, std::string> HistoryStore::saveToFile(std::string_view path) const
{
    json::Value::Array arr;
    arr.reserve(m_entries.size());
    for (const std::string& entry : m_entries) {
        arr.emplace_back(entry);
    }
    const std::expected<std::string, json::SerializeErrorCode> text { json::serialize(json::Value(std::move(arr))) };
    if (!text.has_value()) {
        return std::unexpected("failed to serialise history JSON");
    }
    const std::string pathStr { path };
    const std::filesystem::path parent { std::filesystem::path(pathStr).parent_path() };
    if (!parent.empty()) {
        std::error_code ec;
        std::filesystem::create_directories(parent, ec);
    }
    std::ofstream file(pathStr, std::ios::trunc);
    if (!file.is_open()) {
        return std::unexpected("failed to write history file: " + pathStr);
    }
    file << *text;
    return {};
}

/// @satisfies VICTORIOS-LINEEDIT-008
void HistoryStore::clear() noexcept
{
    m_entries.clear();
}

} // namespace lineedit
