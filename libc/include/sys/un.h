#ifndef _VICTORIOS_SYS_UN_H
#define _VICTORIOS_SYS_UN_H

#include <sys/socket.h>

#ifdef __cplusplus
extern "C" {
#endif

/// @brief Unix domain socket address structure.
struct sockaddr_un {
    /// @brief Address family (`AF_UNIX`).
    sa_family_t sun_family;
    /// @brief Null-terminated filesystem or abstract socket path.
    char sun_path[108];
};

#ifdef __cplusplus
}
#endif

#endif
