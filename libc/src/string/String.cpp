#ifndef _DEFAULT_SOURCE
#define _DEFAULT_SOURCE 1
#endif
#include "victorios/libc/StringOps.hpp"

#include <ctype.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

namespace {

/// @brief Static cursor used by non-reentrant `strtok`.
char* g_strtokCursor = nullptr;

} // namespace

/// @brief Copy `count` non-overlapping bytes from `src` to `dst` and return end pointer.
/// @param dst Destination memory buffer.
/// @param src Source memory buffer.
/// @param count Number of bytes to copy.
/// @return Pointer immediately past last copied byte in `dst`.
/// @satisfies POSIX-2024-STR-001-17
extern "C" void* mempcpy(void* dst, const void* src, size_t count)
{
    (void)victorios::libc::memCpy(dst, src, count);
    return static_cast<char*>(dst) + count;
}

/// @brief Test whether `ch` is an alphanumeric character.
/// @param ch Unsigned character value or `EOF`.
/// @return Non-zero when alphanumeric.
/// @satisfies POSIX-2024-STR-001-17
extern "C" int isalnum(int ch)
{
    return victorios::libc::isAlnum(ch);
}

/// @brief Test whether `ch` is an alphabetic character.
/// @param ch Unsigned character value or `EOF`.
/// @return Non-zero when alphabetic.
/// @satisfies POSIX-2024-STR-001-17
extern "C" int isalpha(int ch)
{
    return victorios::libc::isAlpha(ch);
}

/// @brief Test whether `ch` fits in 7-bit ASCII.
/// @param ch Integer character code.
/// @return Non-zero when 7-bit ASCII.
/// @satisfies POSIX-2024-STR-001-17
extern "C" int isascii(int ch)
{
    return victorios::libc::isAscii(ch);
}

/// @brief Test whether `ch` is a blank character.
/// @param ch Unsigned character value or `EOF`.
/// @return Non-zero when blank.
/// @satisfies POSIX-2024-STR-001-17
extern "C" int isblank(int ch)
{
    return victorios::libc::isBlank(ch);
}

/// @brief Test whether `ch` is a control character.
/// @param ch Unsigned character value or `EOF`.
/// @return Non-zero when control character.
/// @satisfies POSIX-2024-STR-001-17
extern "C" int iscntrl(int ch)
{
    return victorios::libc::isCntrl(ch);
}

/// @brief Test whether `ch` is a decimal digit.
/// @param ch Unsigned character value or `EOF`.
/// @return Non-zero when decimal digit.
/// @satisfies POSIX-2024-STR-001-17
extern "C" int isdigit(int ch)
{
    return victorios::libc::isDigit(ch);
}

/// @brief Test whether `ch` is a printable non-space character.
/// @param ch Unsigned character value or `EOF`.
/// @return Non-zero when graphic.
/// @satisfies POSIX-2024-STR-001-17
extern "C" int isgraph(int ch)
{
    return victorios::libc::isGraph(ch);
}

/// @brief Test whether `ch` is a lowercase letter.
/// @param ch Unsigned character value or `EOF`.
/// @return Non-zero when lowercase.
/// @satisfies POSIX-2024-STR-001-17
extern "C" int islower(int ch)
{
    return victorios::libc::isLower(ch);
}

/// @brief Test whether `ch` is a printable character.
/// @param ch Unsigned character value or `EOF`.
/// @return Non-zero when printable.
/// @satisfies POSIX-2024-STR-001-17
extern "C" int isprint(int ch)
{
    return victorios::libc::isPrint(ch);
}

/// @brief Test whether `ch` is a punctuation character.
/// @param ch Unsigned character value or `EOF`.
/// @return Non-zero when punctuation.
/// @satisfies POSIX-2024-STR-001-68
extern "C" int ispunct(int ch)
{
    return victorios::libc::isPunct(ch);
}

/// @brief Test whether `ch` is a whitespace character.
/// @param ch Unsigned character value or `EOF`.
/// @return Non-zero when whitespace.
/// @satisfies POSIX-2024-STR-001-68
extern "C" int isspace(int ch)
{
    return victorios::libc::isSpace(ch);
}

