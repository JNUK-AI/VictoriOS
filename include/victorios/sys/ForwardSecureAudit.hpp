#pragma once

#include "victorios/crypto/Blake3SipHash.hpp"
#include "victorios/mm/Zeroize.hpp"
#include "victorios/types/Freestanding.hpp"

#include <stddef.h>
#include <stdint.h>

/// @brief Forward-secure ratcheting `BLAKE3` keyed-HMAC audit log formatted for `/proc/security` and `bosun`.
namespace victorios::sys {

/// @brief Structured security denial or containment event category emitted to `/proc/security`.
/// @satisfies VICTORIOS-INTRUSION-002-01
enum class AuditEventKind : uint8_t {
    /// @brief Packet-filter default-deny or rate-limit drop.
    FirewallDrop = 0U,
    /// @brief Irrevocable `pledge` syscall violation.
    PledgeDeny = 1U,
    /// @brief `unveil` subtree traversal block.
    UnveilDeny = 2U,
    /// @brief Simplex worker containment and respawn event.
    SimplexContain = 3U,
    /// @brief Quorum security policy commit event.
    QuorumCommit = 4U,
    /// @brief Userspace service manager lifecycle or generation event.
    ServiceLifecycle = 5U
};

/// @brief One-way ratcheting `BLAKE3` epoch state preventing retroactive forgery of prior entries.
/// @satisfies VICTORIOS-INTRUSION-002-01
struct AuditEpochState {
    /// @brief Active epoch signing key zeroised immediately on every ratchet advance.
    uint8_t epochKey[32] {};
    /// @brief Running chain digest linking all events emitted so far.
    uint8_t chainMac[32] {};
    /// @brief Monotonically advancing epoch counter.
    uint64_t epoch { 0ULL };
    /// @brief Total sealed audit records appended since boot.
    uint64_t recordCount { 0ULL };

