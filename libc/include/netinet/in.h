#ifndef _VICTORIOS_NETINET_IN_H
#define _VICTORIOS_NETINET_IN_H

#include <stdint.h>
#include <sys/socket.h>

#ifdef __cplusplus
extern "C" {
#endif

/// @brief 32-bit `IPv4` address type in network byte order.
typedef uint32_t in_addr_t;
/// @brief 16-bit transport port type in network byte order.
typedef uint16_t in_port_t;

/// @brief `IPv4` internet address structure.
struct in_addr {
    /// @brief 32-bit `IPv4` address in network byte order.
    in_addr_t s_addr;
};

/// @brief `IPv4` socket address structure.
struct sockaddr_in {
    /// @brief Address family (`AF_INET`).
    sa_family_t sin_family;
    /// @brief Transport port in network byte order.
    in_port_t sin_port;
    /// @brief `IPv4` host address.
    struct in_addr sin_addr;
    /// @brief Zero padding matching `sizeof(struct sockaddr)`.
    unsigned char sin_zero[8];
};

/// @brief `IPv6` internet address structure.
struct in6_addr {
    /// @brief 16-byte `IPv6` address octets.
    uint8_t s6_addr[16];
};

/// @brief `IPv6` socket address structure.
struct sockaddr_in6 {
    /// @brief Address family (`AF_INET6`).
    sa_family_t sin6_family;
    /// @brief Transport port in network byte order.
    in_port_t sin6_port;
    /// @brief `IPv6` flow label.
    uint32_t sin6_flowinfo;
    /// @brief `IPv6` host address.
    struct in6_addr sin6_addr;
    /// @brief Scope identifier.
    uint32_t sin6_scope_id;
};

/// @brief Dummy protocol for `IP`.
#define IPPROTO_IP 0
/// @brief Internet Control Message Protocol (`ICMP`).
#define IPPROTO_ICMP 1
/// @brief Transmission Control Protocol (`TCP`).
#define IPPROTO_TCP 6
/// @brief User Datagram Protocol (`UDP`).
#define IPPROTO_UDP 17
/// @brief Internet Protocol version 6 (`IPv6`).
#define IPPROTO_IPV6 41
/// @brief Raw `IP` packets.
#define IPPROTO_RAW 255

/// @brief Wildcard bind address (`0.0.0.0`).
#define INADDR_ANY ((in_addr_t)0x00000000U)
/// @brief Limited broadcast address (`255.255.255.255`).
#define INADDR_BROADCAST ((in_addr_t)0xFFFFFFFFU)
/// @brief Invalid address sentinel (`255.255.255.255`).
#define INADDR_NONE ((in_addr_t)0xFFFFFFFFU)
/// @brief Loopback address (`127.0.0.1`).
#define INADDR_LOOPBACK ((in_addr_t)0x7F000001U)

/// @brief Maximum string buffer length for dotted `IPv4` address.
#define INET_ADDRSTRLEN 16
/// @brief Maximum string buffer length for `IPv6` address.
#define INET6_ADDRSTRLEN 46

/// @brief `IP` Time-To-Live socket option.
#define IP_TTL 2
/// @brief `IP` multicast outgoing interface option.
#define IP_MULTICAST_IF 32
/// @brief `IP` multicast Time-To-Live option.
#define IP_MULTICAST_TTL 33
/// @brief Disable `TCP` Nagle coalescing.
#define TCP_NODELAY 1

/// @brief Convert 32-bit unsigned integer from host to network byte order.
/// @param hostlong Host-order 32-bit value.
/// @return Network-order 32-bit value.
uint32_t htonl(uint32_t hostlong);

/// @brief Convert 16-bit unsigned integer from host to network byte order.
/// @param hostshort Host-order 16-bit value.
/// @return Network-order 16-bit value.
uint16_t htons(uint16_t hostshort);

/// @brief Convert 32-bit unsigned integer from network to host byte order.
/// @param netlong Network-order 32-bit value.
/// @return Host-order 32-bit value.
uint32_t ntohl(uint32_t netlong);

/// @brief Convert 16-bit unsigned integer from network to host byte order.
/// @param netshort Network-order 16-bit value.
/// @return Host-order 16-bit value.
uint16_t ntohs(uint16_t netshort);

/// @brief Wildcard IPv6 address object.
extern const struct in6_addr in6addr_any;
/// @brief Loopback IPv6 address object.
extern const struct in6_addr in6addr_loopback;
/// @brief Well-known IPv6 address initializers.
#define IN6ADDR_ANY_INIT                                                                                               \
    {                                                                                                                  \
        { { 0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0 } }                                                                        \
    }
#define IN6ADDR_LOOPBACK_INIT                                                                                          \
    {                                                                                                                  \
        { { 0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,1 } }                                                                        \
    }

/// @brief IPv6 multicast membership request.
struct ipv6_mreq {
    /// @brief Multicast address.
    struct in6_addr ipv6mr_multiaddr;
    /// @brief Interface index.
    unsigned int ipv6mr_interface;
};

/// @brief IPv6 socket option levels.
#define IPV6_JOIN_GROUP 20
#define IPV6_LEAVE_GROUP 21
#define IPV6_MULTICAST_HOPS 18
#define IPV6_UNICAST_HOPS 16
#define IPV6_V6ONLY 26

/// @brief IPv6 multicast interface option.
#define IPV6_MULTICAST_IF 17

/// @brief IPv6 multicast loop option.
#define IPV6_MULTICAST_LOOP 19

/// @brief IPv6 address test macros.
#define IN6_IS_ADDR_UNSPECIFIED(a) (__builtin_memcmp((a), &(const struct in6_addr) { 0 }, sizeof(struct in6_addr)) == 0)
#define IN6_IS_ADDR_LOOPBACK(a) 0
#define IN6_IS_ADDR_MULTICAST(a) (((const unsigned char*)(a))[0] == 0xff)
#define IN6_IS_ADDR_LINKLOCAL(a) 0
#define IN6_IS_ADDR_V4MAPPED(a) 0
#define IN6_IS_ADDR_SITELOCAL(a) 0
#define IN6_IS_ADDR_MC_NODELOCAL(a) 0
#define IN6_IS_ADDR_MC_LINKLOCAL(a) 0
#define IN6_IS_ADDR_MC_SITELOCAL(a) 0
#define IN6_IS_ADDR_MC_ORGLOCAL(a) 0
#define IN6_IS_ADDR_MC_GLOBAL(a) 0
#define IN6_IS_ADDR_V4COMPAT(a) 0
#define IN6_ARE_ADDR_EQUAL(a, b) (__builtin_memcmp((a), (b), sizeof(struct in6_addr)) == 0)

#ifdef __cplusplus
}
#endif

#endif
