#pragma once

#include "victorios/crypto/ChaChaPoly1305.hpp"
#include "victorios/crypto/KdfHmacArgon2.hpp"
#include "victorios/types/Freestanding.hpp"

#include <stddef.h>
#include <stdint.h>

/// @brief `RFC 8915` Network Time Security (`NTS`) key establishment and `AEAD`-authenticated `NTP` client.
namespace victorios::net {

/// @brief Encoded `NTS` wire packet byte length (`[epoch:8][cookie:16][nonce:12][uid:32][ct:24][tag:16]`).
/// @satisfies VICTORIOS-TLS-003-02
inline constexpr size_t kNtsPacketBytes = 108U;

/// @brief Default maximum forward clock step accepted from one authenticated `NTP` reply (`86,400 s`).
/// @satisfies VICTORIOS-TLS-003-02
inline constexpr uint64_t kNtsDefaultMaxStepSec = 86400ULL;

/// @brief Non-copyable cookie jar storing `NTS-KE` derived `C2S`/`S2C` keys, cookies, and query binding.
/// @satisfies VICTORIOS-TLS-003-02
struct NtsCookieJar {
    /// @brief Client-to-server `AEAD` key derived from `TLS 1.3` `NTS-KE`.
    uint8_t c2sKey[32] {};
    /// @brief Server-to-client `AEAD` key derived from `TLS 1.3` `NTS-KE`.
    uint8_t s2cKey[32] {};
    /// @brief Opaque server cookie value (`16` bytes), rotated on each accepted reply.
    uint8_t cookie[16] {};
    /// @brief Expected `RFC 8915` 32-byte `Unique Identifier` for the active query.
    uint8_t pendingUniqueId[32] {};
    /// @brief Client send timestamp recorded when the active query was built.
    uint64_t pendingQueryEpoch { 0ULL };
    /// @brief Last accepted authenticated `NTP` timestamp guarding against rollback.
    uint64_t lastEpoch { 0ULL };
    /// @brief True while one unconsumed query awaits a response.
    bool hasPendingQuery { false };
    /// @brief True once `NTS-KE` over `TLS 1.3` populated keys and cookie.
    bool ready { false };

    /// @brief Default-construct an empty unarmed `NTS` cookie jar.
    constexpr NtsCookieJar() noexcept = default;
    /// @brief Destroy the jar and zeroise all keys, cookies, and unique identifiers.
    ~NtsCookieJar() noexcept
    {
        clear();
    }
    /// @brief Deleted copy constructor preventing duplication of `NTS` keys.
    NtsCookieJar(const NtsCookieJar&) = delete;
    /// @brief Deleted copy assignment preventing duplication of `NTS` keys.
    NtsCookieJar& operator=(const NtsCookieJar&) = delete;
    /// @brief Deleted move constructor preserving single-owner zeroisation.
    NtsCookieJar(NtsCookieJar&&) = delete;
    /// @brief Deleted move assignment preserving single-owner zeroisation.
    NtsCookieJar& operator=(NtsCookieJar&&) = delete;

