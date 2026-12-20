#ifndef _VICTORIOS_NET_IF_H
#define _VICTORIOS_NET_IF_H

#include <sys/socket.h>

#ifdef __cplusplus
extern "C" {
#endif

/// @brief Maximum network interface name length including null terminator.
#define IFNAMSIZ 16
/// @brief POSIX alias for `IFNAMSIZ`.
#define IF_NAMESIZE IFNAMSIZ

/// @brief Interface is administratively up (`IFF_UP`).
#define IFF_UP 0x1
/// @brief Interface supports broadcast (`IFF_BROADCAST`).
#define IFF_BROADCAST 0x2
/// @brief Interface is a loopback device (`IFF_LOOPBACK`).
#define IFF_LOOPBACK 0x8
/// @brief Interface resources are allocated (`IFF_RUNNING`).
#define IFF_RUNNING 0x40

/// @brief Network interface index and name pair.
struct if_nameindex {
    /// @brief One-based interface index (`0` ends array).
    unsigned int if_index;
    /// @brief Null-terminated interface name (`NULL` ends array).
    char* if_name;
};

/// @brief Network interface `ioctl` payload union.
union IfrIfru {
    /// @brief Socket address payload.
    struct sockaddr ifru_addr;
    /// @brief Interface flags bitmask.
    short ifru_flags;
    /// @brief Interface integer value.
    int ifru_ivalue;
};

/// @brief Network interface `ioctl` request structure.
struct ifreq {
    /// @brief Interface name string.
    char ifr_name[IFNAMSIZ];
    /// @brief Interface address or flags payload.
    union IfrIfru ifr_ifru;
};

/// @brief Map network interface name `ifname` to its one-based index.
/// @param ifname Null-terminated interface name.
/// @return One-based index, or `0` when not found.
unsigned int if_nametoindex(const char* ifname);

/// @brief Map interface index `ifindex` to its name inside `ifname`.
/// @param ifindex One-based interface index.
/// @param ifname Destination buffer of at least `IFNAMSIZ` bytes.
/// @return `ifname` on success, or `NULL` on error.
char* if_indextoname(unsigned int ifindex, char* ifname);

/// @brief Allocate and return array of available network interfaces.
/// @return Null-terminated `if_nameindex` array, or `NULL` on error.
struct if_nameindex* if_nameindex(void);

/// @brief Free an array previously returned by `if_nameindex`.
/// @param ptr Array pointer, or `NULL`.
void if_freenameindex(struct if_nameindex* ptr);

#ifdef __cplusplus
}
#endif

#endif
