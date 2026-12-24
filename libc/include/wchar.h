#ifndef _VICTORIOS_WCHAR_H
#define _VICTORIOS_WCHAR_H

#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <time.h>

#ifdef __cplusplus
extern "C" {
#endif

/// @brief Wide character integer type capable of holding `WEOF`.
typedef unsigned int wint_t;

/// @brief Wide end-of-file sentinel (`WEOF`).
#define WEOF ((wint_t) - 1)

#ifndef WCHAR_MIN
/// @brief Minimum representable value of `wchar_t`.
#define WCHAR_MIN (-0x7FFFFFFF - 1)
#endif
#ifndef WCHAR_MAX
/// @brief Maximum representable value of `wchar_t`.
#define WCHAR_MAX 0x7FFFFFFF
#endif

/// @brief Multibyte conversion shift state matching `victorios::libc::Utf8State`.
typedef struct {
    /// @brief Accumulated Unicode code point during partial decoding.
    uint32_t __codepoint;
    /// @brief Remaining continuation bytes expected.
    uint8_t __remaining;
    /// @brief Expected sequence length (`2..4`).
    uint8_t __expected;
    /// @brief Reserved alignment padding bytes.
    uint8_t __reserved[2];
} mbstate_t;

/// @brief Test whether conversion state `ps` is in initial shift state.
/// @param ps Conversion state pointer, or `NULL`.
/// @return Non-zero when in initial state, or `0`.
int mbsinit(const mbstate_t* ps);

/// @brief Decode one multibyte character from `s` into `pwc`.
/// @param pwc Output wide character pointer, or `NULL`.
/// @param s Input byte pointer, or `NULL` to reset `ps`.
/// @param n Maximum input bytes to inspect.
/// @param ps Shift state pointer, or `NULL`.
/// @return `0` for `NUL`, `1..4` bytes consumed, `(size_t)-2` incomplete, or `(size_t)-1` error.
size_t mbrtowc(wchar_t* pwc, const char* s, size_t n, mbstate_t* ps);

/// @brief Encode wide character `wc` into multibyte buffer `s`.
/// @param s Output buffer (at least `MB_CUR_MAX` bytes), or `NULL` to reset `ps`.
/// @param wc Wide character to encode.
/// @param ps Shift state pointer, or `NULL`.
/// @return Byte count written, or `(size_t)-1` on invalid code point.
size_t wcrtomb(char* s, wchar_t wc, mbstate_t* ps);

/// @brief Inspect length in bytes of the next multibyte character in `s`.
/// @param s Input byte pointer.
/// @param n Maximum input bytes to inspect.
/// @param ps Shift state pointer, or `NULL`.
/// @return `0` for `NUL`, `1..4` bytes, `(size_t)-2` incomplete, or `(size_t)-1` error.
size_t mbrlen(const char* s, size_t n, mbstate_t* ps);

/// @brief Convert multibyte string `*src` into wide buffer `dst`.
/// @param dst Destination wide buffer, or `NULL` to measure length.
/// @param src Pointer to source string pointer updated on completion.
/// @param len Maximum wide characters written to `dst`.
/// @param ps Shift state pointer, or `NULL`.
/// @return Wide character count written, or `(size_t)-1` on encoding error.
size_t mbsrtowcs(wchar_t* dst, const char** src, size_t len, mbstate_t* ps);

/// @brief Convert at most `nms` bytes from `*src` into wide buffer `dst`.
/// @param dst Destination wide buffer, or `NULL` to measure length.
/// @param src Pointer to source string pointer updated on completion.
/// @param nms Maximum source bytes to read.
/// @param len Maximum wide characters written to `dst`.
/// @param ps Shift state pointer, or `NULL`.
/// @return Wide character count written, or `(size_t)-1` on encoding error.
size_t mbsnrtowcs(wchar_t* dst, const char** src, size_t nms, size_t len, mbstate_t* ps);

/// @brief Convert wide string `*src` into multibyte buffer `dst`.
/// @param dst Destination byte buffer, or `NULL` to measure byte length.
/// @param src Pointer to source wide string pointer updated on completion.
/// @param len Maximum bytes written to `dst`.
/// @param ps Shift state pointer, or `NULL`.
/// @return Bytes written excluding `NUL`, or `(size_t)-1` on error.
size_t wcsrtombs(char* dst, const wchar_t** src, size_t len, mbstate_t* ps);

/// @brief Convert at most `nwc` wide characters from `*src` into `dst`.
/// @param dst Destination byte buffer, or `NULL` to measure byte length.
/// @param src Pointer to source wide string pointer updated on completion.
/// @param nwc Maximum wide characters to convert.
/// @param len Maximum bytes written to `dst`.
/// @param ps Shift state pointer, or `NULL`.
/// @return Bytes written excluding `NUL`, or `(size_t)-1` on error.
size_t wcsnrtombs(char* dst, const wchar_t** src, size_t nwc, size_t len, mbstate_t* ps);

/// @brief Widen single-byte character `c` in initial shift state.
/// @param c Input byte (`EOF` or `0..255`).
/// @return Wide character, or `WEOF`.
wint_t btowc(int c);

/// @brief Narrow wide character `c` to a single byte when representable.
/// @param c Input wide character (`wint_t`).
/// @return Single byte (`0..255`), or `EOF`.
int wctob(wint_t c);

/// @brief Compute display column width of wide character `wc`.
/// @param wc Wide character.
/// @return `0`, `1`, `2`, or `-1` for non-printable controls.
int wcwidth(wchar_t wc);

/// @brief Compute total display column width of up to `n` wide characters in `s`.
/// @param s Wide string pointer.
/// @param n Maximum wide characters to inspect.
/// @return Total column width, or `-1` when any character is non-printable.
int wcswidth(const wchar_t* s, size_t n);

/// @brief Compute length of null-terminated wide string `s`.
/// @param s Null-terminated wide character string.
/// @return Number of wide characters before `NUL` terminator.
size_t wcslen(const wchar_t* s);

/// @brief Compute bounded length of wide string `s` up to `maxlen` wide characters.
/// @param s Wide string pointer.
/// @param maxlen Maximum elements to inspect.
/// @return Wide character count before `NUL` or `maxlen`.
size_t wcsnlen(const wchar_t* s, size_t maxlen);

/// @brief Compare wide strings `lhs` and `rhs`.
/// @param lhs First wide string.
/// @param rhs Second wide string.
/// @return Negative, zero, or positive ordering difference.
int wcscmp(const wchar_t* lhs, const wchar_t* rhs);

/// @brief Compare at most `n` wide characters from `lhs` and `rhs`.
/// @param lhs First wide string.
/// @param rhs Second wide string.
/// @param n Maximum wide characters to compare.
/// @return Negative, zero, or positive ordering difference.
int wcsncmp(const wchar_t* lhs, const wchar_t* rhs, size_t n);

/// @brief Copy null-terminated wide string `src` into `dst`.
/// @param dst Destination wide buffer.
/// @param src Source null-terminated wide string.
/// @return `dst`.
wchar_t* wcscpy(wchar_t* dst, const wchar_t* src);

/// @brief Copy up to `n` wide characters from `src` into `dst`.
/// @param dst Destination wide buffer.
/// @param src Source wide string.
/// @param n Maximum wide characters written to `dst`.
/// @return `dst`.
wchar_t* wcsncpy(wchar_t* dst, const wchar_t* src, size_t n);

/// @brief Copy wide string `src` into `dst` and return pointer to terminating `NUL`.
/// @param dst Destination wide buffer.
/// @param src Source wide string.
/// @return Pointer to trailing `NUL` in `dst`.
wchar_t* wcpcpy(wchar_t* dst, const wchar_t* src);

/// @brief Copy up to `n` wide characters from `src` and return pointer to `NUL` or `dst + n`.
/// @param dst Destination wide buffer.
/// @param src Source wide string.
/// @param n Maximum wide characters written.
/// @return Pointer to trailing `NUL` or `dst + n`.
wchar_t* wcpncpy(wchar_t* dst, const wchar_t* src, size_t n);

/// @brief Duplicate wide string `s` onto the heap.
/// @param s Source wide string.
/// @return Heap-allocated wide copy, or `NULL`.
wchar_t* wcsdup(const wchar_t* s);

/// @brief Copy wide string `src` into `dst` of total capacity `size` with guaranteed `NUL`.
/// @param dst Destination wide buffer.
/// @param src Source wide string.
/// @param size Destination capacity in wide characters.
/// @return Total wide length of `src`.
size_t wcslcpy(wchar_t* dst, const wchar_t* src, size_t size);

/// @brief Append wide string `src` to `dst` of total capacity `size` with guaranteed `NUL`.
/// @param dst Destination wide buffer.
/// @param src Source wide string.
/// @param size Destination capacity in wide characters.
/// @return Combined intended wide string length.
size_t wcslcat(wchar_t* dst, const wchar_t* src, size_t size);

/// @brief Locate first occurrence of wide character `wc` in `s`.
/// @param s Wide string pointer.
/// @param wc Target wide character.
/// @return Matching pointer, or `NULL`.
wchar_t* wcschr(const wchar_t* s, wchar_t wc);

/// @brief Locate last occurrence of wide character `wc` in `s`.
/// @param s Wide string pointer.
/// @param wc Target wide character.
/// @return Matching pointer, or `NULL`.
wchar_t* wcsrchr(const wchar_t* s, wchar_t wc);

/// @brief Compare `n` wide characters in buffers `lhs` and `rhs`.
/// @param lhs First wide buffer.
/// @param rhs Second wide buffer.
/// @param n Wide element count.
/// @return Negative, zero, or positive ordering difference.
int wmemcmp(const wchar_t* lhs, const wchar_t* rhs, size_t n);

/// @brief Copy `n` non-overlapping wide characters from `src` to `dst`.
/// @param dst Destination wide buffer.
/// @param src Source wide buffer.
/// @param n Wide element count.
/// @return `dst`.
wchar_t* wmemcpy(wchar_t* dst, const wchar_t* src, size_t n);

/// @brief Copy `n` potentially overlapping wide characters from `src` to `dst`.
/// @param dst Destination wide buffer.
/// @param src Source wide buffer.
/// @param n Wide element count.
/// @return `dst`.
wchar_t* wmemmove(wchar_t* dst, const wchar_t* src, size_t n);

/// @brief Fill `n` wide characters at `dst` with `wc`.
/// @param dst Destination wide buffer.
/// @param wc Fill wide character.
/// @param n Wide element count.
/// @return `dst`.
wchar_t* wmemset(wchar_t* dst, wchar_t wc, size_t n);

/// @brief Search `n` wide characters at `s` for `wc`.
/// @param s Wide buffer pointer.
/// @param wc Target wide character.
/// @param n Wide element count.
/// @return Matching pointer, or `NULL`.
wchar_t* wmemchr(const wchar_t* s, wchar_t wc, size_t n);

/// @brief Format wide string output into `wcs` using `va_list` `ap`.
/// @param wcs Destination wide buffer.
/// @param maxlen Maximum wide characters including `NUL`.
/// @param format Wide format string.
/// @param ap Variadic argument list.
/// @return Wide character count written, or `-1` on truncation or error.
int vswprintf(wchar_t* wcs, size_t maxlen, const wchar_t* format, va_list ap);

/// @brief Format wide string output into `wcs`.
/// @param wcs Destination wide buffer.
/// @param maxlen Maximum wide characters including `NUL`.
/// @param format Wide format string.
/// @return Wide character count written, or `-1` on truncation or error.
int swprintf(wchar_t* wcs, size_t maxlen, const wchar_t* format, ...);

/// @brief Format broken-down time `tm` into wide buffer `wcs`.
/// @param wcs Destination wide buffer.
/// @param maxsize Maximum wide characters including `NUL`.
/// @param format Wide format string.
/// @param timeptr Input broken-down time pointer.
/// @return Wide characters written excluding `NUL`, or `0` on overflow.
size_t wcsftime(wchar_t* wcs, size_t maxsize, const wchar_t* format, const struct tm* timeptr);
/// @brief Compare two wide strings using locale collation.
/// @param a First wide string.
/// @param b Second wide string.
/// @return Sign of the collation difference.
int wcscoll(const wchar_t* a, const wchar_t* b);
/// @brief Transform a wide string for locale-aware comparison.
/// @param dest Destination buffer.
/// @param src Source wide string.
/// @param n Maximum wide characters to write.
/// @return Length of the full transformed string.
size_t wcsxfrm(wchar_t* dest, const wchar_t* src, size_t n);
/// @brief Parse a wide string to `double`.
/// @param nptr Input wide string.
/// @param endptr Optional pointer receiving the first unparsed wide character.
/// @return Parsed value.
double wcstod(const wchar_t* nptr, wchar_t** endptr);
/// @brief Parse a wide string to `float`.
/// @param nptr Input wide string.
/// @param endptr Optional pointer receiving the first unparsed wide character.
/// @return Parsed value.
float wcstof(const wchar_t* nptr, wchar_t** endptr);
/// @brief Parse a wide string to `long double`.
/// @param nptr Input wide string.
/// @param endptr Optional pointer receiving the first unparsed wide character.
/// @return Parsed value.
long double wcstold(const wchar_t* nptr, wchar_t** endptr);
/// @brief Parse a wide string to `long`.
/// @param nptr Input wide string.
/// @param endptr Optional pointer receiving the first unparsed wide character.
/// @param base Numeric radix (`0` or `2..36`).
/// @return Parsed value.
long wcstol(const wchar_t* nptr, wchar_t** endptr, int base);
/// @brief Parse a wide string to `long long`.
/// @param nptr Input wide string.
/// @param endptr Optional pointer receiving the first unparsed wide character.
/// @param base Numeric radix (`0` or `2..36`).
/// @return Parsed value.
long long wcstoll(const wchar_t* nptr, wchar_t** endptr, int base);
/// @brief Parse a wide string to `unsigned long`.
/// @param nptr Input wide string.
/// @param endptr Optional pointer receiving the first unparsed wide character.
/// @param base Numeric radix (`0` or `2..36`).
/// @return Parsed value.
unsigned long wcstoul(const wchar_t* nptr, wchar_t** endptr, int base);
/// @brief Parse a wide string to `unsigned long long`.
/// @param nptr Input wide string.
/// @param endptr Optional pointer receiving the first unparsed wide character.
/// @param base Numeric radix (`0` or `2..36`).
/// @return Parsed value.
unsigned long long wcstoull(const wchar_t* nptr, wchar_t** endptr, int base);
/// @brief Wide-character formatted output to standard output.
/// @param format Wide format string.
/// @param ... Format arguments.
/// @return Characters written, or negative on error.
int wprintf(const wchar_t* format, ...);
/// @brief Wide-character formatted input from standard input.
/// @param format Wide format string.
/// @param ... Output pointers.
/// @return Items matched, or `EOF`.
int wscanf(const wchar_t* format, ...);

/// @brief Read a wide character from a stream.
/// @param stream Input stream.
/// @return The wide character, or `WEOF`.
wint_t fgetwc(FILE* stream);
/// @brief Write a wide character to a stream.
/// @param wc Wide character.
/// @param stream Output stream.
/// @return The character written, or `WEOF`.
wint_t fputwc(wchar_t wc, FILE* stream);
/// @brief Read a wide string from a stream.
/// @param stream Input stream.
/// @param ws Output buffer.
/// @param n Maximum wide characters.
/// @return `ws`, or `NULL` on error or end of stream.
wchar_t* fgetws(wchar_t* __restrict ws, int n, FILE* __restrict stream);
/// @brief Write a wide string to a stream.
/// @param s Wide string.
/// @param stream Output stream.
/// @return Non-negative on success, or `-1`.
int fputws(const wchar_t* __restrict s, FILE* __restrict stream);
/// @brief Read a wide character from standard input.
/// @return The wide character, or `WEOF`.
wint_t getwc(FILE* stream);
/// @brief Write a wide character to standard output.
/// @param wc Wide character.
/// @return The character written, or `WEOF`.
wint_t putwc(wchar_t wc, FILE* stream);
/// @brief Push a wide character back onto a stream.
/// @param wc Wide character.
/// @param stream Input stream.
/// @return The character pushed back, or `WEOF`.
wint_t ungetwc(wint_t wc, FILE* stream);
/// @brief Get or set the orientation of a wide stream.
/// @param stream Stream to query.
/// @param mode Zero to query; non-zero to set orientation.
/// @return The orientation: positive (byte), negative (wide), or zero (unset).
int fwide(FILE* stream, int mode);
/// @brief Wide-character formatted output to a stream.
/// @param stream Output stream.
/// @param format Wide format string.
/// @param ... Format arguments.
/// @return Characters written, or negative on error.
int fwprintf(FILE* stream, const wchar_t* format, ...);
/// @brief Wide-character formatted output to a string.
/// @param s Destination buffer.
/// @param n Maximum wide characters including null.
/// @param format Wide format string.
/// @param ... Format arguments.
/// @return Characters written excluding null, or negative on error.
int swprintf(wchar_t* s, size_t n, const wchar_t* format, ...);
/// @brief Wide-character formatted input from a stream.
/// @param stream Input stream.
/// @param format Wide format string.
/// @param ... Output pointers.
/// @return Items matched, or `EOF`.
int fwscanf(FILE* stream, const wchar_t* format, ...);
/// @brief Wide-character formatted input from a string.
/// @param s Input string.
/// @param format Wide format string.
/// @param ... Output pointers.
/// @return Items matched, or `EOF`.
int swscanf(const wchar_t* s, const wchar_t* format, ...);
/// @brief Wide-character formatted input from standard input.
/// @param format Wide format string.
/// @param ... Output pointers.
/// @return Items matched, or `EOF`.
int wscanf(const wchar_t* format, ...);
/// @brief Read a wide character from standard input.
/// @return The wide character, or `WEOF`.
wint_t getwchar(void);
/// @brief Write a wide character to standard output.
/// @param wc Wide character.
/// @return The character written, or `WEOF`.
wint_t putwchar(wchar_t wc);
/// @brief Wide-character formatted output with a `va_list`.
/// @param stream Output stream.
/// @param format Wide format string.
/// @param arg Argument list.
/// @return Characters written, or negative on error.
int vfwprintf(FILE* stream, const wchar_t* format, va_list arg);
/// @brief Wide-character formatted output to a string with a `va_list`.
/// @param s Destination buffer.
/// @param n Maximum wide characters including null.
/// @param format Wide format string.
/// @param arg Argument list.
/// @return Characters written excluding null, or negative on error.
int vswprintf(wchar_t* s, size_t n, const wchar_t* format, va_list arg);
/// @brief Wide-character formatted input with a `va_list`.
/// @param stream Input stream.
/// @param format Wide format string.
/// @param arg Output pointer list.
/// @return Items matched, or `EOF`.
int vfwscanf(FILE* stream, const wchar_t* format, va_list arg);
/// @brief Wide-character formatted input from a string with a `va_list`.
/// @param s Input string.
/// @param format Wide format string.
/// @param arg Output pointer list.
/// @return Items matched, or `EOF`.
int vswscanf(const wchar_t* s, const wchar_t* format, va_list arg);
/// @brief Wide-character formatted input from standard input with a `va_list`.
/// @param format Wide format string.
/// @param arg Output pointer list.
/// @return Items matched, or `EOF`.
int vwscanf(const wchar_t* format, va_list arg);
/// @brief Wide-character formatted output to standard output with a `va_list`.
/// @param format Wide format string.
/// @param arg Argument list.
/// @return Characters written, or negative on error.
int vwprintf(const wchar_t* format, va_list arg);
/// @brief Concatenate two wide strings.
/// @param dst Destination wide string.
/// @param src Source wide string.
/// @return `dst`.
wchar_t* wcscat(wchar_t* dst, const wchar_t* src);
/// @brief Concatenate at most `n` wide characters.
/// @param dst Destination wide string.
/// @param src Source wide string.
/// @param n Maximum source characters.
/// @return `dst`.
wchar_t* wcsncat(wchar_t* dst, const wchar_t* src, size_t n);
/// @brief Length of the wide prefix without any of a set.
/// @param s Wide string.
/// @param reject Reject set.
/// @return Prefix length.
size_t wcscspn(const wchar_t* s, const wchar_t* reject);
/// @brief Length of the wide prefix within a set.
/// @param s Wide string.
/// @param accept Accept set.
/// @return Prefix length.
size_t wcsspn(const wchar_t* s, const wchar_t* accept);
/// @brief First occurrence of a wide character in a set.
/// @param s Wide string.
/// @param accept Accept set.
/// @return Pointer to the match, or `NULL`.
wchar_t* wcspbrk(const wchar_t* s, const wchar_t* accept);
/// @brief First occurrence of a wide substring.
/// @param haystack Wide string.
/// @param needle Wide substring.
/// @return Pointer to the match, or `NULL`.
wchar_t* wcsstr(const wchar_t* haystack, const wchar_t* needle);
/// @brief Tokenise a wide string.
/// @param s Wide string, or `NULL` to continue.
/// @param delim Delimiter set.
/// @param ptr Save pointer.
/// @return Next token, or `NULL`.
wchar_t* wcstok(wchar_t* s, const wchar_t* delim, wchar_t** ptr);
/// @brief Open a dynamically growing wide-character memory stream.
/// @param bufp Output buffer pointer updated on flush or close.
/// @param sizep Output wide-character count pointer.
/// @return Stream pointer, or `NULL` with `errno` set.
FILE* open_wmemstream(wchar_t** bufp, size_t* sizep);
/// @brief Copy at most `n` wide characters and return pointer to end.
/// @param dst Destination wide buffer.
/// @param src Source wide string.
/// @param n Maximum wide characters to write.
/// @return Pointer to first written null, or `dst + n`.
wchar_t* wcpncpy(wchar_t* dst, const wchar_t* src, size_t n);
/// @brief Compare two wide strings ignoring ASCII case.
/// @param a First wide string.
/// @param b Second wide string.
/// @return Negative, zero, or positive ordering value.
int wcscasecmp(const wchar_t* a, const wchar_t* b);
/// @brief Compare two wide strings ignoring case in `locale`.
/// @param a First wide string.
/// @param b Second wide string.
/// @param locale Locale handle.
/// @return Negative, zero, or positive ordering value.
int wcscasecmp_l(const wchar_t* a, const wchar_t* b, locale_t locale);
/// @brief Compare two wide strings using collation order in `locale`.
/// @param a First wide string.
/// @param b Second wide string.
/// @param locale Locale handle.
/// @return Negative, zero, or positive ordering value.
int wcscoll_l(const wchar_t* a, const wchar_t* b, locale_t locale);
/// @brief Compare up to `n` wide characters ignoring ASCII case.
/// @param a First wide string.
/// @param b Second wide string.
/// @param n Maximum wide characters to compare.
/// @return Negative, zero, or positive ordering value.
int wcsncasecmp(const wchar_t* a, const wchar_t* b, size_t n);
/// @brief Compare up to `n` wide characters ignoring case in `locale`.
/// @param a First wide string.
/// @param b Second wide string.
/// @param n Maximum wide characters to compare.
/// @param locale Locale handle.
/// @return Negative, zero, or positive ordering value.
int wcsncasecmp_l(const wchar_t* a, const wchar_t* b, size_t n, locale_t locale);
/// @brief Transform `src` for collation in `locale` into `dst`.
/// @param dst Destination wide buffer.
/// @param src Source wide string.
/// @param n Maximum wide characters to store.
/// @param locale Locale handle.
/// @return Length of the transformed wide string.
size_t wcsxfrm_l(wchar_t* dst, const wchar_t* src, size_t n, locale_t locale);
#ifdef __cplusplus
}
#endif

#endif
