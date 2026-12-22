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
struct WordexpResult {
    /// @brief Expanded word strings.
    char words[kMaxWordexpWords][kMaxWordexpWord] { };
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
inline bool wordexpGetEnv(const char* name, char* out, size_t outCap) noexcept
{
    if (name == nullptr || out == nullptr || outCap == 0U)
        return false;
    if (environ == nullptr)
        return false;
    const size_t nlen = strLen(name);
    for (size_t i = 0U; environ[i] != nullptr; ++i) {
        const char* e = environ[i];
        size_t j = 0U;
        while (j < nlen && e[j] == name[j])
            ++j;
        if (j == nlen && e[j] == '=') {
            size_t k = j + 1U;
            size_t w = 0U;
            while (e[k] != '\0' && w + 1U < outCap) {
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
inline int wordexpAppendChar(WordexpResult& res, char ch) noexcept
{
    if (res.count == 0U) {
        res.count = 1U;
        res.words[0][0] = '\0';
    }
    const size_t idx = res.count - 1U;
    size_t len = strLen(res.words[idx]);
    if (len + 1U >= kMaxWordexpWord)
        return kWrdeNoSpace;
    res.words[idx][len] = ch;
    res.words[idx][len + 1U] = '\0';
    return 0;
}

/// @brief Start a new empty word.
/// @param res Result container.
/// @return Zero on success, `kWrdeNoSpace` when full.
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

/// @brief Expand `$NAME` and `${NAME}` references in `input`.
/// @param input Input word string.
/// @param res Result container; expansion appends to the current word.
/// @param allowCmd Output true when backquote/`$(` command substitution was seen.
/// @return Zero on success, `kWrdeSyntax` on unbalanced braces, `kWrdeNoSpace` when full.
inline int wordexpExpandVars(const char* input, WordexpResult& res,
    bool& allowCmd) noexcept
{
    if (input == nullptr)
        return kWrdeSyntax;
    allowCmd = false;
    size_t i = 0U;
    while (input[i] != '\0') {
        if (input[i] == '`' || (input[i] == '$' && input[i + 1U] == '(')) {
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
        char name[64] { };
        size_t nlen = 0U;
        if (input[i] == '{') {
            ++i;
            while (input[i] != '\0' && input[i] != '}') {
                if (nlen + 1U >= sizeof(name))
                    return kWrdeSyntax;
                name[nlen++] = input[i++];
            }
            if (input[i] != '}')
                return kWrdeSyntax;
            ++i;
        } else {
            while ((input[i] >= 'a' && input[i] <= 'z') || (input[i] >= 'A' && input[i] <= 'Z')
                || (input[i] >= '0' && input[i] <= '9') || input[i] == '_') {
                if (nlen + 1U >= sizeof(name))
                    return kWrdeSyntax;
                name[nlen++] = input[i++];
            }
        }
        name[nlen] = '\0';
        if (nlen == 0U) {
            const int rc = wordexpAppendChar(res, '$');
            if (rc != 0)
                return rc;
            continue;
        }
        char value[kMaxWordexpWord] { };
        if (wordexpGetEnv(name, value, sizeof(value))) {
            const int rc = wordexpAppendStr(res, value);
            if (rc != 0)
                return rc;
        }
    }
    return 0;
}

/// @brief Split a shell word list on unquoted whitespace into words.
/// @param input Input string.
/// @param res Result container.
/// @return Zero on success, or `kWrdeNoSpace`.
inline int wordexpSplitWords(const char* input, WordexpResult& res) noexcept
{
    if (input == nullptr)
        return kWrdeSyntax;
    res = WordexpResult { };
    bool inWord = false;
    for (size_t i = 0U; input[i] != '\0'; ++i) {
        const char c = input[i];
        if (c == ' ' || c == '\t' || c == '\n') {
            if (inWord) {
                const int rc = wordexpNewWord(res);
                if (rc != 0)
                    return rc;
                inWord = false;
            }
            continue;
        }
        if (!inWord) {
            if (res.count == 0U) {
                const int rc = wordexpNewWord(res);
                if (rc != 0)
                    return rc;
            }
            inWord = true;
        }
        const int rc = wordexpAppendChar(res, c);
        if (rc != 0)
            return rc;
    }
    if (res.count > 0U && res.words[res.count - 1U][0] == '\0')
        --res.count; // drop a trailing empty word
    return 0;
}

} // namespace victorios::libc