/// @brief Test whether `ch` is an uppercase letter.
/// @param ch Unsigned character value or `EOF`.
/// @return Non-zero when uppercase.
/// @satisfies POSIX-2024-STR-001-68
extern "C" int isupper(int ch)
{
    return victorios::libc::isUpper(ch);
}

/// @brief Test whether `ch` is a hexadecimal digit.
/// @param ch Unsigned character value or `EOF`.
/// @return Non-zero when hex digit.
/// @satisfies POSIX-2024-STR-001-68
extern "C" int isxdigit(int ch)
{
    return victorios::libc::isXdigit(ch);
}

/// @brief Convert uppercase letter `ch` to lowercase.
/// @param ch Input character code.
/// @return Lowercase character or `ch`.
/// @satisfies POSIX-2024-STR-001-68
extern "C" int tolower(int ch)
{
    return victorios::libc::toLower(ch);
}

/// @brief Convert lowercase letter `ch` to uppercase.
/// @param ch Input character code.
/// @return Uppercase character or `ch`.
/// @satisfies POSIX-2024-STR-001-68
extern "C" int toupper(int ch)
{
    return victorios::libc::toUpper(ch);
}

/// @cond libc_builtins
/// @brief Copy `count` non-overlapping bytes from `src` to `dst`.
/// @param dst Destination memory buffer.
/// @param src Source memory buffer.
/// @param count Number of bytes to copy.
/// @return Original `dst` pointer.
extern "C" void* memcpy(void* dst, const void* src, size_t count)
{
#if defined(__x86_64__) && defined(__SSE2__)
    if (count >= 64U) {
        /// @brief 16-byte vector type for `SSE2` bulk memory copies.
        using Vec16 = uint8_t __attribute__((__vector_size__(16)));
        /// @brief Packed wrapper guaranteeing unaligned `movups`/`movdqu` codegen.
        struct __attribute__((packed)) UnalignedVec16 {
            /// @brief Wrapped 16-byte vector payload.
            Vec16 v;
        };
        auto* __restrict__ d       = static_cast<uint8_t*>(dst);
        const auto* __restrict__ s = static_cast<const uint8_t*>(src);
        size_t rem                 = count;
        while (rem >= 64U) {
            const Vec16 v0 = static_cast<const UnalignedVec16*>(static_cast<const void*>(s))->v;
            const Vec16 v1 = static_cast<const UnalignedVec16*>(static_cast<const void*>(s + 16U))->v;
            const Vec16 v2 = static_cast<const UnalignedVec16*>(static_cast<const void*>(s + 32U))->v;
            const Vec16 v3 = static_cast<const UnalignedVec16*>(static_cast<const void*>(s + 48U))->v;
            static_cast<UnalignedVec16*>(static_cast<void*>(d))->v       = v0;
            static_cast<UnalignedVec16*>(static_cast<void*>(d + 16U))->v = v1;
            static_cast<UnalignedVec16*>(static_cast<void*>(d + 32U))->v = v2;
            static_cast<UnalignedVec16*>(static_cast<void*>(d + 48U))->v = v3;
            d += 64U;
            s += 64U;
            rem -= 64U;
        }
        if (rem > 0U)
            (void)victorios::libc::memCpy(d, s, rem);
        return dst;
    }
#endif
    return victorios::libc::memCpy(dst, src, count);
}

/// @brief Copy `count` potentially overlapping bytes from `src` to `dst`.
/// @param dst Destination memory buffer.
/// @param src Source memory buffer.
/// @param count Number of bytes to copy.
/// @return Original `dst` pointer.
extern "C" void* memmove(void* dst, const void* src, size_t count)
{
    return victorios::libc::memMove(dst, src, count);
}

/// @brief Fill `count` bytes of `dst` with low byte `value`.
/// @param dst Destination memory buffer.
/// @param value Fill byte value.
/// @param count Number of bytes to fill.
/// @return Original `dst` pointer.
extern "C" void* memset(void* dst, int value, size_t count)
{
    return victorios::libc::memSet(dst, value, count);
}

