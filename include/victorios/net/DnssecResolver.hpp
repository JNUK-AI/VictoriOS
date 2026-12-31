#pragma once

#include "victorios/crypto/Curve25519.hpp"
#include "victorios/types/Freestanding.hpp"

#include <stddef.h>
#include <stdint.h>

/// @brief Validating `DNSSEC` resolver enforcing encrypted `DoT`/`DoH` transport and rejecting bogus `RRSIG` records.
namespace victorios::net {

/// @brief Bounded view of one `DNS` resource record set and its `DNSSEC` `RRSIG`.
/// @satisfies VICTORIOS-TLS-003-01
struct DnsRecordView {
    /// @brief Pointer to canonical RRset wire bytes.
    const uint8_t* rrsetData { nullptr };
    /// @brief Byte length of RRset payload (`<= 512`).
    size_t rrsetLen { 0U };
    /// @brief `Ed25519` `RRSIG` signature bytes (`64` bytes).
    uint8_t rrsig[64] {};
    /// @brief Expiration epoch for this signature.
    uint64_t sigExpiry { 0ULL };
    /// @brief True when received over encrypted `DoT` or `DoH` transport.
    bool encryptedTransport { false };

    /// @brief Check static payload bounds and encrypted transport prerequisite.
    /// @param maxBytes Static RRset byte limit.
    /// @return True when payload is non-empty, bounded, and encrypted.
    bool isWellFormed(size_t maxBytes) const noexcept
    {
        return encryptedTransport && (rrsetData != nullptr) && (rrsetLen > 0U) && (rrsetLen <= maxBytes);
    }
};

/// @brief Verify a child `DNSKEY` digest signature against a trusted root `Ed25519` anchor.
/// @param rootKey 32-byte trusted root `Ed25519` public key.
/// @param childKey 32-byte child zone `Ed25519` public key.
/// @param chainSig 64-byte `Ed25519` signature over `childKey` produced by `rootKey`.
/// @return True when chain signature verifies.
/// @satisfies VICTORIOS-TLS-003-01
inline bool verifyDnskeyChain(
    const uint8_t rootKey[32], const uint8_t childKey[32], const uint8_t chainSig[64]) noexcept
{
    if ((rootKey == nullptr) || (childKey == nullptr) || (chainSig == nullptr)) {
        return false;
    }
    return victorios::crypto::ed25519Verify(rootKey, victorios::types::Span<const uint8_t>(childKey, 32U), chainSig);
}

/// @brief Validate an `RRSIG` signature over `record` against a verified zone `Ed25519` key.
/// @param record Candidate `DNS` record view (must arrive over `DoT` or `DoH`).
/// @param zoneKey Trusted zone `Ed25519` public key.
/// @param nowEpoch Current trusted epoch preventing expired replay.
/// @return True when signature is valid, fresh, and encrypted.
/// @satisfies VICTORIOS-TLS-003-01
inline bool validateRrsig(const DnsRecordView& record, const uint8_t zoneKey[32], uint64_t nowEpoch) noexcept
{
    if ((zoneKey == nullptr) || !record.isWellFormed(512U) || (record.sigExpiry < nowEpoch)) {
        return false;
    }
    return victorios::crypto::ed25519Verify(
        zoneKey, victorios::types::Span<const uint8_t>(record.rrsetData, record.rrsetLen), record.rrsig);
}

/// @brief Resolve and fail-closed validate a `DoT`/`DoH` record against root anchor and zone signature.
/// @param record Candidate encrypted `DNS` record.
/// @param rootKey Trusted root `Ed25519` anchor key.
/// @param zoneKey Child zone `Ed25519` key.
/// @param chainSig Signature linking `zoneKey` to `rootKey`.
/// @param nowEpoch Current trusted monotonic epoch.
/// @return True only when encrypted transport, `DNSKEY` chain, and `RRSIG` all validate.
/// @satisfies VICTORIOS-TLS-003-01
inline bool resolveDoTDoh(const DnsRecordView& record, const uint8_t rootKey[32], const uint8_t zoneKey[32],
    const uint8_t chainSig[64], uint64_t nowEpoch) noexcept
{
    if (!record.encryptedTransport) {
        return false;
    }
    if (!verifyDnskeyChain(rootKey, zoneKey, chainSig)) {
        return false;
    }
    return validateRrsig(record, zoneKey, nowEpoch);
}

} // namespace victorios::net
