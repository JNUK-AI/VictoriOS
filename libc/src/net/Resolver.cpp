#include "../ipc/IpcClient.hpp"
#include "victorios/libc/PatternOps.hpp"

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

/// @brief Read big-endian 16-bit integer from byte buffer.
/// @param p Source two-byte pointer.
/// @return Host-order 16-bit unsigned integer.
uint16_t readBe16(const uint8_t* p) noexcept
{
    return static_cast<uint16_t>((static_cast<uint16_t>(p[0]) << 8U) | static_cast<uint16_t>(p[1]));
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
    while (fgets(line, sizeof(line), f) != nullptr) {
        char* p = line;
        while (*p == ' ' || *p == '\t')
            ++p;
        if (*p == '#' || *p == '\n' || *p == '\0')
            continue;
        char* ipTok = p;
        while (*p != '\0' && !isspace(static_cast<unsigned char>(*p)))
            ++p;
        if (*p == '\0')
            continue;
        *p++ = '\0';
        uint32_t ipHost = 0U;
        if (!victorios::libc::parseIpv4(ipTok, ipHost))
            continue;
        while (*p != '\0') {
            while (*p != '\0' && isspace(static_cast<unsigned char>(*p)))
                ++p;
            if (*p == '#' || *p == '\0')
                break;
            char* nameTok = p;
            while (*p != '\0' && !isspace(static_cast<unsigned char>(*p)) && *p != '#')
                ++p;
            const char saved = *p;
            *p = '\0';
            if (asciiEqIgnoreCase(nameTok, hostname)) {
                outIpHost = ipHost;
                found = true;
                break;
            }
            *p = saved;
        }
        if (found)
            break;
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
    while (fgets(line, sizeof(line), f) != nullptr) {
        char* p = line;
        while (*p == ' ' || *p == '\t')
            ++p;
        if (*p == '#' || *p == '\n' || *p == '\0')
            continue;
        char* ipTok = p;
        while (*p != '\0' && !isspace(static_cast<unsigned char>(*p)))
            ++p;
        if (*p == '\0')
            continue;
        *p++ = '\0';
        uint32_t entryIp = 0U;
        if (!victorios::libc::parseIpv4(ipTok, entryIp))
            continue;
        if (entryIp != ipHost)
            continue;
        while (*p != '\0' && isspace(static_cast<unsigned char>(*p)))
            ++p;
        if (*p == '#' || *p == '\0')
            continue;
        char* nameTok = p;
        while (*p != '\0' && !isspace(static_cast<unsigned char>(*p)) && *p != '#')
            ++p;
        *p = '\0';
        strncpy(outName, nameTok, outNameLen - 1U);
        outName[outNameLen - 1U] = '\0';
        found = true;
        break;
    }
    fclose(f);
    return found;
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
    while (fgets(line, sizeof(line), f) != nullptr) {
        char* p = line;
        while (*p == ' ' || *p == '\t')
            ++p;
        if (*p == '#' || *p == '\n' || *p == '\0')
            continue;
        char* ipTok = p;
        while (*p != '\0' && !isspace(static_cast<unsigned char>(*p)))
            ++p;
        if (*p == '\0')
            continue;
        *p++ = '\0';
        uint32_t tmpIp = 0U;
        if (!victorios::libc::parseIpv4(ipTok, tmpIp) && strncmp(ipTok, "::", 2U) != 0)
            continue;
        while (*p != '\0' && isspace(static_cast<unsigned char>(*p)))
            ++p;
        if (*p == '#' || *p == '\0')
            continue;
        char* nameTok = p;
        while (*p != '\0' && !isspace(static_cast<unsigned char>(*p)) && *p != '#')
            ++p;
        const char saved = *p;
        *p = '\0';
        if (asciiEqIgnoreCase(nameTok, hostname)) {
            strncpy(outName, nameTok, outNameLen - 1U);
            outName[outNameLen - 1U] = '\0';
            found = true;
            *p = saved;
            break;
        }
        *p = saved;
        // Also check aliases.
        while (*p != '\0') {
            while (*p != '\0' && isspace(static_cast<unsigned char>(*p)))
                ++p;
            if (*p == '#' || *p == '\0')
                break;
            char* aliasTok = p;
            while (*p != '\0' && !isspace(static_cast<unsigned char>(*p)) && *p != '#')
                ++p;
            const char saved2 = *p;
            *p = '\0';
            if (asciiEqIgnoreCase(aliasTok, hostname)) {
                strncpy(outName, nameTok, outNameLen - 1U);
                outName[outNameLen - 1U] = '\0';
                found = true;
                *p = saved2;
                break;
            }
            *p = saved2;
        }
        if (found)
            break;
    }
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
    while (fgets(line, sizeof(line), f) != nullptr) {
        char* p = line;
        while (*p == ' ' || *p == '\t')
            ++p;
        if (strncmp(p, "nameserver", 10U) != 0 || !isspace(static_cast<unsigned char>(p[10])))
            continue;
        p += 10;
        while (*p == ' ' || *p == '\t')
            ++p;
        char* end = p;
        while (*end != '\0' && !isspace(static_cast<unsigned char>(*end)) && *end != '#')
            ++end;
        *end = '\0';
        if (victorios::libc::parseIpv4(p, outServerHost)) {
            found = true;
            break;
        }
    }
    fclose(f);
    return found;
}

/// @brief Skip a compressed `DNS` domain name starting at `offset` in `pkt`.
/// @param pkt Packet buffer start.
/// @param pktLen Packet byte length.
/// @param offset Starting byte offset.
/// @return Byte offset immediately after the domain name, or `pktLen + 1` on error.
size_t skipDnsName(const uint8_t* pkt, size_t pktLen, size_t offset) noexcept
{
    size_t pos = offset;
    size_t steps = 0U;
    while (pos < pktLen && steps < pktLen) {
        const uint8_t len = pkt[pos];
        if (len == 0U)
            return pos + 1U;
        if ((len & 0xC0U) == 0xC0U) {
            if (pos + 1U >= pktLen)
                return pktLen + 1U;
            return pos + 2U;
        }
        pos += 1U + static_cast<size_t>(len);
        ++steps;
    }
    return pktLen + 1U;
}

/// @brief Perform a `UDP` `DNS` `A`-record query for `hostname`.
/// @param hostname Domain name string.
/// @param outIpHost Output host-order `IPv4` address.
/// @return True when an `A` record was resolved.
bool queryDnsA(const char* hostname, uint32_t& outIpHost) noexcept
{
    uint32_t nsHost = 0U;
    if (!readResolvConf(nsHost))
        return false;

    uint8_t pkt[512] { };
    pkt[0] = 0x12U;
    pkt[1] = 0x34U;
    pkt[2] = 0x01U;
    pkt[5] = 0x01U;
    size_t pos = 12U;

    const char* p = hostname;
    while (*p != '\0') {
        const char* dot = p;
        while (*dot != '\0' && *dot != '.')
            ++dot;
        const size_t labelLen = static_cast<size_t>(dot - p);
        if (labelLen == 0U || labelLen > 63U || pos + 1U + labelLen + 5U >= sizeof(pkt))
            return false;
        pkt[pos++] = static_cast<uint8_t>(labelLen);
        for (size_t i = 0U; i < labelLen; ++i)
            pkt[pos++] = static_cast<uint8_t>(p[i]);
        p = (*dot == '.') ? (dot + 1) : dot;
    }
    pkt[pos++] = 0U;
    pkt[pos++] = 0U;
    pkt[pos++] = 1U;
    pkt[pos++] = 0U;
    pkt[pos++] = 1U;

    const int fd = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (fd < 0)
        return false;
    struct timeval tv { 2, 0 };
    (void)setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));

    struct sockaddr_in dst { };
    dst.sin_family = AF_INET;
    dst.sin_port = htons(53U);
    dst.sin_addr.s_addr = htonl(nsHost);
    if (sendto(fd, pkt, pos, 0, reinterpret_cast<const struct sockaddr*>(&dst), sizeof(dst))
        != static_cast<ssize_t>(pos)) {
        close(fd);
        return false;
    }

    uint8_t resp[512] { };
    const ssize_t rLen = recvfrom(fd, resp, sizeof(resp), 0, nullptr, nullptr);
    close(fd);
    if (rLen < 12)
        return false;

    const size_t nBytes = static_cast<size_t>(rLen);
    if (resp[0] != 0x12U || resp[1] != 0x34U)
        return false;
    const uint16_t qdCount = readBe16(resp + 4U);
    const uint16_t anCount = readBe16(resp + 6U);
    size_t cur = 12U;
    for (uint16_t i = 0U; i < qdCount; ++i) {
        cur = skipDnsName(resp, nBytes, cur);
        if (cur + 4U > nBytes)
            return false;
        cur += 4U;
    }
    for (uint16_t i = 0U; i < anCount; ++i) {
        cur = skipDnsName(resp, nBytes, cur);
        if (cur + 10U > nBytes)
            return false;
        const uint16_t rType = readBe16(resp + cur);
        const uint16_t rClass = readBe16(resp + cur + 2U);
        const uint16_t rdLen = readBe16(resp + cur + 8U);
        cur += 10U;
        if (cur + rdLen > nBytes)
            return false;
        if (rType == 1U && rClass == 1U && rdLen == 4U) {
            outIpHost = (static_cast<uint32_t>(resp[cur]) << 24U)
                | (static_cast<uint32_t>(resp[cur + 1U]) << 16U)
                | (static_cast<uint32_t>(resp[cur + 2U]) << 8U)
                | static_cast<uint32_t>(resp[cur + 3U]);
            return true;
        }
        cur += rdLen;
    }
    return false;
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
    bool allDigits = true;
    uint32_t num = 0U;
    for (const char* p = service; *p != '\0'; ++p) {
        if (*p < '0' || *p > '9') {
            allDigits = false;
            break;
        }
        num = num * 10U + static_cast<uint32_t>(*p - '0');
    }
    if (allDigits && num <= 65535U) {
        outPortHost = static_cast<uint16_t>(num);
        return true;
    }
    FILE* f = fopen("/etc/services", "r");
    if (f == nullptr)
        return false;
    char line[256] { };
    bool found = false;
    while (fgets(line, sizeof(line), f) != nullptr) {
        char* p = line;
        while (*p == ' ' || *p == '\t')
            ++p;
        if (*p == '#' || *p == '\n' || *p == '\0')
            continue;
        char* svcName = p;
        while (*p != '\0' && !isspace(static_cast<unsigned char>(*p)))
            ++p;
        if (*p == '\0')
            continue;
        *p++ = '\0';
        while (*p != '\0' && isspace(static_cast<unsigned char>(*p)))
            ++p;
        char* portSlash = p;
        while (*p != '\0' && *p != '/' && !isspace(static_cast<unsigned char>(*p)))
            ++p;
        if (*p != '/')
            continue;
        *p++ = '\0';
        char* svcProto = p;
        while (*p != '\0' && !isspace(static_cast<unsigned char>(*p)) && *p != '#')
            ++p;
        *p = '\0';
        if (proto != nullptr && !asciiEqIgnoreCase(svcProto, proto))
            continue;
        if (asciiEqIgnoreCase(svcName, service)) {
            outPortHost = static_cast<uint16_t>(strtoul(portSlash, nullptr, 10));
            found = true;
            break;
        }
    }
    fclose(f);
    return found;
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
    if (af == AF_INET) {
        if (src == nullptr || dst == nullptr)
            return 0;
        uint32_t parts[4] { };
        size_t count = 0U;
        const char* p = src;
        for (;;) {
            if (count >= 4U || *p < '0' || *p > '9')
                return 0;
            uint32_t v = 0U;
            if (p[0] == '0' && p[1] >= '0' && p[1] <= '9')
                return 0;
            while (*p >= '0' && *p <= '9') {
                v = v * 10U + static_cast<uint32_t>(*p - '0');
                if (v > 255U)
                    return 0;
                ++p;
            }
            parts[count++] = v;
            if (*p == '\0')
                break;
            if (*p != '.')
                return 0;
            ++p;
        }
        if (count != 4U)
            return 0;
        const uint32_t hostIp = (parts[0] << 24U) | (parts[1] << 16U) | (parts[2] << 8U) | parts[3];
        static_cast<struct in_addr*>(dst)->s_addr = htonl(hostIp);
        return 1;
    }
    if (af == AF_INET6) {
        if (src == nullptr || dst == nullptr)
            return 0;
        // Parse up to 8 hex groups with at most one "::" compression.
        uint16_t groups[8] { };
        int count = 0;
        int compressAt = -1;
        const char* p = src;
        if (p[0] == ':' && p[1] != ':')
            return 0;
        for (;;) {
            if (p[0] == ':') {
                if (p[1] == ':') {
                    if (compressAt >= 0)
                        return 0;
                    compressAt = count;
                    p += 2;
                    if (*p == '\0')
                        break;
                    continue;
                }
                return 0;
            }
            if (count >= 8)
                return 0;
            // Embedded IPv4 tail ("::192.168.1.1"): parse a dotted quad into two groups.
            // The dot must belong to the current segment, i.e. appear before the next colon.
            const char* segColon = strchr(p, ':');
            const char* segDot = strchr(p, '.');
            if (segDot != nullptr && (segColon == nullptr || segDot < segColon) && count <= 6) {
                uint32_t parts[4] { };
                const char* q = p;
                for (int part = 0; part < 4; ++part) {
                    if (*q < '0' || *q > '9')
                        return 0;
                    const char first = *q;
                    uint32_t v = 0U;
                    int ndigits = 0;
                    while (*q >= '0' && *q <= '9') {
                        v = v * 10U + static_cast<uint32_t>(*q - '0');
                        if (v > 255U)
                            return 0;
                        ++q;
                        ++ndigits;
                    }
                    // Reject leading zeros such as "::012.34.56.78".
                    if (ndigits > 1 && first == '0')
                        return 0;
                    parts[part] = v;
                    if (part < 3) {
                        if (*q != '.')
                            return 0;
                        ++q;
                    }
                }
                if (*q != '\0' && *q != ':')
                    return 0;
                const uint32_t ip = (parts[0] << 24U) | (parts[1] << 16U) | (parts[2] << 8U) | parts[3];
                groups[count++] = static_cast<uint16_t>(ip >> 16U);
                groups[count++] = static_cast<uint16_t>(ip & 0xFFFFU);
                p = q;
                if (*p == '\0')
                    break;
                if (*p != ':')
                    return 0;
                ++p;
                if (*p == '\0')
                    return 0;
                continue;
            }
            uint32_t v = 0U;
            int digits = 0;
            while (isxdigit(static_cast<unsigned char>(*p))) {
                const char c = *p;
                const uint32_t d = c <= '9' ? static_cast<uint32_t>(c - '0')
                    : c <= 'F'              ? static_cast<uint32_t>(c - 'A' + 10)
                                            : static_cast<uint32_t>(c - 'a' + 10);
                v = v * 16U + d;
                if (v > 0xFFFFU)
                    return 0;
                ++digits;
                ++p;
            }
            if (digits == 0 || digits > 4)
                return 0;
            groups[count++] = static_cast<uint16_t>(v);
            if (*p == '\0')
                break;
            if (*p != ':')
                return 0;
            // A second colon starts "::" compression right after this group.
            if (p[1] == ':') {
                if (compressAt >= 0)
                    return 0;
                compressAt = count;
                p += 2;
                if (*p == '\0')
                    break;
                continue;
            }
            ++p;
            if (*p == '\0')
                return 0;
        }
        if (compressAt < 0 && count != 8)
            return 0;
        if (compressAt >= 0 && count == 8)
            return 0;
        auto* out = static_cast<uint8_t*>(dst);
        // The compressed "::" region expands to zero bytes; clear it first
        // because the caller's buffer is not initialized.
        for (int i = 0; i < 16; ++i)
            out[i] = 0U;
        int idx = 0;
        for (int i = 0; i < compressAt; ++i, idx += 2)
            writeBe16(out + idx, groups[i]);
        if (compressAt >= 0) {
            const int tail = count - compressAt;
            idx += (8 - count) * 2;
            for (int i = 0; i < tail; ++i, idx += 2)
                writeBe16(out + idx, groups[compressAt + i]);
        } else {
            for (int i = 0; i < 8; ++i, idx += 2)
                writeBe16(out + idx, groups[i]);
        }
        return 1;
    }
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
    if (af == AF_INET6) {
        const auto* b = static_cast<const uint8_t*>(src);
        // IPv4-mapped addresses print as "::ffff:a.b.c.d".
        bool v4Mapped = true;
        for (int i = 0; i < 10; ++i)
            v4Mapped = v4Mapped && b[i] == 0U;
        v4Mapped = v4Mapped && b[10] == 0xFFU && b[11] == 0xFFU;
        if (v4Mapped) {
            char quad[16] { };
            if (!victorios::libc::formatIpv4((static_cast<uint32_t>(b[12]) << 24U)
                        | (static_cast<uint32_t>(b[13]) << 16U) | (static_cast<uint32_t>(b[14]) << 8U)
                        | static_cast<uint32_t>(b[15]),
                    quad, sizeof(quad))) {
                errno = ENOSPC;
                return nullptr;
            }
            const char prefix[] = "::ffff:";
            const size_t plen = sizeof(prefix) - 1U;
            size_t qlen = 0U;
            while (quad[qlen] != '\0')
                ++qlen;
            if (plen + qlen + 1U > size) {
                errno = ENOSPC;
                return nullptr;
            }
            for (size_t i = 0U; i < plen; ++i)
                dst[i] = prefix[i];
            for (size_t i = 0U; i < qlen; ++i)
                dst[plen + i] = quad[i];
            dst[plen + qlen] = '\0';
            return dst;
        }
        // Find the longest run of zero groups for "::" compression.
        int bestStart = -1;
        int bestLen = 0;
        int curStart = -1;
        int curLen = 0;
        for (int i = 0; i < 8; ++i) {
            const uint16_t g = static_cast<uint16_t>((b[i * 2] << 8U) | b[i * 2 + 1]);
            if (g == 0U) {
                if (curStart < 0)
                    curStart = i;
                ++curLen;
                if (curLen > bestLen) {
                    bestLen = curLen;
                    bestStart = curStart;
                }
            } else {
                curStart = -1;
                curLen = 0;
            }
        }
        if (bestLen < 2) {
            bestStart = -1;
            bestLen = 0;
        }
        size_t pos = 0U;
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
            char tmp[8] { };
            int n = 0;
            uint16_t v = g;
            if (v == 0U) {
                tmp[n++] = '0';
            } else {
                while (v != 0U) {
                    tmp[n++] = "0123456789abcdef"[v & 0xFU];
                    v >>= 4U;
                }
            }
            if (pos + static_cast<size_t>(n) + 2U >= size) {
                errno = ENOSPC;
                return nullptr;
            }
            if (needSep)
                dst[pos++] = ':';
            while (n > 0)
                dst[pos++] = tmp[--n];
            needSep = true;
            ++i;
        }
        dst[pos] = '\0';
        return dst;
    }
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

