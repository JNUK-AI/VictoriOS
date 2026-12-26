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

/// @brief Compare two ASCII strings ignoring case.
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

/// @brief Write a 16-bit value in big-endian order into a byte buffer. @param p Input. @param v Input.
/// @satisfies VICTORIOS-SRV-NET-001-06
void writeBe16(uint8_t* p, uint16_t v) noexcept
{
    p[0] = static_cast<uint8_t>(v >> 8U);
    p[1] = static_cast<uint8_t>(v & 0xFFU);
}

/// @brief Compare two ASCII strings ignoring case. @param line Input value. @param hostname Input value. @param outName
/// Input value. @param outNameLen Input value. @return Result value.

/// @brief Match one `/etc/hosts` line against `hostname` and copy its canonical name.
/// @satisfies VICTORIOS-SRV-NET-001-06
bool matchHostsCanonicalLine(char* line, const char* hostname, char* outName, size_t outNameLen) noexcept
{
    char* p        = line;
    char saved     = '\0';
    char* ipTok    = victorios::libc::net_internal::nextLineToken(p, saved);
    uint32_t tmpIp = 0U;
    if (ipTok == nullptr || (!victorios::libc::parseIpv4(ipTok, tmpIp) && strncmp(ipTok, "::", 2U) != 0))
        return false;
    victorios::libc::net_internal::restoreLineToken(p, saved);
    char* canonTok = victorios::libc::net_internal::nextLineToken(p, saved);
    if (canonTok == nullptr)
        return false;
    char canonCopy[256] {};
    strncpy(canonCopy, canonTok, sizeof(canonCopy) - 1U);
    if (victorios::libc::net_internal::asciiEqIgnoreCase(canonCopy, hostname)) {
        strncpy(outName, canonCopy, outNameLen - 1U);
        outName[outNameLen - 1U] = '\0';
        return true;
    }
    victorios::libc::net_internal::restoreLineToken(p, saved);
    char* aliasTok = nullptr;
    while ((aliasTok = victorios::libc::net_internal::nextLineToken(p, saved)) != nullptr) {
        if (victorios::libc::net_internal::asciiEqIgnoreCase(aliasTok, hostname)) {
            strncpy(outName, canonCopy, outNameLen - 1U);
            outName[outNameLen - 1U] = '\0';
            return true;
        }
        victorios::libc::net_internal::restoreLineToken(p, saved);
    }
    return false;
}

/// @brief Look up canonical name for `hostname` in `/etc/hosts`. @param outServerHost Input value. @return Result
/// value.

/// @brief Read first `IPv4` `nameserver` from `/etc/resolv.conf`.
/// @satisfies VICTORIOS-SRV-NET-001-06
bool readResolvConf(uint32_t& outServerHost) noexcept
{
    FILE* f = fopen("/etc/resolv.conf", "r");
    if (f == nullptr)
        return false;
    char line[256] {};
    bool found = false;
    while (!found && fgets(line, sizeof(line), f) != nullptr) {
        char* p    = line;
        char saved = '\0';
        char* key  = victorios::libc::net_internal::nextLineToken(p, saved);
        if (key == nullptr || strcmp(key, "nameserver") != 0)
            continue;
        victorios::libc::net_internal::restoreLineToken(p, saved);
        char* val = victorios::libc::net_internal::nextLineToken(p, saved);
        if (val != nullptr && victorios::libc::parseIpv4(val, outServerHost))
            found = true;
    }
    fclose(f);
    return found;
}

