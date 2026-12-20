#ifndef _VICTORIOS_NETDB_H
#define _VICTORIOS_NETDB_H

#include <features.h>
#include <netinet/in.h>
#include <sys/socket.h>

#ifdef __cplusplus
extern "C" {
#endif

/// @brief Return address suitable for `bind` when `node` is `NULL`.
#define AI_PASSIVE 0x0001
/// @brief Request canonical host name in `ai_canonname`.
#define AI_CANONNAME 0x0002
/// @brief Require numeric host address without `DNS` lookup.
#define AI_NUMERICHOST 0x0004
/// @brief Require numeric port string without service lookup.
#define AI_NUMERICSERV 0x0400

/// @brief Return numeric host string instead of `DNS` reverse lookup.
#define NI_NUMERICHOST 0x01
/// @brief Return numeric port string instead of service name lookup.
#define NI_NUMERICSERV 0x02
/// @brief Treat host lookup failure as an error.
#define NI_NAMEREQD 0x08
/// @brief Look up datagram service name instead of stream service.
#define NI_DGRAM 0x10

/// @brief Address family not supported by `getaddrinfo`.
#define EAI_FAMILY (-6)
/// @brief Host or service name not found.
#define EAI_NONAME (-2)
/// @brief Out of memory during resolution.
#define EAI_MEMORY (-10)
/// @brief System error recorded in `errno`.
#define EAI_SYSTEM (-11)
/// @brief Destination buffer too small for `getnameinfo`.
#define EAI_OVERFLOW (-12)

/// @brief Host not found resolver error (`HOST_NOT_FOUND`).
#define HOST_NOT_FOUND 1
/// @brief Temporary resolver failure (`TRY_AGAIN`).
#define TRY_AGAIN 2
/// @brief Non-recoverable resolver failure (`NO_RECOVERY`).
#define NO_RECOVERY 3
/// @brief Valid name has no requested record (`NO_DATA`).
#define NO_DATA 4

/// @brief Legacy host database entry structure.
struct hostent {
    /// @brief Official host name.
    char* h_name;
    /// @brief Null-terminated alias list.
    char** h_aliases;
    /// @brief Address family (`AF_INET`).
    int h_addrtype;
    /// @brief Address byte length (`4`).
    int h_length;
    /// @brief Null-terminated list of network-order address pointers.
    char** h_addr_list;
};

/// @brief Primary host address pointer compatibility macro.
#define h_addr h_addr_list[0]

/// @brief Service database entry structure.
struct servent {
    /// @brief Official service name.
    char* s_name;
    /// @brief Null-terminated alias list.
    char** s_aliases;
    /// @brief Port number in network byte order.
    int s_port;
    /// @brief Protocol name (`"tcp"` or `"udp"`).
    char* s_proto;
};

/// @brief Protocol database entry structure.
struct protoent {
    /// @brief Official protocol name.
    char* p_name;
    /// @brief Null-terminated alias list.
    char** p_aliases;
    /// @brief Protocol number.
    int p_proto;
};

/// @brief Linked address record returned by `getaddrinfo`.
struct addrinfo {
    /// @brief Input or output `AI_*` flags.
    int ai_flags;
    /// @brief Address family (`AF_*`).
    int ai_family;
    /// @brief Socket type (`SOCK_*`).
    int ai_socktype;
    /// @brief Protocol number (`IPPROTO_*`).
    int ai_protocol;
    /// @brief Byte length of `ai_addr`.
    socklen_t ai_addrlen;
    /// @brief Pointer to socket address structure.
    struct sockaddr* ai_addr;
    /// @brief Optional canonical host name string.
    char* ai_canonname;
    /// @brief Next `addrinfo` node in linked list.
    struct addrinfo* ai_next;
};

/// @brief Return pointer to thread-local resolver error variable.
/// @return Pointer to `h_errno` storage.
int* __h_errno_location(void);

/// @brief Thread-local host resolver error code macro.
#define h_errno (*__h_errno_location())

/// @brief Return human-readable string for `h_errno` code `err`.
/// @param err Resolver error number.
/// @return Constant error description string.
const char* hstrerror(int err);

/// @brief Return human-readable string for `getaddrinfo` error `errcode`.
/// @param errcode `EAI_*` error code.
/// @return Constant error description string.
const char* gai_strerror(int errcode);

/// @brief Resolve `node` and `service` into a linked `addrinfo` list.
/// @param node Host name or numeric address, or `NULL`.
/// @param service Service name or decimal port, or `NULL`.
/// @param hints Optional resolution constraints.
/// @param res Output head pointer for allocated `addrinfo` list.
/// @return Zero on success, or negative `EAI_*` error code.
int getaddrinfo(const char* node, const char* service, const struct addrinfo* hints, struct addrinfo** res);

/// @brief Free an `addrinfo` list allocated by `getaddrinfo`.
/// @param res Head of `addrinfo` list, or `NULL`.
void freeaddrinfo(struct addrinfo* res);

/// @brief Convert socket address `addr` into host and service strings.
/// @param addr Input socket address.
/// @param addrlen Byte length of `addr`.
/// @param host Optional output host buffer.
/// @param hostlen Byte capacity of `host`.
/// @param serv Optional output service buffer.
/// @param servlen Byte capacity of `serv`.
/// @param flags Conversion flags (`NI_*`).
/// @return Zero on success, or negative `EAI_*` error code.
int getnameinfo(const struct sockaddr* addr, socklen_t addrlen, char* host, socklen_t hostlen, char* serv,
    socklen_t servlen, int flags);

#ifdef _VICTORIOS_LEGACY_ISSUE7
/// @brief Resolve host name `name` into a static `hostent` record.
/// @param name Host name or dotted `IPv4` address.
/// @return Pointer to static `hostent`, or `NULL` with `h_errno` set.
struct hostent* gethostbyname(const char* name);

/// @brief Resolve binary address `addr` into a static `hostent` record.
/// @param addr Binary address pointer.
/// @param len Byte length of `addr`.
/// @param type Address family (`AF_INET`).
/// @return Pointer to static `hostent`, or `NULL`.
struct hostent* gethostbyaddr(const void* addr, socklen_t len, int type);
#endif

/// @brief Look up service `name` and optional `proto` in `/etc/services`.
/// @param name Service name string.
/// @param proto Optional protocol filter (`"tcp"` or `"udp"`).
/// @return Pointer to static `servent`, or `NULL`.
struct servent* getservbyname(const char* name, const char* proto);

/// @brief Look up network-order `port` and optional `proto` in `/etc/services`.
/// @param port Network-order port number.
/// @param proto Optional protocol filter (`"tcp"` or `"udp"`).
/// @return Pointer to static `servent`, or `NULL`.
struct servent* getservbyport(int port, const char* proto);

/// @brief Highest reserved port number.
#define IPPORT_RESERVED 1024
/// @brief Lowest user-reserved port number.
#define IPPORT_USERRESERVED 5000
/// @brief Network database entry.
struct netent {
    /// @brief Official network name.
    char* n_name;
    /// @brief Alias list, null-terminated.
    char** n_aliases;
    /// @brief Address family (`AF_INET`).
    int n_addrtype;
    /// @brief Network address length in bytes.
    uint32_t n_net;
};

/// @brief `getaddrinfo` request flags.
#define AI_V4MAPPED 0x0008
#define AI_ALL 0x0010
#define AI_ADDRCONFIG 0x0020
#define AI_IDN 0x0040

/// @brief `getnameinfo` request flags.
#define NI_NOFQDN 0x04

/// @brief `getnameinfo` numeric scope flag.
#define NI_NUMERICSCOPE 0x20

/// @brief `getaddrinfo` error codes.
#define EAI_AGAIN -3
#define EAI_BADFLAGS -1
#define EAI_FAIL -4
#define EAI_SERVICE -8
#define EAI_SOCKTYPE -7

/// @brief Close the host database.
void endhostent(void);
/// @brief Open the host database.
void sethostent(int stayopen);
/// @brief Get the next host database entry.
struct hostent* gethostent(void);
/// @brief Close the network database.
void endnetent(void);
/// @brief Open the network database.
void setnetent(int stayopen);
/// @brief Get the next network database entry.
struct netent* getnetent(void);
/// @brief Close the protocol database.
void endprotoent(void);
/// @brief Open the protocol database.
void setprotoent(int stayopen);
/// @brief Get the next protocol database entry.
struct protoent* getprotoent(void);
/// @brief Close the service database.
void endservent(void);
/// @brief Open the service database.
void setservent(int stayopen);
/// @brief Get the next service database entry.
struct servent* getservent(void);
/// @brief Get a network entry by address.
/// @param net Network number.
/// @param type Address family.
/// @return Matching entry, or `NULL`.
struct netent* getnetbyaddr(uint32_t net, int type);
/// @brief Get a network entry by name.
/// @param name Network name.
/// @return Matching entry, or `NULL`.
struct netent* getnetbyname(const char* name);
/// @brief Get a protocol entry by name.
/// @param name Protocol name.
/// @return Matching entry, or `NULL`.
struct protoent* getprotobyname(const char* name);
/// @brief Get a protocol entry by number.
/// @param proto Protocol number.
/// @return Matching entry, or `NULL`.
struct protoent* getprotobynumber(int proto);
/// @brief Get a service entry by name.
/// @param name Service name.
/// @param proto Protocol name, or `NULL`.
/// @return Matching entry, or `NULL`.
struct servent* getservbyname(const char* name, const char* proto);
/// @brief Get a service entry by port.
/// @param port Port number in network byte order.
/// @param proto Protocol name, or `NULL`.
/// @return Matching entry, or `NULL`.
struct servent* getservbyport(int port, const char* proto);
#ifdef __cplusplus
}
#endif

#endif