/// @brief Compare `count` bytes of `lhs` and `rhs`.
/// @param lhs Left memory buffer.
/// @param rhs Right memory buffer.
/// @param count Number of bytes to compare.
/// @return Negative, zero, or positive signed difference.
extern "C" int memcmp(const void* lhs, const void* rhs, size_t count)
{
    return victorios::libc::memCmp(lhs, rhs, count);
}
/// @endcond

/// @brief Locate byte `ch` in the first `count` bytes of `ptr`.
/// @param ptr Memory buffer.
/// @param ch Target byte value.
/// @param count Number of bytes to scan.
/// @return Pointer to matching byte, or `NULL`.
/// @satisfies POSIX-2024-STR-001-68
extern "C" void* memchr(const void* ptr, int ch, size_t count)
{
    return victorios::libc::memChr(ptr, ch, count);
}

/// @brief Locate the last occurrence of byte `ch` in `count` bytes of `ptr`.
/// @param ptr Memory buffer.
/// @param ch Target byte value.
/// @param count Number of bytes to scan.
/// @return Pointer to matching byte, or `NULL`.
/// @satisfies POSIX-2024-STR-001-68
extern "C" void* memrchr(const void* ptr, int ch, size_t count)
{
    return victorios::libc::memRchr(ptr, ch, count);
}

/// @brief Compute length of null-terminated string `str`.
/// @param str Input string.
/// @return Byte count excluding null terminator.
/// @satisfies POSIX-2024-STR-001-68
extern "C" size_t strlen(const char* str)
{
    return victorios::libc::strLen(str);
}

/// @brief Compute bounded length of `str` up to `maxlen`.
/// @param str Input string.
/// @param maxlen Maximum bytes to scan.
/// @return Length before null terminator or `maxlen`.
/// @satisfies POSIX-2024-STR-001-68
extern "C" size_t strnlen(const char* str, size_t maxlen)
{
    return victorios::libc::strNlen(str, maxlen);
}

/// @brief Copy null-terminated `src` into `dst`.
/// @param dst Destination buffer.
/// @param src Source string.
/// @return Original `dst` pointer.
/// @satisfies POSIX-2024-STR-001-69
// misra-cpp23-exempt: MISRA-M23-009 (std-byteswap-unreachable) - POSIX C library implementation
extern "C" char* strcpy(char* dst, const char* src) // sec-allow: POSIX.1-2024 standard libc declaration/definition
{
    return victorios::libc::strCpy(dst, src);
}

/// @brief Copy up to `count` bytes from `src` into `dst`.
/// @param dst Destination buffer.
/// @param src Source string.
/// @param count Destination capacity.
/// @return Original `dst` pointer.
/// @satisfies POSIX-2024-STR-001-69
extern "C" char* strncpy(char* dst, const char* src, size_t count)
{
    return victorios::libc::strNcpy(dst, src, count);
}

/// @brief Copy `src` into `dst` and return pointer to null terminator.
/// @param dst Destination buffer.
/// @param src Source string.
/// @return Pointer to terminating null byte.
/// @satisfies POSIX-2024-STR-001-69
extern "C" char* stpcpy(char* dst, const char* src)
{
    return victorios::libc::stpCpy(dst, src);
}

/// @brief Copy up to `count` bytes from `src` into `dst` and return end pointer.
/// @param dst Destination buffer.
/// @param src Source string.
/// @param count Destination capacity.
/// @return Pointer to null terminator or `dst + count`.
/// @satisfies POSIX-2024-STR-001-69
extern "C" char* stpncpy(char* dst, const char* src, size_t count)
{
    return victorios::libc::stpNcpy(dst, src, count);
}

/// @brief Append `src` to `dst`.
/// @param dst Destination string buffer.
/// @param src Source string.
/// @return Original `dst` pointer.
/// @satisfies POSIX-2024-STR-001-69
// misra-cpp23-exempt: MISRA-M23-009 (std-byteswap-unreachable) - POSIX C library implementation
extern "C" char* strcat(char* dst, const char* src) // sec-allow: POSIX.1-2024 standard libc declaration/definition
{
    return victorios::libc::strCat(dst, src);
}

