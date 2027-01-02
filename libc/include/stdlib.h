#ifndef _VICTORIOS_STDLIB_H
#define _VICTORIOS_STDLIB_H

#include <alloca.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/// @brief Standard process exit code indicating success.
#define EXIT_SUCCESS 0
/// @brief Standard process exit code indicating failure.
#define EXIT_FAILURE 1
/// @brief Maximum value returned by `rand()`.
#define RAND_MAX 0x7FFFFFFF

#ifndef NULL
#ifdef __cplusplus
/// @brief Null pointer constant.
#define NULL 0L
#else
/// @brief Null pointer constant.
#define NULL ((void*)0)
#endif
#endif

/// @brief Quotient and remainder structure returned by `div`.
typedef struct {
    /// @brief Integer division quotient.
    int quot;
    /// @brief Integer division remainder.
    int rem;
} div_t;

/// @brief Quotient and remainder structure returned by `ldiv`.
typedef struct {
    /// @brief Long integer division quotient.
    long quot;
    /// @brief Long integer division remainder.
    long rem;
} ldiv_t;

/// @brief Quotient and remainder structure returned by `lldiv`.
typedef struct {
    /// @brief Long long integer division quotient.
    long long quot;
    /// @brief Long long integer division remainder.
    long long rem;
} lldiv_t;

/// @brief Run registered exit handlers and stop the calling process cleanly.
/// @param status Process exit status code.
[[noreturn]] void exit(int status);

/// @brief Stop the calling process immediately without running `atexit` handlers.
/// @param status Process exit status code.
[[noreturn]] void _Exit(int status);

/// @brief Stop the calling process abnormally with signal `SIGABRT` exit status.
[[noreturn]] void abort(void);

/// @brief Register a zero-argument function called at normal process exit.
/// @param func Callback function pointer.
/// @return Zero on success, or non-zero on registration failure.
int atexit(void (*func)(void));

/// @brief Allocate `size` bytes of uninitialized heap storage.
/// @param size Byte count to allocate.
/// @return Allocated pointer, or `NULL`.
void* malloc(size_t size);

/// @brief Allocate zero-initialised storage for `nmemb` items of `size` bytes.
/// @param nmemb Element count.
/// @param size Byte size per element.
/// @return Zeroed pointer, or `NULL`.
void* calloc(size_t nmemb, size_t size);

/// @brief Resize an allocated heap block to `size` bytes.
/// @param ptr Existing heap pointer, or `NULL`.
/// @param size Requested new byte size.
/// @return Resized pointer, or `NULL`.
void* realloc(void* ptr, size_t size);

/// @brief Release a previously allocated heap pointer.
/// @param ptr Heap pointer to free.
void free(void* ptr);

/// @brief Allocate `size` bytes aligned to `alignment`.
/// @param memptr Output pointer receiving allocated address.
/// @param alignment Power-of-two alignment at least `sizeof(void*)`.
/// @param size Requested byte count.
/// @return Zero on success, or positive `errno`.
int posix_memalign(void** memptr, size_t alignment, size_t size);

/// @brief Allocate `size` bytes aligned to `alignment`.
/// @param alignment Power-of-two alignment.
/// @param size Requested byte count.
/// @return Aligned pointer, or `NULL`.
void* aligned_alloc(size_t alignment, size_t size);

/// @brief Resize an array allocation with multiplication overflow checking.
/// @param ptr Existing allocation pointer, or `NULL`.
/// @param nmemb Element count.
/// @param size Byte size of each element.
/// @return Resized allocation pointer, or `NULL` with `errno` set.
void* reallocarray(void* ptr, size_t nmemb, size_t size);

/// @brief Sort `nmemb` elements with an opaque caller context pointer.
/// @param base Array base pointer.
/// @param nmemb Element count.
/// @param size Byte size of each element.
/// @param compar Comparison callback receiving `arg`.
/// @param arg Opaque caller context pointer.
void qsort_r(void* base, size_t nmemb, size_t size, int (*compar)(const void*, const void*, void*), void* arg);

