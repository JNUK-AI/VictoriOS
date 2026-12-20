#ifndef _VICTORIOS_ENDIAN_H
#define _VICTORIOS_ENDIAN_H

#include <byteswap.h>
#include <stdint.h>

/// @brief Little-endian byte order constant.
#define __LITTLE_ENDIAN 1234
/// @brief Big-endian byte order constant.
#define __BIG_ENDIAN 4321
/// @brief Active `x86_64` host byte order (`__LITTLE_ENDIAN`).
#define __BYTE_ORDER __LITTLE_ENDIAN

/// @brief Little-endian byte order alias.
#define LITTLE_ENDIAN __LITTLE_ENDIAN
/// @brief Big-endian byte order alias.
#define BIG_ENDIAN __BIG_ENDIAN
/// @brief Active host byte order alias.
#define BYTE_ORDER __BYTE_ORDER

/// @brief Convert 16-bit host integer to big-endian.
#define htobe16(x) bswap_16(x)
/// @brief Convert 16-bit host integer to little-endian.
#define htole16(x) ((uint16_t)(x))
/// @brief Convert 16-bit big-endian integer to host order.
#define be16toh(x) bswap_16(x)
/// @brief Convert 16-bit little-endian integer to host order.
#define le16toh(x) ((uint16_t)(x))

/// @brief Convert 32-bit host integer to big-endian.
#define htobe32(x) bswap_32(x)
/// @brief Convert 32-bit host integer to little-endian.
#define htole32(x) ((uint32_t)(x))
/// @brief Convert 32-bit big-endian integer to host order.
#define be32toh(x) bswap_32(x)
/// @brief Convert 32-bit little-endian integer to host order.
#define le32toh(x) ((uint32_t)(x))

/// @brief Convert 64-bit host integer to big-endian.
#define htobe64(x) bswap_64(x)
/// @brief Convert 64-bit host integer to little-endian.
#define htole64(x) ((uint64_t)(x))
/// @brief Convert 64-bit big-endian integer to host order.
#define be64toh(x) bswap_64(x)
/// @brief Convert 64-bit little-endian integer to host order.
#define le64toh(x) ((uint64_t)(x))

#endif
