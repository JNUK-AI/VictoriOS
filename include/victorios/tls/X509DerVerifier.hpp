#pragma once

#include "victorios/crypto/Curve25519.hpp"
#include "victorios/crypto/KdfHmacArgon2.hpp"
#include "victorios/types/Freestanding.hpp"

#include <stddef.h>
#include <stdint.h>

/// @brief Strict canonical `X.509` v3 `DER` certificate parser rejecting general `BER` encodings.
namespace victorios::tls {

/// @brief Bounded slice cursor for strict `DER` parsing.
/// @satisfies VICTORIOS-TLS-001-02
struct DerSpan {
    /// @brief Pointer to immutable `DER` bytes.
    const uint8_t* data { nullptr };
    /// @brief Remaining byte length.
    size_t size { 0U };
    /// @brief Current read offset.
    size_t pos { 0U };

    /// @brief Decode canonical long-form `DER` length rejecting indefinite or non-minimal `BER` encodings.
    /// @param lenByte Initial tag length octet (`>= 0x80`).
    /// @param valueOffset Input offset of length octets, updated to value start on success.
    /// @param valueLen Output decoded payload length.
    /// @return True when long-form length is minimal and fits inside `size`.
    bool readLongLen(uint8_t lenByte, size_t& valueOffset, size_t& valueLen) const noexcept
    {
        const size_t octets = static_cast<size_t>(static_cast<unsigned int>(lenByte) & 0x7FU);
        if ((lenByte == 0x80U) || (octets == 0U) || (octets > 2U) || (valueOffset > size)
            || (octets > (size - valueOffset))) {
            return false;
        }
        if (data[valueOffset] == 0x00U) {
            return false;
        }
        size_t decoded = 0U;
        for (size_t i = 0U; i < octets; ++i) {
            decoded = (decoded << 8U) | static_cast<unsigned int>(data[valueOffset + i]);
        }
        if (decoded < 128U) {
            return false;
        }
        valueOffset += octets;
        valueLen = decoded;
        return true;
    }

    /// @brief Decode one strict `DER` tag-length-value item rejecting indefinite or non-minimal `BER` lengths.
    /// @param expectedTag Expected binary tag byte.
    /// @param outValue Output sub-span covering the encoded value bytes.
    /// @return True on canonical `DER` encoding.
    bool readTlv(uint8_t expectedTag, DerSpan& outValue) noexcept
    {
        if ((data == nullptr) || (pos > size) || ((size - pos) < 2U) || (data[pos] != expectedTag)) {
            return false;
        }
        const uint8_t lenByte = data[pos + 1U];
        size_t valueOffset    = pos + 2U;
        size_t valueLen       = lenByte;
        if ((lenByte >= 0x80U) && !readLongLen(lenByte, valueOffset, valueLen)) {
            return false;
        }
        if ((valueOffset > size) || (valueLen > (size - valueOffset))) {
            return false;
        }
        outValue.data = data + valueOffset;
        outValue.size = valueLen;
        outValue.pos  = 0U;
        pos           = valueOffset + valueLen;
        return true;
    }
};

/// @brief Compact parsed summary of a strict `X.509` v3 `DER` certificate.
/// @satisfies VICTORIOS-TLS-001-02
struct ParsedCert {
    /// @brief Encoded version number (`2` means `X.509` v3).
    uint8_t version { 0U };
    /// @brief True when an unknown critical extension was encountered.
    bool hasUnknownCriticalExt { false };
    /// @brief True when `DER` certificate carried a `CA` basic constraint.
    bool isCa { false };
    /// @brief True when `keyCertSign` key usage bit was set.
    bool keyCertSign { false };
    /// @brief Maximum permitted subordinate `CA` depth (`0xFF` means unbounded).
    uint8_t pathLenConstraint { 0U };
    /// @brief Inclusive start of the validity window in epoch seconds.
    uint64_t notBefore { 0ULL };
    /// @brief Inclusive end of the validity window in epoch seconds.
    uint64_t notAfter { 0ULL };
    /// @brief Raw outer `TBS` slice start offset inside the source certificate.
    size_t tbsOffset { 0U };
    /// @brief Raw outer `TBS` byte length including tag and length bytes.
    size_t tbsLen { 0U };
    /// @brief Embedded `Ed25519` subject public key bytes.
    uint8_t subjectPub[32] {};
    /// @brief Embedded `Ed25519` signature bytes.
    uint8_t signature[64] {};
    /// @brief Encoded DNS Subject Alternative Name (`SAN`) entry.
    char sanDnsName[64] {};
    /// @brief Valid byte count stored in `sanDnsName`.
    size_t sanDnsLen { 0U };