/// @brief Wait for a validated `DNS` `A`-record reply matching `txid` and `nsHost`. @param fd Input. @param nsHost
/// Input. @param txid Input. @param hostname Input. @param outIpHost Input. @return Result.
/// @satisfies VICTORIOS-SRV-NET-001-06
bool recvDnsAReply(int fd, uint32_t nsHost, uint16_t txid, const char* hostname, uint32_t& outIpHost) noexcept
{
    uint8_t resp[512] {};
    for (size_t attempt = 0U; attempt < 4U; ++attempt) {
        struct sockaddr_in from {};
        socklen_t fromLen = sizeof(from);
        const ssize_t rLen
            = recvfrom(fd, resp, sizeof(resp), 0, static_cast<struct sockaddr*>(static_cast<void*>(&from)), &fromLen);
        if (rLen < static_cast<ssize_t>(victorios::net::kDnsHeaderLen))
            return false;
        if (fromLen < sizeof(struct sockaddr_in) || from.sin_family != AF_INET || ntohl(from.sin_addr.s_addr) != nsHost
            || ntohs(from.sin_port) != 53U)
            continue;
        if (victorios::net::parseDnsAReply(victorios::types::Span<const uint8_t>(resp, static_cast<size_t>(rLen)), txid,
                victorios::types::StringView(hostname), outIpHost)) {
            return true;
        }
    }
    return false;
}

/// @brief Perform a validated `UDP` `DNS` `A`-record query with randomized `TXID`. @param p Input value. @param out
/// Input value. @return Result value.

/// @brief Parse one decimal octet in `[0, 255]` rejecting leading zeros.
/// @satisfies VICTORIOS-SRV-NET-001-06
bool parseStrictOctet(const char*& p, uint32_t& out) noexcept
{
    if (*p < '0' || *p > '9')
        return false;
    if (p[0] == '0' && p[1] >= '0' && p[1] <= '9')
        return false;
    uint32_t v = 0U;
    while (*p >= '0' && *p <= '9') {
        v = v * 10U + static_cast<uint32_t>(*p - '0');
        if (v > 255U)
            return false;
        ++p;
    }
    out = v;
    return true;
}

/// @brief Parse a dotted-quad `IPv4` address for `inet_pton`. @param p Input value. @param groups Input value. @param
/// count Input value. @return Result value.

/// @brief Parse an embedded `IPv4` tail inside an `IPv6` address string.
/// @satisfies VICTORIOS-SRV-NET-001-06
bool parseEmbeddedIpv4(const char*& p, uint16_t groups[8], int& count) noexcept
{
    uint32_t parts[4] {};
    const char* q = p;
    for (int part = 0; part < 4; ++part) {
        if (!parseStrictOctet(q, parts[part]))
            return false;
        if (part < 3) {
            if (*q != '.')
                return false;
            ++q;
        }
    }
    if (*q != '\0' && *q != ':')
        return false;
    const uint32_t ip = (parts[0] << 24U) | (parts[1] << 16U) | (parts[2] << 8U) | parts[3];
    groups[count++]   = static_cast<uint16_t>(ip >> 16U);
    groups[count++]   = static_cast<uint16_t>(ip & 0xFFFFU);
    p                 = q;
    return true;
}

/// @brief Parse one 1-to-4 hex-digit `IPv6` group. @param p Input. @param out Input. @return Result.
/// @satisfies VICTORIOS-SRV-NET-001-06
bool parseIpv6HexGroup(const char*& p, uint16_t& out) noexcept
{
    uint32_t v = 0U;
    int digits = 0;
    while (isxdigit(static_cast<unsigned char>(*p))) {
        const char c     = *p;
        const uint32_t d = c <= '9' ? static_cast<uint32_t>(c - '0')
            : c <= 'F'              ? static_cast<uint32_t>(c - 'A' + 10)
                                    : static_cast<uint32_t>(c - 'a' + 10);
        v                = v * 16U + d;
        ++digits;
        ++p;
    }
    if (digits == 0 || digits > 4)
        return false;
    out = static_cast<uint16_t>(v);
    return true;
}

/// @brief Write parsed `IPv6` groups and optional `::` compression into `out`. @param groups Input. @param count Input.
/// @param compressAt Input. @param out Input.
/// @satisfies VICTORIOS-SRV-NET-001-06
void emitIpv6Groups(const uint16_t groups[8], int count, int compressAt, uint8_t* out) noexcept
{
    for (int i = 0; i < 16; ++i)
        out[i] = 0U;
    int idx = 0;
    if (compressAt < 0) {
        for (int i = 0; i < 8; ++i, idx += 2)
            writeBe16(out + idx, groups[i]);
        return;
    }
    for (int i = 0; i < compressAt; ++i, idx += 2)
        writeBe16(out + idx, groups[i]);
    idx += (8 - count) * 2;
    for (int i = compressAt; i < count; ++i, idx += 2)
        writeBe16(out + idx, groups[i]);
}

