#pragma once

#include "victorios/crypto/Curve25519.hpp"
#include "victorios/types/Freestanding.hpp"

#include <stddef.h>
#include <stdint.h>

/// @brief Validating `DNSSEC` resolver enforcing encrypted `DoT`/`DoH` transport and rejecting bogus `RRSIG` records.
namespace victorios::net {

/// @brief Bounded delegation record binding a child `DNSKEY` to a zone name, flags, and validity window.
/// @satisfies VICTORIOS-TLS-003-01
struct DnsDelegation {
    /// @brief Delegated child zone name (`1..63` ASCII bytes).
    victorios::types::StringView childZone {};
    /// @brief `RFC 4034` `DNSKEY` flags (`0x0100` Zone Key bit required).
    uint16_t keyFlags { 0x0101U };
    /// @brief Inclusive start of delegation validity in epoch seconds.
    uint64_t inception { 0ULL };
    /// @brief Inclusive end of delegation validity in epoch seconds.
    uint64_t expiry { 0ULL };
    /// @brief Child zone `Ed25519` public key (`32` bytes).
    uint8_t childKey[32] {};
    /// @brief Parent anchor `Ed25519` signature over the canonical delegation payload.
    uint8_t chainSig[64] {};

    /// @brief Lowercase one ASCII character for canonical `DNS` name comparison.
    /// @param ch Input character.
    /// @return Lowercase ASCII character.
    static constexpr char lowerAscii(char ch) noexcept
    {
        return ((ch >= 'A') && (ch <= 'Z')) ? static_cast<char>(ch + ('a' - 'A')) : ch;
    }

    /// @brief Validate bounded ASCII `DNS` zone/owner syntax with no leading dot or control bytes.
    /// @param name Candidate `DNS` name.
    /// @return True when syntax is valid and `1..63` bytes long.
    static constexpr bool isValidZoneName(victorios::types::StringView name) noexcept
    {
        const size_t n = name.size();
        if ((n == 0U) || (n > 63U) || (name[0] == '.') || (name[n - 1U] == '.')) {
            return false;
        }
        char prev = '\0';
        for (size_t i = 0U; i < n; ++i) {
            const unsigned int uc = static_cast<unsigned int>(static_cast<unsigned char>(name[i]));
            if ((uc <= 0x20U) || (uc >= 0x7FU) || ((name[i] == '.') && (prev == '.'))) {
                return false;
            }
            prev = name[i];
        }
        return true;
    }

    /// @brief Return true when two `DNS` names match case-insensitively.
    /// @param lhs First name.
    /// @param rhs Second name.
    /// @return True on identical length and case-folded ASCII bytes.
    static constexpr bool zonesEqual(victorios::types::StringView lhs, victorios::types::StringView rhs) noexcept
    {
        if (lhs.size() != rhs.size()) {
            return false;
        }
        for (size_t i = 0U; i < lhs.size(); ++i) {
            if (lowerAscii(lhs[i]) != lowerAscii(rhs[i])) {
                return false;
            }
        }
        return true;
    }

    /// @brief Append a big-endian 64-bit integer to `outBuf`.
    /// @param outBuf Destination byte buffer.
    /// @param pos Mutable write cursor.
    /// @param value Value to encode.
    static constexpr void appendBe64(uint8_t* outBuf, size_t& pos, uint64_t value) noexcept
    {
        for (size_t i = 0U; i < 8U; ++i) {
            outBuf[pos++] = static_cast<uint8_t>((value >> ((7U - i) * 8U)) & 0xFFULL);
        }
    }

    /// @brief Append a length-prefixed lowercase `DNS` name to `outBuf`.
    /// @param outBuf Destination byte buffer.
    /// @param pos Mutable write cursor.
    /// @param name Validated `DNS` name (`<= 63` bytes).
    static constexpr void appendZoneName(uint8_t* outBuf, size_t& pos, victorios::types::StringView name) noexcept
    {
        outBuf[pos++] = static_cast<uint8_t>(name.size());
        for (size_t i = 0U; i < name.size(); ++i) {
            outBuf[pos++] = static_cast<uint8_t>(lowerAscii(name[i]));
        }
    }