/// @brief Append up to `count` bytes of `src` to `dst`.
/// @param dst Destination string buffer.
/// @param src Source string.
/// @param count Maximum bytes to append.
/// @return Original `dst` pointer.
/// @satisfies POSIX-2024-STR-001-69
extern "C" char* strncat(char* dst, const char* src, size_t count)
{
    return victorios::libc::strNcat(dst, src, count);
}

/// @brief Compare two null-terminated strings.
/// @param lhs Left string.
/// @param rhs Right string.
/// @return Negative, zero, or positive difference.
/// @satisfies POSIX-2024-STR-001-69
extern "C" int strcmp(const char* lhs, const char* rhs)
{
    return victorios::libc::strCmp(lhs, rhs);
}

/// @brief Compare up to `count` bytes of two strings.
/// @param lhs Left string.
/// @param rhs Right string.
/// @param count Maximum bytes to compare.
/// @return Negative, zero, or positive difference.
/// @satisfies POSIX-2024-STR-001-69
extern "C" int strncmp(const char* lhs, const char* rhs, size_t count)
{
    return victorios::libc::strNcmp(lhs, rhs, count);
}

/// @brief Compare two strings ignoring ASCII case.
/// @param lhs Left string.
/// @param rhs Right string.
/// @return Negative, zero, or positive difference.
/// @satisfies POSIX-2024-STR-001-69
extern "C" int strcasecmp(const char* lhs, const char* rhs)
{
    return victorios::libc::strCaseCmp(lhs, rhs);
}

/// @brief Compare up to `count` bytes ignoring ASCII case.
/// @param lhs Left string.
/// @param rhs Right string.
/// @param count Maximum bytes to compare.
/// @return Negative, zero, or positive difference.
/// @satisfies POSIX-2024-STR-001-69
extern "C" int strncasecmp(const char* lhs, const char* rhs, size_t count)
{
    return victorios::libc::strNcaseCmp(lhs, rhs, count);
}

/// @brief Locate first occurrence of character `ch` in `str`.
/// @param str Input string.
/// @param ch Target character.
/// @return Pointer to match or `NULL`.
/// @satisfies POSIX-2024-STR-001-70
extern "C" char* strchr(const char* str, int ch)
{
    return victorios::libc::strChr(str, ch);
}

/// @brief Locate last occurrence of character `ch` in `str`.
/// @param str Input string.
/// @param ch Target character.
/// @return Pointer to match or `NULL`.
/// @satisfies POSIX-2024-STR-001-70
extern "C" char* strrchr(const char* str, int ch)
{
    return victorios::libc::strRchr(str, ch);
}

/// @brief Locate `ch` in `str` or return pointer to null terminator.
/// @param str Input string.
/// @param ch Target character.
/// @return Pointer to match or terminating null byte.
/// @satisfies POSIX-2024-STR-001-70
extern "C" char* strchrnul(const char* str, int ch)
{
    return victorios::libc::strChrNul(str, ch);
}

/// @brief Locate first occurrence of `needle` in `haystack`.
/// @param haystack String to search.
/// @param needle Substring to locate.
/// @return Pointer to match start, or `NULL`.
/// @satisfies POSIX-2024-STR-001-70
extern "C" char* strstr(const char* haystack, const char* needle)
{
    return victorios::libc::strStr(haystack, needle);
}

/// @brief Locate first case-insensitive occurrence of `needle` in `haystack`.
/// @param haystack String to search.
/// @param needle Substring to locate.
/// @return Pointer to match start, or `NULL`.
/// @satisfies POSIX-2024-STR-001-70
extern "C" char* strcasestr(const char* haystack, const char* needle)
{
    return victorios::libc::strCaseStr(haystack, needle);
}

/// @brief Locate first byte in `str` present in `accept`.
/// @param str Input string.
/// @param accept Accepted byte set.
/// @return Pointer to matched byte, or `NULL`.
/// @satisfies POSIX-2024-STR-001-70
extern "C" char* strpbrk(const char* str, const char* accept)
{
    return victorios::libc::strPbrk(str, accept);
}

/// @brief Compute prefix length consisting only of bytes in `accept`.
/// @param str Input string.
/// @param accept Accepted byte set.
/// @return Prefix byte length.
/// @satisfies POSIX-2024-STR-001-70
extern "C" size_t strspn(const char* str, const char* accept)
{
    return victorios::libc::strSpn(str, accept);
}