/// @brief Advance past a single `:` or `::` delimiter between `IPv6` groups. @param p Input. @param compressAt Input.
/// @param count Input. @param done Input. @return Result.
/// @satisfies VICTORIOS-SRV-NET-001-06
bool consumeIpv6Colon(const char*& p, int& compressAt, int count, bool& done) noexcept
{
    if (*p == '\0') {
        done = true;
        return true;
    }
    if (*p != ':')
        return false;
    if (p[1] == ':') {
        if (compressAt >= 0)
            return false;
        compressAt = count;
        p += 2;
        done = (*p == '\0');
        return true;
    }
    ++p;
    return *p != '\0';
}

/// @brief Parse the next `IPv6` hex group or embedded `IPv4` tail. @param p Input. @param groups Input. @param count
/// Input. @return Result.
/// @satisfies VICTORIOS-SRV-NET-001-06
bool parseIpv6Segment(const char*& p, uint16_t groups[8], int& count) noexcept
{
    const char* segColon = strchr(p, ':');
    const char* segDot   = strchr(p, '.');
    if (segDot != nullptr && (segColon == nullptr || segDot < segColon) && count <= 6)
        return parseEmbeddedIpv4(p, groups, count);
    uint16_t val = 0U;
    if (!parseIpv6HexGroup(p, val))
        return false;
    groups[count++] = val;
    return true;
}

/// @brief Parse an `IPv6` presentation string for `inet_pton`. @param b Input value. @param dst Input value. @param
/// size Input value. @return Result value.

/// @brief Format an IPv4-mapped IPv6 address into `dst`.
/// @satisfies VICTORIOS-SRV-NET-001-19
const char* formatIpv6Mapped(const uint8_t* b, char* dst, socklen_t size) noexcept
{
    char quad[16] {};
    const uint32_t v4 = (static_cast<uint32_t>(b[12]) << 24U) | (static_cast<uint32_t>(b[13]) << 16U)
        | (static_cast<uint32_t>(b[14]) << 8U) | static_cast<uint32_t>(b[15]);
    if (!victorios::libc::formatIpv4(v4, quad, sizeof(quad))) {
        errno = ENOSPC;
        return nullptr;
    }
    const int n = snprintf(dst, size, "::ffff:%s", quad);
    if (n < 0 || static_cast<socklen_t>(n) >= size) {
        errno = ENOSPC;
        return nullptr;
    }
    return dst;
}

/// @brief Find the longest run of two or more zero 16-bit groups in `b`. @param b Input. @param bestStart Input. @param
/// bestLen Input.
/// @satisfies VICTORIOS-SRV-NET-001-19
void findIpv6ZeroRun(const uint8_t* b, int& bestStart, int& bestLen) noexcept
{
    bestStart    = -1;
    bestLen      = 0;
    int curStart = -1;
    int curLen   = 0;
    for (int i = 0; i < 8; ++i) {
        const uint16_t g = static_cast<uint16_t>((b[i * 2] << 8U) | b[i * 2 + 1]);
        if (g == 0U) {
            if (curStart < 0)
                curStart = i;
            if (++curLen > bestLen) {
                bestLen   = curLen;
                bestStart = curStart;
            }
        } else {
            curStart = -1;
            curLen   = 0;
        }
    }
    if (bestLen < 2) {
        bestStart = -1;
        bestLen   = 0;
    }
}