/// @brief Resolve `node` and `service` into a linked `addrinfo` list.
/// @param node Host name or numeric address, or `NULL`.
/// @param service Service name or decimal port, or `NULL`.
/// @param hints Optional resolution constraints.
/// @param res Output head pointer for allocated `addrinfo` list.
/// @return Zero on success, or negative `EAI_*` error code.
int getaddrinfo(
    const char* node, const char* service, const struct addrinfo* hints, struct addrinfo** res)
{
    if (res == nullptr || (node == nullptr && service == nullptr))
        return EAI_NONAME;
    *res = nullptr;

    const int family = hints != nullptr ? hints->ai_family : AF_UNSPEC;
    if (family != AF_UNSPEC && family != AF_INET)
        return EAI_FAMILY;
    const int socktype = hints != nullptr && hints->ai_socktype != 0 ? hints->ai_socktype : SOCK_STREAM;
    const int proto = hints != nullptr && hints->ai_protocol != 0
        ? hints->ai_protocol
        : (socktype == SOCK_DGRAM ? IPPROTO_UDP : IPPROTO_TCP);
    const char* protoName = (proto == IPPROTO_UDP) ? "udp" : "tcp";

    uint16_t portHost = 0U;
    if (!lookupServicePort(service, protoName, portHost))
        return EAI_NONAME;

    uint32_t ipHost = INADDR_LOOPBACK;
    if (node == nullptr) {
        ipHost = (hints != nullptr && (hints->ai_flags & AI_PASSIVE) != 0) ? INADDR_ANY
                                                                           : INADDR_LOOPBACK;
    } else {
        struct in_addr numeric { };
        if (inet_pton(AF_INET, node, &numeric) == 1) {
            ipHost = ntohl(numeric.s_addr);
        } else if (hints != nullptr && (hints->ai_flags & AI_NUMERICHOST) != 0) {
            return EAI_NONAME;
        } else if (!lookupEtcHosts(node, ipHost) && !queryDnsA(node, ipHost)) {
            return EAI_NONAME;
        }
    }

    auto* ai = static_cast<struct addrinfo*>(calloc(1U, sizeof(struct addrinfo)));
    auto* sa = static_cast<struct sockaddr_in*>(calloc(1U, sizeof(struct sockaddr_in)));
    if (ai == nullptr || sa == nullptr) {
        free(ai);
        free(sa);
        return EAI_MEMORY;
    }
    sa->sin_family = AF_INET;
    sa->sin_port = htons(portHost);
    sa->sin_addr.s_addr = htonl(ipHost);

    ai->ai_flags = hints != nullptr ? hints->ai_flags : 0;
    ai->ai_family = AF_INET;
    ai->ai_socktype = socktype;
    ai->ai_protocol = proto;
    ai->ai_addrlen = sizeof(struct sockaddr_in);
    ai->ai_addr = reinterpret_cast<struct sockaddr*>(sa);
    if (hints != nullptr && (hints->ai_flags & AI_CANONNAME) != 0 && node != nullptr) {
        char canonBuf[256] { };
        if (lookupEtcHostsCanonical(node, canonBuf, sizeof(canonBuf)))
            ai->ai_canonname = strdup(canonBuf);
        else
            ai->ai_canonname = strdup(node);
    }
    ai->ai_next = nullptr;
    *res = ai;
    return 0;
}

