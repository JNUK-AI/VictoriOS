#pragma once

#include <cstddef>
#include <cstdint>
#include <expected>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace lineedit {

/// @brief Ranked fuzzy match result pairing an entry string with its score.
/// @satisfies VICTORIOS-LINEEDIT-007
struct FuzzyMatch final {
    /// @brief Matched candidate text.
    std::string text;
    /// @brief Positive relevance score (higher ranks earlier).
    std::int64_t score { 0 };
};

/// @brief Compute an iterative subsequence fuzzy match score without recursion.
/// @param[in] query User search query bytes.
/// @param[in] candidate Target text to score.
/// @return Positive score when all query bytes match in order, or `std::nullopt`.
/// @satisfies VICTORIOS-LINEEDIT-007
[[nodiscard]] std::optional<std::int64_t> fuzzyScore(std::string_view query, std::string_view candidate) noexcept;

/// @brief Bounded persistent command history store with prefix suggestion and fuzzy search.
/// @satisfies VICTORIOS-LINEEDIT-007
class HistoryStore final {
public:
    /// @brief Construct a history store capped at `maxEntries`.
    /// @param[in] maxEntries Maximum retained command lines (minimum `1`).
    explicit HistoryStore(std::size_t maxEntries = 4096U) noexcept;

    /// @brief Record a non-empty command line, collapsing consecutive duplicates.
    /// @param[in] line Command text to append.
    void add(std::string_view line);

    /// @brief Return all stored entries from oldest to newest.
    /// @return Const reference to the entry list.
    [[nodiscard]] const std::vector<std::string>& entries() const noexcept;

    /// @brief Find the newest entry starting with `prefix` for ghost autosuggestions.
    /// @param[in] prefix Current line prefix before cursor.
    /// @return Full matching entry, or `std::nullopt` when none matches.
    [[nodiscard]] std::optional<std::string_view> suggestPrefix(std::string_view prefix) const noexcept;

    /// @brief Return up to `maxResults` fuzzy-matched entries ordered by score and recency.
    /// @param[in] query Search query string.
    /// @param[in] maxResults Maximum returned results.
    /// @return Ranked vector of `FuzzyMatch` records.
    [[nodiscard]] std::vector<FuzzyMatch> fuzzySearch(std::string_view query, std::size_t maxResults) const;

    /// @brief Load history entries from a `JSON` string array file.
    /// @param[in] path Path to the history `JSON` file.
    /// @return Empty expected on success, or a diagnostic error string.
    [[nodiscard]] std::expected<void, std::string> loadFromFile(std::string_view path);

    /// @brief Save history entries as a compact `JSON` string array file.
    /// @param[in] path Destination path.
    /// @return Empty expected on success, or a diagnostic error string.
    [[nodiscard]] std::expected<void, std::string> saveToFile(std::string_view path) const;

    /// @brief Clear all in-memory history entries.
    void clear() noexcept;

private:
    /// @brief Upper bound on stored entry count.
    std::size_t m_maxEntries { 4096U };
    /// @brief Ordered entries from oldest (`front`) to newest (`back`).
    std::vector<std::string> m_entries;
};

} // namespace lineedit