/// @brief Append one lowercase hex `IPv6` group with optional leading `:` into `dst`. @param dst Input. @param size
/// Input. @param pos Input. @param val Input. @param needSep Input. @return Result.
/// @satisfies VICTORIOS-SRV-NET-001-19
bool appendIpv6HexGroup(char* dst, socklen_t size, size_t& pos, uint16_t val, bool needSep) noexcept
{
    char tmp[8] {};
    int n = 0;
    if (val == 0U) {
        tmp[n++] = '0';
    } else {
        while (val != 0U) {
            tmp[n++] = "0123456789abcdef"[val & 0xFU];
            val >>= 4U;
        }
    }
    if (pos + static_cast<size_t>(n) + 2U >= size)
        return false;
    if (needSep)
        dst[pos++] = ':';
    while (n > 0)
        dst[pos++] = tmp[--n];
    return true;
}

/// @brief Format a 16-byte `IPv6` address into `dst`.

} // namespace

#pragma GCC visibility push(hidden)
/// @brief Internal resolver helper definitions.
namespace victorios::libc::net_internal {

/// @brief Compare two ASCII strings ignoring case.
/// @satisfies VICTORIOS-SRV-NET-001-19
bool asciiEqIgnoreCase(const char* a, const char* b) noexcept
{
    if (a == nullptr || b == nullptr)
        return false;
    while (*a != '\0' && *b != '\0') {
        if (tolower(static_cast<unsigned char>(*a)) != tolower(static_cast<unsigned char>(*b)))
            return false;
        ++a;
        ++b;
    }
    return *a == '\0' && *b == '\0';
}

/// @brief Advance `p` past ASCII whitespace and extract the next non-comment token. @param p Input. @param saved Input.
/// @return Result.
/// @satisfies VICTORIOS-SRV-NET-001-19
char* nextLineToken(char*& p, char& saved) noexcept
{
    while (*p != '\0' && isspace(static_cast<unsigned char>(*p)))
        ++p;
    if (*p == '#' || *p == '\0')
        return nullptr;
    char* start = p;
    while (*p != '\0' && !isspace(static_cast<unsigned char>(*p)) && *p != '#')
        ++p;
    saved = *p;
    *p    = '\0';
    return start;
}

/// @brief Restore a saved delimiter character after `nextLineToken`. @param p Input. @param saved Input.
/// @satisfies VICTORIOS-SRV-NET-001-19
void restoreLineToken(char*& p, char saved) noexcept
{
    *p = saved;
}

/// @brief Look up `hostname` in `/etc/hosts` and return host-order `IPv4` address. @param hostname Input. @param
/// outIpHost Input. @return Result.
/// @satisfies VICTORIOS-SRV-NET-001-19
bool lookupEtcHosts(const char* hostname, uint32_t& outIpHost) noexcept
{
    if (hostname == nullptr)
        return false;
    if (asciiEqIgnoreCase(hostname, "localhost")) {
        outIpHost = INADDR_LOOPBACK;
        return true;
    }
    FILE* f = fopen("/etc/hosts", "r");
    if (f == nullptr)
        return false;
    char line[256] {};
    bool found = false;
    while (!found && fgets(line, sizeof(line), f) != nullptr) {
        char* p         = line;
        char saved      = '\0';
        char* ipTok     = nextLineToken(p, saved);
        uint32_t ipHost = 0U;
        if (ipTok == nullptr || !victorios::libc::parseIpv4(ipTok, ipHost))
            continue;
        restoreLineToken(p, saved);
        char* nameTok = nullptr;
        while ((nameTok = nextLineToken(p, saved)) != nullptr) {
            if (asciiEqIgnoreCase(nameTok, hostname)) {
                outIpHost = ipHost;
                found     = true;
                break;
            }
            restoreLineToken(p, saved);
        }
    }
    fclose(f);
    return found;
}

/// @brief Reverse-lookup host-order `IPv4` address `ipHost` in `/etc/hosts`. @param ipHost Input. @param outName Input.
/// @param outNameLen Input. @return Result.
/// @satisfies VICTORIOS-SRV-NET-001-19
bool reverseLookupEtcHosts(uint32_t ipHost, char* outName, size_t outNameLen) noexcept
{
    if (outName == nullptr || outNameLen == 0U)
        return false;
    if (ipHost == INADDR_LOOPBACK) {
        strncpy(outName, "localhost", outNameLen - 1U);
        outName[outNameLen - 1U] = '\0';
        return true;
    }
    FILE* f = fopen("/etc/hosts", "r");
    if (f == nullptr)
        return false;
    char line[256] {};
    bool found = false;
    while (!found && fgets(line, sizeof(line), f) != nullptr) {
        char* p          = line;
        char saved       = '\0';
        char* ipTok      = nextLineToken(p, saved);
        uint32_t entryIp = 0U;
        if (ipTok == nullptr || !victorios::libc::parseIpv4(ipTok, entryIp) || entryIp != ipHost)
            continue;
        restoreLineToken(p, saved);
        char* nameTok = nextLineToken(p, saved);
        if (nameTok == nullptr)
            continue;
        strncpy(outName, nameTok, outNameLen - 1U);
        outName[outNameLen - 1U] = '\0';
        found                    = true;
    }
    fclose(f);
    return found;
}

/// @brief Match one `/etc/hosts` line against `hostname` and copy its canonical name. @param hostname Input. @param
/// outName Input. @param outNameLen Input. @return Result.

/// @brief Look up canonical name for `hostname` in `/etc/hosts`.
/// @satisfies VICTORIOS-SRV-NET-001-19
bool lookupEtcHostsCanonical(const char* hostname, char* outName, size_t outNameLen) noexcept
{
    if (hostname == nullptr || outName == nullptr || outNameLen == 0U)
        return false;
    FILE* f = fopen("/etc/hosts", "r");
    if (f == nullptr)
        return false;
    char line[256] {};
    bool found = false;
    while (!found && fgets(line, sizeof(line), f) != nullptr)
        found = matchHostsCanonicalLine(line, hostname, outName, outNameLen);
    fclose(f);
    return found;
}

/// @brief Read first `IPv4` `nameserver` from `/etc/resolv.conf`. @param hostname Input. @param outIpHost Input.
/// @return Result.

/// @brief Perform a validated `UDP` `DNS` `A`-record query with randomized `TXID`.
/// @satisfies VICTORIOS-SRV-NET-001-19
bool queryDnsA(const char* hostname, uint32_t& outIpHost) noexcept
{
    uint32_t nsHost = 0U;
    uint16_t txid   = 0U;
    if (hostname == nullptr || !readResolvConf(nsHost) || getentropy(&txid, sizeof(txid)) != 0)
        return false;

    uint8_t pkt[512] {};
    size_t queryLen = 0U;
    if (!victorios::net::encodeDnsAQuery(
            victorios::types::StringView(hostname), txid, victorios::types::Span<uint8_t>(pkt, sizeof(pkt)), queryLen))
        return false;

    const int fd = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (fd < 0)
        return false;
    struct timeval tv { 2, 0 };
    (void)setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));

    struct sockaddr_in dst {};
    dst.sin_family      = AF_INET;
    dst.sin_port        = htons(53U);
    dst.sin_addr.s_addr = htonl(nsHost);
    const bool sent
        = sendto(fd, pkt, queryLen, 0, static_cast<const struct sockaddr*>(static_cast<const void*>(&dst)), sizeof(dst))
        == static_cast<ssize_t>(queryLen);
    const bool resolved = sent && recvDnsAReply(fd, nsHost, txid, hostname, outIpHost);
    close(fd);
    return resolved;
}

