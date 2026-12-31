#pragma once

#include <cstddef>
#include <expected>
#include <string>
#include <string_view>

/// @brief Reusable hosted C++23 interactive line editor, completion engine, and plugin host.
namespace lineedit {

/// @brief Length of a lowercase hexadecimal `SHA-256` digest string.
/// @satisfies VICTORIOS-LINEEDIT-001
inline constexpr std::size_t kSha256HexLength { 64U };

/// @brief Maximum file size permitted when hashing a manifest or plugin module (`4 MB`).
/// @satisfies VICTORIOS-LINEEDIT-001
inline constexpr std::size_t kSha256MaxFileBytes { 4U * 1024U * 1024U };

/// @brief Compute the lowercase hexadecimal `SHA-256` digest of an in-memory byte slice.
/// @param[in] data Input byte view to hash.
/// @return Lowercase 64-character hexadecimal `SHA-256` digest.
/// @satisfies VICTORIOS-LINEEDIT-001
[[nodiscard]] std::string sha256Hex(std::string_view data);

/// @brief Read and compute the lowercase hexadecimal `SHA-256` digest of a regular file.
/// @param[in] path Filesystem path to hash.
/// @return Digest string on success, or a diagnostic error message.
/// @satisfies VICTORIOS-LINEEDIT-001
[[nodiscard]] std::expected<std::string, std::string> sha256FileHex(std::string_view path);

} // namespace lineedit
