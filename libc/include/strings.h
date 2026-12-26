#ifndef _VICTORIOS_STRINGS_H
#define _VICTORIOS_STRINGS_H

#include <features.h>
#include <locale.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/// @brief Compare two strings ignoring ASCII case.
/// @param lhs Left string.
/// @param rhs Right string.
/// @return Negative, zero, or positive case-folded difference.
int strcasecmp(const char* lhs, const char* rhs);

/// @brief Compare at most `count` bytes ignoring ASCII case.
/// @param lhs Left string.
/// @param rhs Right string.
/// @param count Maximum bytes to compare.
/// @return Negative, zero, or positive case-folded difference.
int strncasecmp(const char* lhs, const char* rhs, size_t count);

/// @brief Find 1-based index of the least significant set bit in `value`.
/// @param value Input integer.
/// @return Bit position (`1..32`), or `0` when `value == 0`.
int ffs(int value);

#ifdef _VICTORIOS_LEGACY_ISSUE7
/// @brief Zero `count` bytes at `dst`.
/// @param dst Destination memory buffer.
/// @param count Byte count to zero.
void bzero(void* dst, size_t count);

/// @brief Compare `count` bytes of `lhs` and `rhs`.
/// @param lhs Left buffer.
/// @param rhs Right buffer.
/// @param count Number of bytes to compare.
/// @return Zero if equal, non-zero if different.
int bcmp(const void* lhs, const void* rhs, size_t count);
#endif

/// @brief Locale-aware case-insensitive compare.
/// @param a First string.
/// @param b Second string.
/// @param locale Locale object from `newlocale`.
/// @return Sign of the comparison.
int strcasecmp_l(const char* a, const char* b, locale_t locale);
/// @brief Locale-aware bounded case-insensitive compare.
/// @param a First string.
/// @param b Second string.
/// @param n Maximum bytes to compare.
/// @param locale Locale object from `newlocale`.
/// @return Sign of the comparison.
int strncasecmp_l(const char* a, const char* b, size_t n, locale_t locale);
#ifdef __cplusplus
}
#endif

#endif