/// @brief Parse a decimal port string in `[0, 65535]`. @param src Input. @param dst Input. @return Result.

/// @brief Parse a dotted-quad `IPv4` address for `inet_pton`.
/// @satisfies VICTORIOS-SRV-NET-001-20
int inetPtonIpv4(const char* src, void* dst) noexcept
{
    uint32_t parts[4] {};
    const char* p = src;
    for (size_t i = 0U; i < 4U; ++i) {
        if (!parseStrictOctet(p, parts[i]))
            return 0;
        if (i < 3U) {
            if (*p != '.')
                return 0;
            ++p;
        }
    }
    if (*p != '\0')
        return 0;
    const uint32_t hostIp                     = (parts[0] << 24U) | (parts[1] << 16U) | (parts[2] << 8U) | parts[3];
    static_cast<struct in_addr*>(dst)->s_addr = htonl(hostIp);
    return 1;
}

/// @brief Parse an embedded `IPv4` tail inside an `IPv6` address string. @param src Input. @param dst Input. @return
/// Result.

/// @brief Parse an `IPv6` presentation string for `inet_pton`.
/// @satisfies VICTORIOS-SRV-NET-001-20
int inetPtonIpv6(const char* src, void* dst) noexcept
{
    uint16_t groups[8] {};
    int count      = 0;
    int compressAt = -1;
    const char* p  = src;
    if (p[0] == ':') {
        if (p[1] != ':')
            return 0;
        compressAt = 0;
        p += 2;
    }
    bool done = (*p == '\0');
    while (!done) {
        if (count >= 8 || !parseIpv6Segment(p, groups, count) || !consumeIpv6Colon(p, compressAt, count, done))
            return 0;
    }
    if ((compressAt < 0 && count != 8) || (compressAt >= 0 && count == 8))
        return 0;
    emitIpv6Groups(groups, count, compressAt, static_cast<uint8_t*>(dst));
    return 1;
}

