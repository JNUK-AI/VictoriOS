#ifndef _VICTORIOS_NETINET_TCP_H
#define _VICTORIOS_NETINET_TCP_H

#ifdef __cplusplus
extern "C" {
#endif

/// @brief `TCP_NODELAY` option: disable Nagle's algorithm.
#define TCP_NODELAY 1
/// @brief `TCP_MAXSEG` option: get or set the maximum segment size.
#define TCP_MAXSEG 2
/// @brief `TCP_NOPUSH` option: defer sends until the buffer is full.
#define TCP_NOPUSH 4
/// @brief `TCP_NOOPT` option: strip TCP options.
#define TCP_NOOPT 8
/// @brief `TCP_KEEPALIVE` option: probe idle connections.
#define TCP_KEEPALIVE 16
/// @brief `TCP_KEEPIDLE` option: idle time before keepalive probes.
#define TCP_KEEPIDLE 17
/// @brief `TCP_KEEPINTVL` option: interval between keepalive probes.
#define TCP_KEEPINTVL 18
/// @brief `TCP_KEEPCNT` option: number of keepalive probes.
#define TCP_KEEPCNT 19

#ifdef __cplusplus
}
#endif

#endif