    /// @brief Zeroise all symmetric keys, cookie bytes, and pending query state.
    void clear() noexcept
    {
        victorios::crypto::ChaCha20Block::wipeSecret(c2sKey, sizeof(c2sKey));
        victorios::crypto::ChaCha20Block::wipeSecret(s2cKey, sizeof(s2cKey));
        victorios::crypto::ChaCha20Block::wipeSecret(cookie, sizeof(cookie));
        victorios::crypto::ChaCha20Block::wipeSecret(pendingUniqueId, sizeof(pendingUniqueId));
        pendingQueryEpoch = 0ULL;
        lastEpoch         = 0ULL;
        hasPendingQuery   = false;
        ready             = false;
    }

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
    jar.clear();
    if (!tls13Verified || (tlsExporter32 == nullptr) || (cookie16 == nullptr)) {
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
        jar.clear();
        return false;
    }
    for (size_t i = 0U; i < 16U; ++i) {
        jar.cookie[i] = cookie16[i];
    }
    jar.ready = true;
    return true;
}

/// @brief Build a `108`-byte `NTS` query transmitting explicit wire nonce and 32-byte `Unique Identifier`.
/// @param jar Armed `NTS` cookie jar recording the active query binding.
/// @param nonce12 12-byte unique query nonce.
/// @param uniqueId32 32-byte random `RFC 8915` `Unique Identifier`.
/// @param queryEpoch Client monotonic send timestamp.
/// @param outPacket Output `108`-byte query packet.
/// @return True when query was constructed cleanly.
/// @satisfies VICTORIOS-TLS-003-02
inline bool buildNtsQuery(NtsCookieJar& jar, const uint8_t nonce12[12], const uint8_t uniqueId32[32],
    uint64_t queryEpoch, uint8_t outPacket[kNtsPacketBytes]) noexcept
{
    if (!jar.ready || (nonce12 == nullptr) || (uniqueId32 == nullptr) || (outPacket == nullptr)) {
        return false;
    }
    uint8_t pt[24] {};
    for (size_t i = 0U; i < 8U; ++i) {
        const uint8_t byte = static_cast<uint8_t>((queryEpoch >> ((7U - i) * 8U)) & 0xFFULL);
        outPacket[i]       = byte;
        pt[i]              = byte;
    }
    for (size_t i = 0U; i < 16U; ++i) {
        outPacket[8U + i] = jar.cookie[i];
        pt[8U + i]        = jar.cookie[i];
    }
    for (size_t i = 0U; i < 12U; ++i) {
        outPacket[24U + i] = nonce12[i];
    }
    for (size_t i = 0U; i < 32U; ++i) {
        outPacket[36U + i]     = uniqueId32[i];
        jar.pendingUniqueId[i] = uniqueId32[i];
    }
    const bool ok = victorios::crypto::aeadSeal(jar.c2sKey, nonce12,
        victorios::types::Span<const uint8_t>(outPacket, 68U), victorios::types::Span<const uint8_t>(pt, sizeof(pt)),
        victorios::types::Span<uint8_t>(outPacket + 68U, 40U));
    victorios::crypto::ChaCha20Block::wipeSecret(pt, sizeof(pt));
    if (!ok) {
        victorios::crypto::ChaCha20Block::wipeSecret(jar.pendingUniqueId, sizeof(jar.pendingUniqueId));
        return false;
    }
    jar.pendingQueryEpoch = queryEpoch;
    jar.hasPendingQuery   = true;
    return true;
}

/// @brief Authenticate an `NTS` reply, verify `Unique Identifier`, rotate cookie, and cap forward clock steps.
/// @param jar Armed `NTS` cookie jar with a pending query.
/// @param response Encoded `108`-byte server response carrying wire nonce and echoed `Unique Identifier`.
/// @param maxStepSec Maximum permitted forward epoch jump beyond baseline.
/// @param acceptedEpochOut Output authenticated epoch timestamp.
/// @return True only when `Unique Identifier`, `AEAD` tag, monotonicity, and step cap all validate.
/// @satisfies VICTORIOS-TLS-003-02
inline bool verifyNtsResponse(NtsCookieJar& jar, const uint8_t response[kNtsPacketBytes], uint64_t maxStepSec,
    uint64_t& acceptedEpochOut) noexcept
{
    acceptedEpochOut = 0ULL;
    if (!jar.ready || !jar.hasPendingQuery || (response == nullptr)) {
        return false;
    }
    if (!victorios::crypto::ctEqual(response + 36U, jar.pendingUniqueId, 32U)) {
        return false;
    }
    uint8_t pt[24] {};
    const victorios::types::Span<const uint8_t> aad(response, 68U);
    const victorios::types::Span<const uint8_t> ct(response + 68U, 40U);
    const bool ok = victorios::crypto::aeadOpen(
        jar.s2cKey, response + 24U, aad, ct, victorios::types::Span<uint8_t>(pt, sizeof(pt)));
    if (!ok) {
        return false;
    }
    uint64_t epoch = 0ULL;
    for (size_t i = 0U; i < 8U; ++i) {
        epoch = (epoch << 8U) | static_cast<unsigned int>(pt[i]);
    }
    const uint64_t baseline = (jar.lastEpoch > jar.pendingQueryEpoch) ? jar.lastEpoch : jar.pendingQueryEpoch;
    const bool stepOk       = jar.isMonotonic(epoch) && (epoch >= baseline) && ((epoch - baseline) <= maxStepSec);
    if (!stepOk) {
        victorios::crypto::ChaCha20Block::wipeSecret(pt, sizeof(pt));
        return false;
    }
    for (size_t i = 0U; i < 16U; ++i) {
        jar.cookie[i] = pt[8U + i];
    }
    victorios::crypto::ChaCha20Block::wipeSecret(pt, sizeof(pt));
    victorios::crypto::ChaCha20Block::wipeSecret(jar.pendingUniqueId, sizeof(jar.pendingUniqueId));
    jar.hasPendingQuery = false;
    jar.lastEpoch       = epoch;
    acceptedEpochOut    = epoch;
    return true;
}

} // namespace victorios::net
