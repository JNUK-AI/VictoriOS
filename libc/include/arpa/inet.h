#ifndef _VICTORIOS_ARPA_INET_H
#define _VICTORIOS_ARPA_INET_H

#include <netinet/in.h>

#ifdef __cplusplus
extern "C" {
#endif

/// @brief Parse `IPv4` address string `cp` into `inp`.
/// @param cp Input dotted-quad or numeric string.
/// @param inp Output `in_addr` structure.
/// @return `1` on success, or `0` on invalid input.
int inet_aton(const char* cp, struct in_addr* inp);

/// @brief Format `IPv4` address `in` into static dotted-quad string.
/// @param in Input `in_addr` structure.
/// @return Static dotted-quad string pointer.
char* inet_ntoa(struct in_addr in);

/// @brief Parse `IPv4` string `cp` into network-order `in_addr_t`.
/// @param cp Input `IPv4` string.
/// @return Network-order address, or `INADDR_NONE` on error.
in_addr_t inet_addr(const char* cp);

/// @brief Parse presentation-format address `src` for `af` into `dst`.
/// @param af Address family (`AF_INET` or `AF_INET6`).
/// @param src Input address string.
/// @param dst Output binary address buffer.
/// @return `1` on success, `0` on invalid text, or `-1` on unsupported family.
int inet_pton(int af, const char* src, void* dst);

/// @brief Format binary address `src` of family `af` into `dst`.
/// @param af Address family (`AF_INET` or `AF_INET6`).
/// @param src Input binary address buffer.
/// @param dst Destination string buffer.
/// @param size Byte capacity of `dst`.
/// @return `dst` on success, or `NULL` on error.
const char* inet_ntop(int af, const void* src, char* dst, socklen_t size);

#ifdef __cplusplus
}
#endif

#endif
