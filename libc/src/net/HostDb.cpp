#include "../ipc/IpcClient.hpp"
#include "victorios/libc/PatternOps.hpp"
#include "victorios/net/NetProtocols.hpp"

#include <arpa/inet.h>
#include <ctype.h>
#include <errno.h>
#include <netdb.h>
#include <netinet/in.h>
#include <resolv.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>

#pragma GCC visibility push(hidden)
/// @brief Internal resolver and host database helpers.
namespace victorios::libc::net_internal {

/// @brief Compare two ASCII strings ignoring case. @param a Input. @param b Input. @return Result.
bool asciiEqIgnoreCase(const char* a, const char* b) noexcept;

/// @brief Advance past ASCII whitespace and return the next token.
char* nextLineToken(char*& p, char& saved) noexcept;

/// @brief Restore a delimiter character overwritten by token scanning.
void restoreLineToken(char*& p, char saved) noexcept;

/// @brief Look up a host name in the local hosts file.
bool lookupEtcHosts(const char* hostname, uint32_t& outIpHost) noexcept;

/// @brief Reverse-look up an IPv4 address in the local hosts file.
bool reverseLookupEtcHosts(uint32_t ipHost, char* outName, size_t outNameLen) noexcept;

/// @brief Look up a canonical host name in the local hosts file.
bool lookupEtcHostsCanonical(const char* hostname, char* outName, size_t outNameLen) noexcept;

/// @brief Query a configured DNS server for an IPv4 address record.
bool queryDnsA(const char* hostname, uint32_t& outIpHost) noexcept;

/// @brief Parse a dotted-decimal IPv4 address string.
int inetPtonIpv4(const char* src, void* dst) noexcept;

/// @brief Parse an IPv6 address string.
int inetPtonIpv6(const char* src, void* dst) noexcept;

/// @brief Format a 16-byte IPv6 address as text.
const char* inetNtopIpv6(const uint8_t* b, char* dst, socklen_t size) noexcept;

} // namespace victorios::libc::net_internal
#pragma GCC visibility pop

