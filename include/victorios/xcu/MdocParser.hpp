#pragma once

#include <stddef.h>
#include <stdint.h>

/// @brief Freestanding parsers and helpers for `POSIX.1-2024` base `XCU` utilities.
namespace victorios::xcu {

/// @brief Maximum tokens parsed from a single `mdoc(7)` macro line.
inline constexpr size_t kMaxMdocTokens = 32U;

/// @brief Non-owning slice pointing to one parsed `mdoc(7)` token.
struct MdocToken {
    /// @brief Pointer to token start within the source line.
    const char* start { nullptr };
    /// @brief Byte length of the token slice.
    size_t len { 0U };
};

/// @brief Compare a token slice against a null-terminated ASCII literal.
/// @param s Token slice pointer.
/// @param len Token slice byte length.
/// @param lit Null-terminated ASCII literal.
/// @return True when both sequences have equal bytes and length.
inline constexpr bool tokenEquals(const char* s, size_t len, const char* lit) noexcept
{
    if (s == nullptr || lit == nullptr)
        return false;
    size_t i = 0U;
    while (i < len && lit[i] != '\0') {
        if (s[i] != lit[i])
            return false;
        ++i;
    }
    return i == len && lit[i] == '\0';
}

/// @brief Test whether a token is standalone trailing punctuation.
/// @param s Token slice pointer.
/// @param len Token slice byte length.
/// @return True for `.`, `,`, `;`, `:`, `)`, or `]`.
inline constexpr bool isMdocPunct(const char* s, size_t len) noexcept
{
    if (s == nullptr || len != 1U)
        return false;
    const char c = s[0];
    return c == '.' || c == ',' || c == ';' || c == ':' || c == ')' || c == ']';
}

/// @brief Test whether a token names a supported inline `mdoc(7)` macro.
/// @param s Token slice pointer.
/// @param len Token slice byte length.
/// @return True when `s` matches a supported inline macro name.
inline constexpr bool isMdocInlineMacro(const char* s, size_t len) noexcept
{
    return tokenEquals(s, len, "Nm") || tokenEquals(s, len, "Nd")
        || tokenEquals(s, len, "Op") || tokenEquals(s, len, "Fl")
        || tokenEquals(s, len, "Ar") || tokenEquals(s, len, "Cm")
        || tokenEquals(s, len, "Ic") || tokenEquals(s, len, "Dv")
        || tokenEquals(s, len, "Ev") || tokenEquals(s, len, "Pa")
        || tokenEquals(s, len, "Sq") || tokenEquals(s, len, "Dq")
        || tokenEquals(s, len, "Pq") || tokenEquals(s, len, "Xr")
        || tokenEquals(s, len, "Ns") || tokenEquals(s, len, "No")
        || tokenEquals(s, len, "St");
}

/// @brief Resolve an `mdoc(7)` `.St` standard code to its citation string.
/// @param code Standard code slice (for example `"-p1003.1-2024"`).
/// @param len Byte length of `code`.
/// @return Citation string pointer, or `nullptr` when unknown.
inline constexpr const char* resolveMdocStandard(const char* code, size_t len) noexcept
{
    if (tokenEquals(code, len, "-p1003.1-2024"))
        return "IEEE Std 1003.1-2024";
    if (tokenEquals(code, len, "-p1003.1-2008"))
        return "IEEE Std 1003.1-2008";
    return nullptr;
}

/// @brief Split an `mdoc(7)` macro line into bounded token slices.
/// @param line Source macro line without leading dot.
/// @param lineLen Byte length of `line`.
/// @param outTokens Output array receiving parsed token slices.
/// @param maxTokens Capacity of `outTokens`.
/// @return Number of tokens written (`<= maxTokens`).
inline size_t splitMdocTokens(
    const char* line, size_t lineLen, MdocToken* outTokens, size_t maxTokens) noexcept
{
    if (line == nullptr || outTokens == nullptr || maxTokens == 0U)
        return 0U;

    size_t count = 0U;
    size_t pos = 0U;
    while (pos < lineLen && count < maxTokens) {
        while (pos < lineLen && (line[pos] == ' ' || line[pos] == '\t'))
            ++pos;
        if (pos >= lineLen)
            break;

        if (line[pos] == '"') {
            ++pos;
            const size_t start = pos;
            while (pos < lineLen && line[pos] != '"')
                ++pos;
            outTokens[count].start = line + start;
            outTokens[count].len = pos - start;
            ++count;
            if (pos < lineLen && line[pos] == '"')
                ++pos;
        } else {
            const size_t start = pos;
            while (pos < lineLen && line[pos] != ' ' && line[pos] != '\t')
                ++pos;
            outTokens[count].start = line + start;
            outTokens[count].len = pos - start;
            ++count;
        }
    }
    return count;
}

/// @brief Compute a bounded word-wrap break position for paragraph output.
/// @param text Input paragraph slice.
/// @param textLen Remaining byte length of `text`.
/// @param maxWidth Maximum columns per wrapped line.
/// @return Byte count to emit on the current line (`<= textLen`).
inline size_t computeWrapBreak(const char* text, size_t textLen, size_t maxWidth) noexcept
{
    if (text == nullptr || textLen == 0U || maxWidth == 0U)
        return 0U;
    if (textLen <= maxWidth)
        return textLen;

    size_t lastSpace = 0U;
    bool foundSpace = false;
    for (size_t i = 0U; i < maxWidth; ++i) {
        if (text[i] == ' ') {
            lastSpace = i;
            foundSpace = true;
        }
    }
    if (text[maxWidth] == ' ')
        return maxWidth;
    if (foundSpace && lastSpace > 0U)
        return lastSpace;
    return maxWidth;
}

} // namespace victorios::xcu