    /// @brief Serialise the signed delegation payload covering flags, validity, zone name, and key.
    /// @param outBuf Output buffer (`>= 128` bytes).
    /// @param outLen Output valid byte count.
    /// @return True when delegation metadata is valid and encoded cleanly.
    bool buildSignedPayload(uint8_t outBuf[128], size_t& outLen) const noexcept
    {
        outLen = 0U;
        if (!isValidZoneName(childZone) || (inception > expiry)) {
            return false;
        }
        static constexpr char kHdr[13] = "DNSSEC-DS-V1";
        size_t pos                     = 0U;
        for (size_t i = 0U; i < 13U; ++i) {
            outBuf[pos++] = static_cast<uint8_t>(kHdr[i]);
        }
        outBuf[pos++] = static_cast<uint8_t>((static_cast<unsigned int>(keyFlags) >> 8U) & 0xFFU);
        outBuf[pos++] = static_cast<uint8_t>(static_cast<unsigned int>(keyFlags) & 0xFFU);
        appendBe64(outBuf, pos, inception);
        appendBe64(outBuf, pos, expiry);
        appendZoneName(outBuf, pos, childZone);
        for (size_t i = 0U; i < 32U; ++i) {
            outBuf[pos++] = childKey[i];
        }
        outLen = pos;
        return true;
    }
};

/// @brief Bounded view of one `DNS` resource record set and its `DNSSEC` `RRSIG` metadata.
/// @satisfies VICTORIOS-TLS-003-01
struct DnsRecordView {
    /// @brief Owner domain name of the RRset (`1..63` ASCII bytes).
    victorios::types::StringView ownerName {};
    /// @brief Signer zone name authoritative for this RRset (`1..63` ASCII bytes).
    victorios::types::StringView signerZone {};
    /// @brief Covered `DNS` record type (`1` for `A`, `28` for `AAAA`).
    uint16_t rrType { 1U };
    /// @brief Pointer to canonical RRset wire bytes.
    const uint8_t* rrsetData { nullptr };
    /// @brief Byte length of RRset payload (`<= 512`).
    size_t rrsetLen { 0U };
    /// @brief `Ed25519` `RRSIG` signature bytes (`64` bytes).
    uint8_t rrsig[64] {};
    /// @brief Inclusive signature inception epoch.
    uint64_t sigInception { 0ULL };
    /// @brief Inclusive signature expiration epoch.
    uint64_t sigExpiry { 0ULL };
    /// @brief True when received over encrypted `DoT` or `DoH` transport.
    bool encryptedTransport { false };

    /// @brief Verify `ownerName` lies strictly within `signerZone` (in-bailiwick label boundary).
    /// @return True when `ownerName == signerZone` or ends with `.signerZone`.
    bool isInBailiwick() const noexcept
    {
        if (!DnsDelegation::isValidZoneName(ownerName) || !DnsDelegation::isValidZoneName(signerZone)) {
            return false;
        }
        if (DnsDelegation::zonesEqual(ownerName, signerZone)) {
            return true;
        }
        if (ownerName.size() <= (signerZone.size() + 1U)) {
            return false;
        }
        const size_t dotIdx = ownerName.size() - signerZone.size() - 1U;
        if (ownerName[dotIdx] != '.') {
            return false;
        }
        const victorios::types::StringView tail(ownerName.data() + dotIdx + 1U, ownerName.size() - dotIdx - 1U);
        return DnsDelegation::zonesEqual(tail, signerZone);
    }

    /// @brief Check payload bounds, encrypted transport, bailiwick, and inception order.
    /// @param maxBytes Static RRset byte limit.
    /// @return True when record metadata satisfies static prerequisites.
    bool isWellFormed(size_t maxBytes) const noexcept
    {
        return encryptedTransport && (rrsetData != nullptr) && (rrsetLen > 0U) && (rrsetLen <= maxBytes)
            && (sigInception <= sigExpiry) && isInBailiwick();
    }