    /// @brief Reset all fields element-wise to avoid misaligned aggregate assignment under `ESBMC`.
    void reset() noexcept
    {
        version               = 0U;
        hasUnknownCriticalExt = false;
        isCa                  = false;
        keyCertSign           = false;
        pathLenConstraint     = 0U;
        notBefore             = 0ULL;
        notAfter              = 0ULL;
        tbsOffset             = 0U;
        tbsLen                = 0U;
        sanDnsLen             = 0U;
        for (size_t i = 0U; i < 32U; ++i) {
            subjectPub[i] = 0U;
        }
        for (size_t i = 0U; i < 64U; ++i) {
            signature[i]  = 0U;
            sanDnsName[i] = '\0';
        }
    }

    /// @brief Convert an ASCII uppercase character to lowercase.
    /// @param ch Input character.
    /// @return Lowercase ASCII character or original value.
    static constexpr char asciiLower(char ch) noexcept
    {
        return ((ch >= 'A') && (ch <= 'Z')) ? static_cast<char>(ch + ('a' - 'A')) : ch;
    }

    /// @brief Validate printable ASCII DNS label characters.
    /// @param ch Candidate character byte.
    /// @return True when character is printable ASCII excluding spaces and wildcards.
    static constexpr bool isValidDnsChar(char ch) noexcept
    {
        const unsigned int uc = static_cast<unsigned int>(static_cast<unsigned char>(ch));
        return (uc > 0x20U) && (uc < 0x7FU) && (ch != '*');
    }

    /// @brief Validate printable DNS hostname characters and disallow empty labels.
    /// @param name Candidate DNS name string view.
    /// @param allowWildcard True when a leading `*.` wildcard is permitted.
    /// @return True when syntax matches strict ASCII DNS rules.
    static constexpr bool isValidDnsSyntax(victorios::types::StringView name, bool allowWildcard) noexcept
    {
        if (!hasValidDnsBounds(name)) {
            return false;
        }
        const bool hasWildcard = allowWildcard && (name.size() >= 3U) && (name[0] == '*') && (name[1] == '.');
        const size_t start     = hasWildcard ? 2U : 0U;
        return checkDnsChars(name, start);
    }

    /// @brief Check DNS length and leading/trailing dot boundaries.
    /// @param name Candidate DNS name.
    /// @return True when length is `1..63` without leading or trailing dot.
    static constexpr bool hasValidDnsBounds(victorios::types::StringView name) noexcept
    {
        const size_t n = name.size();
        return (n > 0U) && (n <= 63U) && (name[0] != '.') && (name[n - 1U] != '.');
    }

    /// @brief Check DNS label characters starting at `start`.
    /// @param name Candidate DNS name.
    /// @param start Starting offset past optional wildcard prefix.
    /// @return True when all characters are valid and no empty labels exist.
    static constexpr bool checkDnsChars(victorios::types::StringView name, size_t start) noexcept
    {
        char prev = '\0';
        for (size_t i = start; i < name.size(); ++i) {
            const bool badDot = (name[i] == '.') && ((i == start) || (prev == '.'));
            if (!isValidDnsChar(name[i]) || badDot) {
                return false;
            }
            prev = name[i];
        }
        return true;
    }

    /// @brief Parse an exact 8-byte big-endian `DER` `INTEGER` epoch timestamp.
    /// @param span Source `DER` cursor positioned at the `INTEGER` tag.
    /// @param outEpoch Output 64-bit epoch value.
    /// @return True when canonical 8-byte epoch was decoded.
    static bool readEpoch64(DerSpan& span, uint64_t& outEpoch) noexcept
    {
        DerSpan valTlv {};
        if (!span.readTlv(0x02U, valTlv) || (valTlv.size != 8U)) {
            return false;
        }
        uint64_t acc = 0ULL;
        for (size_t i = 0U; i < 8U; ++i) {
            acc = (acc << 8U) | static_cast<unsigned int>(valTlv.data[i]);
        }
        outEpoch = acc;
        return true;
    }

