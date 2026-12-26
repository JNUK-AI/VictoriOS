#ifndef _VICTORIOS_SYS_SOCKET_H
#define _VICTORIOS_SYS_SOCKET_H

#include <sys/types.h>

#ifdef __cplusplus
extern "C" {
#endif

/// @brief Socket address family tag type.
typedef unsigned short sa_family_t;
/// @brief Socket address structure byte length type.
typedef unsigned int socklen_t;

/// @brief Unspecified address family.
#define AF_UNSPEC 0
/// @brief Local Unix domain socket family.
#define AF_UNIX 1
/// @brief Local domain socket alias.
#define AF_LOCAL AF_UNIX
/// @brief Internet Protocol version 4 (`IPv4`) address family.
#define AF_INET 2
/// @brief Internet Protocol version 6 (`IPv6`) address family.
#define AF_INET6 10

/// @brief Unspecified protocol family.
#define PF_UNSPEC AF_UNSPEC
/// @brief Local Unix protocol family.
#define PF_UNIX AF_UNIX
/// @brief Local domain protocol alias.
#define PF_LOCAL AF_LOCAL
/// @brief Internet Protocol version 4 (`IPv4`) protocol family.
#define PF_INET AF_INET
/// @brief Internet Protocol version 6 (`IPv6`) protocol family.
#define PF_INET6 AF_INET6

/// @brief Reliable byte-stream socket type.
#define SOCK_STREAM 1
/// @brief Connectionless datagram socket type.
#define SOCK_DGRAM 2
/// @brief Raw network-layer packet socket type.
#define SOCK_RAW 3
/// @brief Reliably delivered message socket type.
#define SOCK_RDM 4
/// @brief Sequenced packet stream socket type.
#define SOCK_SEQPACKET 5
/// @brief Set close-on-exec flag atomically on socket creation.
#define SOCK_CLOEXEC 02000000
/// @brief Set close-on-fork flag atomically on socket creation.
#define SOCK_CLOFORK 04000000
/// @brief Enable non-blocking mode atomically on socket creation.
#define SOCK_NONBLOCK 04000

/// @brief Socket-level option layer identifier.
#define SOL_SOCKET 1
/// @brief Allow reuse of local addresses.
#define SO_REUSEADDR 2
/// @brief Query socket type.
#define SO_TYPE 3
/// @brief Query and clear pending socket error.
#define SO_ERROR 4
/// @brief Allow transmission of broadcast datagrams.
#define SO_BROADCAST 6
/// @brief Query or set transmit buffer size.
#define SO_SNDBUF 7
/// @brief Query or set receive buffer size.
#define SO_RCVBUF 8
/// @brief Enable keep-alive probes on stream sockets.
#define SO_KEEPALIVE 9
/// @brief Configure legacy receive timeout (`struct timeval`).
#define SO_RCVTIMEO_OLD 20
/// @brief Configure legacy send timeout (`struct timeval`).
#define SO_SNDTIMEO_OLD 21
/// @brief Query whether socket is listening for connections.
#define SO_ACCEPTCONN 30
/// @brief Query socket protocol number.
#define SO_PROTOCOL 38
/// @brief Query socket address family.
#define SO_DOMAIN 39
/// @brief Configure receive timeout (`struct timeval`).
#define SO_RCVTIMEO 66
/// @brief Configure send timeout (`struct timeval`).
#define SO_SNDTIMEO 67

/// @brief Peek at incoming message without removing it.
#define MSG_PEEK 0x02
/// @brief Truncated datagram indicator flag.
#define MSG_TRUNC 0x20
/// @brief Non-blocking message flag.
#define MSG_DONTWAIT 0x40
/// @brief Wait until full requested byte count arrives.
#define MSG_WAITALL 0x100
/// @brief Set close-on-exec flag on received control message descriptors.
/// @satisfies VICTORIOS-CORE-002-07
#define MSG_CMSG_CLOEXEC 0x40000000
/// @brief Set close-on-fork flag on received control message descriptors.
#define MSG_CMSG_CLOFORK 0x80000000U
/// @brief Suppress `SIGPIPE` on peer disconnect.
#define MSG_NOSIGNAL 0x4000

/// @brief Disable further receives.
#define SHUT_RD 0
/// @brief Disable further sends.
#define SHUT_WR 1
/// @brief Disable both receives and sends.
#define SHUT_RDWR 2

/// @brief Generic socket address header.
struct sockaddr {
    /// @brief Address family (`AF_*`).
    sa_family_t sa_family;
    /// @brief Protocol-specific address bytes.
    char sa_data[14];
};

/// @brief Storage buffer large enough for any supported socket address.
struct sockaddr_storage {
    /// @brief Address family (`AF_*`).
    sa_family_t ss_family;
    /// @brief Alignment padding bytes.
    char __ss_padding[126];
};

/// @brief Scatter-gather `I/O` buffer descriptor.
struct iovec {
    /// @brief Base memory address of buffer.
    void* iov_base;
    /// @brief Byte length of buffer.
    size_t iov_len;
};

/// @brief Message header used by `sendmsg` and `recvmsg`.
struct msghdr {
    /// @brief Optional peer address pointer.
    void* msg_name;
    /// @brief Byte size of peer address buffer.
    socklen_t msg_namelen;
    /// @brief Array of scatter-gather `iovec` entries.
    struct iovec* msg_iov;
    /// @brief Element count in `msg_iov`.
    int msg_iovlen;
    /// @brief Optional ancillary control data buffer.
    void* msg_control;
    /// @brief Byte length of ancillary data buffer.
    socklen_t msg_controllen;
    /// @brief Flags returned on received message.
    int msg_flags;
};

/// @brief Ancillary control message header inside `msg_control`.
/// @satisfies VICTORIOS-CORE-002-07
struct cmsghdr {
    /// @brief Byte length including header and payload.
    socklen_t cmsg_len;
    /// @brief Originating protocol level.
    int cmsg_level;
    /// @brief Protocol-specific control type.
    int cmsg_type;
};

/// @brief Align length up to `size_t` boundary.
#define CMSG_ALIGN(len) (((len) + sizeof(size_t) - 1U) & ~(sizeof(size_t) - 1U))
/// @brief Return total space needed for control message payload `len`.
#define CMSG_SPACE(len) (CMSG_ALIGN(sizeof(struct cmsghdr)) + CMSG_ALIGN(len))
/// @brief Return encoded `cmsg_len` value for payload `len`.
#define CMSG_LEN(len) (CMSG_ALIGN(sizeof(struct cmsghdr)) + (len))
/// @brief Return pointer to payload data after `cmsghdr`.
#define CMSG_DATA(cmsg) ((unsigned char*)(cmsg) + CMSG_ALIGN(sizeof(struct cmsghdr)))
/// @brief Return first `cmsghdr` inside `msghdr`, or `NULL`.
#define CMSG_FIRSTHDR(mhdr)                                                                                            \
    ((mhdr)->msg_controllen >= sizeof(struct cmsghdr) ? (struct cmsghdr*)(mhdr)->msg_control : (struct cmsghdr*)0)

/// @brief Allocate a socket descriptor for `domain`, `type`, and `protocol`.
/// @param domain Address family (`AF_*`).
/// @param type Socket type and optional flags (`SOCK_*`).
/// @param protocol Protocol number (`0` for default).
/// @return Non-negative socket descriptor, or `-1`.
int socket(int domain, int type, int protocol);

/// @brief Bind socket `sockfd` to local address `addr`.
/// @param sockfd Open socket descriptor.
/// @param addr Local endpoint address.
/// @param addrlen Byte length of `addr`.
/// @return Zero on success, or `-1`.
int bind(int sockfd, const struct sockaddr* addr, socklen_t addrlen);

/// @brief Mark bound stream socket `sockfd` as passive listener.
/// @param sockfd Bound stream socket descriptor.
/// @param backlog Pending connection queue hint.
/// @return Zero on success, or `-1`.
int listen(int sockfd, int backlog);

/// @brief Accept an incoming connection on listening socket `sockfd`.
/// @param sockfd Listening socket descriptor.
/// @param addr Optional peer address output buffer.
/// @param addrlen Optional input/output byte size of `addr`.
/// @return Connected socket descriptor, or `-1`.
int accept(int sockfd, struct sockaddr* addr, socklen_t* addrlen);

/// @brief Accept an incoming connection with socket flags.
/// @param sockfd Listening socket descriptor.
/// @param addr Optional peer address output buffer.
/// @param addrlen Optional input/output byte size of `addr`.
/// @param flags Accept flags (`SOCK_NONBLOCK`, `SOCK_CLOEXEC`).
/// @return Connected socket descriptor, or `-1`.
int accept4(int sockfd, struct sockaddr* addr, socklen_t* addrlen, int flags);

/// @brief Connect socket `sockfd` to peer `addr`.
/// @param sockfd Open socket descriptor.
/// @param addr Target peer address.
/// @param addrlen Byte length of `addr`.
/// @return Zero on success, or `-1`.
int connect(int sockfd, const struct sockaddr* addr, socklen_t addrlen);

/// @brief Transmit bytes on connected socket `sockfd`.
/// @param sockfd Open socket descriptor.
/// @param buf Source payload buffer.
/// @param len Byte length to send.
/// @param flags Send flags (`MSG_*`).
/// @return Bytes sent, or `-1`.
ssize_t send(int sockfd, const void* buf, size_t len, int flags);

/// @brief Transmit bytes on socket `sockfd` to optional `dest_addr`.
/// @param sockfd Open socket descriptor.
/// @param buf Source payload buffer.
/// @param len Byte length to send.
/// @param flags Send flags (`MSG_*`).
/// @param dest_addr Optional destination address.
/// @param addrlen Byte length of `dest_addr`.
/// @return Bytes sent, or `-1`.
ssize_t sendto(int sockfd, const void* buf, size_t len, int flags, const struct sockaddr* dest_addr, socklen_t addrlen);

/// @brief Transmit scatter-gather message `msg` on socket `sockfd`.
/// @param sockfd Open socket descriptor.
/// @param msg Message header.
/// @param flags Send flags (`MSG_*`).
/// @return Bytes sent, or `-1`.
ssize_t sendmsg(int sockfd, const struct msghdr* msg, int flags);

/// @brief Receive bytes from connected socket `sockfd`.
/// @param sockfd Open socket descriptor.
/// @param buf Destination buffer.
/// @param len Maximum byte capacity of `buf`.
/// @param flags Receive flags (`MSG_*`).
/// @return Bytes received, `0` on `EOF`, or `-1`.
ssize_t recv(int sockfd, void* buf, size_t len, int flags);

/// @brief Receive bytes from socket `sockfd` with optional sender address.
/// @param sockfd Open socket descriptor.
/// @param buf Destination buffer.
/// @param len Maximum byte capacity of `buf`.
/// @param flags Receive flags (`MSG_*`).
/// @param src_addr Optional sender address output buffer.
/// @param addrlen Optional input/output byte size of `src_addr`.
/// @return Bytes received, `0` on `EOF`, or `-1`.
ssize_t recvfrom(int sockfd, void* buf, size_t len, int flags, struct sockaddr* src_addr, socklen_t* addrlen);

/// @brief Receive scatter-gather message `msg` from socket `sockfd`.
/// @param sockfd Open socket descriptor.
/// @param msg Message header.
/// @param flags Receive flags (`MSG_*`).
/// @return Bytes received, `0` on `EOF`, or `-1`.
ssize_t recvmsg(int sockfd, struct msghdr* msg, int flags);

/// @brief Shut down receive, transmit, or both halves of `sockfd`.
/// @param sockfd Open socket descriptor.
/// @param how Shutdown mode (`SHUT_RD`, `SHUT_WR`, `SHUT_RDWR`).
/// @return Zero on success, or `-1`.
int shutdown(int sockfd, int how);

/// @brief Query local bound address of socket `sockfd`.
/// @param sockfd Open socket descriptor.
/// @param addr Destination address buffer.
/// @param addrlen Input/output byte size of `addr`.
/// @return Zero on success, or `-1`.
int getsockname(int sockfd, struct sockaddr* addr, socklen_t* addrlen);

/// @brief Query connected peer address of socket `sockfd`.
/// @param sockfd Open connected socket descriptor.
/// @param addr Destination address buffer.
/// @param addrlen Input/output byte size of `addr`.
/// @return Zero on success, or `-1`.
int getpeername(int sockfd, struct sockaddr* addr, socklen_t* addrlen);

/// @brief Query socket option `optname` at `level` on `sockfd`.
/// @param sockfd Open socket descriptor.
/// @param level Option level (`SOL_SOCKET`).
/// @param optname Option identifier (`SO_*`).
/// @param optval Destination value buffer.
/// @param optlen Input/output byte size of `optval`.
/// @return Zero on success, or `-1`.
int getsockopt(int sockfd, int level, int optname, void* optval, socklen_t* optlen);

/// @brief Update socket option `optname` at `level` on `sockfd`.
/// @param sockfd Open socket descriptor.
/// @param level Option level (`SOL_SOCKET`).
/// @param optname Option identifier (`SO_*`).
/// @param optval Source option value buffer.
/// @param optlen Byte size of `optval`.
/// @return Zero on success, or `-1`.
int setsockopt(int sockfd, int level, int optname, const void* optval, socklen_t optlen);

/// @brief Create a connected bidirectional local socket pair.
/// @param domain Address family (`AF_UNIX`).
/// @param type Socket type and optional flags (`SOCK_*`).
/// @param protocol Protocol number (`0`).
/// @param sv Output array receiving `[fd0, fd1]`.
/// @return Zero on success, or `-1`.
int socketpair(int domain, int type, int protocol, int sv[2]);

/// @brief Socket control message type for passing open file descriptors.
/// @satisfies VICTORIOS-CORE-002-07
#define SCM_RIGHTS 0x01
/// @brief Socket control message type for passing process credentials.
#define SCM_CREDENTIALS 0x02
/// @brief Socket control message type for passing peer process-identifier descriptors.
#define SCM_PEERPIDFD 0x03

/// @brief Iterate to the next control message header.
/// @satisfies VICTORIOS-CORE-002-07
/// @param mhdr Message header being walked.
/// @param cmsg Current control message header.
/// @return Next header, or `NULL` at the end.
#define CMSG_NXTHDR(mhdr, cmsg)                                                                                        \
    ((cmsg) == (struct cmsghdr*)0                                                                                      \
            ? CMSG_FIRSTHDR(mhdr)                                                                                      \
            : (((cmsg)->cmsg_len < sizeof(struct cmsghdr))                                                             \
                          || ((unsigned char*)(cmsg) < (unsigned char*)(mhdr)->msg_control)                            \
                          || ((size_t)((unsigned char*)(cmsg) - (unsigned char*)(mhdr)->msg_control)                   \
                              > (size_t)(mhdr)->msg_controllen)                                                        \
                          || (CMSG_ALIGN((size_t)(cmsg)->cmsg_len) > (size_t)(mhdr)->msg_controllen                    \
                                  - (size_t)((unsigned char*)(cmsg) - (unsigned char*)(mhdr)->msg_control))            \
                          || (((size_t)(mhdr)->msg_controllen                                                          \
                                  - (size_t)((unsigned char*)(cmsg) - (unsigned char*)(mhdr)->msg_control)             \
                                  - CMSG_ALIGN((size_t)(cmsg)->cmsg_len))                                              \
                              < sizeof(struct cmsghdr))                                                                \
                      ? (struct cmsghdr*)0                                                                             \
                      : (struct cmsghdr*)((unsigned char*)(cmsg) + CMSG_ALIGN((size_t)(cmsg)->cmsg_len))))

/// @brief `SO_LINGER` option value.
struct linger {
    /// @brief Whether linger is enabled.
    int l_onoff;
    /// @brief Linger timeout in seconds.
    int l_linger;
};

/// @brief Enable socket-level debugging output.
#define SO_DEBUG 1
/// @brief Bypass routing tables for outbound packets.
#define SO_DONTROUTE 5
/// @brief Deliver out-of-band data inline with normal stream bytes.
#define SO_OOBINLINE 10
/// @brief Configure close linger behaviour (`struct linger`).
#define SO_LINGER 13

/// @brief Configure receive low-water mark in bytes.
#define SO_RCVLOWAT 18
/// @brief Configure transmit low-water mark in bytes.
#define SO_SNDLOWAT 19

/// @brief Listen backlog maximum.
#define SOMAXCONN 128
/// @brief Test whether a socket is at the out-of-band mark.
/// @param sockfd Socket descriptor.
/// @return `1` at the mark, `0` otherwise, `-1` with `errno` set.
int sockatmark(int sockfd);

/// @brief Process out-of-band data flag.
#define MSG_OOB 0x1
/// @brief Bypass routing for this send operation.
#define MSG_DONTROUTE 0x4
/// @brief Control data was truncated due to insufficient buffer capacity.
/// @satisfies VICTORIOS-CORE-002-07
#define MSG_CTRUNC 0x8
/// @brief End-of-record marker flag.
#define MSG_EOR 0x80

#ifdef __cplusplus
}
#endif

#endif
