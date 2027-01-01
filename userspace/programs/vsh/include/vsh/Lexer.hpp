#pragma once

#include "lineedit/Vt100.hpp"

#include <cstddef>
#include <cstdint>
#include <expected>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace vsh {

/// @brief Maximum tokens accepted from a single source unit.
/// @satisfies VICTORIOS-VSH-006
inline constexpr std::size_t kMaxTokens { 4096U };

/// @brief Lexical token categories for the `vsh` shell grammar.
/// @satisfies VICTORIOS-VSH-005
enum class TokenKind : std::uint8_t {
    Word, ///< Bare identifier, command name, flag, or path word.
    SingleQuoted, ///< Literal single-quoted string.
    DoubleQuoted, ///< Double-quoted string supporting interpolation.
    IntLiteral, ///< Signed integer literal token.
    Variable, ///< Variable reference `$name` or `${name}`.
    Spread, ///< Explicit list spread `...$name`.
    Pipe, ///< Pipeline operator `|`.
    AndIf, ///< Logical conjunction `&&`.
    OrIf, ///< Logical disjunction `||`.
    Semi, ///< Statement separator `;`.
    Newline, ///< Statement-terminating newline.
    LBrace, ///< Opening brace `{`.
    RBrace, ///< Closing brace `}`.
    LBracket, ///< Opening bracket `[`.
    RBracket, ///< Closing bracket `]`.
    LParen, ///< Opening parenthesis `(`.
    RParen, ///< Closing parenthesis `)`.
    Comma, ///< Separator comma `,`.
    Colon, ///< Key-value colon `:`.
    RedirIn, ///< Input redirection `<`.
    RedirOut, ///< Truncating output redirection `>`.
    RedirAppend, ///< Appending output redirection `>>`.
    RedirErrOut, ///< Error output redirection `2>`.
    RedirErrToOut, ///< Merge stderr into stdout `2>&1`.
    Assign, ///< Assignment operator `=`.
    Eq, ///< Equality comparison `==`.
    NotEq, ///< Inequality comparison `!=`.
    Lt, ///< Less-than comparison `<`.
    Le, ///< Less-or-equal comparison `<=`.
    Gt, ///< Greater-than comparison `>`.
    Ge, ///< Greater-or-equal comparison `>=`.
    KwLet, ///< Keyword `let`.
    KwFn, ///< Keyword `fn`.
    KwIf, ///< Keyword `if`.
    KwElse, ///< Keyword `else`.
    KwFor, ///< Keyword `for`.
    KwIn, ///< Keyword `in`.
    KwWhile, ///< Keyword `while`.
    KwTry, ///< Keyword `try`.
    KwCatch, ///< Keyword `catch`.
    KwReturn, ///< Keyword `return`.
    KwBreak, ///< Keyword `break`.
    KwContinue, ///< Keyword `continue`.
    KwTrue, ///< Literal keyword `true`.
    KwFalse, ///< Literal keyword `false`.
    KwNull, ///< Literal keyword `null`.
    EndOfInput, ///< Synthetic end-of-stream sentinel.
    Invalid ///< Lexical error token.
};

/// @brief Single token pairing its kind, raw slice, and decoded text.
/// @satisfies VICTORIOS-VSH-005
struct Token final {
    /// @brief Classified token category.
    TokenKind kind { TokenKind::EndOfInput };
    /// @brief Zero-based byte offset in source.
    std::size_t start { 0U };
    /// @brief Raw source length in bytes.
    std::size_t length { 0U };
    /// @brief Unescaped or normalised token text.
    std::string text;
};

/// @brief Predicate checking whether a command name resolves to a builtin or executable.
/// @satisfies VICTORIOS-VSH-006
using CommandResolverFn = std::function<bool(std::string_view)>;

/// @brief Tokenise `source` iteratively with bounded token count.
/// @param[in] source Input shell script or command line.
/// @return Token stream ending in `EndOfInput`, or a diagnostic error string.
/// @satisfies VICTORIOS-VSH-006
[[nodiscard]] std::expected<std::vector<Token>, std::string> tokenize(std::string_view source);

/// @brief Produce live syntax highlight spans compatible with `lineedit::LineEditor`.
/// @param[in] source Current editable input buffer.
/// @param[in] resolver Optional command lookup callback for valid/invalid colouring.
/// @return Ordered vector of `lineedit::HighlightSpan` records.
/// @satisfies VICTORIOS-VSH-006
[[nodiscard]] std::vector<lineedit::HighlightSpan> classifyForHighlight(
    std::string_view source, const CommandResolverFn& resolver);

} // namespace vsh