/// @brief Register a callback executed by `quick_exit`.
/// @param func Callback function.
/// @return Zero on success, or non-zero when full.
int at_quick_exit(void (*func)(void));

/// @brief Stop the process after invoking `at_quick_exit` handlers.
/// @param status Exit status code.
[[noreturn]] void quick_exit(int status);

/// @brief Create a unique temporary file with open flags `flags`.
/// @param tmpl Mutable path template ending in `"XXXXXX"`.
/// @param flags Extra open flags (`O_CLOEXEC`, `O_CLOFORK`, `O_APPEND`).
/// @return Open file descriptor, or `-1` on failure.
int mkostemp(char* tmpl, int flags);

/// @brief Convert string `nptr` to `long`.
/// @param nptr Input numeric string.
/// @param endptr Optional pointer receiving first unparsed byte.
/// @param base Numeric radix (`0` or `2..36`).
/// @return Parsed `long` integer.
long strtol(const char* nptr, char** endptr, int base);

/// @brief Convert string `nptr` to `long long`.
/// @param nptr Input numeric string.
/// @param endptr Optional pointer receiving first unparsed byte.
/// @param base Numeric radix (`0` or `2..36`).
/// @return Parsed `long long` integer.
long long strtoll(const char* nptr, char** endptr, int base);

/// @brief Convert string `nptr` to `unsigned long`.
/// @param nptr Input numeric string.
/// @param endptr Optional pointer receiving first unparsed byte.
/// @param base Numeric radix (`0` or `2..36`).
/// @return Parsed `unsigned long` integer.
unsigned long strtoul(const char* nptr, char** endptr, int base);

/// @brief Convert string `nptr` to `unsigned long long`.
/// @param nptr Input numeric string.
/// @param endptr Optional pointer receiving first unparsed byte.
/// @param base Numeric radix (`0` or `2..36`).
/// @return Parsed `unsigned long long` integer.
unsigned long long strtoull(const char* nptr, char** endptr, int base);

/// @brief Convert string `nptr` to `int`.
/// @param nptr Input numeric string.
/// @return Parsed `int`.
int atoi(const char* nptr);

/// @brief Convert string `nptr` to `long`.
/// @param nptr Input numeric string.
/// @return Parsed `long`.
long atol(const char* nptr);

/// @brief Convert string `nptr` to `long long`.
/// @param nptr Input numeric string.
/// @return Parsed `long long`.
long long atoll(const char* nptr);

/// @brief Convert string `nptr` to `double`.
/// @param nptr Input numeric string.
/// @param endptr Optional pointer receiving first unparsed byte.
/// @return Parsed `double`.
double strtod(const char* nptr, char** endptr);

/// @brief Convert string `nptr` to `float`.
/// @param nptr Input numeric string.
/// @param endptr Optional pointer receiving first unparsed byte.
/// @return Parsed `float`.
float strtof(const char* nptr, char** endptr);

/// @brief Convert string `nptr` to `long double`.
/// @param nptr Input numeric string.
/// @param endptr Optional pointer receiving first unparsed byte.
/// @return Parsed `long double`.
long double strtold(const char* nptr, char** endptr);

#ifndef _VICTORIOS_LOCALE_T_DEFINED
/// @brief Guard preventing duplicate `locale_t` definitions.
#define _VICTORIOS_LOCALE_T_DEFINED 1
/// @brief Opaque thread-local locale object handle.
typedef void* locale_t;
#endif

/// @brief Convert string `nptr` to `long long` under `locale`.
/// @param nptr Input numeric string.
/// @param endptr Optional pointer receiving first unparsed byte.
/// @param base Numeric radix (`0` or `2..36`).
/// @param locale Locale handle (ignored for C numeric parsing).
/// @return Parsed `long long` integer.
long long strtoll_l(const char* nptr, char** endptr, int base, locale_t locale);

