#pragma once

#include "victorios/libc/StringOps.hpp"

#include <stddef.h>
#include <stdint.h>

/// @brief Freestanding native `UTF-8` and `POSIX` locale, codec, and wide-character helpers.
namespace victorios::libc {

/// @brief Supported native character encoding modes.
/// @satisfies POSIX-2024-STR-001-03
enum class LocaleMode : uint8_t {
    /// @brief Classic 8-bit `C` / `POSIX` byte locale (`MB_CUR_MAX = 1`).
    PosixC = 0,
    /// @brief Native `UTF-8` multibyte locale (`MB_CUR_MAX = 4`).
    Utf8 = 1
};

/// @brief Incremental multibyte conversion state matching `mbstate_t`.
/// @satisfies POSIX-2024-STR-001-03
struct Utf8State {
    /// @brief Accumulated Unicode code point during partial multibyte decoding.
    uint32_t codepoint { 0U };
    /// @brief Remaining continuation bytes expected (`0` when in initial shift state).
    uint8_t remaining { 0U };
    /// @brief Total expected sequence length (`2..4`) for overlong range validation.
    uint8_t expected { 0U };
};

/// @brief Parse a locale name string into `LocaleMode`.
/// @param name Input locale string (`"C"`, `"POSIX"`, `"C.utf8"`, `"en_US.utf8"`).
/// @param outMode Output locale mode set on valid names.
/// @return Canonical locale name string, or `nullptr` when unsupported.
/// @satisfies POSIX-2024-STR-001-03
inline const char* parseLocaleName(const char* name, LocaleMode& outMode) noexcept
{
    if (name == nullptr)
        return nullptr;
    if ((strCmp(name, "C") == 0) || (strCmp(name, "POSIX") == 0)) {
        outMode = LocaleMode::PosixC;
        return strCmp(name, "POSIX") == 0 ? "POSIX" : "C";
    }
    if ((strCmp(name, "C.utf8") == 0) || (strCmp(name, "C.UTF-8") == 0)) {
        outMode = LocaleMode::Utf8;
        return "C.utf8";
    }
    if ((strCmp(name, "en_US.utf8") == 0) || (strCmp(name, "en_US.UTF-8") == 0) || (strCmp(name, "en_US") == 0)) {
        outMode = LocaleMode::Utf8;
        return "en_US.utf8";
    }
    return nullptr;
}

/// @brief Internal UTF-8 decoding and width helpers for `LocaleOps.hpp`.
namespace detail {

/// @brief Inclusive Unicode scalar range for width lookup tables.
/// @satisfies POSIX-2024-STR-001-03
struct CodepointRange {
    /// @brief Lower bound of the range.
    uint32_t lo { 0U };
    /// @brief Upper bound of the range.
    uint32_t hi { 0U };
};

/// @brief Initialise multi-byte UTF-8 shift state from a lead byte.
/// @param lead First byte of a multi-byte sequence.
/// @param state Shift state to populate.
/// @return True when `lead` is a valid multi-byte lead byte.
/// @satisfies POSIX-2024-STR-001-03
inline bool utf8StartLead(uint8_t lead, Utf8State& state) noexcept
{
    if ((lead >= 0xC2U) && (lead <= 0xDFU)) {
        state.codepoint = static_cast<uint32_t>(lead & 0x1FU);
        state.remaining = 1U;
        state.expected  = 2U;
        return true;
    }
    if ((lead >= 0xE0U) && (lead <= 0xEFU)) {
        state.codepoint = static_cast<uint32_t>(lead & 0x0FU);
        state.remaining = 2U;
        state.expected  = 3U;
        return true;
    }
    if ((lead >= 0xF0U) && (lead <= 0xF4U)) {
        state.codepoint = static_cast<uint32_t>(lead & 0x07U);
        state.remaining = 3U;
        state.expected  = 4U;
        return true;
    }
    return false;
}

/// @brief Validate that a decoded code point is canonical and non-surrogate.
/// @param cp Decoded Unicode code point.
/// @param exp Expected UTF-8 byte length (`2..4`).
/// @return True when the decoded scalar is valid.
/// @satisfies POSIX-2024-STR-001-03
constexpr bool utf8IsValidScalar(uint32_t cp, uint8_t exp) noexcept
{
    if (exp == 2U)
        return cp >= 0x80U;
    if (exp == 3U)
        return (cp >= 0x800U) && ((cp < 0xD800U) || (cp > 0xDFFFU));
    if (exp == 4U)
        return (cp >= 0x10000U) && (cp <= 0x10FFFFU);
    return true;
}

/// @brief Test whether `cp` lies inside any range in `ranges`.
/// @param cp Unicode code point.
/// @param ranges Sorted range table.
/// @param count Number of entries in `ranges`.
/// @return True when `cp` falls within any range.
/// @satisfies POSIX-2024-STR-001-03
constexpr bool inCodepointRanges(uint32_t cp, const CodepointRange* ranges, size_t count) noexcept
{
    for (size_t i = 0U; i < count; ++i) {
        if ((cp >= ranges[i].lo) && (cp <= ranges[i].hi))
            return true;
    }
    return false;
}

/// @brief Consume continuation bytes for an active UTF-8 sequence.
/// @param s Input byte sequence.
/// @param n Maximum input byte count.
/// @param consumed Current input offset; advanced as bytes are consumed.
/// @param state Active shift state.
/// @return `0` when complete, `static_cast<size_t>(-2)` when incomplete, or `static_cast<size_t>(-1)` on error.
/// @satisfies POSIX-2024-STR-001-03
inline size_t utf8ConsumeContinuations(const char* s, size_t n, size_t& consumed, Utf8State& state) noexcept
{
    while (state.remaining > 0U) {
        if (consumed >= n)
            return static_cast<size_t>(-2);
        const uint8_t cont = static_cast<uint8_t>(s[consumed]);
        if ((cont & 0xC0U) != 0x80U) {
            state = Utf8State {};
            return static_cast<size_t>(-1);
        }
        state.codepoint = (state.codepoint << 6U) | static_cast<uint32_t>(cont & 0x3FU);
        --state.remaining;
        ++consumed;
    }
    return 0U;
}

} // namespace detail

/// @brief Decode up to `n` bytes from `s` into one Unicode code point `outCp`.
/// @param outCp Output wide character code point.
/// @param s Input byte sequence, or `nullptr` to reset `state`.
/// @param n Maximum number of input bytes to inspect.
/// @param state Incremental shift state updated across partial reads.
/// @param utf8Mode True for `UTF-8` decoding, or false for `PosixC` single-byte mode.
/// @return `0` for `NUL`, `1..4` bytes consumed, `static_cast<size_t>(-2)` when incomplete, or
/// `static_cast<size_t>(-1)` on error.
/// @satisfies POSIX-2024-STR-001-03
inline size_t utf8DecodeStep(uint32_t& outCp, const char* s, size_t n, Utf8State& state, bool utf8Mode) noexcept
{
    if (s == nullptr) {
        state = Utf8State {};
        return 0U;
    }
    if (n == 0U)
        return static_cast<size_t>(-2);
    if (!utf8Mode) {
        state           = Utf8State {};
        const uint8_t b = static_cast<uint8_t>(s[0]);
        outCp           = static_cast<uint32_t>(b);
        return b == 0U ? 0U : 1U;
    }

    size_t consumed = 0U;
    if (state.remaining == 0U) {
        const uint8_t lead = static_cast<uint8_t>(s[0]);
        if (lead < 0x80U) {
            outCp = static_cast<uint32_t>(lead);
            return lead == 0U ? 0U : 1U;
        }
        if (!detail::utf8StartLead(lead, state)) {
            state = Utf8State {};
            return static_cast<size_t>(-1);
        }
        consumed = 1U;
    }

    const size_t contRc = detail::utf8ConsumeContinuations(s, n, consumed, state);
    if (contRc != 0U)
        return contRc;

    const uint32_t cp = state.codepoint;
    const uint8_t exp = state.expected;
    state             = Utf8State {};
    if (!detail::utf8IsValidScalar(cp, exp))
        return static_cast<size_t>(-1);
    outCp = cp;
    return cp == 0U ? 0U : consumed;
}

/// @brief Encode Unicode code point `cp` into `out` (at least 4 bytes writable).
/// @param out Destination byte buffer.
/// @param cp Unicode scalar value to encode.
/// @param utf8Mode True for `UTF-8` encoding, or false for single-byte `PosixC` mode.
/// @return Byte count written (`1..4`), or `static_cast<size_t>(-1)` on invalid code point.
/// @satisfies POSIX-2024-STR-001-03
inline size_t utf8Encode(char* out, uint32_t cp, bool utf8Mode) noexcept
{
    if (out == nullptr)
        return 1U;
    if (!utf8Mode) {
        if (cp > 0xFFU)
            return static_cast<size_t>(-1);
        out[0] = static_cast<char>(static_cast<uint8_t>(cp));
        return 1U;
    }
    if (cp <= 0x7FU) {
        out[0] = static_cast<char>(static_cast<uint8_t>(cp));
        return 1U;
    }
    if (cp <= 0x7FFU) {
        out[0] = static_cast<char>(static_cast<uint8_t>(0xC0U | (cp >> 6U)));
        out[1] = static_cast<char>(static_cast<uint8_t>(0x80U | (cp & 0x3FU)));
        return 2U;
    }
    if (((cp >= 0xD800U) && (cp <= 0xDFFFU)) || (cp > 0x10FFFFU))
        return static_cast<size_t>(-1);
    if (cp <= 0xFFFFU) {
        out[0] = static_cast<char>(static_cast<uint8_t>(0xE0U | (cp >> 12U)));
        out[1] = static_cast<char>(static_cast<uint8_t>(0x80U | ((cp >> 6U) & 0x3FU)));
        out[2] = static_cast<char>(static_cast<uint8_t>(0x80U | (cp & 0x3FU)));
        return 3U;
    }
    out[0] = static_cast<char>(static_cast<uint8_t>(0xF0U | (cp >> 18U)));
    out[1] = static_cast<char>(static_cast<uint8_t>(0x80U | ((cp >> 12U) & 0x3FU)));
    out[2] = static_cast<char>(static_cast<uint8_t>(0x80U | ((cp >> 6U) & 0x3FU)));
    out[3] = static_cast<char>(static_cast<uint8_t>(0x80U | (cp & 0x3FU)));
    return 4U;
}

/// @brief Test whether wide code point `cp` is an uppercase letter in the `C` locale.
/// @param cp Unicode code point.
/// @return True only for `'A'..'Z'`; Latin-1 letters are not alphabetic in the `C` locale.
/// @satisfies POSIX-2024-STR-001-30
inline bool isWUpper(uint32_t cp) noexcept
{
    return (cp >= U'A') && (cp <= U'Z');
}

/// @brief Test whether wide code point `cp` is a lowercase letter in the `C` locale.
/// @param cp Unicode code point.
/// @return True only for `'a'..'z'`; Latin-1 letters are not alphabetic in the `C` locale.
/// @satisfies POSIX-2024-STR-001-30
inline bool isWLower(uint32_t cp) noexcept
{
    return (cp >= U'a') && (cp <= U'z');
}

/// @brief Test whether wide code point `cp` is alphabetic in the `C` locale.
/// @param cp Unicode code point.
/// @return True only for ASCII letters.
/// @satisfies POSIX-2024-STR-001-30
inline bool isWAlpha(uint32_t cp) noexcept
{
    return isWUpper(cp) || isWLower(cp);
}

/// @brief Test whether wide code point `cp` is an ASCII decimal digit.
/// @param cp Unicode code point.
/// @return True for `'0'..'9'`.
/// @satisfies POSIX-2024-STR-001-30
inline bool isWDigit(uint32_t cp) noexcept
{
    return (cp >= U'0') && (cp <= U'9');
}

/// @brief Test whether wide code point `cp` is a hexadecimal digit.
/// @param cp Unicode code point.
/// @return True for `'0'..'9'`, `'a'..'f'`, or `'A'..'F'`.
/// @satisfies POSIX-2024-STR-001-30
inline bool isWXDigit(uint32_t cp) noexcept
{
    return isWDigit(cp) || ((cp >= U'a') && (cp <= U'f')) || ((cp >= U'A') && (cp <= U'F'));
}

/// @brief Test whether wide code point `cp` is alphanumeric.
/// @param cp Unicode code point.
/// @return True when `cp` is alphabetic or a decimal digit.
/// @satisfies POSIX-2024-STR-001-30
inline bool isWAlnum(uint32_t cp) noexcept
{
    return isWAlpha(cp) || isWDigit(cp);
}

/// @brief Test whether wide code point `cp` is a blank character in the `C` locale.
/// @param cp Unicode code point.
/// @return True only for space (`0x20`) and tab (`0x09`); `0xA0` is not blank in the `C` locale.
/// @satisfies POSIX-2024-STR-001-30
inline bool isWBlank(uint32_t cp) noexcept
{
    return (cp == U' ') || (cp == U'\t');
}

/// @brief Test whether wide code point `cp` is whitespace in the `C` locale.
/// @param cp Unicode code point.
/// @return True only for `0x09..0x0D` and `0x20`; `0xA0` is not whitespace in the `C` locale.
/// @satisfies POSIX-2024-STR-001-30
inline bool isWSpace(uint32_t cp) noexcept
{
    return (cp == U' ') || ((cp >= U'\t') && (cp <= U'\r'));
}

/// @brief Test whether wide code point `cp` is a control character.
/// @param cp Unicode code point.
/// @return True for `C0` (`0x00..0x1F`) and `0x7F` controls in the `C` locale.
/// @satisfies POSIX-2024-STR-001-30
inline bool isWCntrl(uint32_t cp) noexcept
{
    return (cp <= 0x1FU) || (cp == 0x7FU);
}

/// @brief Test whether wide code point `cp` is printable.
/// @param cp Unicode code point.
/// @return True for valid non-control Unicode code points.
/// @satisfies POSIX-2024-STR-001-30
inline bool isWPrint(uint32_t cp) noexcept
{
    // C locale printable range: 0x20..0x7E.
    return (cp >= 0x20U) && (cp <= 0x7EU);
}

/// @brief Test whether wide code point `cp` has a visible glyph.
/// @param cp Unicode code point.
/// @return True when `cp` is printable and not whitespace.
/// @satisfies POSIX-2024-STR-001-31
inline bool isWGraph(uint32_t cp) noexcept
{
    return isWPrint(cp) && !isWSpace(cp);
}

/// @brief Test whether wide code point `cp` is punctuation.
/// @param cp Unicode code point.
/// @return True for printable non-space, non-alphanumeric code points.
/// @satisfies POSIX-2024-STR-001-31
inline bool isWPunct(uint32_t cp) noexcept
{
    return isWGraph(cp) && !isWAlnum(cp);
}

/// @brief Convert uppercase code point `cp` to lowercase.
/// @param cp Unicode code point.
/// @return Lowercase code point, or `cp` unchanged.
/// @satisfies POSIX-2024-STR-001-31
inline uint32_t toWLower(uint32_t cp) noexcept
{
    if ((cp >= U'A') && (cp <= U'Z'))
        return cp + 32U;
    if (((cp >= 0xC0U) && (cp <= 0xD6U)) || ((cp >= 0xD8U) && (cp <= 0xDEU)))
        return cp + 32U;
    return cp;
}

/// @brief Convert lowercase code point `cp` to uppercase.
/// @param cp Unicode code point.
/// @return Uppercase code point, or `cp` unchanged.
/// @satisfies POSIX-2024-STR-001-31
inline uint32_t toWUpper(uint32_t cp) noexcept
{
    if ((cp >= U'a') && (cp <= U'z'))
        return cp - 32U;
    if (((cp >= 0xE0U) && (cp <= 0xF6U)) || ((cp >= 0xF8U) && (cp <= 0xFEU)))
        return cp - 32U;
    return cp;
}

/// @brief Compute terminal display column width of Unicode code point `cp`.
/// @param cp Unicode code point.
/// @return `0` for `NUL`/combining marks, `1` for narrow, `2` for wide `CJK`/emoji, or `-1` for controls.
/// @satisfies POSIX-2024-STR-001-31
inline int wcWidth(uint32_t cp) noexcept
{
    if (cp == 0U)
        return 0;
    if (isWCntrl(cp))
        return -1;
    static constexpr detail::CodepointRange kZeroRanges[] = {
        { 0x0300U, 0x036FU },
        { 0x200BU, 0x200DU },
        { 0xFE00U, 0xFE0FU },
    };
    if (detail::inCodepointRanges(cp, kZeroRanges, 3U))
        return 0;
    static constexpr detail::CodepointRange kWideRanges[] = {
        { 0x1100U, 0x115FU },
        { 0x2329U, 0x232AU },
        { 0x2E80U, 0x303EU },
        { 0x3040U, 0xA4CFU },
        { 0xAC00U, 0xD7A3U },
        { 0xF900U, 0xFAFFU },
        { 0xFE10U, 0xFE19U },
        { 0xFE30U, 0xFE6FU },
        { 0xFF00U, 0xFF60U },
        { 0xFFE0U, 0xFFE6U },
        { 0x1F300U, 0x1FAFFU },
        { 0x20000U, 0x3FFFDU },
    };
    return detail::inCodepointRanges(cp, kWideRanges, 12U) ? 2 : 1;
}

/// @brief Return element count of null-terminated wide string `s`.
/// @param s Wide string pointer.
/// @return Wide character count before `NUL` terminator.
/// @satisfies POSIX-2024-STR-001-31
inline size_t wcsLen(const wchar_t* s) noexcept
{
    size_t len = 0U;
    while ((s != nullptr) && (s[len] != L'\0'))
        ++len;
    return len;
}

/// @brief Return bounded length of wide string `s` up to `maxlen` wide characters.
/// @param s Wide string pointer.
/// @param maxlen Maximum elements to inspect.
/// @return Wide character count before `NUL` or `maxlen`.
/// @satisfies POSIX-2024-STR-001-31
inline size_t wcsNLen(const wchar_t* s, size_t maxlen) noexcept
{
    size_t len = 0U;
    while ((s != nullptr) && (len < maxlen) && (s[len] != L'\0'))
        ++len;
    return len;
}

/// @brief Lexicographically compare wide strings `lhs` and `rhs`.
/// @param lhs First wide string.
/// @param rhs Second wide string.
/// @return Negative, zero, or positive ordering difference.
/// @satisfies POSIX-2024-STR-001-31
inline int wcsCmp(const wchar_t* lhs, const wchar_t* rhs) noexcept
{
    size_t i = 0U;
    while ((lhs[i] != L'\0') && (lhs[i] == rhs[i]))
        ++i;
    return lhs[i] < rhs[i] ? -1 : (lhs[i] > rhs[i] ? 1 : 0);
}

/// @brief Compare at most `n` wide characters from `lhs` and `rhs`.
/// @param lhs First wide string.
/// @param rhs Second wide string.
/// @param n Maximum wide character count.
/// @return Negative, zero, or positive ordering difference.
/// @satisfies POSIX-2024-STR-001-31
inline int wcsNCmp(const wchar_t* lhs, const wchar_t* rhs, size_t n) noexcept
{
    for (size_t i = 0U; i < n; ++i) {
        if ((lhs[i] != rhs[i]) || (lhs[i] == L'\0'))
            return lhs[i] < rhs[i] ? -1 : (lhs[i] > rhs[i] ? 1 : 0);
    }
    return 0;
}

/// @brief Copy null-terminated wide string `src` into `dst`.
/// @param dst Destination wide buffer.
/// @param src Source null-terminated wide string.
/// @return `dst`.
/// @satisfies POSIX-2024-STR-001-31
inline wchar_t* wcsCpy(wchar_t* dst, const wchar_t* src) noexcept
{
    size_t i = 0U;
    while (src[i] != L'\0') {
        dst[i] = src[i];
        ++i;
    }
    dst[i] = L'\0';
    return dst;
}

/// @brief Copy up to `n` wide characters from `src` into `dst`, padding with `NUL`.
/// @param dst Destination wide buffer.
/// @param src Source wide string.
/// @param n Maximum wide characters written to `dst`.
/// @return `dst`.
/// @satisfies POSIX-2024-STR-001-32
inline wchar_t* wcsNCpy(wchar_t* dst, const wchar_t* src, size_t n) noexcept
{
    size_t i = 0U;
    for (; (i < n) && (src[i] != L'\0'); ++i)
        dst[i] = src[i];
    for (; i < n; ++i)
        dst[i] = L'\0';
    return dst;
}

/// @brief Locate first occurrence of wide character `wc` in `s`.
/// @param s Wide string pointer.
/// @param wc Wide character to locate.
/// @return Pointer to matching element, or `nullptr`.
/// @satisfies POSIX-2024-STR-001-32
inline const wchar_t* wcsChr(const wchar_t* s, wchar_t wc) noexcept
{
    if (s == nullptr)
        return nullptr;
    for (size_t i = 0U;; ++i) {
        if (s[i] == wc)
            return &s[i];
        if (s[i] == L'\0')
            return nullptr;
    }
}

/// @brief Locate last occurrence of wide character `wc` in `s`.
/// @param s Wide string pointer.
/// @param wc Wide character to locate.
/// @return Pointer to matching element, or `nullptr`.
/// @satisfies POSIX-2024-STR-001-32
inline const wchar_t* wcsRChr(const wchar_t* s, wchar_t wc) noexcept
{
    if (s == nullptr)
        return nullptr;
    const wchar_t* found = nullptr;
    for (size_t i = 0U;; ++i) {
        if (s[i] == wc)
            found = &s[i];
        if (s[i] == L'\0')
            return found;
    }
}

/// @brief Compare `n` wide characters of buffers `lhs` and `rhs`.
/// @param lhs First wide buffer.
/// @param rhs Second wide buffer.
/// @param n Number of wide elements to compare.
/// @return Negative, zero, or positive ordering difference.
/// @satisfies POSIX-2024-STR-001-32
inline int wMemCmp(const wchar_t* lhs, const wchar_t* rhs, size_t n) noexcept
{
    for (size_t i = 0U; i < n; ++i) {
        if (lhs[i] != rhs[i])
            return lhs[i] < rhs[i] ? -1 : 1;
    }
    return 0;
}

/// @brief Copy `n` non-overlapping wide characters from `src` to `dst`.
/// @param dst Destination wide buffer.
/// @param src Source wide buffer.
/// @param n Wide character count.
/// @return `dst`.
/// @satisfies POSIX-2024-STR-001-32
inline wchar_t* wMemCpy(wchar_t* dst, const wchar_t* src, size_t n) noexcept
{
    for (size_t i = 0U; i < n; ++i)
        dst[i] = src[i];
    return dst;
}

/// @brief Copy `n` potentially overlapping wide characters from `src` to `dst`.
/// @param dst Destination wide buffer.
/// @param src Source wide buffer.
/// @param n Wide character count.
/// @return `dst`.
/// @satisfies POSIX-2024-STR-001-32
inline wchar_t* wMemMove(wchar_t* dst, const wchar_t* src, size_t n) noexcept
{
    if (dst < src) {
        for (size_t i = 0U; i < n; ++i)
            dst[i] = src[i];
    } else if (dst > src) {
        for (size_t i = n; i > 0U; --i)
            dst[i - 1U] = src[i - 1U];
    }
    // else: intentionally unhandled
    return dst;
}

/// @brief Fill `n` wide characters at `dst` with `wc`.
/// @param dst Destination wide buffer.
/// @param wc Fill wide character.
/// @param n Wide character count.
/// @return `dst`.
/// @satisfies POSIX-2024-STR-001-32
inline wchar_t* wMemSet(wchar_t* dst, wchar_t wc, size_t n) noexcept
{
    for (size_t i = 0U; i < n; ++i)
        dst[i] = wc;
    return dst;
}

/// @brief Search `n` wide characters at `s` for `wc`.
/// @param s Wide character buffer.
/// @param wc Target wide character.
/// @param n Wide character count.
/// @return Pointer to first match, or `nullptr`.
/// @satisfies POSIX-2024-STR-001-32
inline const wchar_t* wMemChr(const wchar_t* s, wchar_t wc, size_t n) noexcept
{
    for (size_t i = 0U; i < n; ++i) {
        if (s[i] == wc)
            return &s[i];
    }
    return nullptr;
}

/// @brief Select singular or plural message using `C`/`POSIX` locale rules.
/// @param singular Singular form string.
/// @param plural Plural form string.
/// @param n Item count.
/// @return `singular` when `n == 1`, otherwise `plural`.
/// @satisfies POSIX-2024-STR-001-32
inline constexpr const char* selectPluralMessage(const char* singular, const char* plural, unsigned long n) noexcept
{
    return n == 1UL ? singular : plural;
}

} // namespace victorios::libc
