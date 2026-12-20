#ifndef _VICTORIOS_MONETARY_H
#define _VICTORIOS_MONETARY_H

#include <locale.h>
#include <stddef.h>
#include <sys/types.h>

#ifdef __cplusplus
extern "C" {
#endif

/// @brief Format a monetary value per the current locale into `s`.
/// @param s Destination buffer.
/// @param max Maximum bytes to write.
/// @param format `printf`-style format with `%n` (local) or `%i` (international).
/// @param ... Monetary value as `double` argument.
/// @return Bytes written excluding null terminator, or `-1`.
ssize_t strfmon(char* s, size_t max, const char* format, ...);

/// @brief Format a monetary value per the given locale.
/// @param s Destination buffer.
/// @param max Maximum bytes to write.
/// @param locale Locale object from `newlocale`.
/// @param format `printf`-style format with `%n` or `%i`.
/// @param ... Monetary value as `double` argument.
/// @return Bytes written excluding null terminator, or `-1`.
ssize_t strfmon_l(char* s, size_t max, locale_t locale, const char* format, ...);

#ifdef __cplusplus
}
#endif

#endif
