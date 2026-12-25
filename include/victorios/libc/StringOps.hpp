#pragma once

#include <stddef.h>
#include <stdint.h>

/// @brief Pure freestanding character classification, memory, string, and error-table helpers.
namespace victorios::libc {

/// @brief Test whether `ch` is an ASCII whitespace character.
/// @param ch Unsigned character value or `EOF`.
/// @return Non-zero when `ch` is whitespace.
constexpr int isSpace(int ch) noexcept
{
    return ((ch == ' ') || ((ch >= '\t') && (ch <= '\r'))) ? 1 : 0;
}

/// @brief Test whether `ch` is a horizontal blank character (space or `0x09` tab).
/// @param ch Unsigned character value or `EOF`.
/// @return Non-zero when `ch` is blank.
constexpr int isBlank(int ch) noexcept
{
    return ((ch == ' ') || (ch == '\t')) ? 1 : 0;
}

/// @brief Test whether `ch` is a decimal digit (`0`..`9`).
/// @param ch Unsigned character value or `EOF`.
/// @return Non-zero when `ch` is a decimal digit.
constexpr int isDigit(int ch) noexcept
{
    return ((ch >= '0') && (ch <= '9')) ? 1 : 0;
}

/// @brief Test whether `ch` is a hexadecimal digit.
/// @param ch Unsigned character value or `EOF`.
/// @return Non-zero when `ch` is a hex digit.
constexpr int isXdigit(int ch) noexcept
{
    return ((isDigit(ch) != 0) || ((ch >= 'a') && (ch <= 'f')) || ((ch >= 'A') && (ch <= 'F'))) ? 1 : 0;
}

/// @brief Test whether `ch` is an ASCII lowercase letter.
/// @param ch Unsigned character value or `EOF`.
/// @return Non-zero when `ch` is lowercase.
constexpr int isLower(int ch) noexcept
{
    return ((ch >= 'a') && (ch <= 'z')) ? 1 : 0;
}

/// @brief Test whether `ch` is an ASCII uppercase letter.
/// @param ch Unsigned character value or `EOF`.
/// @return Non-zero when `ch` is uppercase.
constexpr int isUpper(int ch) noexcept
{
    return ((ch >= 'A') && (ch <= 'Z')) ? 1 : 0;
}

/// @brief Test whether `ch` is an ASCII alphabetic letter.
/// @param ch Unsigned character value or `EOF`.
/// @return Non-zero when `ch` is alphabetic.
constexpr int isAlpha(int ch) noexcept
{
    return ((isLower(ch) != 0) || (isUpper(ch) != 0)) ? 1 : 0;
}

/// @brief Test whether `ch` is an ASCII alphanumeric character.
/// @param ch Unsigned character value or `EOF`.
/// @return Non-zero when `ch` is alphanumeric.
constexpr int isAlnum(int ch) noexcept
{
    return ((isAlpha(ch) != 0) || (isDigit(ch) != 0)) ? 1 : 0;
}

/// @brief Test whether `ch` is an ASCII control character.
/// @param ch Unsigned character value or `EOF`.
/// @return Non-zero when `ch` is a control character.
constexpr int isCntrl(int ch) noexcept
{
    return (((ch >= 0) && (ch < 0x20)) || (ch == 0x7F)) ? 1 : 0;
}

/// @brief Test whether `ch` is an ASCII printable character including space.
/// @param ch Unsigned character value or `EOF`.
/// @return Non-zero when `ch` is printable.
constexpr int isPrint(int ch) noexcept
{
    return ((ch >= 0x20) && (ch <= 0x7E)) ? 1 : 0;
}

/// @brief Test whether `ch` is an ASCII printable character excluding space.
/// @param ch Unsigned character value or `EOF`.
/// @return Non-zero when `ch` is graphic.
constexpr int isGraph(int ch) noexcept
{
    return ((ch >= 0x21) && (ch <= 0x7E)) ? 1 : 0;
}

/// @brief Test whether `ch` is an ASCII punctuation character.
/// @param ch Unsigned character value or `EOF`.
/// @return Non-zero when `ch` is punctuation.
constexpr int isPunct(int ch) noexcept
{
    return ((isGraph(ch) != 0) && !(isAlnum(ch) != 0)) ? 1 : 0;
}

/// @brief Test whether `ch` fits in 7-bit ASCII (`0..127`).
/// @param ch Integer character code.
/// @return Non-zero when `ch` is 7-bit ASCII.
constexpr int isAscii(int ch) noexcept
{
    return ((ch >= 0) && (ch <= 0x7F)) ? 1 : 0;
}

/// @brief Convert an ASCII uppercase character to lowercase.
/// @param ch Input character code.
/// @return Lowercase character if `isUpper(ch)`, else `ch`.
constexpr int toLower(int ch) noexcept
{
    return (isUpper(ch) != 0) ? (ch + ('a' - 'A')) : ch;
}

/// @brief Convert an ASCII lowercase character to uppercase.
/// @param ch Input character code.
/// @return Uppercase character if `isLower(ch)`, else `ch`.
constexpr int toUpper(int ch) noexcept
{
    return (isLower(ch) != 0) ? (ch - ('a' - 'A')) : ch;
}

/// @brief Copy `count` non-overlapping bytes from `src` to `dst`.
/// @param dst Destination memory pointer.
/// @param src Source memory pointer.
/// @param count Number of bytes to copy.
/// @return Original `dst` pointer.
inline void* memCpy(void* dst, const void* src, size_t count) noexcept
{
    auto* d       = static_cast<uint8_t*>(dst);
    const auto* s = static_cast<const uint8_t*>(src);
#if defined(__clang__) || defined(__GNUC__)
    /// @brief Alias-safe unaligned 64-bit word type for bulk copy loops.
    using UnalignedU64 = uint64_t __attribute__((__may_alias__, __aligned__(1)));
    if (count >= 32U) {
        size_t rem     = count;
        auto* dw       = static_cast<UnalignedU64*>(static_cast<void*>(d));
        const auto* sw = static_cast<const UnalignedU64*>(static_cast<const void*>(s));
        while (rem >= 32U) {
            const uint64_t w0 = sw[0];
            const uint64_t w1 = sw[1];
            const uint64_t w2 = sw[2];
            const uint64_t w3 = sw[3];
            dw[0]             = w0;
            dw[1]             = w1;
            dw[2]             = w2;
            dw[3]             = w3;
            dw += 4;
            sw += 4;
            rem -= 32U;
        }
        while (rem >= 8U) {
            *dw++ = *sw++;
            rem -= 8U;
        }
        d = static_cast<uint8_t*>(static_cast<void*>(dw));
        s = static_cast<const uint8_t*>(static_cast<const void*>(sw));
        for (size_t i = 0U; i < rem; ++i)
            d[i] = s[i];
        return dst;
    }
#endif
    for (size_t i = 0U; i < count; ++i)
        d[i] = s[i];
    return dst;
}

/// @brief Copy `count` potentially overlapping bytes from `src` to `dst`.
/// @param dst Destination memory pointer.
/// @param src Source memory pointer.
/// @param count Number of bytes to copy.
/// @return Original `dst` pointer.
inline void* memMove(void* dst, const void* src, size_t count) noexcept
{
    auto* d       = static_cast<uint8_t*>(dst);
    const auto* s = static_cast<const uint8_t*>(src);
    if ((d == s) || (count == 0U))
        return dst;
    if (d < s) {
        if (static_cast<size_t>(s - d) >= count)
            return memCpy(dst, src, count);
        for (size_t i = 0U; i < count; ++i)
            d[i] = s[i];
    } else {
        for (size_t i = count; i > 0U; --i)
            d[i - 1U] = s[i - 1U];
    }
    return dst;
}

/// @brief Fill `count` bytes of `dst` with low byte `value`.
/// @param dst Destination memory pointer.
/// @param value Fill byte value.
/// @param count Number of bytes to fill.
/// @return Original `dst` pointer.
inline void* memSet(void* dst, int value, size_t count) noexcept
{
    auto* d            = static_cast<uint8_t*>(dst);
    const uint8_t byte = static_cast<uint8_t>(value);
#if defined(__clang__) || defined(__GNUC__)
    /// @brief Alias-safe 64-bit word type for unrolled fill loops.
    using AliasedU64 = uint64_t __attribute__((__may_alias__));
    if (count >= 16U) {
        size_t rem = count;
        while ((__builtin_bit_cast(uintptr_t, d) & 7U) != 0U) {
            *d++ = byte;
            --rem;
        }
        const uint64_t word = static_cast<uint64_t>(byte) * 0x0101010101010101ULL;
        auto* dw            = static_cast<AliasedU64*>(static_cast<void*>(d));
        while (rem >= 32U) {
            dw[0] = word;
            dw[1] = word;
            dw[2] = word;
            dw[3] = word;
            dw += 4;
            rem -= 32U;
        }
        while (rem >= 8U) {
            *dw++ = word;
            rem -= 8U;
        }
        d = static_cast<uint8_t*>(static_cast<void*>(dw));
        for (size_t i = 0U; i < rem; ++i)
            d[i] = byte;
        return dst;
    }
#endif
    for (size_t i = 0U; i < count; ++i)
        d[i] = byte;
    return dst;
}

/// @brief Compare `count` bytes of `lhs` and `rhs`.
/// @param lhs Left memory buffer.
/// @param rhs Right memory buffer.
/// @param count Number of bytes to compare.
/// @return Negative, zero, or positive difference at the first mismatching byte.
inline int memCmp(const void* lhs, const void* rhs, size_t count) noexcept
{
    const auto* a = static_cast<const uint8_t*>(lhs);
    const auto* b = static_cast<const uint8_t*>(rhs);
#if defined(__clang__) || defined(__GNUC__)
    /// @brief Alias-safe 64-bit word type for unrolled comparison loops.
    using AliasedU64 = uint64_t __attribute__((__may_alias__));
    if ((count >= 16U) && (((__builtin_bit_cast(uintptr_t, a) ^ __builtin_bit_cast(uintptr_t, b)) & 7U) == 0U)) {
        size_t rem = count;
        while ((__builtin_bit_cast(uintptr_t, a) & 7U) != 0U) {
            if (*a != *b)
                return static_cast<int>(*a) - static_cast<int>(*b);
            ++a;
            ++b;
            --rem;
        }
        const auto* aw = static_cast<const AliasedU64*>(static_cast<const void*>(a));
        const auto* bw = static_cast<const AliasedU64*>(static_cast<const void*>(b));
        while (rem >= 8U) {
            if (*aw != *bw)
                break;
            ++aw;
            ++bw;
            rem -= 8U;
        }
        a     = static_cast<const uint8_t*>(static_cast<const void*>(aw));
        b     = static_cast<const uint8_t*>(static_cast<const void*>(bw));
        count = rem;
    }
#endif
    for (size_t i = 0U; i < count; ++i) {
        if (a[i] != b[i])
            return static_cast<int>(a[i]) - static_cast<int>(b[i]);
    }
    return 0;
}

/// @brief Cast away `const` for POSIX C byte search APIs returning `void*`.
/// @param p Pointer into caller buffer.
/// @return Non-const byte pointer.
inline uint8_t* unconstByte(const uint8_t* p) noexcept
{
    return const_cast<uint8_t*>(p); // misra-cpp23-exempt: MISRA-M23-003 (std-byteswap-unreachable) - POSIX C API
}

/// @brief Cast away `const` for POSIX C string search APIs returning `char*`.
/// @param p Pointer into caller string.
/// @return Non-const character pointer.
inline char* unconstChar(const char* p) noexcept
{
    return const_cast<char*>(p); // misra-cpp23-exempt: MISRA-M23-003 (std-byteswap-unreachable) - POSIX C API
}

/// @brief Locate the first occurrence of byte `ch` within `count` bytes of `ptr`.
/// @param ptr Memory buffer to search.
/// @param ch Target byte value.
/// @param count Number of bytes to scan.
/// @return Pointer to matching byte, or `nullptr` when absent.
inline void* memChr(const void* ptr, int ch, size_t count) noexcept
{
    const auto* bytes    = static_cast<const uint8_t*>(ptr);
    const uint8_t target = static_cast<uint8_t>(ch);
    for (size_t i = 0U; i < count; ++i) {
        if (bytes[i] == target)
            return unconstByte(bytes + i);
    }
    return nullptr;
}

/// @brief Locate the last occurrence of byte `ch` within `count` bytes of `ptr`.
/// @param ptr Memory buffer to search.
/// @param ch Target byte value.
/// @param count Number of bytes to scan.
/// @return Pointer to matching byte, or `nullptr` when absent.
inline void* memRchr(const void* ptr, int ch, size_t count) noexcept
{
    const auto* bytes    = static_cast<const uint8_t*>(ptr);
    const uint8_t target = static_cast<uint8_t>(ch);
    for (size_t i = count; i > 0U; --i) {
        if (bytes[i - 1U] == target)
            return unconstByte(bytes + (i - 1U));
    }
    return nullptr;
}

/// @brief Compute the byte length of null-terminated string `str`.
/// @param str Null-terminated input string.
/// @return Number of bytes before the terminating null byte.
inline size_t strLen(const char* str) noexcept
{
    size_t n = 0U;
    while (str[n] != '\0')
        ++n;
    return n;
}

/// @brief Compute the bounded byte length of `str` up to `maxLen`.
/// @param str Input string pointer.
/// @param maxLen Maximum bytes to inspect.
/// @return Length before null terminator or `maxLen`.
inline size_t strNlen(const char* str, size_t maxLen) noexcept
{
    size_t n = 0U;
    while ((n < maxLen) && (str[n] != '\0'))
        ++n;
    return n;
}

/// @brief Compare two null-terminated strings lexicographically.
/// @param lhs Left string.
/// @param rhs Right string.
/// @return Negative, zero, or positive signed difference.
inline int strCmp(const char* lhs, const char* rhs) noexcept
{
    while ((*lhs != '\0') && (*lhs == *rhs)) {
        ++lhs;
        ++rhs;
    }
    return static_cast<int>(static_cast<uint8_t>(*lhs)) - static_cast<int>(static_cast<uint8_t>(*rhs));
}

/// @brief Compare at most `count` bytes of two strings lexicographically.
/// @param lhs Left string.
/// @param rhs Right string.
/// @param count Maximum bytes to compare.
/// @return Negative, zero, or positive signed difference.
inline int strNcmp(const char* lhs, const char* rhs, size_t count) noexcept
{
    for (size_t i = 0U; i < count; ++i) {
        const uint8_t a = static_cast<uint8_t>(lhs[i]);
        const uint8_t b = static_cast<uint8_t>(rhs[i]);
        if ((a != b) || (a == 0U))
            return static_cast<int>(a) - static_cast<int>(b);
    }
    return 0;
}

/// @brief Compare two strings ignoring ASCII case.
/// @param lhs Left string.
/// @param rhs Right string.
/// @return Negative, zero, or positive case-folded difference.
inline int strCaseCmp(const char* lhs, const char* rhs) noexcept
{
    while (*lhs != '\0') {
        const int a = toLower(static_cast<uint8_t>(*lhs));
        const int b = toLower(static_cast<uint8_t>(*rhs));
        if (a != b)
            return a - b;
        ++lhs;
        ++rhs;
    }
    return toLower(static_cast<uint8_t>(*lhs)) - toLower(static_cast<uint8_t>(*rhs));
}

/// @brief Compare at most `count` bytes of two strings ignoring ASCII case.
/// @param lhs Left string.
/// @param rhs Right string.
/// @param count Maximum bytes to compare.
/// @return Negative, zero, or positive case-folded difference.
inline int strNcaseCmp(const char* lhs, const char* rhs, size_t count) noexcept
{
    for (size_t i = 0U; i < count; ++i) {
        const int a = toLower(static_cast<uint8_t>(lhs[i]));
        const int b = toLower(static_cast<uint8_t>(rhs[i]));
        if ((a != b) || (lhs[i] == '\0'))
            return a - b;
    }
    return 0;
}

/// @brief Copy null-terminated string `src` into `dst`.
/// @param dst Destination buffer.
/// @param src Source string.
/// @return Original `dst` pointer.
inline char* strCpy(char* dst, const char* src) noexcept
{
    size_t i = 0U;
    while (src[i] != '\0') {
        dst[i] = src[i];
        ++i;
    }
    dst[i] = '\0';
    return dst;
}

/// @brief Copy up to `count` bytes from `src` into `dst`, padding remainder with nulls.
/// @param dst Destination buffer.
/// @param src Source string.
/// @param count Fixed destination byte count.
/// @return Original `dst` pointer.
inline char* strNcpy(char* dst, const char* src, size_t count) noexcept
{
    size_t i = 0U;
    while ((i < count) && (src[i] != '\0')) {
        dst[i] = src[i];
        ++i;
    }
    while (i < count) {
        dst[i] = '\0';
        ++i;
    }
    return dst;
}

/// @brief Copy null-terminated `src` into `dst` and return pointer to null terminator.
/// @param dst Destination buffer.
/// @param src Source string.
/// @return Pointer to the terminating null byte in `dst`.
inline char* stpCpy(char* dst, const char* src) noexcept
{
    while (*src != '\0')
        *dst++ = *src++;
    *dst = '\0';
    return dst;
}

/// @brief Copy up to `count` bytes from `src` into `dst` and return end pointer.
/// @param dst Destination buffer.
/// @param src Source string.
/// @param count Maximum byte count.
/// @return Pointer to the first written null byte or `dst + count`.
inline char* stpNcpy(char* dst, const char* src, size_t count) noexcept
{
    size_t i = 0U;
    while ((i < count) && (src[i] != '\0')) {
        dst[i] = src[i];
        ++i;
    }
    char* end = dst + i;
    while (i < count) {
        dst[i] = '\0';
        ++i;
    }
    return end;
}

/// @brief Append null-terminated `src` onto the end of `dst`.
/// @param dst Destination string buffer.
/// @param src Source string to append.
/// @return Original `dst` pointer.
inline char* strCat(char* dst, const char* src) noexcept
{
    (void)strCpy(dst + strLen(dst), src);
    return dst;
}

/// @brief Append at most `count` bytes of `src` onto `dst` with a trailing null byte.
/// @param dst Destination string buffer.
/// @param src Source string to append.
/// @param count Maximum source bytes to append.
/// @return Original `dst` pointer.
inline char* strNcat(char* dst, const char* src, size_t count) noexcept
{
    char* tail = dst + strLen(dst);
    size_t i   = 0U;
    while ((i < count) && (src[i] != '\0')) {
        tail[i] = src[i];
        ++i;
    }
    tail[i] = '\0';
    return dst;
}

/// @brief Locate the first occurrence of character `ch` in string `str`.
/// @param str Null-terminated string.
/// @param ch Character value converted to `char`.
/// @return Pointer to matched byte (including null), or `nullptr`.
inline char* strChr(const char* str, int ch) noexcept
{
    const char target = static_cast<char>(ch);
    for (;; ++str) {
        if (*str == target)
            return unconstChar(str);
        if (*str == '\0')
            return nullptr;
    }
}

/// @brief Locate the last occurrence of character `ch` in string `str`.
/// @param str Null-terminated string.
/// @param ch Character value converted to `char`.
/// @return Pointer to last match (including null), or `nullptr`.
inline char* strRchr(const char* str, int ch) noexcept
{
    const char target = static_cast<char>(ch);
    const char* last  = nullptr;
    for (;; ++str) {
        if (*str == target)
            last = str;
        if (*str == '\0')
            return unconstChar(last);
    }
}

/// @brief Locate `ch` in `str`, or return pointer to terminating null byte when absent.
/// @param str Null-terminated string.
/// @param ch Character value converted to `char`.
/// @return Pointer to matched byte or terminating null byte.
inline char* strChrNul(const char* str, int ch) noexcept
{
    const char target = static_cast<char>(ch);
    while ((*str != '\0') && (*str != target))
        ++str;
    return unconstChar(str);
}

/// @brief Locate the first occurrence of substring `needle` in `haystack`.
/// @param haystack Null-terminated string to search.
/// @param needle Null-terminated substring to locate.
/// @return Pointer to match start, or `nullptr` when absent.
inline char* strStr(const char* haystack, const char* needle) noexcept
{
    if (*needle == '\0')
        return unconstChar(haystack);
    const size_t nlen = strLen(needle);
    for (const char* p = haystack; *p != '\0'; ++p) {
        if ((*p == *needle) && (strNcmp(p, needle, nlen) == 0))
            return unconstChar(p);
    }
    return nullptr;
}

/// @brief Locate the first case-insensitive occurrence of `needle` in `haystack`.
/// @param haystack Null-terminated string to search.
/// @param needle Null-terminated substring to locate.
/// @return Pointer to match start, or `nullptr` when absent.
inline char* strCaseStr(const char* haystack, const char* needle) noexcept
{
    if (*needle == '\0')
        return unconstChar(haystack);
    const size_t nlen = strLen(needle);
    for (const char* p = haystack; *p != '\0'; ++p) {
        if (strNcaseCmp(p, needle, nlen) == 0)
            return unconstChar(p);
    }
    return nullptr;
}

/// @brief Compute length of initial segment of `str` consisting solely of bytes in `accept`.
/// @param str Input string.
/// @param accept Allowed byte set.
/// @return Leading matching byte count.
inline size_t strSpn(const char* str, const char* accept) noexcept
{
    size_t n = 0U;
    while ((str[n] != '\0') && (strChr(accept, static_cast<uint8_t>(str[n])) != nullptr))
        ++n;
    return n;
}

/// @brief Compute length of initial segment of `str` with zero bytes from `reject`.
/// @param str Input string.
/// @param reject Rejected byte set.
/// @return Leading non-matching byte count.
inline size_t strCspn(const char* str, const char* reject) noexcept
{
    size_t n = 0U;
    while ((str[n] != '\0') && (strChr(reject, static_cast<uint8_t>(str[n])) == nullptr))
        ++n;
    return n;
}

/// @brief Locate the first byte in `str` matching any byte in `accept`.
/// @param str Input string.
/// @param accept Target byte set.
/// @return Pointer to matched byte, or `nullptr`.
inline char* strPbrk(const char* str, const char* accept) noexcept
{
    const char* p = str + strCspn(str, accept);
    return *p != '\0' ? unconstChar(p) : nullptr;
}

/// @brief Split `str` into reentrant tokens delimited by `delim`.
/// @param str Input string on first call, or `nullptr` on subsequent calls.
/// @param delim Null-terminated delimiter character set.
/// @param savePtr Caller-owned cursor state between calls.
/// @return Next null-terminated token, or `nullptr` when exhausted.
// misra-cpp23-exempt: MISRA-M23-020 (constexpr-cpp23) - mutates str through pointer, reference, or compound operator
inline char* strTokR(char* str, const char* delim, char** savePtr) noexcept
{
    char* cur = str != nullptr ? str : *savePtr;
    if (cur == nullptr)
        return nullptr;
    cur += strSpn(cur, delim);
    if (*cur == '\0') {
        *savePtr = nullptr;
        return nullptr;
    }
    char* end = cur + strCspn(cur, delim);
    if (*end != '\0') {
        *end     = '\0';
        *savePtr = end + 1;
    } else {
        *savePtr = nullptr;
    }
    return cur;
}

/// @brief Extract next delimiter-separated field from `*stringp`, preserving empty fields.
/// @param stringp Pointer to current cursor updated on return.
/// @param delim Delimiter character set.
/// @return Extracted field start, or `nullptr` when `*stringp` is null.
inline char* strSep(char** stringp, const char* delim) noexcept
{
    char* start = *stringp;
    if (start == nullptr)
        return nullptr;
    char* end = strPbrk(start, delim);
    if (end != nullptr) {
        *end     = '\0';
        *stringp = end + 1;
    } else {
        *stringp = nullptr;
    }
    return start;
}

/// @brief Internal lookup tables for version, error, and signal formatting.
namespace detail {

/// @brief Code-to-message entry for `strError` and `strSignal`.
struct CodeMessage {
    /// @brief Numeric POSIX error or signal code.
    int code { 0 };
    /// @brief Static diagnostic message.
    const char* text { nullptr };
};

/// @brief Normal state for `strVersCmp`.
inline constexpr int kVersSN = 0x0;
/// @brief Integer digit run state for `strVersCmp`.
inline constexpr int kVersSI = 0x3;
/// @brief Fractional digit run state for `strVersCmp`.
inline constexpr int kVersSF = 0x6;
/// @brief Leading-zero fractional state for `strVersCmp`.
inline constexpr int kVersSZ = 0x9;
/// @brief Direct character comparison action for `strVersCmp`.
inline constexpr int kVersCmp = 2;
/// @brief Digit-length comparison action for `strVersCmp`.
inline constexpr int kVersLen = 3;

/// @brief State transition table for `strVersCmp`.
inline constexpr uint8_t kVersNextState[]
    = { kVersSN, kVersSI, kVersSZ, kVersSN, kVersSI, kVersSI, kVersSN, kVersSF, kVersSF, kVersSN, kVersSF, kVersSZ };

/// @brief Result-action table for `strVersCmp`.
inline constexpr int8_t kVersResultType[]
    = { kVersCmp, kVersCmp, kVersCmp, kVersCmp, kVersLen, kVersCmp, kVersCmp, kVersCmp, kVersCmp, kVersCmp, -1, -1, 1,
          kVersLen, kVersLen, 1, kVersLen, kVersLen, kVersCmp, kVersCmp, kVersCmp, kVersCmp, kVersCmp, kVersCmp,
          kVersCmp, kVersCmp, kVersCmp, kVersCmp, 1, 1, -1, kVersCmp, kVersCmp, -1, kVersCmp, kVersCmp };

/// @brief Find a message by numeric code in a static lookup table.
/// @param table Lookup table base pointer.
/// @param count Number of entries in `table`.
/// @param code Target numeric code.
/// @param fallback Default string when `code` is absent.
/// @return Matching message or `fallback`.
constexpr const char* lookupCodeMessage(const CodeMessage* table, size_t count, int code, const char* fallback) noexcept
{
    for (size_t i = 0U; i < count; ++i) {
        if (table[i].code == code)
            return table[i].text;
    }
    return fallback;
}

/// @brief Static table mapping POSIX `errno` values to diagnostic strings.
inline constexpr CodeMessage kErrnoTable[] = {
    { 0, "Success" },
    { 1, "Operation not permitted" },
    { 2, "No such file or directory" },
    { 3, "No such process" },
    { 4, "Interrupted system call" },
    { 5, "Input/output error" },
    { 6, "No such device or address" },
    { 7, "Argument list too long" },
    { 8, "Exec format error" },
    { 9, "Bad file descriptor" },
    { 10, "No child processes" },
    { 11, "Resource temporarily unavailable" },
    { 12, "Cannot allocate memory" },
    { 13, "Permission denied" },
    { 14, "Bad address" },
    { 16, "Device or resource busy" },
    { 17, "File exists" },
    { 18, "Invalid cross-device link" },
    { 19, "No such device" },
    { 20, "Not a directory" },
    { 21, "Is a directory" },
    { 22, "Invalid argument" },
    { 23, "Too many open files in system" },
    { 24, "Too many open files" },
    { 25, "Inappropriate ioctl for device" },
    { 27, "File too large" },
    { 28, "No space left on device" },
    { 29, "Illegal seek" },
    { 30, "Read-only file system" },
    { 31, "Too many links" },
    { 32, "Broken pipe" },
    { 33, "Numerical argument out of domain" },
    { 34, "Numerical result out of range" },
    { 36, "File name too long" },
    { 38, "Function not implemented" },
    { 39, "Directory not empty" },
    { 40, "Too many levels of symbolic links" },
    { 42, "No message of desired type" },
    { 43, "Identifier removed" },
    { 75, "Value too large for defined data type" },
    { 84, "Invalid or incomplete multibyte or wide character" },
    { 88, "Socket operation on non-socket" },
    { 95, "Operation not supported" },
    { 97, "Address family not supported by protocol" },
    { 98, "Address already in use" },
    { 99, "Cannot assign requested address" },
    { 101, "Network is unreachable" },
    { 104, "Connection reset by peer" },
    { 106, "Transport endpoint is already connected" },
    { 107, "Transport endpoint is not connected" },
    { 110, "Connection timed out" },
    { 111, "Connection refused" },
    { 115, "Operation now in progress" },
};

} // namespace detail

/// @brief Compare version strings treating embedded digit runs numerically.
/// @param lhs Left version string.
/// @param rhs Right version string.
/// @return Negative, zero, or positive version ordering.
inline int strVersCmp(const char* lhs, const char* rhs) noexcept
{
    const auto* p1 = static_cast<const uint8_t*>(static_cast<const void*>(lhs));
    const auto* p2 = static_cast<const uint8_t*>(static_cast<const void*>(rhs));
    if (p1 == p2)
        return 0;

    uint8_t c1 = *p1++;
    uint8_t c2 = *p2++;
    int state  = detail::kVersSN + ((c1 == '0') + ((isDigit(c1) != 0) ? 1 : 0));

    int diff = static_cast<int>(c1) - static_cast<int>(c2);
    while (diff == 0) {
        if (c1 == '\0')
            return diff;
        state = detail::kVersNextState[state];
        c1    = *p1++;
        c2    = *p2++;
        state += (c1 == '0') + ((isDigit(c1) != 0) ? 1 : 0);
        diff = static_cast<int>(c1) - static_cast<int>(c2);
    }

    state = detail::kVersResultType[state * 3 + ((c2 == '0') + ((isDigit(c2) != 0) ? 1 : 0))];
    if (state == detail::kVersCmp)
        return diff;
    if (state == detail::kVersLen) {
        while ((isDigit(*p1++) != 0)) {
            if (!(isDigit(*p2++) != 0))
                return 1;
        }
        return (isDigit(*p2) != 0) ? -1 : diff;
    }
    return state;
}

/// @brief Map a positive `errno` value to a human-readable POSIX diagnostic string.
/// @param errnum Error number.
/// @return Null-terminated static error message.
inline const char* strError(int errnum) noexcept
{
    return detail::lookupCodeMessage(
        detail::kErrnoTable, sizeof(detail::kErrnoTable) / sizeof(detail::kErrnoTable[0]), errnum, "Unknown error");
}

/// @brief Map a POSIX signal number to a human-readable signal description.
/// @param sig Signal number.
/// @return Null-terminated static signal name.
inline const char* strSignal(int sig) noexcept
{
    static constexpr detail::CodeMessage kSignalTable[] = {
        { 1, "Hangup" },
        { 2, "Interrupt" },
        { 3, "Quit" },
        { 4, "Illegal instruction" },
        { 5, "Trace/breakpoint trap" },
        { 6, "Aborted" },
        { 7, "Bus error" },
        { 8, "Floating point exception" },
        { 9, "Killed" },
        { 10, "User defined signal 1" },
        { 11, "Segmentation fault" },
        { 12, "User defined signal 2" },
        { 13, "Broken pipe" },
        { 14, "Alarm clock" },
        { 15, "Terminated" },
        { 17, "Child exited" },
        { 18, "Continued" },
        { 19, "Stopped (signal)" },
        { 20, "Stopped" },
        { 21, "Stopped (tty input)" },
        { 22, "Stopped (tty output)" },
        { 23, "Urgent I/O condition" },
        { 24, "CPU time limit exceeded" },
        { 25, "File size limit exceeded" },
        { 26, "Virtual timer expired" },
        { 27, "Profiling timer expired" },
        { 28, "Window changed" },
        { 29, "I/O possible" },
        { 30, "Power failure" },
        { 31, "Bad system call" },
    };
    return detail::lookupCodeMessage(
        kSignalTable, sizeof(kSignalTable) / sizeof(kSignalTable[0]), sig, "Unknown signal");
}

/// @brief Zero `count` bytes at `dst` with volatile stores so compilers keep them.
/// @param dst Destination memory buffer.
/// @param count Number of bytes to overwrite with zero.
// misra-cpp23-exempt: MISRA-M23-020 (constexpr-cpp23) - mutates dst through volatile pointer
inline void explicitBzero(void* dst, size_t count) noexcept
{
    if ((dst == nullptr) || (count == 0U))
        return;
    auto* bytes = static_cast<volatile uint8_t*>(dst);
    for (size_t i = 0U; i < count; ++i)
        bytes[i] = 0U;
}

} // namespace victorios::libc
