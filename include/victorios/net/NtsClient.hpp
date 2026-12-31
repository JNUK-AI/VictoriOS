#pragma once

#include "victorios/crypto/ChaChaPoly1305.hpp"
#include "victorios/crypto/KdfHmacArgon2.hpp"
#include "victorios/types/Freestanding.hpp"

#include <stddef.h>
#include <stdint.h>

/// @brief `RFC 8915` Network Time Security (`NTS`) key establishment and `AEAD`-authenticated `NTP` client.
namespace victorios::net {

/// @brief Compact bounded cookie jar storing `NTS-KE` derived `C2S`/`S2C` keys and opaque cookies.
/// @satisfies VICTORIOS-TLS-003-02
struct NtsCookieJar {
    /// @brief Client-to-server `AEAD` key derived from `TLS 1.3` `NTS-KE`.
    uint8_t c2sKey[32] {};
    /// @brief Server-to-client `AEAD` key derived from `TLS 1.3` `NTS-KE`.
    uint8_t s2cKey[32] {};
    /// @brief Opaque server cookie value (`16` bytes).
    uint8_t cookie[16] {};
    /// @brief Last accepted authenticated `NTP` timestamp guarding against rollback.
    uint64_t lastEpoch { 0ULL };
    /// @brief True once `NTS-KE` over `TLS 1.3` populated keys and cookie.
    bool ready { false };

    /// @brief Reject candidate timestamps that roll backwards relative to `lastEpoch`.
    /// @param candidateEpoch Proposed authenticated timestamp.
    /// @return True when timestamp moves monotonically forward or equals `lastEpoch`.
    constexpr bool isMonotonic(uint64_t candidateEpoch) const noexcept
    {
        return candidateEpoch >= lastEpoch;
    }
};

/// @brief Derive `NTS` `C2S`/`S2C` keys from a completed `TLS 1.3` exporter secret and store cookie.
/// @param jar Output `NTS` cookie jar.
/// @param tlsExporter32 32-byte `TLS 1.3` exporter secret from `NTS-KE`.
/// @param cookie16 Opaque 16-byte server cookie issued during `NTS-KE`.
/// @param tls13Verified True only when peer `TLS 1.3` handshake verified cleanly.
/// @return True when cookie jar was armed safely.
/// @satisfies VICTORIOS-TLS-003-02
inline bool runNtsKeTls13(
    NtsCookieJar& jar, const uint8_t tlsExporter32[32], const uint8_t cookie16[16], bool tls13Verified) noexcept
{
    if (!tls13Verified || (tlsExporter32 == nullptr) || (cookie16 == nullptr)) {
        jar.ready = false;
        return false;
    }
    static constexpr uint8_t kC2sLabel[3] { 'c', '2', 's' };
    static constexpr uint8_t kS2cLabel[3] { 's', '2', 'c' };
    const victorios::types::Span<const uint8_t> prk(tlsExporter32, 32U);
    const bool ok = victorios::crypto::hkdfExpand(prk, victorios::types::Span<const uint8_t>(kC2sLabel, 3U),
                        victorios::types::Span<uint8_t>(jar.c2sKey, 32U))
        && victorios::crypto::hkdfExpand(prk, victorios::types::Span<const uint8_t>(kS2cLabel, 3U),
            victorios::types::Span<uint8_t>(jar.s2cKey, 32U));
    if (!ok) {
        jar.ready = false;
        return false;
    }
    for (size_t i = 0U; i < 16U; ++i) {
        jar.cookie[i] = cookie16[i];
    }
    jar.ready = true;
    return true;
}

/// @brief Build a bounded `48`-byte `NTS`-authenticated `NTP` query packet with cookie and `AEAD` tag.
/// @param jar Armed `NTS` cookie jar.
/// @param nonce12 12-byte unique query nonce.
/// @param queryEpoch Client monotonic send timestamp.
/// @param outPacket Output `48`-byte query (`[epoch:8][cookie:16][ct:8][tag:16]`).
/// @return True when query was constructed cleanly.
/// @satisfies VICTORIOS-TLS-003-02
inline bool buildNtsQuery(
    const NtsCookieJar& jar, const uint8_t nonce12[12], uint64_t queryEpoch, uint8_t outPacket[48]) noexcept
{
    if (!jar.ready || (nonce12 == nullptr) || (outPacket == nullptr)) {
        return false;
    }
    uint8_t pt[8] {};
    for (size_t i = 0U; i < 8U; ++i) {
        const uint8_t byte = static_cast<uint8_t>((queryEpoch >> ((7U - i) * 8U)) & 0xFFULL);
        outPacket[i]       = byte;
        pt[i]              = byte;
    }
    for (size_t i = 0U; i < 16U; ++i) {
        outPacket[8U + i] = jar.cookie[i];
    }
    return victorios::crypto::aeadSeal(jar.c2sKey, nonce12, victorios::types::Span<const uint8_t>(outPacket, 24U),
        victorios::types::Span<const uint8_t>(pt, 8U), victorios::types::Span<uint8_t>(outPacket + 24U, 24U));
}

/// @brief Authenticate an `NTS` response packet and guard `jar.lastEpoch` against rollback attacks.
/// @param jar Armed `NTS` cookie jar updated on valid monotonic timestamp.
/// @param nonce12 12-byte nonce corresponding to the query/response exchange.
/// @param response48 Encoded `48`-byte server response (`[hdr:24][ct:8][tag:16]`).
/// @param acceptedEpochOut Output authenticated epoch timestamp.
/// @return True only when `AEAD` tag matches and timestamp does not roll backwards.
/// @satisfies VICTORIOS-TLS-003-02
inline bool verifyNtsResponse(
    NtsCookieJar& jar, const uint8_t nonce12[12], const uint8_t response48[48], uint64_t& acceptedEpochOut) noexcept
{
    acceptedEpochOut = 0ULL;
    if (!jar.ready || (nonce12 == nullptr) || (response48 == nullptr)) {
        return false;
    }
    uint8_t pt[8] {};
    const bool ok
        = victorios::crypto::aeadOpen(jar.s2cKey, nonce12, victorios::types::Span<const uint8_t>(response48, 24U),
            victorios::types::Span<const uint8_t>(response48 + 24U, 24U), victorios::types::Span<uint8_t>(pt, 8U));
    if (!ok) {
        return false;
    }
    uint64_t epoch = 0ULL;
    for (size_t i = 0U; i < 8U; ++i) {
        epoch = (epoch << 8U) | static_cast<unsigned int>(pt[i]);
    }
    if (!jar.isMonotonic(epoch)) {
        return false;
    }
    jar.lastEpoch    = epoch;
    acceptedEpochOut = epoch;
    return true;
}

} // namespace victorios::net
