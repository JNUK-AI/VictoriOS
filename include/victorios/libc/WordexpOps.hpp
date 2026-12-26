#pragma once

#include "victorios/libc/StringOps.hpp"

#include <stddef.h>
#include <stdint.h>

extern "C" {
/// @brief Null-terminated process environment array (global scope).
extern char** environ;
}

/// @brief Freestanding word-expansion core backing `wordexp.h`.
namespace victorios::libc {

/// @brief Maximum expanded words tracked by the expansion core.
inline constexpr size_t kMaxWordexpWords = 64U;

/// @brief Maximum bytes per expanded word.
inline constexpr size_t kMaxWordexpWord = 256U;

/// @brief `WRDE_*` error codes.
inline constexpr int kWrdeNoSpace = 1;
/// @brief Command substitution was found and `WRDE_NOCMD` is set (`WRDE_CMDSUB`).
inline constexpr int kWrdeCmdSubst = 4;
/// @brief Syntax error in the input (`WRDE_SYNTAX`).
inline constexpr int kWrdeSyntax = 5;

/// @brief Expansion result container mirroring `wordexp_t`.
/// @satisfies POSIX-2024-STR-001-08
struct WordexpResult {
    /// @brief Expanded word strings.
    char words[kMaxWordexpWords][kMaxWordexpWord] {};
    /// @brief Active word count (`we_wordc`).
    size_t count { 0U };
    /// @brief Offset of the first word (`we_offs` reserves leading nulls).
    size_t offset { 0U };
};

/// @brief Look up an environment variable by name.
/// @param name Null-terminated variable name.
/// @param out Destination buffer for the value.
/// @param outCap Capacity of out.
/// @return True when the variable exists and fit.
/// @satisfies POSIX-2024-STR-001-08
inline bool wordexpGetEnv(const char* name, char* out, size_t outCap) noexcept
{
    if ((name == nullptr) || (out == nullptr) || (outCap == 0U))
        return false;
    if (environ == nullptr)
        return false;
    const size_t nlen = strLen(name);
    for (size_t i = 0U; environ[i] != nullptr; ++i) {
        const char* e = environ[i];
        size_t j      = 0U;
        while ((j < nlen) && (e[j] == name[j]))
            ++j;
        if ((j == nlen) && (e[j] == '=')) {
            size_t k = j + 1U;
            size_t w = 0U;
            while ((e[k] != '\0') && (w + 1U < outCap)) {
                out[w++] = e[k++];
            }
            out[w] = '\0';
            return true;
        }
    }
    return false;
}

/// @brief Append one character to the current word buffer.
/// @param res Result container.
/// @param ch Character to append.
/// @return Zero on success, `kWrdeNoSpace` when full.
/// @satisfies POSIX-2024-STR-001-08
inline int wordexpAppendChar(WordexpResult& res, char ch) noexcept
{
    if (res.count == 0U) {
        res.count       = 1U;
        res.words[0][0] = '\0';
    }
    const size_t idx = res.count - 1U;
    size_t len       = strLen(res.words[idx]);
    if (len + 1U >= kMaxWordexpWord)
        return kWrdeNoSpace;
    res.words[idx][len]      = ch;
    res.words[idx][len + 1U] = '\0';
    return 0;
}

/// @brief Start a new empty word.
/// @param res Result container.
/// @return Zero on success, `kWrdeNoSpace` when full.
/// @satisfies POSIX-2024-STR-001-08
inline int wordexpNewWord(WordexpResult& res) noexcept
{
    if (res.count >= kMaxWordexpWords)
        return kWrdeNoSpace;
    res.words[res.count][0] = '\0';
    ++res.count;
    return 0;
}

/// @brief Append a string to the current word.
/// @param res Result container.
/// @param s Null-terminated string.
/// @return Zero on success, or the first error code.
/// @satisfies POSIX-2024-STR-001-08
inline int wordexpAppendStr(WordexpResult& res, const char* s) noexcept
{
    if (s == nullptr)
        return 0;
    for (size_t i = 0U; s[i] != '\0'; ++i) {
        const int rc = wordexpAppendChar(res, s[i]);
        if (rc != 0)
            return rc;
    }
    return 0;
}

/// @brief Internal variable-parsing and splitting helpers for `WordexpOps.hpp`.
namespace detail {

/// @brief Test whether a character is valid in an unbraced shell variable name.
/// @param c Character to classify.
/// @return True for ASCII letters, digits, or underscore.
/// @satisfies POSIX-2024-STR-001-08
constexpr bool isWordexpNameChar(char c) noexcept
{
    return ((c >= 'a') && (c <= 'z')) || ((c >= 'A') && (c <= 'Z')) || ((c >= '0') && (c <= '9')) || (c == '_');
}

/// @brief Test whether a character is an unquoted word separator.
/// @param c Character to classify.
/// @return True for space, tab, or newline.
/// @satisfies POSIX-2024-STR-001-08
constexpr bool isWordexpSpace(char c) noexcept
{
    return (c == ' ') || (c == '\t') || (c == '\n');
}

/// @brief Parse a braced or unbraced shell variable name after `$`.
/// @param input Source word string.
/// @param i Current index; advanced past the variable name.
/// @param name Output buffer for the variable name.
/// @param nameCap Capacity of `name` in bytes.
/// @param outLen Output length of the parsed name.
/// @return Zero on success, or `kWrdeSyntax` on malformed syntax.
/// @satisfies POSIX-2024-STR-001-08
inline int wordexpReadVarName(const char* input, size_t& i, char* name, size_t nameCap, size_t& outLen) noexcept
{
    outLen = 0U;
    if (input[i] == '{') {
        ++i;
        while ((input[i] != '\0') && (input[i] != '}')) {
            if (outLen + 1U >= nameCap)
                return kWrdeSyntax;
            name[outLen++] = input[i++];
        }
        if (input[i] != '}')
            return kWrdeSyntax;
        ++i;
    } else {
        while (isWordexpNameChar(input[i])) {
            if (outLen + 1U >= nameCap)
                return kWrdeSyntax;
            name[outLen++] = input[i++];
        }
    }
    name[outLen] = '\0';
    return 0;
}

/// @brief Expand one `$NAME` or `${NAME}` token starting after `$`.
/// @param input Source word string.
/// @param i Current index; advanced past the token.
/// @param res Result container receiving expanded characters.
/// @return Zero on success, `kWrdeSyntax`, or `kWrdeNoSpace`.
/// @satisfies POSIX-2024-STR-001-08
inline int wordexpExpandOneVar(const char* input, size_t& i, WordexpResult& res) noexcept
{
    char name[64] {};
    size_t nlen      = 0U;
    const int nameRc = wordexpReadVarName(input, i, name, sizeof(name), nlen);
    if (nameRc != 0)
        return nameRc;
    if (nlen == 0U)
        return wordexpAppendChar(res, '$');
    char value[kMaxWordexpWord] {};
    if (wordexpGetEnv(name, value, sizeof(value)))
        return wordexpAppendStr(res, value);
    return 0;
}

} // namespace detail

/// @brief Expand `$NAME` and `${NAME}` references in `input`.
/// @param input Input word string.
/// @param res Result container; expansion appends to the current word.
/// @param allowCmd Output true when backquote/`$(` command substitution was seen.
/// @return Zero on success, `kWrdeSyntax` on unbalanced braces, `kWrdeNoSpace` when full.
/// @satisfies POSIX-2024-STR-001-08
inline int wordexpExpandVars(const char* input, WordexpResult& res, bool& allowCmd) noexcept
{
    if (input == nullptr)
        return kWrdeSyntax;
    allowCmd = false;
    size_t i = 0U;
    while (input[i] != '\0') {
        if ((input[i] == '`') || ((input[i] == '$') && (input[i + 1U] == '('))) {
            allowCmd = true;
            ++i;
            continue;
        }
        if (input[i] != '$') {
            const int rc = wordexpAppendChar(res, input[i]);
            if (rc != 0)
                return rc;
            ++i;
            continue;
        }
        ++i;
        const int rc = detail::wordexpExpandOneVar(input, i, res);
        if (rc != 0)
            return rc;
    }
    return 0;
}

/// @brief Split a shell word list on unquoted whitespace into words.
/// @param input Input string.
/// @param res Result container.
/// @return Zero on success, or `kWrdeNoSpace`.
/// @satisfies POSIX-2024-SH-001-03
inline int wordexpSplitWords(const char* input, WordexpResult& res) noexcept
{
    if (input == nullptr)
        return kWrdeSyntax;
    res         = WordexpResult {};
    bool inWord = false;
    for (size_t i = 0U; input[i] != '\0'; ++i) {
        const char c = input[i];
        if (detail::isWordexpSpace(c)) {
            if (inWord) {
                const int rc = wordexpNewWord(res);
                if (rc != 0)
                    return rc;
                inWord = false;
            }
            continue;
        }
        if (!inWord && (res.count == 0U)) {
            const int rc = wordexpNewWord(res);
            if (rc != 0)
                return rc;
        }
        inWord       = true;
        const int rc = wordexpAppendChar(res, c);
        if (rc != 0)
            return rc;
    }
    if ((res.count > 0U) && (res.words[res.count - 1U][0] == '\0'))
        --res.count;
    return 0;
}

} // namespace victorios::libc