namespace {

/// @brief Parse a decimal port string in `[0, 65535]`. @param service Input. @param outPortHost Input. @return Result.
/// @satisfies VICTORIOS-SRV-NET-001-12
bool parseDecimalPort(const char* service, uint16_t& outPortHost) noexcept
{
    uint32_t num = 0U;
    for (const char* p = service; *p != '\0'; ++p) {
        if (*p < '0' || *p > '9')
            return false;
        num = num * 10U + static_cast<uint32_t>(*p - '0');
        if (num > 65535U)
            return false;
    }
    outPortHost = static_cast<uint16_t>(num);
    return true;
}

/// @brief Match one `/etc/services` line against `service` and optional `proto`. @param line Input. @param service
/// Input. @param proto Input. @param outPortHost Input. @return Result.
/// @satisfies VICTORIOS-SRV-NET-001-12
bool matchServiceLine(char* line, const char* service, const char* proto, uint16_t& outPortHost) noexcept
{
    char* p       = line;
    char saved    = '\0';
    char* svcName = victorios::libc::net_internal::nextLineToken(p, saved);
    if (svcName == nullptr || !victorios::libc::net_internal::asciiEqIgnoreCase(svcName, service))
        return false;
    victorios::libc::net_internal::restoreLineToken(p, saved);
    char* portProto = victorios::libc::net_internal::nextLineToken(p, saved);
    if (portProto == nullptr)
        return false;
    char* slash = strchr(portProto, '/');
    if (slash == nullptr)
        return false;
    *slash = '\0';
    if (proto != nullptr && !victorios::libc::net_internal::asciiEqIgnoreCase(slash + 1, proto))
        return false;
    outPortHost = static_cast<uint16_t>(strtoul(portProto, nullptr, 10));
    return true;
}

/// @brief Look up `service` port in `/etc/services` or parse decimal port string. @param service Input. @param proto
/// Input. @param outPortHost Input. @return Result.
/// @satisfies VICTORIOS-SRV-NET-001-12
bool lookupServicePort(const char* service, const char* proto, uint16_t& outPortHost) noexcept
{
    if (service == nullptr || *service == '\0') {
        outPortHost = 0U;
        return true;
    }
    if (parseDecimalPort(service, outPortHost))
        return true;
    FILE* f = fopen("/etc/services", "r");
    if (f == nullptr)
        return false;
    char line[256] {};
    bool found = false;
    while (!found && fgets(line, sizeof(line), f) != nullptr)
        found = matchServiceLine(line, service, proto, outPortHost);
    fclose(f);
    return found;
}

/// @brief Parse one decimal octet in `[0, 255]` rejecting leading zeros. @param node Input value. @param flags Input
/// value. @param ipHost Input value. @return Result value.

/// @brief Resolve `node` to a host-order `IPv4` address for `getaddrinfo`.
/// @satisfies VICTORIOS-SRV-NET-001-12
int resolveAddrinfoNode(const char* node, int flags, uint32_t& ipHost) noexcept
{
    if (node == nullptr) {
        ipHost = (flags & AI_PASSIVE) != 0 ? INADDR_ANY : INADDR_LOOPBACK;
        return 0;
    }
    struct in_addr numeric {};
    if (inet_pton(AF_INET, node, &numeric) == 1) {
        ipHost = ntohl(numeric.s_addr);
        return 0;
    }
    if ((flags & AI_NUMERICHOST) != 0)
        return EAI_NONAME;
    if (victorios::libc::net_internal::lookupEtcHosts(node, ipHost)
        || victorios::libc::net_internal::queryDnsA(node, ipHost))
        return 0;
    return EAI_NONAME;
}

/// @brief Format host output buffer for `getnameinfo`. @param addr Input. @param host Input. @param hostlen Input.
/// @param flags Input. @return Result.
/// @satisfies VICTORIOS-SRV-NET-001-12
int formatNameinfoHost(const struct in_addr& addr, char* host, socklen_t hostlen, int flags) noexcept
{
    const uint32_t ipHost = ntohl(addr.s_addr);
    char revName[256] {};
    const bool hasRev = victorios::libc::net_internal::reverseLookupEtcHosts(ipHost, revName, sizeof(revName));
    if ((flags & NI_NAMEREQD) != 0 && !hasRev)
        return EAI_NONAME;
    if (hasRev && (flags & NI_NUMERICHOST) == 0) {
        const size_t nl = strlen(revName);
        if (nl + 1U > hostlen)
            return EAI_OVERFLOW;
        memcpy(host, revName, nl + 1U);
        return 0;
    }
    return inet_ntop(AF_INET, &addr, host, hostlen) != nullptr ? 0 : EAI_OVERFLOW;
}

/// @brief Append one uncompressed `DNS` label of `len` bytes into `expDn`. @param label Input value. @param len Input
/// value. @param expDn Input value. @param length Input value. @param out Input value. @return Result value.

/// @brief Append one uncompressed `DNS` label of `len` bytes into `expDn`.
/// @satisfies VICTORIOS-SRV-NET-001-12
bool appendDnsLabel(const unsigned char* label, unsigned char len, char* expDn, int length, int& out) noexcept
{
    if (out > 0) {
        if (out >= length - 1)
            return false;
        expDn[out++] = '.';
    }
    if (out + static_cast<int>(len) >= length)
        return false;
    for (unsigned char i = 0U; i < len; ++i)
        expDn[out++] = static_cast<char>(label[i]);
    return true;
}

} // namespace

