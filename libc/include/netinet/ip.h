#ifndef _VICTORIOS_NETINET_IP_H
#define _VICTORIOS_NETINET_IP_H

#include <netinet/in.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/// @brief `IPv4` protocol version number.
#define IPVERSION 4

/// @brief Linux-style `IPv4` header structure.
struct iphdr {
    /// @brief Header length in 32-bit words.
    uint8_t ihl : 4;
    /// @brief Protocol version (`4`).
    uint8_t version : 4;
    /// @brief Type of service field.
    uint8_t tos;
    /// @brief Total datagram byte length.
    uint16_t tot_len;
    /// @brief Fragment identification.
    uint16_t id;
    /// @brief Fragment flags and offset.
    uint16_t frag_off;
    /// @brief Time to live hop limit.
    uint8_t ttl;
    /// @brief Encapsulated protocol (`IPPROTO_*`).
    uint8_t protocol;
    /// @brief Header checksum.
    uint16_t check;
    /// @brief Source `IPv4` address.
    uint32_t saddr;
    /// @brief Destination `IPv4` address.
    uint32_t daddr;
};

/// @brief `BSD`-style `IPv4` header structure.
struct ip {
    /// @brief Header length in 32-bit words.
    uint8_t ip_hl : 4;
    /// @brief Protocol version (`4`).
    uint8_t ip_v : 4;
    /// @brief Type of service field.
    uint8_t ip_tos;
    /// @brief Total datagram byte length.
    uint16_t ip_len;
    /// @brief Fragment identification.
    uint16_t ip_id;
    /// @brief Fragment offset and flags.
    uint16_t ip_off;
    /// @brief Time to live hop limit.
    uint8_t ip_ttl;
    /// @brief Encapsulated protocol (`IPPROTO_*`).
    uint8_t ip_p;
    /// @brief Header checksum.
    uint16_t ip_sum;
    /// @brief Source `IPv4` address.
    struct in_addr ip_src;
    /// @brief Destination `IPv4` address.
    struct in_addr ip_dst;
};

#ifdef __cplusplus
}
#endif

#endif