    /// @brief Decode `X.509` validity sequence and path-length constraint fields.
    /// @param tbs Remaining `TBS` cursor.
    /// @return True when validity window and `pathLenConstraint` are well formed.
    bool parseValidityAndPathLen(DerSpan& tbs) noexcept
    {
        DerSpan validityTlv {};
        if (!tbs.readTlv(0x30U, validityTlv)) {
            return false;
        }
        if (!readEpoch64(validityTlv, notBefore) || !readEpoch64(validityTlv, notAfter)
            || (validityTlv.pos != validityTlv.size) || (notBefore > notAfter)) {
            return false;
        }
        DerSpan pathTlv {};
        if (!tbs.readTlv(0x02U, pathTlv) || (pathTlv.size != 1U)) {
            return false;
        }
        pathLenConstraint = pathTlv.data[0];
        return isCa || (pathLenConstraint == 0U);
    }

    /// @brief Decode `X.509` subject public key and DNS `SAN` entry.
    /// @param tbs Remaining `TBS` cursor.
    /// @return True when key is 32 bytes, `SAN` syntax is valid, and no trailing bytes remain.
    bool parseKeyAndSan(DerSpan& tbs) noexcept
    {
        DerSpan keyTlv {};
        if (!tbs.readTlv(0x04U, keyTlv) || (keyTlv.size != 32U)) {
            return false;
        }
        for (size_t i = 0U; i < 32U; ++i) {
            subjectPub[i] = keyTlv.data[i];
        }
        DerSpan sanTlv {};
        if (!tbs.readTlv(0x82U, sanTlv) || (sanTlv.size > 63U) || (tbs.pos != tbs.size)) {
            return false;
        }
        sanDnsLen = sanTlv.size;
        for (size_t i = 0U; i < sanDnsLen; ++i) {
            sanDnsName[i] = static_cast<char>(sanTlv.data[i]);
        }
        if (sanDnsLen == 0U) {
            return isCa;
        }
        return isValidDnsSyntax(victorios::types::StringView(sanDnsName, sanDnsLen), true);
    }

    /// @brief Decode `X.509` v3 version, flags, validity, path length, key, and `SAN` from a `TBS` slice.
    /// @param tbs To-be-signed `DER` sequence contents.
    /// @return True when all fields are canonical and no trailing bytes remain.
    bool parseTbsFields(DerSpan& tbs) noexcept
    {
        DerSpan verTlv {};
        if (!tbs.readTlv(0xA0U, verTlv) || (verTlv.size != 3U) || (verTlv.data[0] != 0x02U) || (verTlv.data[1] != 0x01U)
            || (verTlv.data[2] != 2U)) {
            return false;
        }
        version = 2U;
        DerSpan flagsTlv {};
        if (!tbs.readTlv(0x01U, flagsTlv) || (flagsTlv.size != 1U)) {
            return false;
        }
        const unsigned int flags = static_cast<unsigned int>(flagsTlv.data[0]);
        isCa                     = (flags & 0x01U) != 0U;
        hasUnknownCriticalExt    = (flags & 0x02U) != 0U;
        keyCertSign              = (flags & 0x04U) != 0U;
        if (hasUnknownCriticalExt || !parseValidityAndPathLen(tbs)) {
            return false;
        }
        return parseKeyAndSan(tbs);
    }

    /// @brief Match `expectedHost` against `sanDnsName` using `RFC 6125` single-label wildcard rules.
    /// @param expectedHost Target DNS hostname requested by the client.
    /// @return True when `sanDnsName` authorises `expectedHost`.
    bool matchesHostname(victorios::types::StringView expectedHost) const noexcept
    {
        if (!isValidDnsSyntax(expectedHost, false) || (sanDnsLen == 0U)) {
            return false;
        }
        const victorios::types::StringView san(sanDnsName, sanDnsLen);
        if ((sanLenExact(san, expectedHost))) {
            return true;
        }
        if ((san.size() < 4U) || (san[0] != '*') || (san[1] != '.')) {
            return false;
        }
        const victorios::types::StringView suffix(san.data() + 1U, san.size() - 1U);
        const victorios::types::StringView baseDomain(san.data() + 2U, san.size() - 2U);
        if ((suffix.size() >= expectedHost.size()) || !hasTwoLabels(baseDomain)) {
            return false;
        }
        const size_t prefixLen = expectedHost.size() - suffix.size();
        for (size_t i = 0U; i < prefixLen; ++i) {
            if (expectedHost[i] == '.') {
                return false;
            }
        }
        const victorios::types::StringView hostSuffix(expectedHost.data() + prefixLen, expectedHost.size() - prefixLen);
        return sanLenExact(suffix, hostSuffix);
    }

