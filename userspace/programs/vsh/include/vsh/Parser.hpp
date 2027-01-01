#pragma once

#include "vsh/Ast.hpp"
#include "vsh/Lexer.hpp"

#include <cstddef>
#include <expected>
#include <string>
#include <string_view>
#include <vector>

namespace vsh {

/// @brief Maximum permitted nested block or expression depth during parsing.
/// @satisfies VICTORIOS-VSH-009
inline constexpr std::size_t kMaxParseDepth { 64U };

/// @brief Diagnostic record emitted when parsing rejects invalid syntax.
/// @satisfies VICTORIOS-VSH-009
struct ParseError final {
    /// @brief Byte offset in the source buffer where parsing failed.
    std::size_t offset { 0U };
    /// @brief Human-readable failure description.
    std::string message;
};

/// @brief Parse a tokenised `vsh` source string iteratively into an arena `AstProgram`.
/// @param[in] source Input shell script or command line.
/// @param[in] maxDepth Maximum nesting depth ceiling (`<= kMaxParseDepth`).
/// @return Parsed `AstProgram` or a structured `ParseError`.
/// @satisfies VICTORIOS-VSH-009
[[nodiscard]] std::expected<AstProgram, ParseError> parse(
    std::string_view source, std::size_t maxDepth = kMaxParseDepth);

} // namespace vsh