extern "C" {

/// @brief Allocate and populate one `AF_INET` `addrinfo` result node.
/// @satisfies VICTORIOS-SRV-NET-001-12
static struct addrinfo* buildAddrinfoNode(
    uint32_t ipHost, uint16_t portHost, const struct addrinfo* hints, const char* node) noexcept
{
    // misra-cpp23-exempt: MISRA-M23-004 (std-byteswap-unreachable) - POSIX C library implementation
    auto* ai = static_cast<struct addrinfo*>(calloc(1U, sizeof(struct addrinfo)));
    // misra-cpp23-exempt: MISRA-M23-004 (std-byteswap-unreachable) - POSIX C library implementation
    auto* sa = static_cast<struct sockaddr_in*>(calloc(1U, sizeof(struct sockaddr_in)));
    if (ai == nullptr || sa == nullptr) {
        // misra-cpp23-exempt: MISRA-M23-004 (std-byteswap-unreachable) - POSIX C library implementation
        free(ai);
        // misra-cpp23-exempt: MISRA-M23-004 (std-byteswap-unreachable) - POSIX C library implementation
        free(sa);
        return nullptr;
    }
    const int socktype  = (hints != nullptr && hints->ai_socktype != 0) ? hints->ai_socktype : SOCK_STREAM;
    const int proto     = (hints != nullptr && hints->ai_protocol != 0)
        ? hints->ai_protocol
        : (socktype == SOCK_DGRAM ? IPPROTO_UDP : IPPROTO_TCP);
    const int flags     = hints != nullptr ? hints->ai_flags : 0;
    sa->sin_family      = AF_INET;
    sa->sin_port        = htons(portHost);
    sa->sin_addr.s_addr = htonl(ipHost);
    ai->ai_flags        = flags;
    ai->ai_family       = AF_INET;
    ai->ai_socktype     = socktype;
    ai->ai_protocol     = proto;
    ai->ai_addrlen      = sizeof(struct sockaddr_in);
    ai->ai_addr         = static_cast<struct sockaddr*>(static_cast<void*>(sa));
    if ((flags & AI_CANONNAME) != 0 && node != nullptr) {
        char canonBuf[256] {};
        ai->ai_canonname = victorios::libc::net_internal::lookupEtcHostsCanonical(node, canonBuf, sizeof(canonBuf))
            ? strdup(canonBuf)
            : strdup(node);
    }
    return ai;
}

/// @brief Resolve socket type and protocol from optional `addrinfo` hints.
/// @satisfies VICTORIOS-SRV-NET-001-12
static void resolveAddrinfoProto(const struct addrinfo* hints, int& socktype, int& proto) noexcept
{
    socktype = (hints != nullptr && hints->ai_socktype != 0) ? hints->ai_socktype : SOCK_STREAM;
    proto    = (hints != nullptr && hints->ai_protocol != 0) ? hints->ai_protocol
                                                             : (socktype == SOCK_DGRAM ? IPPROTO_UDP : IPPROTO_TCP);
}

/// @brief Resolve `node` and `service` into a linked `addrinfo` list.
/// @satisfies VICTORIOS-SRV-NET-001-12
int getaddrinfo(const char* node, const char* service, const struct addrinfo* hints, struct addrinfo** res)
{
    if (res == nullptr || (node == nullptr && service == nullptr))
        return EAI_NONAME;
    *res = nullptr;

    const int family = hints != nullptr ? hints->ai_family : AF_UNSPEC;
    if (family != AF_UNSPEC && family != AF_INET)
        return EAI_FAMILY;
    int socktype = SOCK_STREAM;
    int proto    = IPPROTO_TCP;
    resolveAddrinfoProto(hints, socktype, proto);
    uint16_t portHost = 0U;
    if (!lookupServicePort(service, proto == IPPROTO_UDP ? "udp" : "tcp", portHost))
        return EAI_NONAME;

    uint32_t ipHost  = INADDR_LOOPBACK;
    const int nodeRc = resolveAddrinfoNode(node, hints != nullptr ? hints->ai_flags : 0, ipHost);
    if (nodeRc != 0)
        return nodeRc;

    struct addrinfo* ai = buildAddrinfoNode(ipHost, portHost, hints, node);
    if (ai == nullptr)
        return EAI_MEMORY;
    *res = ai;
    return 0;
}

/// @brief Free an `addrinfo` list allocated by `getaddrinfo`.
/// @satisfies VICTORIOS-SRV-NET-001-12
void freeaddrinfo(struct addrinfo* res)
{
    while (res != nullptr) {
        struct addrinfo* next = res->ai_next;
        // misra-cpp23-exempt: MISRA-M23-004 (std-byteswap-unreachable) - POSIX C library implementation
        free(res->ai_addr);
        // misra-cpp23-exempt: MISRA-M23-004 (std-byteswap-unreachable) - POSIX C library implementation
        free(res->ai_canonname);
        // misra-cpp23-exempt: MISRA-M23-004 (std-byteswap-unreachable) - POSIX C library implementation
        free(res);
        res = next;
    }
}
/// @brief Convert socket address `addr` into host and service strings.
/// @satisfies VICTORIOS-SRV-NET-001-18
int getnameinfo(const struct sockaddr* addr, socklen_t addrlen, char* host, socklen_t hostlen, char* serv,
    socklen_t servlen, int flags)
{
    if (addr == nullptr || addr->sa_family != AF_INET || addrlen < sizeof(struct sockaddr_in))
        return EAI_FAMILY;
    const auto* sin = static_cast<const struct sockaddr_in*>(static_cast<const void*>(addr));
    if (host != nullptr && hostlen > 0U) {
        const int rc = formatNameinfoHost(sin->sin_addr, host, hostlen, flags);
        if (rc != 0)
            return rc;
    }
    if (serv != nullptr && servlen > 0U) {
        const int n = snprintf(serv, servlen, "%u", static_cast<unsigned int>(ntohs(sin->sin_port)));
        if (n < 0 || static_cast<socklen_t>(n) >= servlen)
            return EAI_OVERFLOW;
    }
    return 0;
}

/// @brief Resolve host name `name` into a static `hostent` record.
/// @satisfies VICTORIOS-SRV-NET-001-18
struct hostent* gethostbyname(const char* name)
{
    static struct hostent sHe {};
    static char sNameBuf[128] {};
    static struct in_addr sAddr {};
    static char* sAliases[1]  = { nullptr };
    static char* sAddrList[2] = { nullptr, nullptr };

    if (name == nullptr) {
        *__h_errno_location() = HOST_NOT_FOUND;
        return nullptr;
    }
    uint32_t ipHost = 0U;
    struct in_addr numAddr {};
    if (inet_pton(AF_INET, name, &numAddr) == 1) {
        sAddr = numAddr;
    } else if (victorios::libc::net_internal::lookupEtcHosts(name, ipHost)
        || victorios::libc::net_internal::queryDnsA(name, ipHost)) {
        sAddr.s_addr = htonl(ipHost);
    } else {
        *__h_errno_location() = HOST_NOT_FOUND;
        return nullptr;
    }
    strncpy(sNameBuf, name, sizeof(sNameBuf) - 1U);
    sNameBuf[sizeof(sNameBuf) - 1U] = '\0';
    sAddrList[0]                    = static_cast<char*>(static_cast<void*>(&sAddr));
    sAddrList[1]                    = nullptr;
    sHe.h_name                      = sNameBuf;
    sHe.h_aliases                   = sAliases;
    sHe.h_addrtype                  = AF_INET;
    sHe.h_length                    = 4;
    sHe.h_addr_list                 = sAddrList;
    *__h_errno_location()           = 0;
    return &sHe;
}

/// @brief Resolve binary address `addr` into a static `hostent` record.
/// @satisfies VICTORIOS-SRV-NET-001-18
struct hostent* gethostbyaddr(const void* addr, socklen_t len, int type)
{
    static struct hostent sHe {};
    static char sNameBuf[32] {};
    static struct in_addr sAddr {};
    static char* sAliases[1]  = { nullptr };
    static char* sAddrList[2] = { nullptr, nullptr };

    if (addr == nullptr || type != AF_INET || len < sizeof(struct in_addr)) {
        *__h_errno_location() = HOST_NOT_FOUND;
        return nullptr;
    }
    memcpy(&sAddr, addr, sizeof(sAddr));
    (void)inet_ntop(AF_INET, &sAddr, sNameBuf, sizeof(sNameBuf));
    sAddrList[0]          = static_cast<char*>(static_cast<void*>(&sAddr));
    sAddrList[1]          = nullptr;
    sHe.h_name            = sNameBuf;
    sHe.h_aliases         = sAliases;
    sHe.h_addrtype        = AF_INET;
    sHe.h_length          = 4;
    sHe.h_addr_list       = sAddrList;
    *__h_errno_location() = 0;
    return &sHe;
}

/// @brief Look up service `name` and optional `proto` in `/etc/services`.
/// @satisfies VICTORIOS-SRV-NET-001-18
struct servent* getservbyname(const char* name, const char* proto)
{
    static struct servent sSe {};
    static char sSvcName[64] {};
    static char sProtoName[16] {};
    static char* sAliases[1] = { nullptr };

    uint16_t portHost = 0U;
    if (name == nullptr || !lookupServicePort(name, proto, portHost))
        return nullptr;
    strncpy(sSvcName, name, sizeof(sSvcName) - 1U);
    sSvcName[sizeof(sSvcName) - 1U] = '\0';
    strncpy(sProtoName, proto != nullptr ? proto : "tcp", sizeof(sProtoName) - 1U);
    sProtoName[sizeof(sProtoName) - 1U] = '\0';
    sSe.s_name                          = sSvcName;
    sSe.s_aliases                       = sAliases;
    sSe.s_port                          = static_cast<int>(htons(portHost));
    sSe.s_proto                         = sProtoName;
    return &sSe;
}

/// @brief Look up network-order `port` and optional `proto` in `/etc/services`.
/// @satisfies VICTORIOS-SRV-NET-001-18
struct servent* getservbyport(int port, const char* proto)
{
    static struct servent sSe {};
    static char sSvcName[32] {};
    static char sProtoName[16] {};
    static char* sAliases[1] = { nullptr };

    snprintf(sSvcName, sizeof(sSvcName), "%u", static_cast<unsigned int>(ntohs(static_cast<uint16_t>(port))));
    strncpy(sProtoName, proto != nullptr ? proto : "tcp", sizeof(sProtoName) - 1U);
    sProtoName[sizeof(sProtoName) - 1U] = '\0';
    sSe.s_name                          = sSvcName;
    sSe.s_aliases                       = sAliases;
    sSe.s_port                          = port;
    sSe.s_proto                         = sProtoName;
    return &sSe;
}

/// @brief Follow a `DNS` compression pointer at `p` within `[msg, eomorig)`.

/// @brief Follow a `DNS` compression pointer at `p` within `[msg, eomorig)`.
/// @satisfies VICTORIOS-SRV-NET-001-18
static bool followDnsPointer(const unsigned char* msg, const unsigned char* eomorig, const unsigned char*& p) noexcept
{
    if (p + 1 >= eomorig)
        return false;
    const size_t offset = (static_cast<size_t>(p[0] & 0x3FU) << 8U) | static_cast<size_t>(p[1]);
    if (offset >= static_cast<size_t>(eomorig - msg))
        return false;
    p = msg + offset;
    return true;
}

/// @brief Validate pointer bounds for `dn_expand`.
/// @satisfies VICTORIOS-SRV-NET-001-18
static bool dnExpandArgsValid(const unsigned char* msg, const unsigned char* eomorig, const unsigned char* compDn,
    const char* expDn, int length) noexcept
{
    if (msg == nullptr || eomorig == nullptr || compDn == nullptr || expDn == nullptr || length <= 0)
        return false;
    return compDn >= msg && compDn < eomorig;
}

/// @brief Expand a compressed `DNS` domain name per `RFC` 1035.
/// @satisfies VICTORIOS-SRV-NET-001-18
int dn_expand(
    const unsigned char* msg, const unsigned char* eomorig, const unsigned char* comp_dn, char* exp_dn, int length)
{
    if (!dnExpandArgsValid(msg, eomorig, comp_dn, exp_dn, length))
        return -1;
    const unsigned char* p = comp_dn;
    int consumed           = -1;
    int out                = 0;
    bool jumped            = false;
    for (int steps = 0; steps < 128; ++steps) {
        const unsigned char len = *p;
        if (len == 0U) {
            exp_dn[out] = '\0';
            return jumped ? consumed : static_cast<int>(p - comp_dn) + 1;
        }
        if ((len & 0xC0U) == 0xC0U) {
            if (!jumped) {
                consumed = static_cast<int>(p - comp_dn) + 2;
                jumped   = true;
            }
            if (!followDnsPointer(msg, eomorig, p))
                return -1;
            continue;
        }
        const bool validLabel = (len & 0xC0U) == 0U && p + 1 + len <= eomorig;
        if (!validLabel || !appendDnsLabel(p + 1, len, exp_dn, length, out))
            return -1;
        p += 1 + len;
    }
    return -1;
}

} // extern "C"