    /// @brief Check issuer `CA` flags and both certificate validity windows.
    /// @param leaf Subject certificate.
    /// @param issuer Issuer certificate.
    /// @param nowEpoch Current trusted epoch seconds.
    /// @return True when issuer is a valid `CA` and both certificates are fresh.
    static bool checkBaseFreshness(const ParsedCert& leaf, const ParsedCert& issuer, uint64_t nowEpoch) noexcept
    {
        const bool flagsOk
            = !leaf.hasUnknownCriticalExt && !issuer.hasUnknownCriticalExt && issuer.isCa && issuer.keyCertSign;
        const bool timeOk = (issuer.notBefore <= nowEpoch) && (nowEpoch <= issuer.notAfter)
            && (leaf.notBefore <= nowEpoch) && (nowEpoch <= leaf.notAfter);
        return flagsOk && timeOk;
    }

    /// @brief Check issuer `CA`, key usage, validity window, path length, and `SAN` constraints.
    /// @param leaf Parsed subject certificate.
    /// @param issuer Parsed issuer certificate.
    /// @param expectedHost Expected DNS hostname for end-entity certificates.
    /// @param nowEpoch Current trusted epoch seconds.
    /// @return True when all `RFC 5280` and `RFC 6125` constraints pass.
    static bool checkChainConstraints(const ParsedCert& leaf, const ParsedCert& issuer,
        victorios::types::StringView expectedHost, uint64_t nowEpoch) noexcept
    {
        if (!checkBaseFreshness(leaf, issuer, nowEpoch)) {
            return false;
        }
        if (leaf.isCa) {
            return leaf.keyCertSign && (issuer.pathLenConstraint > 0U)
                && ((issuer.pathLenConstraint == 0xFFU) || (leaf.pathLenConstraint < issuer.pathLenConstraint));
        }
        return (expectedHost.size() > 0U) && leaf.matchesHostname(expectedHost);
    }

    /// @brief Return true when two ASCII strings match case-insensitively.
    /// @param lhs First string view.
    /// @param rhs Second string view.
    /// @return True on identical length and case-folded bytes.
    static constexpr bool sanLenExact(victorios::types::StringView lhs, victorios::types::StringView rhs) noexcept
    {
        if (lhs.size() != rhs.size()) {
            return false;
        }
        for (size_t i = 0U; i < lhs.size(); ++i) {
            if (asciiLower(lhs[i]) != asciiLower(rhs[i])) {
                return false;
            }
        }
        return true;
    }

