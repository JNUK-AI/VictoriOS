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

namespace {

/// @brief Write a 16-bit value in big-endian order into a byte buffer.
/// @param p Destination two-byte pointer.
/// @param v Host-order 16-bit value.
void writeBe16(uint8_t* p, uint16_t v) noexcept
{
    p[0] = static_cast<uint8_t>(v >> 8U);
    p[1] = static_cast<uint8_t>(v & 0xFFU);
}

/// @brief Compare two ASCII strings ignoring case.
/// @param a First null-terminated string.
/// @param b Second null-terminated string.
/// @return True when equal ignoring ASCII case.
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

/// @brief Advance `p` past ASCII whitespace and extract the next non-comment token.
/// @param p Mutable cursor advanced past the token.
/// @param saved Output character overwritten by null terminator.
/// @return Token start pointer, or `nullptr` at end of line or `#`.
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

/// @brief Restore a saved delimiter character after `nextLineToken`.
/// @param p Cursor positioned at the null byte written by `nextLineToken`.
/// @param saved Character saved by `nextLineToken`.
void restoreLineToken(char*& p, char saved) noexcept
{
    *p = saved;
}

/// @brief Look up `hostname` in `/etc/hosts` and return host-order `IPv4` address.
/// @param hostname Target host name string.
/// @param outIpHost Output host-order `IPv4` address.
/// @return True when a matching host entry is found.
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
    char line[256] { };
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

/// @brief Reverse-lookup host-order `IPv4` address `ipHost` in `/etc/hosts`.
/// @param ipHost Host-order `IPv4` address.
/// @param outName Output buffer for canonical host name.
/// @param outNameLen Capacity of `outName` buffer.
/// @return True when a matching reverse entry is found.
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
    char line[256] { };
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

/// @brief Match one `/etc/hosts` line against `hostname` and copy its canonical name.
/// @param line Mutable hosts line.
/// @param hostname Target host name.
/// @param outName Output buffer for canonical name.
/// @param outNameLen Capacity of `outName`.
/// @return True when matched.
bool matchHostsCanonicalLine(char* line, const char* hostname, char* outName, size_t outNameLen) noexcept
{
    char* p        = line;
    char saved     = '\0';
    char* ipTok    = nextLineToken(p, saved);
    uint32_t tmpIp = 0U;
    if (ipTok == nullptr || (!victorios::libc::parseIpv4(ipTok, tmpIp) && strncmp(ipTok, "::", 2U) != 0))
        return false;
    restoreLineToken(p, saved);
    char* canonTok = nextLineToken(p, saved);
    if (canonTok == nullptr)
        return false;
    char canonCopy[256] { };
    strncpy(canonCopy, canonTok, sizeof(canonCopy) - 1U);
    if (asciiEqIgnoreCase(canonCopy, hostname)) {
        strncpy(outName, canonCopy, outNameLen - 1U);
        outName[outNameLen - 1U] = '\0';
        return true;
    }
    restoreLineToken(p, saved);
    char* aliasTok = nullptr;
    while ((aliasTok = nextLineToken(p, saved)) != nullptr) {
        if (asciiEqIgnoreCase(aliasTok, hostname)) {
            strncpy(outName, canonCopy, outNameLen - 1U);
            outName[outNameLen - 1U] = '\0';
            return true;
        }
        restoreLineToken(p, saved);
    }
    return false;
}

/// @brief Look up canonical name for `hostname` in `/etc/hosts`.
/// @param hostname Target host name.
/// @param outName Output buffer for canonical name.
/// @param outNameLen Capacity of buffer.
/// @return True when found.
bool lookupEtcHostsCanonical(const char* hostname, char* outName, size_t outNameLen) noexcept
{
    if (hostname == nullptr || outName == nullptr || outNameLen == 0U)
        return false;
    FILE* f = fopen("/etc/hosts", "r");
    if (f == nullptr)
        return false;
    char line[256] { };
    bool found = false;
    while (!found && fgets(line, sizeof(line), f) != nullptr)
        found = matchHostsCanonicalLine(line, hostname, outName, outNameLen);
    fclose(f);
    return found;
}

/// @brief Read first `IPv4` `nameserver` from `/etc/resolv.conf`.
/// @param outServerHost Output host-order `IPv4` address.
/// @return True when a nameserver address is configured.
bool readResolvConf(uint32_t& outServerHost) noexcept
{
    FILE* f = fopen("/etc/resolv.conf", "r");
    if (f == nullptr)
        return false;
    char line[256] { };
    bool found = false;
    while (!found && fgets(line, sizeof(line), f) != nullptr) {
        char* p    = line;
        char saved = '\0';
        char* key  = nextLineToken(p, saved);
        if (key == nullptr || strcmp(key, "nameserver") != 0)
            continue;
        restoreLineToken(p, saved);
        char* val = nextLineToken(p, saved);
        if (val != nullptr && victorios::libc::parseIpv4(val, outServerHost))
            found = true;
    }
    fclose(f);
    return found;
}

/// @brief Wait for a validated `DNS` `A`-record reply matching `txid` and `nsHost`.
/// @param fd Open UDP socket descriptor.
/// @param nsHost Expected nameserver host-order IPv4 address.
/// @param txid Expected DNS transaction ID.
/// @param hostname Queried domain name.
/// @param outIpHost Output resolved host-order IPv4 address.
/// @return True when a valid reply was received.
bool recvDnsAReply(int fd, uint32_t nsHost, uint16_t txid, const char* hostname, uint32_t& outIpHost) noexcept
{
    uint8_t resp[512] { };
    for (size_t attempt = 0U; attempt < 4U; ++attempt) {
        struct sockaddr_in from { };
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

/// @brief Perform a validated `UDP` `DNS` `A`-record query with randomized `TXID`.
/// @param hostname Domain name string.
/// @param outIpHost Output host-order `IPv4` address.
/// @return True when a validated `A` record was resolved.
bool queryDnsA(const char* hostname, uint32_t& outIpHost) noexcept
{
    uint32_t nsHost = 0U;
    uint16_t txid   = 0U;
    if (hostname == nullptr || !readResolvConf(nsHost) || getentropy(&txid, sizeof(txid)) != 0)
        return false;

    uint8_t pkt[512] { };
    size_t queryLen = 0U;
    if (!victorios::net::encodeDnsAQuery(
            victorios::types::StringView(hostname), txid, victorios::types::Span<uint8_t>(pkt, sizeof(pkt)), queryLen))
        return false;

    const int fd = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (fd < 0)
        return false;
    struct timeval tv { 2, 0 };
    (void)setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));

    struct sockaddr_in dst { };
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

/// @brief Parse a decimal port string in `[0, 65535]`.
/// @param service Null-terminated string.
/// @param outPortHost Output parsed port number.
/// @return True when `service` is a valid decimal port.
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

/// @brief Match one `/etc/services` line against `service` and optional `proto`.
/// @param line Mutable services line.
/// @param service Service name.
/// @param proto Optional protocol filter.
/// @param outPortHost Output port number.
/// @return True when matched.
bool matchServiceLine(char* line, const char* service, const char* proto, uint16_t& outPortHost) noexcept
{
    char* p       = line;
    char saved    = '\0';
    char* svcName = nextLineToken(p, saved);
    if (svcName == nullptr || !asciiEqIgnoreCase(svcName, service))
        return false;
    restoreLineToken(p, saved);
    char* portProto = nextLineToken(p, saved);
    if (portProto == nullptr)
        return false;
    char* slash = strchr(portProto, '/');
    if (slash == nullptr)
        return false;
    *slash = '\0';
    if (proto != nullptr && !asciiEqIgnoreCase(slash + 1, proto))
        return false;
    outPortHost = static_cast<uint16_t>(strtoul(portProto, nullptr, 10));
    return true;
}

/// @brief Look up `service` port in `/etc/services` or parse decimal port string.
/// @param service Service name or decimal port number.
/// @param proto Optional protocol filter (`"tcp"` or `"udp"`).
/// @param outPortHost Output host-order port number.
/// @return True when port resolved successfully.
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
    char line[256] { };
    bool found = false;
    while (!found && fgets(line, sizeof(line), f) != nullptr)
        found = matchServiceLine(line, service, proto, outPortHost);
    fclose(f);
    return found;
}

/// @brief Parse one decimal octet in `[0, 255]` rejecting leading zeros.
/// @param p Cursor advanced past the digits.
/// @param out Output octet value.
/// @return True when a valid octet was parsed.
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

/// @brief Parse a dotted-quad `IPv4` address for `inet_pton`.
/// @param src Input string.
/// @param dst Output `struct in_addr` pointer.
/// @return `1` on success, or `0` on invalid text.
int inetPtonIpv4(const char* src, void* dst) noexcept
{
    uint32_t parts[4] { };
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

/// @brief Parse an embedded `IPv4` tail inside an `IPv6` address string.
/// @param p Cursor advanced past the parsed dotted quad.
/// @param groups Output 16-bit group array.
/// @param count Current group count, incremented by two on success.
/// @return True when an embedded dotted quad was parsed cleanly.
bool parseEmbeddedIpv4(const char*& p, uint16_t groups[8], int& count) noexcept
{
    uint32_t parts[4] { };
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

/// @brief Parse one 1-to-4 hex-digit `IPv6` group.
/// @param p Cursor advanced past the hex digits.
/// @param out Output 16-bit group value.
/// @return True on valid group.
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

/// @brief Write parsed `IPv6` groups and optional `::` compression into `out`.
/// @param groups Parsed 16-bit groups.
/// @param count Number of parsed groups.
/// @param compressAt Index of `::`, or `-1`.
/// @param out 16-byte destination buffer.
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

/// @brief Advance past a single `:` or `::` delimiter between `IPv6` groups.
/// @param p Cursor positioned at `:` or `\0`.
/// @param compressAt Recorded compression index, updated on `::`.
/// @param count Current parsed group count.
/// @param done Output flag set to true when the address string ends.
/// @return True when syntax is valid.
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

/// @brief Parse the next `IPv6` hex group or embedded `IPv4` tail.
/// @param p Cursor advanced past the parsed component.
/// @param groups Group array updated in place.
/// @param count Group count updated in place.
/// @return True on valid component.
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

/// @brief Parse an `IPv6` presentation string for `inet_pton`.
/// @param src Input string.
/// @param dst Output 16-byte address buffer.
/// @return `1` on success, or `0` on invalid text.
int inetPtonIpv6(const char* src, void* dst) noexcept
{
    uint16_t groups[8] { };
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

/// @brief Format an IPv4-mapped IPv6 address into `dst`.
/// @param b 16-byte IPv6 address.
/// @param dst Output string buffer.
/// @param size Capacity of `dst`.
/// @return `dst` on success, or `nullptr` with `errno = ENOSPC`.
const char* formatIpv6Mapped(const uint8_t* b, char* dst, socklen_t size) noexcept
{
    char quad[16] { };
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

/// @brief Find the longest run of two or more zero 16-bit groups in `b`.
/// @param b 16-byte IPv6 address.
/// @param bestStart Output starting group index, or `-1`.
/// @param bestLen Output run length, or `0`.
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

/// @brief Append one lowercase hex `IPv6` group with optional leading `:` into `dst`.
/// @param dst Destination string buffer.
/// @param size Buffer capacity in bytes.
/// @param pos Current write offset, updated in place.
/// @param val 16-bit group value.
/// @param needSep True to prepend `:`.
/// @return True on success, or false on `ENOSPC`.
bool appendIpv6HexGroup(char* dst, socklen_t size, size_t& pos, uint16_t val, bool needSep) noexcept
{
    char tmp[8] { };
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
/// @param b 16-byte address buffer.
/// @param dst Destination string buffer.
/// @param size Buffer capacity.
/// @return `dst` on success, or `nullptr` with `errno = ENOSPC`.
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
/// @param node Host name, numeric address, or `nullptr`.
/// @param flags `AI_*` flags.
/// @param ipHost Output host-order `IPv4` address.
/// @return Zero on success, or `EAI_NONAME`.
int resolveAddrinfoNode(const char* node, int flags, uint32_t& ipHost) noexcept
{
    if (node == nullptr) {
        ipHost = (flags & AI_PASSIVE) != 0 ? INADDR_ANY : INADDR_LOOPBACK;
        return 0;
    }
    struct in_addr numeric { };
    if (inet_pton(AF_INET, node, &numeric) == 1) {
        ipHost = ntohl(numeric.s_addr);
        return 0;
    }
    if ((flags & AI_NUMERICHOST) != 0)
        return EAI_NONAME;
    if (lookupEtcHosts(node, ipHost) || queryDnsA(node, ipHost))
        return 0;
    return EAI_NONAME;
}

/// @brief Format host output buffer for `getnameinfo`.
/// @param addr Input `in_addr`.
/// @param host Destination host buffer.
/// @param hostlen Capacity of `host`.
/// @param flags `NI_*` flags.
/// @return Zero on success, or negative `EAI_*` code.
int formatNameinfoHost(const struct in_addr& addr, char* host, socklen_t hostlen, int flags) noexcept
{
    const uint32_t ipHost = ntohl(addr.s_addr);
    char revName[256] { };
    const bool hasRev = reverseLookupEtcHosts(ipHost, revName, sizeof(revName));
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

/// @brief Append one uncompressed `DNS` label of `len` bytes into `expDn`.
/// @param label Start of label bytes (excluding length byte).
/// @param len Label byte length.
/// @param expDn Destination buffer.
/// @param length Capacity of `expDn`.
/// @param out Current write offset, updated in place.
/// @return True on success, or false on overflow.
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

/// @brief Convert 32-bit unsigned integer from host to network byte order.
/// @param hostlong Host-order 32-bit value.
/// @return Network-order 32-bit value.
uint32_t htonl(uint32_t hostlong)
{
    return __builtin_bswap32(hostlong);
}

/// @brief Convert 16-bit unsigned integer from host to network byte order.
/// @param hostshort Host-order 16-bit value.
/// @return Network-order 16-bit value.
uint16_t htons(uint16_t hostshort)
{
    return __builtin_bswap16(hostshort);
}

/// @brief Convert 32-bit unsigned integer from network to host byte order.
/// @param netlong Network-order 32-bit value.
/// @return Host-order 32-bit value.
uint32_t ntohl(uint32_t netlong)
{
    return __builtin_bswap32(netlong);
}

/// @brief Convert 16-bit unsigned integer from network to host byte order.
/// @param netshort Network-order 16-bit value.
/// @return Host-order 16-bit value.
uint16_t ntohs(uint16_t netshort)
{
    return __builtin_bswap16(netshort);
}

/// @brief Parse `IPv4` address string `cp` into `inp`.
/// @param cp Input dotted-quad or numeric string.
/// @param inp Output `in_addr` structure.
/// @return `1` on success, or `0` on invalid input.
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
/// @param in Input `in_addr` structure.
/// @return Static dotted-quad string pointer.
char* inet_ntoa(struct in_addr in)
{
    static char sBuf[16] { };
    (void)victorios::libc::formatIpv4(ntohl(in.s_addr), sBuf, sizeof(sBuf));
    return sBuf;
}

/// @brief Parse `IPv4` string `cp` into network-order `in_addr_t`.
/// @param cp Input `IPv4` string.
/// @return Network-order address, or `INADDR_NONE` on error.
in_addr_t inet_addr(const char* cp)
{
    struct in_addr addr { };
    if (inet_aton(cp, &addr) == 0)
        return INADDR_NONE;
    return addr.s_addr;
}

/// @brief Parse presentation-format address `src` for `af` into `dst`.
/// @param af Address family (`AF_INET` or `AF_INET6`).
/// @param src Input address string.
/// @param dst Output binary address buffer.
/// @return `1` on success, `0` on invalid text, or `-1` on unsupported family.
int inet_pton(int af, const char* src, void* dst)
{
    if (af == AF_INET)
        return (src != nullptr && dst != nullptr) ? inetPtonIpv4(src, dst) : 0;
    if (af == AF_INET6)
        return (src != nullptr && dst != nullptr) ? inetPtonIpv6(src, dst) : 0;
    errno = EAFNOSUPPORT;
    return -1;
}

/// @brief Format binary address `src` of family `af` into `dst`.
/// @param af Address family (`AF_INET` or `AF_INET6`).
/// @param src Input binary address buffer.
/// @param dst Destination string buffer.
/// @param size Byte capacity of `dst`.
/// @return `dst` on success, or `NULL` on error.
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
        return inetNtopIpv6(static_cast<const uint8_t*>(src), dst, size);
    errno = EAFNOSUPPORT;
    return nullptr;
}

/// @brief Return pointer to thread-local resolver error variable.
/// @return Pointer to `h_errno` storage.
int* __h_errno_location(void)
{
    victorios::libc::ThreadControlBlock* tcb = nullptr;
    asm volatile("mov %%fs:0, %0" : "=r"(tcb));
    if (tcb != nullptr)
        return &tcb->hErrNo;
    return &victorios::libc::detail::mainTcb().hErrNo;
}

/// @brief Return human-readable string for `h_errno` code `err`.
/// @param err Resolver error number.
/// @return Constant error description string.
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
/// @param errcode `EAI_*` error code.
/// @return Constant error description string.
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
/// @param ipHost Resolved host-order IPv4 address.
/// @param portHost Resolved host-order port.
/// @param hints Optional caller hints.
/// @param node Original node string for optional `AI_CANONNAME`.
/// @return Allocated `addrinfo` node, or `nullptr` on `ENOMEM`.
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
        char canonBuf[256] { };
        ai->ai_canonname = lookupEtcHostsCanonical(node, canonBuf, sizeof(canonBuf)) ? strdup(canonBuf) : strdup(node);
    }
    return ai;
}

/// @brief Resolve socket type and protocol from optional `addrinfo` hints.
/// @param hints Optional caller hints.
/// @param socktype Output socket type.
/// @param proto Output IP protocol.
static void resolveAddrinfoProto(const struct addrinfo* hints, int& socktype, int& proto) noexcept
{
    socktype = (hints != nullptr && hints->ai_socktype != 0) ? hints->ai_socktype : SOCK_STREAM;
    proto    = (hints != nullptr && hints->ai_protocol != 0) ? hints->ai_protocol
                                                             : (socktype == SOCK_DGRAM ? IPPROTO_UDP : IPPROTO_TCP);
}

/// @brief Resolve `node` and `service` into a linked `addrinfo` list.
/// @param node Host name or numeric address, or `NULL`.
/// @param service Service name or decimal port, or `NULL`.
/// @param hints Optional resolution constraints.
/// @param res Output head pointer for allocated `addrinfo` list.
/// @return Zero on success, or negative `EAI_*` error code.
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
/// @param res Head of `addrinfo` list, or `NULL`.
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
// clean-allow: CC-002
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
/// @param name Host name or dotted `IPv4` address.
/// @return Pointer to static `hostent`, or `NULL` with `h_errno` set.
struct hostent* gethostbyname(const char* name)
{
    static struct hostent sHe { };
    static char sNameBuf[128] { };
    static struct in_addr sAddr { };
    static char* sAliases[1]  = { nullptr };
    static char* sAddrList[2] = { nullptr, nullptr };

    if (name == nullptr) {
        *__h_errno_location() = HOST_NOT_FOUND;
        return nullptr;
    }
    uint32_t ipHost = 0U;
    struct in_addr numAddr { };
    if (inet_pton(AF_INET, name, &numAddr) == 1) {
        sAddr = numAddr;
    } else if (lookupEtcHosts(name, ipHost) || queryDnsA(name, ipHost)) {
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
/// @param addr Binary address pointer.
/// @param len Byte length of `addr`.
/// @param type Address family (`AF_INET`).
/// @return Pointer to static `hostent`, or `NULL`.
struct hostent* gethostbyaddr(const void* addr, socklen_t len, int type)
{
    static struct hostent sHe { };
    static char sNameBuf[32] { };
    static struct in_addr sAddr { };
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
/// @param name Service name string.
/// @param proto Optional protocol filter (`"tcp"` or `"udp"`).
/// @return Pointer to static `servent`, or `NULL`.
struct servent* getservbyname(const char* name, const char* proto)
{
    static struct servent sSe { };
    static char sSvcName[64] { };
    static char sProtoName[16] { };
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
/// @param port Network-order port number.
/// @param proto Optional protocol filter (`"tcp"` or `"udp"`).
/// @return Pointer to static `servent`, or `NULL`.
struct servent* getservbyport(int port, const char* proto)
{
    static struct servent sSe { };
    static char sSvcName[32] { };
    static char sProtoName[16] { };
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
/// @param msg Start of the DNS message.
/// @param eomorig End of the DNS message.
/// @param p Pointer cursor updated to the jump target.
/// @return True on valid pointer, or false on bounds error.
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
/// @param msg Start of the DNS message.
/// @param eomorig End of the DNS message.
/// @param compDn Start of compressed domain name.
/// @param expDn Output buffer.
/// @param length Capacity of `expDn`.
/// @return True when arguments are valid.
static bool dnExpandArgsValid(const unsigned char* msg, const unsigned char* eomorig, const unsigned char* compDn,
    const char* expDn, int length) noexcept
{
    if (msg == nullptr || eomorig == nullptr || compDn == nullptr || expDn == nullptr || length <= 0)
        return false;
    return compDn >= msg && compDn < eomorig;
}

/// @brief Expand a compressed `DNS` domain name per `RFC` 1035.
/// @param msg Start of the `DNS` message packet.
/// @param eomorig End-of-message pointer (one past the last valid byte).
/// @param comp_dn Pointer to the compressed domain name inside `msg`.
/// @param exp_dn Destination buffer for the expanded dotted name.
/// @param length Capacity of `exp_dn` in bytes.
/// @return Bytes consumed from `comp_dn`, or `-1` on error.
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