/// @brief Compute prefix length containing zero bytes from `reject`.
/// @param str Input string.
/// @param reject Rejected byte set.
/// @return Prefix byte length.
/// @satisfies POSIX-2024-STR-001-70
extern "C" size_t strcspn(const char* str, const char* reject)
{
    return victorios::libc::strCspn(str, reject);
}

/// @brief Split string into tokens reentrantly.
/// @param str Input string or `NULL` to resume.
/// @param delim Delimiter byte set.
/// @param saveptr Caller cursor pointer.
/// @return Next token pointer, or `NULL`.
/// @satisfies POSIX-2024-STR-001-70
extern "C" char* strtok_r(char* str, const char* delim, char** saveptr)
{
    return victorios::libc::strTokR(str, delim, saveptr);
}

/// @brief Split string into tokens using static internal state.
/// @param str Input string or `NULL` to resume.
/// @param delim Delimiter byte set.
/// @return Next token pointer, or `NULL`.
/// @satisfies POSIX-2024-STR-001-70
extern "C" char* strtok(char* str, const char* delim)
{
    return victorios::libc::strTokR(str, delim, &g_strtokCursor);
}

/// @brief Extract delimiter-separated field from `*stringp`.
/// @param stringp Pointer to cursor string.
/// @param delim Delimiter byte set.
/// @return Extracted field start, or `NULL`.
/// @satisfies POSIX-2024-STR-001-71
extern "C" char* strsep(char** stringp, const char* delim)
{
    return victorios::libc::strSep(stringp, delim);
}

/// @brief Compare version strings treating embedded numbers numerically.
/// @param lhs Left version string.
/// @param rhs Right version string.
/// @return Negative, zero, or positive version ordering.
/// @satisfies POSIX-2024-STR-001-71
extern "C" int strverscmp(const char* lhs, const char* rhs)
{
    return victorios::libc::strVersCmp(lhs, rhs);
}

/// @brief Duplicate `str` into newly allocated heap storage.
/// @param str Input null-terminated string.
/// @return Heap-allocated copy, or `NULL`.
/// @satisfies POSIX-2024-STR-001-71
extern "C" char* strdup(const char* str)
{
    const size_t len = victorios::libc::strLen(str);
    // misra-cpp23-exempt: MISRA-M23-004 (std-byteswap-unreachable) - POSIX C library implementation
    auto* copy = static_cast<char*>(malloc(len + 1U));
    if (copy == nullptr)
        return nullptr;
    (void)victorios::libc::memCpy(copy, str, len + 1U);
    return copy;
}

/// @brief Duplicate at most `maxlen` bytes of `str` into heap storage.
/// @param str Input string.
/// @param maxlen Maximum source bytes to copy.
/// @return Null-terminated heap copy, or `NULL`.
/// @satisfies POSIX-2024-STR-001-71
extern "C" char* strndup(const char* str, size_t maxlen)
{
    const size_t len = victorios::libc::strNlen(str, maxlen);
    // misra-cpp23-exempt: MISRA-M23-004 (std-byteswap-unreachable) - POSIX C library implementation
    auto* copy = static_cast<char*>(malloc(len + 1U));
    if (copy == nullptr)
        return nullptr;
    (void)victorios::libc::memCpy(copy, str, len);
    copy[len] = '\0';
    return copy;
}

/// @brief Return human-readable diagnostic string for `errnum`.
/// @param errnum Positive `errno` value.
/// @return Static null-terminated error description.
/// @satisfies POSIX-2024-STR-001-71
extern "C" char* strerror(int errnum)
{
    return victorios::libc::unconstChar(victorios::libc::strError(errnum));
}

/// @brief Copy a string with truncation to a fixed-size buffer.
/// @param dst Destination buffer.
/// @param src Source string.
/// @param size Destination buffer size.
/// @return Length of `src`.
/// @satisfies POSIX-2024-STR-001-71
extern "C" size_t strlcpy(char* dst, const char* src, size_t size)
{
    const size_t srcLen = victorios::libc::strLen(src != nullptr ? src : "");
    if (dst != nullptr && size > 0U) {
        const size_t copyLen = srcLen < size - 1U ? srcLen : size - 1U;
        for (size_t i = 0U; i < copyLen; ++i)
            dst[i] = src[i];
        dst[copyLen] = '\0';
    }
    return srcLen;
}