    /// @brief Return true when a wildcard base domain contains at least two DNS labels.
    /// @param domain Sub-domain after `*.`.
    /// @return True when at least one internal dot separates two non-empty labels.
    static constexpr bool hasTwoLabels(victorios::types::StringView domain) noexcept
    {
        for (size_t i = 1U; (i + 1U) < domain.size(); ++i) {
            if (domain[i] == '.') {
                return true;
            }
        }
        return false;
    }
};

/// @brief Parse a canonical `X.509` v3 `DER` envelope and reject general `BER` or unknown critical extensions.
/// @param der Raw certificate bytes.
/// @param out Output parsed certificate summary.
/// @return True when canonical `DER` structure is valid.
/// @satisfies VICTORIOS-TLS-001-02
inline bool parseStrictDerCert(victorios::types::Span<const uint8_t> der, ParsedCert& out) noexcept
{
    out.reset();
    if ((der.data() == nullptr) || (der.size() < 120U)) {
        return false;
    }
    DerSpan root { der.data(), der.size(), 0U };
    DerSpan certSeq {};
    DerSpan tbs {};
    if (!root.readTlv(0x30U, certSeq) || (root.pos != root.size)) {
        return false;
    }
    const size_t tbsStart = certSeq.pos;
    if (!certSeq.readTlv(0x30U, tbs)) {
        return false;
    }
    out.tbsOffset = static_cast<size_t>((certSeq.data + tbsStart) - der.data());
    out.tbsLen    = certSeq.pos - tbsStart;
    DerSpan sigTlv {};
    if (!out.parseTbsFields(tbs) || !certSeq.readTlv(0x04U, sigTlv) || (sigTlv.size != 64U)
        || (certSeq.pos != certSeq.size)) {
        return false;
    }
    for (size_t i = 0U; i < 64U; ++i) {
        out.signature[i] = sigTlv.data[i];
    }
    return true;
}

/// @brief Verify an `OCSP` staple bound to `certDer` (`[status:1][expiry:8][certSha256:32][sig:64]`).
/// @param ocspBytes Staple payload (`105` bytes).
/// @param certDer Canonical `DER` bytes of the target leaf certificate.
/// @param responderPub Trusted `OCSP` responder `Ed25519` public key.
/// @param nowEpoch Current trusted monotonic epoch.
/// @return True when status is good (`0`), unexpired, digest matches `certDer`, and signature verifies.
/// @satisfies VICTORIOS-TLS-001-02
inline bool verifyOcspStaple(victorios::types::Span<const uint8_t> ocspBytes,
    victorios::types::Span<const uint8_t> certDer, const uint8_t responderPub[32], uint64_t nowEpoch) noexcept
{
    if ((ocspBytes.data() == nullptr) || (ocspBytes.size() != 105U) || (certDer.data() == nullptr)
        || (certDer.size() == 0U) || (responderPub == nullptr) || (ocspBytes[0] != 0U)) {
        return false;
    }
    uint64_t expiry = 0ULL;
    for (size_t i = 0U; i < 8U; ++i) {
        expiry = (expiry << 8U) | static_cast<unsigned int>(ocspBytes[1U + i]);
    }
    if (expiry < nowEpoch) {
        return false;
    }
    uint8_t certDigest[32] {};
    victorios::crypto::Sha2::sha256(certDer, certDigest);
    if (!victorios::crypto::ctEqual(ocspBytes.data() + 9U, certDigest, 32U)) {
        return false;
    }
    return victorios::crypto::ed25519Verify(
        responderPub, victorios::types::Span<const uint8_t>(ocspBytes.data(), 41U), ocspBytes.data() + 41U);
}

/// @brief Verify a Certificate Transparency `SCT` bound to `certDer` (`[version:1][ts:8][certSha256:32][sig:64]`).
/// @param sctBytes Encoded `SCT` record bytes (`105` bytes).
/// @param certDer Canonical `DER` bytes of the target leaf certificate.
/// @param logPub Trusted Certificate Transparency log `Ed25519` public key.
/// @param nowEpoch Current trusted monotonic epoch.
/// @return True when `SCT` version is v1 (`0`), timestamp is valid, digest matches, and signature validates.
/// @satisfies VICTORIOS-TLS-001-02
inline bool verifyCtSctList(victorios::types::Span<const uint8_t> sctBytes,
    victorios::types::Span<const uint8_t> certDer, const uint8_t logPub[32], uint64_t nowEpoch) noexcept
{
    if ((sctBytes.data() == nullptr) || (sctBytes.size() != 105U) || (certDer.data() == nullptr)
        || (certDer.size() == 0U) || (logPub == nullptr) || (sctBytes[0] != 0U)) {
        return false;
    }
    uint64_t ts = 0ULL;
    for (size_t i = 0U; i < 8U; ++i) {
        ts = (ts << 8U) | static_cast<unsigned int>(sctBytes[1U + i]);
    }
    if (ts > nowEpoch) {
        return false;
    }
    uint8_t certDigest[32] {};
    victorios::crypto::Sha2::sha256(certDer, certDigest);
    if (!victorios::crypto::ctEqual(sctBytes.data() + 9U, certDigest, 32U)) {
        return false;
    }
    return victorios::crypto::ed25519Verify(
        logPub, victorios::types::Span<const uint8_t>(sctBytes.data(), 41U), sctBytes.data() + 41U);
}

/// @brief Verify a certificate against an issuer enforcing `CA`, `keyCertSign`, `pathLen`, validity, and `SAN`.
/// @param leafDer Canonical `DER` bytes of the leaf or subordinate certificate.
/// @param leaf Parsed subject certificate summary from `parseStrictDerCert`.
/// @param issuer Parsed trusted issuer certificate summary.
/// @param expectedHost Expected DNS hostname for end-entity certificates.
/// @param nowEpoch Current trusted epoch seconds.
/// @return True when constraints, validity, hostname, and signature all validate.
/// @satisfies VICTORIOS-TLS-001-02
inline bool verifyCertChain(victorios::types::Span<const uint8_t> leafDer, const ParsedCert& leaf,
    const ParsedCert& issuer, victorios::types::StringView expectedHost, uint64_t nowEpoch) noexcept
{
    if ((leafDer.data() == nullptr) || !ParsedCert::checkChainConstraints(leaf, issuer, expectedHost, nowEpoch)) {
        return false;
    }
    if ((leaf.tbsLen == 0U) || (leaf.tbsOffset > leafDer.size()) || (leaf.tbsLen > (leafDer.size() - leaf.tbsOffset))) {
        return false;
    }
    return victorios::crypto::ed25519Verify(issuer.subjectPub,
        victorios::types::Span<const uint8_t>(leafDer.data() + leaf.tbsOffset, leaf.tbsLen), leaf.signature);
}

} // namespace victorios::tls