/// @brief Format an IPv4-mapped IPv6 address into `dst`. @param b Input. @param dst Input. @param size Input. @return
/// Result.

/// @brief Format a 16-byte `IPv6` address into `dst`.
/// @satisfies VICTORIOS-SRV-NET-001-20
const char* inetNtopIpv6(const uint8_t* b, char* dst, socklen_t size) noexcept
{
    bool v4Mapped = (b[10] == 0xFFU && b[11] == 0xFFU);
    for (int i = 0; i < 10 && v4Mapped; ++i)
        v4Mapped = (b[i] == 0U);
    if (v4Mapped)
        return formatIpv6Mapped(b, dst, size);

    int bestStart = -1;
    int bestLen   = 0;
    findIpv6ZeroRun(b, bestStart, bestLen);
    size_t pos   = 0U;
    bool needSep = false;
    for (int i = 0; i < 8;) {
        if (i == bestStart) {
            if (pos + 2U >= size) {
                errno = ENOSPC;
                return nullptr;
            }
            dst[pos++] = ':';
            dst[pos++] = ':';
            i += bestLen;
            needSep = false;
            continue;
        }
        const uint16_t g = static_cast<uint16_t>((b[i * 2] << 8U) | b[i * 2 + 1]);
        if (!appendIpv6HexGroup(dst, size, pos, g, needSep)) {
            errno = ENOSPC;
            return nullptr;
        }
        needSep = true;
        ++i;
    }
    dst[pos] = '\0';
    return dst;
}

/// @brief Resolve `node` to a host-order `IPv4` address for `getaddrinfo`.

} // namespace victorios::libc::net_internal
#pragma GCC visibility pop