    /// @brief Append a null-terminated ASCII string into a bounded buffer.
    /// @param dst Destination character buffer.
    /// @param cap Total byte capacity of `dst`.
    /// @param pos Current write offset updated on output.
    /// @param text Null-terminated source string.
    static constexpr void appendText(char* dst, size_t cap, size_t& pos, const char* text) noexcept
    {
        size_t i = 0U;
        while ((text[i] != '\0') && (pos + 1U < cap)) {
            dst[pos++] = text[i++];
        }
    }
};

/// @brief Seed a fresh audit epoch key from a non-zero 32-byte entropy buffer.
/// @param state Mutable audit epoch state initialised in place.
/// @param seed Thirty-two-byte entropy seed (must not be all zeros).
/// @return True when seeded cleanly, or false on null or all-zero seed.
/// @satisfies VICTORIOS-INTRUSION-002-01
inline bool seedAuditEpochKey(AuditEpochState& state, const uint8_t seed[32]) noexcept
{
    if (seed == nullptr) {
        return false;
    }
    uint8_t nonzero = 0U;
    for (size_t i = 0U; i < 32U; ++i) {
        nonzero = static_cast<uint8_t>(static_cast<unsigned int>(nonzero) | static_cast<unsigned int>(seed[i]));
    }
    if (nonzero == 0U) {
        return false;
    }
    for (size_t i = 0U; i < 32U; ++i) {
        state.epochKey[i] = seed[i];
        state.chainMac[i] = 0U;
    }
    state.epoch       = 0ULL;
    state.recordCount = 0ULL;
    return true;
}

/// @brief Advance the one-way `BLAKE3` epoch key and immediately zeroise the superseded key.
/// @param state Mutable audit epoch state.
/// @return True after deriving `epoch + 1` key material and wiping the previous key.
/// @satisfies VICTORIOS-INTRUSION-002-01
inline bool ratchetEpochKey(AuditEpochState& state) noexcept
{
    static constexpr uint8_t kLabel[7] { 'r', 'a', 't', 'c', 'h', 'e', 't' };
    uint8_t nextKey[32] {};
    victorios::crypto::blake3KeyedHash(
        state.epochKey, victorios::types::Span<const uint8_t>(kLabel, sizeof(kLabel)), nextKey);
    victorios::mm::zeroizeBytes(state.epochKey, sizeof(state.epochKey));
    for (size_t i = 0U; i < 32U; ++i) {
        state.epochKey[i] = nextKey[i];
    }
    victorios::mm::zeroizeBytes(nextKey, sizeof(nextKey));
    state.epoch += 1ULL;
    return true;
}

/// @brief Append one event record into the ratcheting `BLAKE3` chain and advance the epoch key.
/// @param state Mutable audit epoch state.
/// @param kind Event category being sealed.
/// @param subjectId Process, socket, or rule identifier associated with the event.
/// @param outMac Optional output buffer receiving the new 32-byte chain MAC.
/// @return True when record sealed cleanly.
/// @satisfies VICTORIOS-INTRUSION-002-01
inline bool appendAuditRecord(
    AuditEpochState& state, AuditEventKind kind, uint32_t subjectId, uint8_t outMac[32]) noexcept
{
    if (outMac == nullptr) {
        return false;
    }
    uint8_t payload[37] {};
    for (size_t i = 0U; i < 32U; ++i) {
        payload[i] = state.chainMac[i];
    }
    payload[32] = static_cast<uint8_t>(kind);
    payload[33] = static_cast<uint8_t>((subjectId >> 24U) & 0xFFU);
    payload[34] = static_cast<uint8_t>((subjectId >> 16U) & 0xFFU);
    payload[35] = static_cast<uint8_t>((subjectId >> 8U) & 0xFFU);
    payload[36] = static_cast<uint8_t>(subjectId & 0xFFU);
    victorios::crypto::blake3KeyedHash(
        state.epochKey, victorios::types::Span<const uint8_t>(payload, sizeof(payload)), state.chainMac);
    for (size_t i = 0U; i < 32U; ++i) {
        outMac[i] = state.chainMac[i];
    }
    state.recordCount += 1ULL;
    return ratchetEpochKey(state);
}

/// @brief Verify one sequential `BLAKE3` chain link given the historical epoch key and prior MAC.
/// @param epochKey Historical epoch key at step `t`.
/// @param prevMac Previous chain MAC at step `t - 1`.
/// @param kind Event category sealed at step `t`.
/// @param subjectId Identifier sealed at step `t`.
/// @param expectedMac Expected 32-byte chain MAC at step `t`.
/// @return True when recomputed MAC matches `expectedMac` in constant time.
/// @satisfies VICTORIOS-INTRUSION-002-01
inline bool verifyAuditChain(const uint8_t epochKey[32], const uint8_t prevMac[32], AuditEventKind kind,
    uint32_t subjectId, const uint8_t expectedMac[32]) noexcept
{
    if ((epochKey == nullptr) || (prevMac == nullptr) || (expectedMac == nullptr)) {
        return false;
    }
    uint8_t payload[37] {};
    for (size_t i = 0U; i < 32U; ++i) {
        payload[i] = prevMac[i];
    }
    payload[32] = static_cast<uint8_t>(kind);
    payload[33] = static_cast<uint8_t>((subjectId >> 24U) & 0xFFU);
    payload[34] = static_cast<uint8_t>((subjectId >> 16U) & 0xFFU);
    payload[35] = static_cast<uint8_t>((subjectId >> 8U) & 0xFFU);
    payload[36] = static_cast<uint8_t>(subjectId & 0xFFU);
    uint8_t computed[32] {};
    victorios::crypto::blake3KeyedHash(
        epochKey, victorios::types::Span<const uint8_t>(payload, sizeof(payload)), computed);
    return victorios::crypto::ctEqual(computed, expectedMac, 32U);
}

/// @brief Format a deterministic single-line security denial record for `/proc/security` and `bosun`.
/// @param kind Security event category.
/// @param subjectId Numeric identifier of the affected entity.
/// @param outBuf Destination character buffer.
/// @param outCap Capacity of `outBuf` in bytes (requires `>= 32`).
/// @return Bytes written excluding trailing null byte, or `0` on insufficient capacity.
/// @satisfies VICTORIOS-INTRUSION-002-01
inline size_t formatBosunDenialLine(AuditEventKind kind, uint32_t subjectId, char* outBuf, size_t outCap) noexcept
{
    if ((outBuf == nullptr) || (outCap < 32U)) {
        return 0U;
    }
    static constexpr const char* kLabels[6] { "fw_drop", "pledge", "unveil", "simplex", "quorum", "service" };
    const size_t idx  = static_cast<size_t>(kind);
    const char* label = (idx < 6U) ? kLabels[idx] : "unknown";
    size_t pos        = 0U;
    AuditEpochState::appendText(outBuf, outCap, pos, "sec_event=");
    AuditEpochState::appendText(outBuf, outCap, pos, label);
    AuditEpochState::appendText(outBuf, outCap, pos, " id=");
    static constexpr char kHex[] = "0123456789abcdef";
    for (int shift = 28; (shift >= 0) && (pos + 1U < outCap); shift -= 4) {
        outBuf[pos++] = kHex[(subjectId >> static_cast<unsigned int>(shift)) & 0xFU];
    }
    if (pos + 1U < outCap) {
        outBuf[pos++] = '\n';
    }
    outBuf[pos] = '\0';
    return pos;
}

} // namespace victorios::sys
