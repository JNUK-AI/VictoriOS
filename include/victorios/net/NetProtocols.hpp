#pragma once

#include "victorios/net/NetWireTypes.hpp"
#include "victorios/types/Freestanding.hpp"

#include <stddef.h>
#include <stdint.h>

/// @brief Domain Name System (`DNS`) wire codecs and shared network protocol headers.
namespace victorios::net {

/// @brief Maximum `DNS` header size in bytes.
inline constexpr size_t kDnsHeaderLen = 12U;

/// @brief Maximum compressed `DNS` name length in bytes.
inline constexpr size_t kDnsMaxNameLen = 255U;

/// @brief Maximum `DNS` label length in bytes.
inline constexpr size_t kDnsMaxLabelLen = 63U;

/// @brief Maximum compression pointer jumps allowed while decoding one `DNS` name.
inline constexpr size_t kDnsMaxPtrJumps = 8U;

/// @brief Convert one ASCII byte to lowercase.
/// @param c Input byte character.
/// @return Lowercase ASCII byte.
/// @satisfies VICTORIOS-SRV-NET-001-04
constexpr char dnsLowerAscii(char c) noexcept
{
    return ((c >= 'A') && (c <= 'Z')) ? static_cast<char>(c - 'A' + 'a') : c;
}

/// @brief Compare two `DNS` domain names ignoring case and an optional trailing dot.
/// @param a First domain name view.
/// @param b Second domain name view.
/// @return True when both names match identically.
/// @satisfies VICTORIOS-SRV-NET-001-04
inline bool dnsNamesEqual(victorios::types::StringView a, victorios::types::StringView b) noexcept
{
    size_t lenA = a.size();
    size_t lenB = b.size();
    if ((lenA > 0U) && (a[lenA - 1U] == '.'))
        --lenA;
    if ((lenB > 0U) && (b[lenB - 1U] == '.'))
        --lenB;
    if (lenA != lenB)
        return false;
    for (size_t i = 0U; i < lenA; ++i) {
        if (dnsLowerAscii(a[i]) != dnsLowerAscii(b[i]))
            return false;
    }
    return true;
}

/// @brief Encode dot-separated `DNS` labels from `hostname` into `outBuf` starting at `pos`.
/// @param hostname Domain name string without a trailing dot.
/// @param outBuf Destination packet buffer.
/// @param pos In-out write cursor advanced past the encoded labels.
/// @return True when all labels are valid and fit with space for the trailing fields.
/// @satisfies VICTORIOS-SRV-NET-001-04
inline bool encodeDnsLabels(
    victorios::types::StringView hostname, victorios::types::Span<uint8_t> outBuf, size_t& pos) noexcept
{
    size_t idx       = 0U;
    const size_t end = hostname.size();
    while (idx < end) {
        size_t dot = idx;
        while ((dot < end) && (hostname[dot] != '.'))
            ++dot;
        const size_t labelLen = dot - idx;
        if ((labelLen == 0U) || (labelLen > kDnsMaxLabelLen) || (pos + 1U + labelLen + 5U > outBuf.size()))
            return false;
        outBuf[pos++] = static_cast<uint8_t>(labelLen);
        for (size_t i = 0U; i < labelLen; ++i)
            outBuf[pos++] = static_cast<uint8_t>(hostname[idx + i]);
        idx = (dot < end) ? (dot + 1U) : dot;
    }
    return true;
}

/// @brief Encode a standard recursive `DNS` `A`-record query into `outBuf`.
/// @param hostname Domain name string without leading or empty labels.
/// @param txid Randomized 16-bit transaction identifier.
/// @param outBuf Destination packet buffer.
/// @param outLen Output total encoded query byte count.
/// @return True when `hostname` is valid and fits in `outBuf`.
/// @satisfies VICTORIOS-SRV-NET-001-04
inline bool encodeDnsAQuery(victorios::types::StringView hostname, uint16_t txid,
    victorios::types::Span<uint8_t> outBuf, size_t& outLen) noexcept
{
    outLen = 0U;
    if (hostname.empty() || (hostname.size() > kDnsMaxNameLen) || (outBuf.size() < kDnsHeaderLen + 6U))
        return false;
    size_t end = hostname.size();
    if (hostname[end - 1U] == '.')
        --end;
    if (end == 0U)
        return false;

    for (size_t i = 0U; i < kDnsHeaderLen; ++i)
        outBuf[i] = 0U;
    writeBe16(outBuf.data() + 0U, txid);
    writeBe16(outBuf.data() + 2U, 0x0100U); // RD=1
    writeBe16(outBuf.data() + 4U, 1U); // QDCOUNT=1

    size_t pos = kDnsHeaderLen;
    if (!encodeDnsLabels(victorios::types::StringView(hostname.data(), end), outBuf, pos))
        return false;
    outBuf[pos++] = 0U;
    writeBe16(outBuf.data() + pos, 1U); // QTYPE = A
    writeBe16(outBuf.data() + pos + 2U, 1U); // QCLASS = IN
    outLen = pos + 4U;
    return true;
}

/// @brief Mutable cursor tracking wire and output positions while decoding one `DNS` name.
/// @satisfies VICTORIOS-SRV-NET-001-04
struct DnsDecodeCursor {
    /// @brief Current byte offset inside the wire packet.
    size_t pos { 0U };
    /// @brief Current write offset inside the output name buffer.
    size_t outPos { 0U };
    /// @brief Compression pointer jumps taken so far.
    size_t jumps { 0U };
    /// @brief Wire offset immediately following the initial name or first pointer.
    size_t nextOffset { 0U };
    /// @brief True after following a compression pointer.
    bool jumped { false };
};

/// @brief Follow one `DNS` compression pointer while rejecting loops and forward jumps.
/// @param pkt Complete `DNS` packet bytes.
/// @param len First pointer byte (`(len & 0xC0) == 0xC0`).
/// @param cur Mutable decode cursor updated to the jump target.
/// @return True when the pointer is well-formed and backwards.
/// @satisfies VICTORIOS-SRV-NET-001-04
inline bool followDnsPointer(victorios::types::Span<const uint8_t> pkt, uint8_t len, DnsDecodeCursor& cur) noexcept
{
    if ((cur.pos + 1U >= pkt.size()) || (cur.jumps >= kDnsMaxPtrJumps))
        return false;
    const size_t target = (static_cast<size_t>(len & 0x3FU) << 8U) | static_cast<size_t>(pkt[cur.pos + 1U]);
    if ((target >= cur.pos) || (target >= pkt.size()))
        return false;
    if (!cur.jumped)
        cur.nextOffset = cur.pos + 2U;
    cur.jumped = true;
    ++cur.jumps;
    cur.pos = target;
    return true;
}

/// @brief Copy one `DNS` wire label into `outName` with a separating dot when needed.
/// @param pkt Complete `DNS` packet bytes.
/// @param len Label length byte (`1..63`).
/// @param outName Output dotted name buffer.
/// @param outCap Capacity of `outName` in bytes.
/// @param cur Mutable decode cursor advanced past the label.
/// @return True when the label fits in both `pkt` and `outName`.
/// @satisfies VICTORIOS-SRV-NET-001-04
inline bool appendDnsLabel(
    victorios::types::Span<const uint8_t> pkt, uint8_t len, char* outName, size_t outCap, DnsDecodeCursor& cur) noexcept
{
    if (((len & 0xC0U) != 0U) || (len > kDnsMaxLabelLen) || (cur.pos + 1U + len > pkt.size()))
        return false;
    if (cur.outPos > 0U) {
        if (cur.outPos + 1U >= outCap)
            return false;
        outName[cur.outPos++] = '.';
    }
    if (cur.outPos + len >= outCap)
        return false;
    for (size_t i = 0U; i < len; ++i)
        outName[cur.outPos++] = static_cast<char>(pkt[cur.pos + 1U + i]);
    cur.pos += 1U + static_cast<size_t>(len);
    return true;
}

/// @brief Decode a `DNS` domain name with bounded compression pointer validation.
/// @param pkt Complete `DNS` packet bytes.
/// @param startOffset Offset of the name inside `pkt`.
/// @param outName Output buffer receiving null-terminated dotted name.
/// @param outCap Capacity of `outName` in bytes.
/// @param outNextOffset Output byte offset immediately after the wire name at `startOffset`.
/// @return True when the name decodes cleanly without loops or out-of-bounds jumps.
/// @satisfies VICTORIOS-SRV-NET-001-04
inline bool decodeDnsName(victorios::types::Span<const uint8_t> pkt, size_t startOffset, char* outName, size_t outCap,
    size_t& outNextOffset) noexcept
{
    if ((outName == nullptr) || (outCap == 0U) || (startOffset >= pkt.size()))
        return false;
    DnsDecodeCursor cur {};
    cur.pos = startOffset;

    for (size_t steps = 0U; steps < kDnsMaxNameLen; ++steps) {
        if (cur.pos >= pkt.size())
            return false;
        const uint8_t len = pkt[cur.pos];
        if (len == 0U) {
            if (!cur.jumped)
                cur.nextOffset = cur.pos + 1U;
            outName[cur.outPos] = '\0';
            outNextOffset       = cur.nextOffset;
            return true;
        }
        if ((len & 0xC0U) == 0xC0U) {
            if (!followDnsPointer(pkt, len, cur))
                return false;
            continue;
        }
        if (!appendDnsLabel(pkt, len, outName, outCap, cur))
            return false;
    }
    return false;
}

/// @brief Validate fixed `DNS` reply header flags and question/answer counts.
/// @param resp Raw `DNS` reply packet bytes.
/// @param expectedTxid Transaction identifier sent in the query.
/// @param outAnCount Output validated answer record count.
/// @return True when the header represents a valid non-truncated response.
/// @satisfies VICTORIOS-SRV-NET-001-04
inline bool validateDnsReplyHeader(
    victorios::types::Span<const uint8_t> resp, uint16_t expectedTxid, uint16_t& outAnCount) noexcept
{
    if ((resp.size() < kDnsHeaderLen) || (readBe16(resp.data() + 0U) != expectedTxid))
        return false;
    const uint16_t flags = readBe16(resp.data() + 2U);
    if (((flags & 0x8000U) == 0U) || ((flags & 0x7A0FU) != 0U))
        return false;
    const uint16_t qdCount = readBe16(resp.data() + 4U);
    const uint16_t anCount = readBe16(resp.data() + 6U);
    if ((qdCount != 1U) || (anCount == 0U) || (anCount > 64U))
        return false;
    outAnCount = anCount;
    return true;
}

/// @brief Verify the `DNS` reply question section matches `expectedHostname` (`IN A`).
/// @param resp Raw `DNS` reply packet bytes.
/// @param expectedHostname Queried domain name.
/// @param cur In-out wire offset advanced past the question section.
/// @return True when the question name, type, and class match.
/// @satisfies VICTORIOS-SRV-NET-001-04
inline bool validateDnsQuestion(
    victorios::types::Span<const uint8_t> resp, victorios::types::StringView expectedHostname, size_t& cur) noexcept
{
    char qName[kDnsMaxNameLen + 1U] {};
    if (!decodeDnsName(resp, cur, qName, sizeof(qName), cur))
        return false;
    if (!dnsNamesEqual(victorios::types::StringView(qName), expectedHostname) || (cur + 4U > resp.size()))
        return false;
    if ((readBe16(resp.data() + cur) != 1U) || (readBe16(resp.data() + cur + 2U) != 1U))
        return false;
    cur += 4U;
    return true;
}

/// @brief Copy a bounded domain name into a null-terminated target buffer.
/// @param src Source domain name view.
/// @param dst Destination fixed-size character array.
/// @satisfies VICTORIOS-SRV-NET-001-15
inline void copyDnsNameBuf(victorios::types::StringView src, char (&dst)[kDnsMaxNameLen + 1U]) noexcept
{
    const size_t n = src.size() < kDnsMaxNameLen ? src.size() : kDnsMaxNameLen;
    for (size_t i = 0U; i < n; ++i)
        dst[i] = src[i];
    dst[n] = '\0';
}

/// @brief Mutable state carried across `DNS` answer records while chasing `CNAME` aliases.
/// @satisfies VICTORIOS-SRV-NET-001-15
struct DnsAnswerWalk {
    /// @brief Current wire byte offset inside the reply packet.
    size_t cur { 0U };
    /// @brief Number of `CNAME` aliases followed so far.
    size_t cnameHops { 0U };
    /// @brief Active target owner name being matched.
    char targetName[kDnsMaxNameLen + 1U] {};
};

/// @brief Inspect one `DNS` answer record, updating `walk` or populating `outIpHost`.
/// @param resp Raw `DNS` reply packet bytes.
/// @param walk Mutable answer walk state.
/// @param outIpHost Output host-order IPv4 address on `A` record match.
/// @return `1` when an `A` record matched, `0` to continue scanning, or `-1` on error.
/// @satisfies VICTORIOS-SRV-NET-001-15
inline int32_t stepDnsAnswerRecord(
    victorios::types::Span<const uint8_t> resp, DnsAnswerWalk& walk, uint32_t& outIpHost) noexcept
{
    char ownerName[kDnsMaxNameLen + 1U] {};
    size_t nextCur = 0U;
    if (!decodeDnsName(resp, walk.cur, ownerName, sizeof(ownerName), nextCur) || (nextCur + 10U > resp.size()))
        return -1;
    const uint16_t rType  = readBe16(resp.data() + nextCur);
    const uint16_t rClass = readBe16(resp.data() + nextCur + 2U);
    const uint16_t rdLen  = readBe16(resp.data() + nextCur + 8U);
    const size_t rdataOff = nextCur + 10U;
    if (rdataOff + rdLen > resp.size())
        return -1;

    if ((rClass == 1U)
        && dnsNamesEqual(victorios::types::StringView(ownerName), victorios::types::StringView(walk.targetName))) {
        if ((rType == 1U) && (rdLen == 4U)) {
            outIpHost = readBe32(resp.data() + rdataOff);
            return 1;
        }
        if ((rType == 5U) && (walk.cnameHops < 4U)) {
            char aliasName[kDnsMaxNameLen + 1U] {};
            size_t aliasEnd = 0U;
            if (!decodeDnsName(resp, rdataOff, aliasName, sizeof(aliasName), aliasEnd))
                return -1;
            copyDnsNameBuf(victorios::types::StringView(aliasName), walk.targetName);
            ++walk.cnameHops;
        }
    }
    walk.cur = rdataOff + rdLen;
    return 0;
}

/// @brief Validate a `DNS` reply packet and extract the first matching `A` record.
/// @param resp Raw `DNS` reply packet bytes.
/// @param expectedTxid Transaction identifier sent in the query.
/// @param expectedHostname Queried domain name.
/// @param outIpHost Output host-order IPv4 address.
/// @return True when transaction ID, header flags, question, and answer owner all validate.
/// @satisfies VICTORIOS-SRV-NET-001-15
inline bool parseDnsAReply(victorios::types::Span<const uint8_t> resp, uint16_t expectedTxid,
    victorios::types::StringView expectedHostname, uint32_t& outIpHost) noexcept
{
    uint16_t anCount = 0U;
    if (expectedHostname.empty() || !validateDnsReplyHeader(resp, expectedTxid, anCount))
        return false;
    DnsAnswerWalk walk {};
    walk.cur = kDnsHeaderLen;
    if (!validateDnsQuestion(resp, expectedHostname, walk.cur))
        return false;
    copyDnsNameBuf(expectedHostname, walk.targetName);

    for (uint16_t i = 0U; i < anCount; ++i) {
        const int32_t step = stepDnsAnswerRecord(resp, walk, outIpHost);
        if (step != 0)
            return step > 0;
    }
    return false;
}

} // namespace victorios::net
