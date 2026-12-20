#ifndef _VICTORIOS_INTTYPES_H
#define _VICTORIOS_INTTYPES_H
#include <stddef.h>

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/// @brief Format specifier for signed 64-bit decimal integers.
#define PRId64 "ld"
/// @brief Format specifier for signed 64-bit integers.
#define PRIi64 "li"
/// @brief Format specifier for unsigned 64-bit decimal integers.
#define PRIu64 "lu"
/// @brief Format specifier for unsigned 64-bit lowercase hex integers.
#define PRIx64 "lx"
/// @brief Format specifier for unsigned 64-bit uppercase hex integers.
#define PRIX64 "lX"
/// @brief Format specifier for signed 32-bit decimal integers.
#define PRId32 "d"
/// @brief Format specifier for unsigned 32-bit decimal integers.
#define PRIu32 "u"
/// @brief Format specifier for unsigned 32-bit lowercase hex integers.
#define PRIx32 "x"

/// @brief Scan specifier for signed 64-bit decimal integers.
#define SCNd64 "ld"
/// @brief Scan specifier for unsigned 64-bit decimal integers.
#define SCNu64 "lu"
/// @brief Scan specifier for unsigned 64-bit hex integers.
#define SCNx64 "lx"

/// @brief Quotient and remainder structure for `imaxdiv`.
typedef struct {
    /// @brief Integer division quotient.
    intmax_t quot;
    /// @brief Integer division remainder.
    intmax_t rem;
} imaxdiv_t;

/// @brief Convert string `nptr` to `intmax_t`.
/// @param nptr Input numeric string.
/// @param endptr Optional pointer receiving first unparsed byte.
/// @param base Numeric radix (`0` or `2..36`).
/// @return Parsed signed 64-bit integer.
intmax_t strtoimax(const char* nptr, char** endptr, int base);

/// @brief Convert string `nptr` to `uintmax_t`.
/// @param nptr Input numeric string.
/// @param endptr Optional pointer receiving first unparsed byte.
/// @param base Numeric radix (`0` or `2..36`).
/// @return Parsed unsigned 64-bit integer.
uintmax_t strtoumax(const char* nptr, char** endptr, int base);

/// @brief Complete `printf` and `scanf` format macros for fixed-width integer types.
#define PRIdMAX "ld"
#define PRIiMAX "li"
#define PRIuMAX "lu"
#define PRIoMAX "lo"
#define PRIxMAX "lx"
#define PRIXMAX "lX"
#define PRIdPTR "ld"
#define PRIiPTR "li"
#define PRIuPTR "lu"
#define PRIoPTR "lo"
#define PRIxPTR "lx"
#define PRIXPTR "lX"
#define SCNdMAX "ld"
#define SCNiMAX "li"
#define SCNuMAX "lu"
#define SCNoMAX "lo"
#define SCNxMAX "lx"
#define SCNdPTR "ld"
#define SCNiPTR "li"
#define SCNuPTR "lu"
#define SCNoPTR "lo"
#define SCNxPTR "lx"