extern "C" {

/// @brief Convert 32-bit unsigned integer from host to network byte order.
/// @satisfies VICTORIOS-SRV-NET-001-20
uint32_t htonl(uint32_t hostlong)
{
    return __builtin_bswap32(hostlong);
}

/// @brief Convert 16-bit unsigned integer from host to network byte order.
/// @satisfies VICTORIOS-SRV-NET-001-20
uint16_t htons(uint16_t hostshort)
{
    return __builtin_bswap16(hostshort);
}

/// @brief Convert 32-bit unsigned integer from network to host byte order.
/// @satisfies VICTORIOS-SRV-NET-001-20
uint32_t ntohl(uint32_t netlong)
{
    return __builtin_bswap32(netlong);
}

/// @brief Convert 16-bit unsigned integer from network to host byte order.
/// @satisfies VICTORIOS-SRV-NET-001-20
uint16_t ntohs(uint16_t netshort)
{
    return __builtin_bswap16(netshort);
}

/// @brief Parse `IPv4` address string `cp` into `inp`.
/// @satisfies VICTORIOS-SRV-NET-001-20
int inet_aton(const char* cp, struct in_addr* inp)
{
    uint32_t hostIp = 0U;
    if (!victorios::libc::parseIpv4(cp, hostIp))
        return 0;
    if (inp != nullptr)
        inp->s_addr = htonl(hostIp);
    return 1;
}

/// @brief Format `IPv4` address `in` into static dotted-quad string.
/// @satisfies VICTORIOS-SRV-NET-001-20
char* inet_ntoa(struct in_addr in)
{
    static char sBuf[16] {};
    (void)victorios::libc::formatIpv4(ntohl(in.s_addr), sBuf, sizeof(sBuf));
    return sBuf;
}

/// @brief Parse `IPv4` string `cp` into network-order `in_addr_t`.
/// @satisfies VICTORIOS-SRV-NET-001-20
in_addr_t inet_addr(const char* cp)
{
    struct in_addr addr {};
    if (inet_aton(cp, &addr) == 0)
        return INADDR_NONE;
    return addr.s_addr;
}

/// @brief Parse presentation-format address `src` for `af` into `dst`.
/// @satisfies VICTORIOS-SRV-NET-001-21
int inet_pton(int af, const char* src, void* dst)
{
    if (af == AF_INET)
        return (src != nullptr && dst != nullptr) ? victorios::libc::net_internal::inetPtonIpv4(src, dst) : 0;
    if (af == AF_INET6)
        return (src != nullptr && dst != nullptr) ? victorios::libc::net_internal::inetPtonIpv6(src, dst) : 0;
    errno = EAFNOSUPPORT;
    return -1;
}

/// @brief Format binary address `src` of family `af` into `dst`.
/// @satisfies VICTORIOS-SRV-NET-001-21
const char* inet_ntop(int af, const void* src, char* dst, socklen_t size)
{
    if (src == nullptr || dst == nullptr) {
        errno = EINVAL;
        return nullptr;
    }
    if (af == AF_INET) {
        const auto* addr = static_cast<const struct in_addr*>(src);
        if (!victorios::libc::formatIpv4(ntohl(addr->s_addr), dst, size)) {
            errno = ENOSPC;
            return nullptr;
        }
        return dst;
    }
    if (af == AF_INET6)
        return victorios::libc::net_internal::inetNtopIpv6(static_cast<const uint8_t*>(src), dst, size);
    errno = EAFNOSUPPORT;
    return nullptr;
}

/// @brief Return pointer to thread-local resolver error variable.
/// @satisfies VICTORIOS-SRV-NET-001-21
int* __h_errno_location(void)
{
    victorios::libc::ThreadControlBlock* tcb = nullptr;
    asm volatile("mov %%fs:0, %0" : "=r"(tcb));
    if (tcb != nullptr)
        return &tcb->hErrNo;
    return &victorios::libc::detail::mainTcb().hErrNo;
}

/// @brief Return human-readable string for `h_errno` code `err`.
/// @satisfies VICTORIOS-SRV-NET-001-21
const char* hstrerror(int err)
{
    switch (err) {
    case 0:
        return "Resolver Error 0 (no error)";
    case HOST_NOT_FOUND:
        return "Unknown host";
    case TRY_AGAIN:
        return "Host name lookup failure";
    case NO_RECOVERY:
        return "Unknown server error";
    case NO_DATA:
        return "No address associated with name";
    default:
        return "Unknown resolver error";
    }
}

/// @brief Return human-readable string for `getaddrinfo` error `errcode`.
/// @satisfies VICTORIOS-SRV-NET-001-21
const char* gai_strerror(int errcode)
{
    switch (errcode) {
    case 0:
        return "Success";
    case EAI_FAMILY:
        return "ai_family not supported";
    case EAI_NONAME:
        return "Name or service not known";
    case EAI_MEMORY:
        return "Memory allocation failure";
    case EAI_OVERFLOW:
        return "Argument buffer overflow";
    default:
        return "System error";
    }
}

/// @brief Allocate and populate one `AF_INET` `addrinfo` result node.

} // extern "C"