/// @brief Convert string `nptr` to `unsigned long long` under `locale`.
/// @param nptr Input numeric string.
/// @param endptr Optional pointer receiving first unparsed byte.
/// @param base Numeric radix (`0` or `2..36`).
/// @param locale Locale handle (ignored for C numeric parsing).
/// @return Parsed `unsigned long long` integer.
unsigned long long strtoull_l(const char* nptr, char** endptr, int base, locale_t locale);

/// @brief Convert string `nptr` to `float` under `locale`.
/// @param nptr Input numeric string.
/// @param endptr Optional pointer receiving first unparsed byte.
/// @param locale Locale handle (ignored for C numeric parsing).
/// @return Parsed `float`.
float strtof_l(const char* nptr, char** endptr, locale_t locale);

/// @brief Convert string `nptr` to `double` under `locale`.
/// @param nptr Input numeric string.
/// @param endptr Optional pointer receiving first unparsed byte.
/// @param locale Locale handle (ignored for C numeric parsing).
/// @return Parsed `double`.
double strtod_l(const char* nptr, char** endptr, locale_t locale);

/// @brief Convert string `nptr` to `long double` under `locale`.
/// @param nptr Input numeric string.
/// @param endptr Optional pointer receiving first unparsed byte.
/// @param locale Locale handle (ignored for C numeric parsing).
/// @return Parsed `long double`.
long double strtold_l(const char* nptr, char** endptr, locale_t locale);

/// @brief Convert string `nptr` to `double`.
/// @param nptr Input numeric string.
/// @return Parsed `double`.
double atof(const char* nptr);

/// @brief Sort `nmemb` elements of `size` bytes using `compar`.
/// @param base Array base pointer.
/// @param nmemb Element count.
/// @param size Byte size of each element.
/// @param compar Comparison callback.
void qsort(void* base, size_t nmemb, size_t size, int (*compar)(const void*, const void*));

/// @brief Binary-search sorted array `base` for `key`.
/// @param key Key pointer.
/// @param base Sorted array base pointer.
/// @param nmemb Element count.
/// @param size Byte size of each element.
/// @param compar Comparison callback.
/// @return Matching element pointer, or `NULL`.
void* bsearch(const void* key, const void* base, size_t nmemb, size_t size, int (*compar)(const void*, const void*));

/// @brief Compute absolute value of `int` `j`.
/// @param j Input integer.
/// @return Non-negative magnitude.
int abs(int j);

/// @brief Compute absolute value of `long` `j`.
/// @param j Input integer.
/// @return Non-negative magnitude.
long labs(long j);

/// @brief Compute absolute value of `long long` `j`.
/// @param j Input integer.
/// @return Non-negative magnitude.
long long llabs(long long j);

/// @brief Compute quotient and remainder of `numer / denom`.
/// @param numer Dividend.
/// @param denom Divisor.
/// @return `div_t` result.
div_t div(int numer, int denom);

/// @brief Compute quotient and remainder of `numer / denom` for `long`.
/// @param numer Dividend.
/// @param denom Divisor.
/// @return `ldiv_t` result.
ldiv_t ldiv(long numer, long denom);

/// @brief Compute quotient and remainder of `numer / denom` for `long long`.
/// @param numer Dividend.
/// @param denom Divisor.
/// @return `lldiv_t` result.
lldiv_t lldiv(long long numer, long long denom);

/// @brief Generate next pseudo-random integer in `[0, RAND_MAX]`.
/// @return Pseudo-random integer.
int rand(void);

/// @brief Seed the pseudo-random number generator.
/// @param seed New generator seed.
void srand(unsigned int seed);

/// @brief Look up value of environment variable `name`.
/// @param name Variable name.
/// @return Value string, or `NULL`.
char* getenv(const char* name);

/// @brief Insert or update environment variable `name`.
/// @param name Variable name.
/// @param value Variable value.
/// @param overwrite Non-zero to replace existing entry.
/// @return Zero on success, or `-1`.
int setenv(const char* name, const char* value, int overwrite);

/// @brief Remove environment variable `name`.
/// @param name Variable name.
/// @return Zero on success, or `-1`.
int unsetenv(const char* name);

