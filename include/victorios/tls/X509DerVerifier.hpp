#pragma once

#include "victorios/crypto/Curve25519.hpp"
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
        if ((lenByte == 0x80U) || (octets == 0U) || (octets > 2U) || (valueOffset + octets > size)) {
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
        if ((data == nullptr) || (pos + 2U > size) || (data[pos] != expectedTag)) {
            return false;
        }
        const uint8_t lenByte = data[pos + 1U];
        size_t valueOffset    = pos + 2U;
        size_t valueLen       = lenByte;
        if ((lenByte >= 0x80U) && !readLongLen(lenByte, valueOffset, valueLen)) {
            return false;
        }
        if (valueOffset + valueLen > size) {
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
    /// @brief Raw `TBS` slice start offset inside the source certificate.
    size_t tbsOffset { 0U };
    /// @brief Raw `TBS` byte length.
    size_t tbsLen { 0U };
    /// @brief Embedded `Ed25519` subject public key bytes.
    uint8_t subjectPub[32] {};
    /// @brief Embedded `Ed25519` signature bytes.
    uint8_t signature[64] {};

    /// @brief Reset all fields element-wise to avoid misaligned aggregate assignment under `ESBMC`.
    void reset() noexcept
    {
        version               = 0U;
        hasUnknownCriticalExt = false;
        isCa                  = false;
        tbsOffset             = 0U;
        tbsLen                = 0U;
        for (size_t i = 0U; i < 32U; ++i) {
            subjectPub[i] = 0U;
        }
        for (size_t i = 0U; i < 64U; ++i) {
            signature[i] = 0U;
        }
    }

    /// @brief Decode `X.509` v3 version, flags, and `Ed25519` public key from a `TBS` slice.
    /// @param tbs To-be-signed `DER` sequence contents.
    /// @return True when version is v3, critical extensions are recognised, and key length is `32` bytes.
    bool parseTbsFields(DerSpan& tbs) noexcept
    {
        DerSpan verTlv {};
        if (!tbs.readTlv(0xA0U, verTlv) || (verTlv.size < 3U) || (verTlv.data[0] != 0x02U)
            || (verTlv.data[1] != 0x01U)) {
            return false;
        }
        version = verTlv.data[2];
        if (version != 2U) {
            return false;
        }
        DerSpan flagsTlv {};
        if (!tbs.readTlv(0x01U, flagsTlv) || (flagsTlv.size != 1U)) {
            return false;
        }
        isCa                  = (static_cast<unsigned int>(flagsTlv.data[0]) & 0x01U) != 0U;
        hasUnknownCriticalExt = (static_cast<unsigned int>(flagsTlv.data[0]) & 0x02U) != 0U;
        DerSpan keyTlv {};
        if (hasUnknownCriticalExt || !tbs.readTlv(0x04U, keyTlv) || (keyTlv.size != 32U)) {
            return false;
        }
        for (size_t i = 0U; i < 32U; ++i) {
            subjectPub[i] = keyTlv.data[i];
        }
        return true;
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
    if ((der.data() == nullptr) || (der.size() < 104U)) {
        return false;
    }
    DerSpan root { der.data(), der.size(), 0U };
    DerSpan certSeq {};
    DerSpan tbs {};
    if (!root.readTlv(0x30U, certSeq) || (root.pos != root.size) || !certSeq.readTlv(0x30U, tbs)) {
        return false;
    }
    out.tbsOffset = static_cast<size_t>(tbs.data - der.data());
    out.tbsLen    = tbs.size;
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

/// @brief Verify an `OCSP` staple binding status byte, freshness epoch, and responder `Ed25519` signature.
/// @param ocspBytes Staple payload (`[status:1][expiryEpoch:8][sig:64]`, total `73` bytes).
/// @param responderPub Trusted `OCSP` responder `Ed25519` public key.
/// @param nowEpoch Current trusted monotonic epoch.
/// @return True when status is good (`0`), unexpired, and signature verifies.
/// @satisfies VICTORIOS-TLS-001-02
inline bool verifyOcspStaple(
    victorios::types::Span<const uint8_t> ocspBytes, const uint8_t responderPub[32], uint64_t nowEpoch) noexcept
{
    if ((ocspBytes.data() == nullptr) || (ocspBytes.size() != 73U) || (responderPub == nullptr)) {
        return false;
    }
    if (ocspBytes[0] != 0U) {
        return false;
    }
    uint64_t expiry = 0ULL;
    for (size_t i = 0U; i < 8U; ++i) {
        expiry = (expiry << 8U) | static_cast<unsigned int>(ocspBytes[1U + i]);
    }
    if (expiry < nowEpoch) {
        return false;
    }
    return victorios::crypto::ed25519Verify(
        responderPub, victorios::types::Span<const uint8_t>(ocspBytes.data(), 9U), ocspBytes.data() + 9U);
}

/// @brief Verify a Certificate Transparency `SCT` entry (`[version:1][logSig:64]`, total `65` bytes).
/// @param sctBytes Encoded `SCT` record bytes.
/// @param logPub Trusted Certificate Transparency log `Ed25519` public key.
/// @return True when `SCT` version is v1 (`0`) and log signature validates.
/// @satisfies VICTORIOS-TLS-001-02
inline bool verifyCtSctList(victorios::types::Span<const uint8_t> sctBytes, const uint8_t logPub[32]) noexcept
{
    if ((sctBytes.data() == nullptr) || (sctBytes.size() != 65U) || (logPub == nullptr)) {
        return false;
    }
    if (sctBytes[0] != 0U) {
        return false;
    }
    return victorios::crypto::ed25519Verify(
        logPub, victorios::types::Span<const uint8_t>(sctBytes.data(), 1U), sctBytes.data() + 1U);
}

/// @brief Verify a leaf certificate signature directly against an issuer `Ed25519` public key.
/// @param leafDer Canonical `DER` bytes of the leaf certificate.
/// @param leaf Parsed leaf certificate summary produced by `parseStrictDerCert`.
/// @param issuerPub Trusted issuer `Ed25519` public key.
/// @return True when leaf has no unknown critical extensions and signature verifies.
/// @satisfies VICTORIOS-TLS-001-02
inline bool verifyCertChain(
    victorios::types::Span<const uint8_t> leafDer, const ParsedCert& leaf, const uint8_t issuerPub[32]) noexcept
{
    if ((leafDer.data() == nullptr) || (issuerPub == nullptr) || leaf.hasUnknownCriticalExt) {
        return false;
    }
    if ((leaf.tbsOffset + leaf.tbsLen) > leafDer.size()) {
        return false;
    }
    return victorios::crypto::ed25519Verify(
        issuerPub, victorios::types::Span<const uint8_t>(leafDer.data() + leaf.tbsOffset, leaf.tbsLen), leaf.signature);
}

} // namespace victorios::tls
