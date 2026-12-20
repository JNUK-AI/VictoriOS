#ifndef _VICTORIOS_UCHAR_H
#define _VICTORIOS_UCHAR_H

#include <stddef.h>
#include <stdint.h>
#include <wchar.h>

#ifdef __cplusplus
extern "C" {
#endif

#ifndef __cplusplus
/// @brief Unsigned 16-bit UTF-16 code unit type (`ISO` C11/C17).
typedef uint_least16_t char16_t;
/// @brief Unsigned 32-bit UTF-32 code unit type (`ISO` C11/C17).
typedef uint_least32_t char32_t;
#endif

/// @brief Convert a multibyte sequence to a UTF-16 `char16_t` code unit.
/// @param pc16 Output UTF-16 unit pointer.
/// @param s Input multibyte string.
/// @param n Maximum bytes to inspect.
/// @param ps Conversion state.
/// @return Bytes consumed, `0`, or `(size_t)-1`/`-2`/`-3`.
size_t mbrtoc16(char16_t* pc16, const char* s, size_t n, mbstate_t* ps);

/// @brief Convert a UTF-16 `char16_t` code unit to a multibyte sequence.
/// @param s Output byte buffer.
/// @param c16 Input UTF-16 unit.
/// @param ps Conversion state.
/// @return Bytes written, or `(size_t)-1` on error.
size_t c16rtomb(char* s, char16_t c16, mbstate_t* ps);

/// @brief Convert a multibyte sequence to a UTF-32 `char32_t` code unit.
/// @param pc32 Output UTF-32 unit pointer.
/// @param s Input multibyte string.
/// @param n Maximum bytes to inspect.
/// @param ps Conversion state.
/// @return Bytes consumed, `0`, or `(size_t)-1`/`-2`.
size_t mbrtoc32(char32_t* pc32, const char* s, size_t n, mbstate_t* ps);

/// @brief Convert a UTF-32 `char32_t` code unit to a multibyte sequence.
/// @param s Output byte buffer.
/// @param c32 Input UTF-32 unit.
/// @param ps Conversion state.
/// @return Bytes written, or `(size_t)-1` on error.
size_t c32rtomb(char* s, char32_t c32, mbstate_t* ps);

#ifdef __cplusplus
}
#endif

#endif
