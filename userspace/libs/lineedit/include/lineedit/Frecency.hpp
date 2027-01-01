#pragma once

#include <cstddef>
#include <cstdint>
#include <expected>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace lineedit {

/// @brief Recorded directory visit entry used for frecency ranking.
/// @satisfies VICTORIOS-LINEEDIT-012
struct FrecencyEntry final {
    /// @brief Canonical or absolute directory path.
    std::string path;
    /// @brief Cumulative visit weight.
    std::uint64_t visits { 1U };
    /// @brief Unix timestamp in seconds (`s`) of the latest visit.
    std::int64_t lastVisitSeconds { 0 };
};

/// @brief Bounded directory jump store ranking paths by frequency and recency decay.
/// @satisfies VICTORIOS-LINEEDIT-012
class FrecencyStore final {
public:
    /// @brief Construct a frecency index capped at `maxEntries`.
    /// @param[in] maxEntries Maximum tracked directories (minimum `1`).
    explicit FrecencyStore(std::size_t maxEntries = 512U) noexcept;

    /// @brief Record a visit to `path` at timestamp `nowSeconds` (`s`).
    /// @param[in] path Directory path entered.
    /// @param[in] nowSeconds Current Unix timestamp in seconds (`s`).
    void recordVisit(std::string_view path, std::int64_t nowSeconds);

    /// @brief Find the highest-ranked directory matching `query`.
    /// @param[in] query Fuzzy query text.
    /// @param[in] nowSeconds Current Unix timestamp in seconds (`s`).
    /// @return Best matching directory path, or `std::nullopt`.
    [[nodiscard]] std::optional<std::string_view> queryBest(std::string_view query, std::int64_t nowSeconds) const;

    /// @brief Return all tracked entries.
    /// @return Const reference to tracked entries.
    [[nodiscard]] const std::vector<FrecencyEntry>& entries() const noexcept;

    /// @brief Load frecency state from a `JSON` array file.
    /// @param[in] path Source `JSON` file path.
    /// @return Empty expected on success, or an error string.
    [[nodiscard]] std::expected<void, std::string> loadFromFile(std::string_view path);

    /// @brief Save frecency state as a compact `JSON` array file.
    /// @param[in] path Destination `JSON` file path.
    /// @return Empty expected on success, or an error string.
    [[nodiscard]] std::expected<void, std::string> saveToFile(std::string_view path) const;

private:
    /// @brief Maximum tracked directory count.
    std::size_t m_maxEntries { 512U };
    /// @brief Stored directory visit entries.
    std::vector<FrecencyEntry> m_entries;
};

} // namespace lineedit