/// @brief Install caller-owned `NAME=VALUE` environment string.
/// @param string Environment entry string.
/// @return Zero on success, or `-1`.
int putenv(char* string);

#ifdef _VICTORIOS_LEGACY_ISSUE7
/// @brief Clear all environment variables.
/// @return Zero on success, or `-1`.
int clearenv(void);
#endif

/// @brief Open an unused pseudo-terminal master device.
/// @param flags Open flags (`O_RDWR`, `O_NOCTTY`, `O_CLOEXEC`).
/// @return Master file descriptor, or `-1`.
int posix_openpt(int flags);

/// @brief Grant access permissions on slave pseudo-terminal for `fd`.
/// @param fd Master pseudo-terminal descriptor.
/// @return Zero on success, or `-1`.
int grantpt(int fd);

/// @brief Unlock slave pseudo-terminal associated with master `fd`.
/// @param fd Master pseudo-terminal descriptor.
/// @return Zero on success, or `-1`.
int unlockpt(int fd);

/// @brief Return slave pseudo-terminal path for master `fd` in static buffer.
/// @param fd Master pseudo-terminal descriptor.
/// @return Slave path string, or `NULL`.
char* ptsname(int fd);

/// @brief Copy slave pseudo-terminal path for master `fd` into `buf`.
/// @param fd Master pseudo-terminal descriptor.
/// @param buf Destination buffer.
/// @param buflen Byte capacity of `buf`.
/// @return Zero on success, or positive `errno`.
int ptsname_r(int fd, char* buf, size_t buflen);

/// @brief Resolve canonical absolute path of `path` into `resolved_path`.
/// @param path Input relative or symbolic path.
/// @param resolved_path Optional destination buffer, or `NULL` to heap-allocate.
/// @return Resolved path string, or `NULL`.
char* realpath(const char* path, char* resolved_path);

/// @brief Create and open a unique temporary file from `template_str`.
/// @param template_str Mutable path template ending in `"XXXXXX"`.
/// @return Open file descriptor, or `-1`.
int mkstemp(char* template_str);

/// @brief Create a unique temporary directory from `template_str`.
/// @param template_str Mutable path template ending in `"XXXXXX"`.
/// @return `template_str` on success, or `NULL`.
char* mkdtemp(char* template_str);

#ifdef _VICTORIOS_LEGACY_ISSUE7
/// @brief Generate a unique temporary filename from `template_str`.
/// @param template_str Mutable path template ending in `"XXXXXX"`.
/// @return `template_str` pointer.
char* mktemp(char* template_str);
#endif
/// @brief Parse a sub-option string against an option table.
/// @param optionp Pointer to the current option substring.
/// @param tokens Null-terminated array of recognised option names.
/// @param valuep Output pointer to the option value.
/// @return Index of the matched token, or `-1` when unrecognized.
int getsubopt(char** optionp, char* const* tokens, char** valuep);

/// @brief Execute shell `command` via `/bin/sh -c`.
/// @param command Null-terminated shell command, or `NULL` to test shell availability.
/// @return Wait status or `1` when probing with `NULL`.
int system(const char* command);

/// @brief Return maximum multibyte character byte length for the active locale.
/// @return `1` in `C`/`POSIX` mode, or `4` in `UTF-8` mode.
size_t __victorios_mb_cur_max(void);

/// @brief Maximum byte length of a multibyte character in the active locale.
#define MB_CUR_MAX (__victorios_mb_cur_max())

/// @brief Inspect byte length of the multibyte character at `s`.
/// @param s Input multibyte sequence, or `NULL`.
/// @param n Maximum bytes to inspect.
/// @return Byte count, `0` for `NUL`, or `-1` on encoding error.
int mblen(const char* s, size_t n);

/// @brief Decode one multibyte character from `s` into `pwc`.
/// @param pwc Output wide character pointer, or `NULL`.
/// @param s Input multibyte sequence, or `NULL`.
/// @param n Maximum bytes to inspect.
/// @return Byte count, `0` for `NUL`, or `-1` on encoding error.
int mbtowc(wchar_t* pwc, const char* s, size_t n);