    /// @brief Serialise canonical `RRSIG` metadata and RRset bytes covered by `rrsig`.
    /// @param outBuf Output buffer (`>= 768` bytes).
    /// @param outLen Output valid byte count.
    /// @return True when encoded cleanly inside `outBuf`.
    bool buildSignedPayload(uint8_t outBuf[768], size_t& outLen) const noexcept
    {
        outLen = 0U;
        if (!isWellFormed(512U)) {
            return false;
        }
        static constexpr char kHdr[16] = "DNSSEC-RRSIG-V1";
        size_t pos                     = 0U;
        for (size_t i = 0U; i < 16U; ++i) {
            outBuf[pos++] = static_cast<uint8_t>(kHdr[i]);
        }
        outBuf[pos++] = static_cast<uint8_t>((static_cast<unsigned int>(rrType) >> 8U) & 0xFFU);
        outBuf[pos++] = static_cast<uint8_t>(static_cast<unsigned int>(rrType) & 0xFFU);
        DnsDelegation::appendBe64(outBuf, pos, sigInception);
        DnsDelegation::appendBe64(outBuf, pos, sigExpiry);
        DnsDelegation::appendZoneName(outBuf, pos, signerZone);
        DnsDelegation::appendZoneName(outBuf, pos, ownerName);
        outBuf[pos++] = static_cast<uint8_t>((rrsetLen >> 8U) & 0xFFU);
        outBuf[pos++] = static_cast<uint8_t>(rrsetLen & 0xFFU);
        for (size_t i = 0U; i < rrsetLen; ++i) {
            outBuf[pos++] = rrsetData[i];
        }
        outLen = pos;
        return true;
    }
};

/// @brief Verify a zone-bound child `DNSKEY` delegation against a trusted root `Ed25519` anchor.
/// @param rootKey 32-byte trusted root `Ed25519` public key.
/// @param delegation Child zone delegation metadata, validity, key, and parent signature.
/// @param nowEpoch Current trusted monotonic epoch seconds.
/// @return True when Zone Key flag, validity, and delegation signature all verify.
/// @satisfies VICTORIOS-TLS-003-01
inline bool verifyDnskeyChain(const uint8_t rootKey[32], const DnsDelegation& delegation, uint64_t nowEpoch) noexcept
{
    if ((rootKey == nullptr) || ((static_cast<unsigned int>(delegation.keyFlags) & 0x0100U) == 0U)) {
        return false;
    }
    if ((nowEpoch < delegation.inception) || (nowEpoch > delegation.expiry)) {
        return false;
    }
    uint8_t payload[128] {};
    size_t payloadLen = 0U;
    if (!delegation.buildSignedPayload(payload, payloadLen)) {
        return false;
    }
    return victorios::crypto::ed25519Verify(
        rootKey, victorios::types::Span<const uint8_t>(payload, payloadLen), delegation.chainSig);
}

/// @brief Validate an `RRSIG` signature over canonical `RRSIG` metadata and RRset bytes.
/// @param record Candidate `DNS` record view (must arrive over `DoT` or `DoH` in bailiwick).
/// @param zoneKey Trusted zone `Ed25519` public key.
/// @param nowEpoch Current trusted epoch preventing premature or expired replay.
/// @return True when metadata, validity window, bailiwick, and signature all validate.
/// @satisfies VICTORIOS-TLS-003-01
inline bool validateRrsig(const DnsRecordView& record, const uint8_t zoneKey[32], uint64_t nowEpoch) noexcept
{
    if ((zoneKey == nullptr) || !record.isWellFormed(512U) || (nowEpoch < record.sigInception)
        || (nowEpoch > record.sigExpiry)) {
        return false;
    }
    uint8_t payload[768] {};
    size_t payloadLen = 0U;
    if (!record.buildSignedPayload(payload, payloadLen)) {
        return false;
    }
    return victorios::crypto::ed25519Verify(
        zoneKey, victorios::types::Span<const uint8_t>(payload, payloadLen), record.rrsig);
}

/// @brief Resolve and fail-closed validate a `DoT`/`DoH` record against root anchor and zone delegation.
/// @param record Candidate encrypted `DNS` record.
/// @param rootKey Trusted root `Ed25519` anchor key.
/// @param delegation Child zone delegation linking `signerZone` and key to `rootKey`.
/// @param nowEpoch Current trusted monotonic epoch seconds.
/// @return True only when encrypted transport, bailiwick, delegation, and `RRSIG` all validate.
/// @satisfies VICTORIOS-TLS-003-01
inline bool resolveDoTDoh(
    const DnsRecordView& record, const uint8_t rootKey[32], const DnsDelegation& delegation, uint64_t nowEpoch) noexcept
{
    if (!record.isWellFormed(512U) || !DnsDelegation::zonesEqual(delegation.childZone, record.signerZone)) {
        return false;
    }
    if (!verifyDnskeyChain(rootKey, delegation, nowEpoch)) {
        return false;
    }
    return validateRrsig(record, delegation.childKey, nowEpoch);
}

} // namespace victorios::net
