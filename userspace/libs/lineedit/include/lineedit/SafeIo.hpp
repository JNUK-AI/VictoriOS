#pragma once

#include <cstddef>
#include <expected>
#include <optional>
#include <string>
#include <string_view>

namespace lineedit {

/// @brief Default maximum size permitted when reading regular state or script files (`4 MB`).
/// @satisfies VICTORIOS-LINEEDIT-023
inline constexpr std::size_t kDefaultMaxFileBytes { 4U * 1024U * 1024U };

/// @brief Read a regular file non-blockingly up to `maxBytes`, rejecting FIFOs and special files.
/// @param[in] path Filesystem path to open and read.
/// @param[in] maxBytes Maximum permitted byte count.
/// @return File contents on success, or a diagnostic error string.
/// @satisfies VICTORIOS-LINEEDIT-023
[[nodiscard]] std::expected<std::string, std::string> readRegularFileBounded(
    std::string_view path, std::size_t maxBytes = kDefaultMaxFileBytes);

/// @brief Read an optional regular file non-blockingly, returning `nullopt` only when absent (`ENOENT`).
/// @param[in] path Filesystem path to open and read.
/// @param[in] maxBytes Maximum permitted byte count.
/// @return Optional file contents when present or absent, or an error string for non-regular or oversized files.
/// @satisfies VICTORIOS-LINEEDIT-023
[[nodiscard]] std::expected<std::optional<std::string>, std::string> readOptionalRegularFileBounded(
    std::string_view path, std::size_t maxBytes = kDefaultMaxFileBytes);

/// @brief Atomically write `content` to `path` with mode `0600` via a sibling temporary file and `rename`.
/// @param[in] path Destination file path.
/// @param[in] content Bytes to persist.
/// @return Empty expected on success, or a diagnostic error string.
/// @satisfies VICTORIOS-LINEEDIT-023
[[nodiscard]] std::expected<void, std::string> writeFileAtomicPrivate(std::string_view path, std::string_view content);

/// @brief Compare two equal-length byte slices without short-circuiting on mismatches.
/// @param[in] lhs First byte view.
/// @param[in] rhs Second byte view.
/// @return True only when both views share identical length and content.
/// @satisfies VICTORIOS-LINEEDIT-023
[[nodiscard]] bool constantTimeEquals(std::string_view lhs, std::string_view rhs) noexcept;

/// @brief Replace `C0`, `DEL`, and `UTF-8` `C1` control sequences with `?` while preserving printable text.
/// @param[in] text Raw untrusted text slice.
/// @return Sanitised text safe for terminal display.
/// @satisfies VICTORIOS-LINEEDIT-023
[[nodiscard]] std::string sanitiseTerminalText(std::string_view text);

} // namespace lineedit