/// @brief Free an `addrinfo` list allocated by `getaddrinfo`.
/// @param res Head of `addrinfo` list, or `NULL`.
void freeaddrinfo(struct addrinfo* res)
{
    while (res != nullptr) {
        struct addrinfo* next = res->ai_next;
        free(res->ai_addr);
        free(res->ai_canonname);
        free(res);
        res = next;
    }
}

/// @brief Convert socket address `addr` into host and service strings.
/// @param addr Input socket address.
/// @param addrlen Byte length of `addr`.
/// @param host Optional output host buffer.
/// @param hostlen Byte capacity of `host`.
/// @param serv Optional output service buffer.
/// @param servlen Byte capacity of `serv`.
/// @param flags Conversion flags (`NI_*`).
/// @return Zero on success, or negative `EAI_*` error code.
int getnameinfo(const struct sockaddr* addr, socklen_t addrlen, char* host, socklen_t hostlen,
    char* serv, socklen_t servlen, int flags)
{
    if (addr == nullptr || addr->sa_family != AF_INET || addrlen < sizeof(struct sockaddr_in))
        return EAI_FAMILY;
    const auto* sin = reinterpret_cast<const struct sockaddr_in*>(addr);
    if (host != nullptr && hostlen > 0U) {
        const uint32_t ipHost = ntohl(sin->sin_addr.s_addr);
        char revName[256] { };
        if ((flags & NI_NAMEREQD) != 0) {
            if (!reverseLookupEtcHosts(ipHost, revName, sizeof(revName)))
                return EAI_NONAME;
            const size_t nl = strlen(revName);
            if (nl + 1U > hostlen)
                return EAI_OVERFLOW;
            memcpy(host, revName, nl + 1U);
        } else if (reverseLookupEtcHosts(ipHost, revName, sizeof(revName))
            && (flags & NI_NUMERICHOST) == 0) {
            const size_t nl = strlen(revName);
            if (nl + 1U > hostlen)
                return EAI_OVERFLOW;
            memcpy(host, revName, nl + 1U);
        } else {
            if (inet_ntop(AF_INET, &sin->sin_addr, host, hostlen) == nullptr)
                return EAI_OVERFLOW;
        }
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
    static char* sAliases[1] = { nullptr };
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
    sAddrList[0] = reinterpret_cast<char*>(&sAddr);
    sAddrList[1] = nullptr;
    sHe.h_name = sNameBuf;
    sHe.h_aliases = sAliases;
    sHe.h_addrtype = AF_INET;
    sHe.h_length = 4;
    sHe.h_addr_list = sAddrList;
    *__h_errno_location() = 0;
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
    static char* sAliases[1] = { nullptr };
    static char* sAddrList[2] = { nullptr, nullptr };

    if (addr == nullptr || type != AF_INET || len < sizeof(struct in_addr)) {
        *__h_errno_location() = HOST_NOT_FOUND;
        return nullptr;
    }
    memcpy(&sAddr, addr, sizeof(sAddr));
    (void)inet_ntop(AF_INET, &sAddr, sNameBuf, sizeof(sNameBuf));
    sAddrList[0] = reinterpret_cast<char*>(&sAddr);
    sAddrList[1] = nullptr;
    sHe.h_name = sNameBuf;
    sHe.h_aliases = sAliases;
    sHe.h_addrtype = AF_INET;
    sHe.h_length = 4;
    sHe.h_addr_list = sAddrList;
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
    sSe.s_name = sSvcName;
    sSe.s_aliases = sAliases;
    sSe.s_port = static_cast<int>(htons(portHost));
    sSe.s_proto = sProtoName;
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
    sSe.s_name = sSvcName;
    sSe.s_aliases = sAliases;
    sSe.s_port = port;
    sSe.s_proto = sProtoName;
    return &sSe;
}

/// @brief Expand a compressed `DNS` domain name per `RFC` 1035.
/// @param msg Start of the `DNS` message packet.
/// @param eomorig End-of-message pointer (one past the last valid byte).
/// @param comp_dn Pointer to the compressed domain name inside `msg`.
/// @param exp_dn Destination buffer for the expanded dotted name.
/// @param length Capacity of `exp_dn` in bytes.
/// @return Bytes consumed from `comp_dn`, or `-1` on error.
int dn_expand(const unsigned char* msg, const unsigned char* eomorig,
    const unsigned char* comp_dn, char* exp_dn, int length)
{
    if (msg == nullptr || eomorig == nullptr || comp_dn == nullptr
        || exp_dn == nullptr || length <= 0)
        return -1;
    if (comp_dn < msg || comp_dn >= eomorig)
        return -1;

    const unsigned char* p = comp_dn;
    int consumed = -1;
    int out = 0;
    bool jumped = false;

    for (int steps = 0; steps < 128; ++steps) {
        if (p < msg || p >= eomorig)
            return -1;
        const unsigned char len = *p;
        if (len == 0U) {
            if (!jumped)
                consumed = static_cast<int>(p - comp_dn) + 1;
            exp_dn[out] = '\0';
            return consumed;
        }
        if ((len & 0xC0U) == 0xC0U) {
            if (p + 1 >= eomorig)
                return -1;
            if (!jumped) {
                consumed = static_cast<int>(p - comp_dn) + 2;
                jumped = true;
            }
            const size_t offset = (static_cast<size_t>(len & 0x3FU) << 8U)
                | static_cast<size_t>(p[1]);
            if (offset >= static_cast<size_t>(eomorig - msg))
                return -1;
            p = msg + offset;
            continue;
        }
        if ((len & 0xC0U) != 0U)
            return -1;
        if (p + 1 + len > eomorig)
            return -1;
        if (out > 0) {
            if (out >= length - 1)
                return -1;
            exp_dn[out++] = '.';
        }
        if (out + static_cast<int>(len) >= length)
            return -1;
        for (unsigned char i = 0U; i < len; ++i)
            exp_dn[out++] = static_cast<char>(p[1 + i]);
        p += 1 + len;
    }
    return -1;
}

} // extern "C"