#define PRId8 "hhd"
#define PRId16 "hd"
#define PRIdLEAST8 "hhd"
#define PRIdLEAST16 "hd"
#define PRIdLEAST32 "d"
#define PRIdLEAST64 "ld"
#define PRIdFAST8 "hhd"
#define PRIdFAST16 "hd"
#define PRIdFAST32 "d"
#define PRIdFAST64 "ld"
#define PRIi8 "hhi"
#define PRIi16 "hi"
#define PRIi32 "i"
#define PRIiLEAST8 "hhi"
#define PRIiLEAST16 "hi"
#define PRIiLEAST32 "i"
#define PRIiLEAST64 "li"
#define PRIiFAST8 "hhi"
#define PRIiFAST16 "hi"
#define PRIiFAST32 "i"
#define PRIiFAST64 "li"
#define PRIu8 "hhu"
#define PRIu16 "hu"
#define PRIuLEAST8 "hhu"
#define PRIuLEAST16 "hu"
#define PRIuLEAST32 "u"
#define PRIuLEAST64 "lu"
#define PRIuFAST8 "hhu"
#define PRIuFAST16 "hu"
#define PRIuFAST32 "u"
#define PRIuFAST64 "lu"
#define PRIo8 "hho"
#define PRIo16 "ho"
#define PRIo32 "o"
#define PRIo64 "lo"
#define PRIoLEAST8 "hho"
#define PRIoLEAST16 "ho"
#define PRIoLEAST32 "o"
#define PRIoLEAST64 "lo"
#define PRIoFAST8 "hho"
#define PRIoFAST16 "ho"
#define PRIoFAST32 "o"
#define PRIoFAST64 "lo"
#define PRIx8 "hhx"
#define PRIx16 "hx"
#define PRIxLEAST8 "hhx"
#define PRIxLEAST16 "hx"
#define PRIxLEAST32 "x"
#define PRIxLEAST64 "lx"
#define PRIxFAST8 "hhx"
#define PRIxFAST16 "hx"
#define PRIxFAST32 "x"
#define PRIxFAST64 "lx"
#define PRIX8 "hhX"
#define PRIX16 "hX"
#define PRIX32 "X"
#define PRIXLEAST8 "hhX"
#define PRIXLEAST16 "hX"
#define PRIXLEAST32 "X"
#define PRIXLEAST64 "lX"
#define PRIXFAST8 "hhX"
#define PRIXFAST16 "hX"
#define PRIXFAST32 "X"
#define PRIXFAST64 "lX"
#define SCNd8 "hhd"
#define SCNd16 "hd"
#define SCNd32 "d"
#define SCNdLEAST8 "hhd"
#define SCNdLEAST16 "hd"
#define SCNdLEAST32 "d"
#define SCNdLEAST64 "ld"
#define SCNdFAST8 "hhd"
#define SCNdFAST16 "hd"
#define SCNdFAST32 "d"
#define SCNdFAST64 "ld"
#define SCNi8 "hhi"
#define SCNi16 "hi"
#define SCNi32 "i"
#define SCNi64 "li"
#define SCNiLEAST8 "hhi"
#define SCNiLEAST16 "hi"
#define SCNiLEAST32 "i"
#define SCNiLEAST64 "li"
#define SCNiFAST8 "hhi"
#define SCNiFAST16 "hi"
#define SCNiFAST32 "i"
#define SCNiFAST64 "li"
#define SCNu8 "hhu"
#define SCNu16 "hu"
#define SCNu32 "u"
#define SCNuLEAST8 "hhu"
#define SCNuLEAST16 "hu"
#define SCNuLEAST32 "u"
#define SCNuLEAST64 "lu"
#define SCNuFAST8 "hhu"
#define SCNuFAST16 "hu"
#define SCNuFAST32 "u"
#define SCNuFAST64 "lu"
#define SCNo8 "hho"
#define SCNo16 "ho"
#define SCNo32 "o"
#define SCNo64 "lo"
#define SCNoLEAST8 "hho"
#define SCNoLEAST16 "ho"
#define SCNoLEAST32 "o"
#define SCNoLEAST64 "lo"
#define SCNoFAST8 "hho"
#define SCNoFAST16 "ho"
#define SCNoFAST32 "o"
#define SCNoFAST64 "lo"
#define SCNx8 "hhx"
#define SCNx16 "hx"
#define SCNx32 "x"
#define SCNxLEAST8 "hhx"
#define SCNxLEAST16 "hx"
#define SCNxLEAST32 "x"
#define SCNxLEAST64 "lx"
#define SCNxFAST8 "hhx"
#define SCNxFAST16 "hx"
#define SCNxFAST32 "x"
#define SCNxFAST64 "lx"

/// @brief Absolute value of an `intmax_t`.
/// @param j Value.
/// @return Absolute value.
intmax_t imaxabs(intmax_t j);
/// @brief Divide and remainder of `intmax_t` values.
/// @param numer Numerator.
/// @param denom Denominator.
/// @return Quotient and remainder pair.
imaxdiv_t imaxdiv(intmax_t numer, intmax_t denom);
/// @brief Parse a wide string to `intmax_t`.
/// @param nptr Input wide string.
/// @param endptr Optional pointer receiving the first unparsed wide character.
/// @param base Numeric radix (`0` or `2..36`).
/// @return Parsed value.
intmax_t wcstoimax(const wchar_t* nptr, wchar_t** endptr, int base);
/// @brief Parse a wide string to `uintmax_t`.
/// @param nptr Input wide string.
/// @param endptr Optional pointer receiving the first unparsed wide character.
/// @param base Numeric radix (`0` or `2..36`).
/// @return Parsed value.
uintmax_t wcstoumax(const wchar_t* nptr, wchar_t** endptr, int base);
#ifdef __cplusplus
}
#endif

#endif