/// @brief Encode wide character `wc` into multibyte buffer `s`.
/// @param s Output byte buffer, or `NULL`.
/// @param wc Wide character to encode.
/// @return Byte count written, or `-1` on invalid code point.
int wctomb(char* s, wchar_t wc);

/// @brief Convert multibyte string `src` into wide buffer `dst`.
/// @param dst Destination wide buffer, or `NULL` to measure length.
/// @param src Source null-terminated multibyte string.
/// @param len Maximum wide characters written to `dst`.
/// @return Wide character count written, or `(size_t)-1` on error.
size_t mbstowcs(wchar_t* dst, const char* src, size_t len);

/// @brief Convert wide string `src` into multibyte buffer `dst`.
/// @param dst Destination byte buffer, or `NULL` to measure length.
/// @param src Source null-terminated wide string.
/// @param len Maximum bytes written to `dst`.
/// @return Byte count written, or `(size_t)-1` on error.
size_t wcstombs(char* dst, const wchar_t* src, size_t len);

/// @brief Parse a `long double` from a string.
/// @param nptr Input numeric string.
/// @param endptr Optional pointer receiving the first unparsed byte.
/// @param base Numeric radix (`0` or `2..36`).
/// @return Parsed `long double` value.
long double strtold(const char* nptr, char** endptr);
/// @brief Convert a base-64 string to a `long`.
/// @param s Base-64 encoded string.
/// @return Decoded `long` value.
long a64l(const char* s);
/// @brief Convert a `long` to a base-64 string.
/// @param value Value to encode.
/// @return Static null-terminated base-64 string.
char* l64a(long value);
/// @brief Pseudo-random double in `[0.0, 1.0)`.
/// @return The pseudo-random value.
double drand48(void);
/// @brief Seed `drand48` from a 48-bit value.
/// @param seed48 48-bit seed split into three 16-bit words.
void srand48(long seed48);
/// @brief Return the current `drand48` state.
/// @param seed48 Copy of the three 16-bit state words.
/// @return Pointer to the previous state.
unsigned short* seed48(unsigned short seed48[3]);
/// @brief Set the `drand48` state from three 16-bit words.
/// @param seed48 New state words.
void lcong48(unsigned short seed48[3]);
/// @brief Pseudo-random double from a 48-bit state.
/// @param xsubi Three 16-bit state words.
/// @return The pseudo-random value in `[0.0, 1.0)`.
double erand48(unsigned short xsubi[3]);
/// @brief Initialise the `random` state array.
/// @param seed Seed value.
/// @param state State buffer of at least 32 bytes.
/// @param n State buffer size in bytes.
/// @return Pointer to the previous state, or `NULL`.
char* initstate(unsigned seed, char* state, size_t n);
/// @brief Switch the `random` generator to a given state.
/// @param state State buffer from `initstate`.
/// @return Pointer to the previous state, or `NULL`.
char* setstate(char* state);
/// @brief Pseudo-random `long` in `[0, 2^31)`.
/// @return The pseudo-random value.
long random(void);
/// @brief Seed the `random` generator.
/// @param seed Seed value.
void srandom(unsigned seed);
/// @brief Pseudo-random `long` from a 48-bit state.
/// @param xsubi Three 16-bit state words.
/// @return The pseudo-random value in `[0, 2^31)`.
long jrand48(unsigned short xsubi[3]);
/// @brief Pseudo-random `long` in `[0, 2^31)` from a 48-bit state.
long lrand48(void);
/// @brief Pseudo-random `long` in `[-2^31, 2^31)` from a 48-bit state.
long mrand48(void);
/// @brief Pseudo-random `long` in `[0, 2^31)` from a 48-bit state.
long nrand48(unsigned short xsubi[3]);
/// @brief Set the encryption key for `encrypt`.
/// @param key 64-bit key bytes.
void setkey(const char* key);
#ifdef __cplusplus
}
#endif

#endif
