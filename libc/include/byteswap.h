#ifndef _VICTORIOS_BYTESWAP_H
#define _VICTORIOS_BYTESWAP_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/// @brief Reverse byte order of a 16-bit unsigned integer.
#define bswap_16(x) __builtin_bswap16((uint16_t)(x))
/// @brief Reverse byte order of a 32-bit unsigned integer.
#define bswap_32(x) __builtin_bswap32((uint32_t)(x))
/// @brief Reverse byte order of a 64-bit unsigned integer.
#define bswap_64(x) __builtin_bswap64((uint64_t)(x))

#ifdef __cplusplus
}
#endif

#endif