/// @brief Concatenate a string with truncation to a fixed-size buffer.
/// @param dst Destination buffer.
/// @param src Source string.
/// @param size Destination buffer size.
/// @return Total length of `dst` plus `src`.
/// @satisfies POSIX-2024-STR-001-71
extern "C" size_t strlcat(char* dst, const char* src, size_t size)
{
    const size_t srcLen = victorios::libc::strLen(src != nullptr ? src : "");
    if (dst == nullptr || size == 0U)
        return srcLen;
    const size_t dstLen = victorios::libc::strNlen(dst, size);
    if (dstLen == size)
        return size + srcLen;
    const size_t room    = size - dstLen - 1U;
    const size_t copyLen = srcLen < room ? srcLen : room;
    for (size_t i = 0U; i < copyLen; ++i)
        dst[dstLen + i] = src[i];
    dst[dstLen + copyLen] = '\0';
    return dstLen + srcLen;
}

/// @brief Find a byte substring in a buffer.
/// @param haystack Buffer to search.
/// @param haystacklen Buffer length in bytes.
/// @param needle Substring to find.
/// @param needlelen Substring length in bytes.
/// @return Pointer to the first match, or `NULL`.
/// @satisfies POSIX-2024-STR-001-71
extern "C" void* memmem(const void* haystack, size_t haystacklen, const void* needle, size_t needlelen)
{
    if (needlelen == 0U)
        return victorios::libc::unconstByte(static_cast<const uint8_t*>(haystack));
    if (haystack == nullptr || needle == nullptr || needlelen > haystacklen)
        return nullptr;
    const auto* h = static_cast<const uint8_t*>(haystack);
    const auto* n = static_cast<const uint8_t*>(needle);
    for (size_t i = 0U; i + needlelen <= haystacklen; ++i) {
        bool match = true;
        for (size_t j = 0U; j < needlelen; ++j) {
            if (h[i + j] != n[j]) {
                match = false;
                break;
            }
        }
        if (match)
            return victorios::libc::unconstByte(h + i);
    }
    return nullptr;
}

/// @brief Return human-readable description for signal `sig`.
/// @param sig Signal number.
/// @return Static null-terminated signal name.
/// @satisfies POSIX-2024-STR-001-71
extern "C" char* strsignal(int sig)
{
    return victorios::libc::unconstChar(victorios::libc::strSignal(sig));
}

/// @brief Find 1-based index of the least significant set bit in `value`.
/// @param value Input integer.
/// @return Bit position (`1..32`), or `0` when `value == 0`.
/// @satisfies POSIX-2024-STR-001-71
extern "C" int ffs(int value)
{
    if (value == 0)
        return 0;
    return __builtin_ctz(static_cast<unsigned int>(value)) + 1;
}

/// @brief Zero `count` bytes at `dst`.
/// @param dst Destination memory buffer.
/// @param count Byte count to zero.
/// @satisfies POSIX-2024-STR-001-72
extern "C" void bzero(void* dst, size_t count)
{
    (void)victorios::libc::memSet(dst, 0, count);
}

/// @brief Zero `count` bytes without compiler dead-store elimination.
/// @param dst Destination memory buffer.
/// @param count Byte count to zero.
/// @satisfies POSIX-2024-STR-001-72
extern "C" void explicit_bzero(void* dst, size_t count)
{
    victorios::libc::explicitBzero(dst, count);
}

/// @brief Compare `count` bytes of `lhs` and `rhs`.
/// @param lhs Left buffer.
/// @param rhs Right buffer.
/// @param count Number of bytes to compare.
/// @return Zero if equal, non-zero if different.
/// @satisfies POSIX-2024-STR-001-72
extern "C" int bcmp(const void* lhs, const void* rhs, size_t count)
{
    return victorios::libc::memCmp(lhs, rhs, count);
}
