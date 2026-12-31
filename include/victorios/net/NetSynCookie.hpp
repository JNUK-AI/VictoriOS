#pragma once

#include "victorios/crypto/Blake3SipHash.hpp"
#include "victorios/types/Freestanding.hpp"

#include <stddef.h>
#include <stdint.h>

/// @brief Stateless `SipHash-2-4` `SYN` cookies and `RFC 6056` ephemeral port randomisation.
namespace victorios::net {

/// @brief Four-tuple identifying a candidate `TCP` `SYN` handshake.
/// @satisfies VICTORIOS-NET-002-01
struct SynTuple {
    /// @brief Remote source IPv4 address (host byte order).
    uint32_t srcIp { 0U };
    /// @brief Local destination IPv4 address (host byte order).
    uint32_t dstIp { 0U };
    /// @brief Remote source `TCP` port.
    uint16_t srcPort { 0U };
    /// @brief Local destination `TCP` port.
    uint16_t dstPort { 0U };

    /// @brief Serialise the tuple and epoch bucket into a 16-byte buffer.
    /// @param epoch Coarse time counter bucket.
    /// @param out Output 16-byte canonical byte buffer.
    void encode(uint32_t epoch, uint8_t out[16]) const noexcept
    {
        const uint32_t words[4] {
            srcIp,
            dstIp,
            (static_cast<uint32_t>(srcPort) << 16U) | static_cast<uint32_t>(dstPort),
            epoch,
        };
        for (size_t i = 0U; i < 4U; ++i) {
            out[i * 4U]        = static_cast<uint8_t>((words[i] >> 24U) & 0xFFU);
            out[(i * 4U) + 1U] = static_cast<uint8_t>((words[i] >> 16U) & 0xFFU);
            out[(i * 4U) + 2U] = static_cast<uint8_t>((words[i] >> 8U) & 0xFFU);
            out[(i * 4U) + 3U] = static_cast<uint8_t>(words[i] & 0xFFU);
        }
    }
};

/// @brief Compute a stateless 32-bit `SipHash-2-4` `SYN` cookie for `tuple` and `epoch`.
/// @param key 16-byte secret server key (nullable returns `0`).
/// @param tuple Incoming `SYN` four-tuple.
/// @param epoch Coarse monotonic time bucket.
/// @return Stateless 32-bit initial sequence cookie.
/// @satisfies VICTORIOS-NET-002-01
inline uint32_t computeSynCookie(const uint8_t key[16], const SynTuple& tuple, uint32_t epoch) noexcept
{
    if (key == nullptr) {
        return 0U;
    }
    uint8_t msg[16] {};
    tuple.encode(epoch, msg);
    const uint64_t tag = victorios::crypto::sipHash24(key, victorios::types::Span<const uint8_t>(msg, sizeof(msg)));
    return static_cast<uint32_t>(tag & 0xFFFFFFFFU);
}

/// @brief Verify an echoed `ACK - 1` value against current or immediately prior `SYN`-cookie epochs.
/// @param key 16-byte secret server key.
/// @param tuple Candidate `TCP` four-tuple.
/// @param cookieAck Echoed acknowledgment number minus one.
/// @param currentEpoch Active monotonic epoch bucket.
/// @return True only when `cookieAck` matches the current or previous epoch cookie.
/// @satisfies VICTORIOS-NET-002-01
inline bool verifySynCookie(
    const uint8_t key[16], const SynTuple& tuple, uint32_t cookieAck, uint32_t currentEpoch) noexcept
{
    if (key == nullptr) {
        return false;
    }
    const uint32_t cur = computeSynCookie(key, tuple, currentEpoch);
    if (cookieAck == cur) {
        return true;
    }
    if (currentEpoch > 0U) {
        return cookieAck == computeSynCookie(key, tuple, currentEpoch - 1U);
    }
    return false;
}

/// @brief Select an unpredictable ephemeral port inside `[49152, 65535]` per `RFC 6056` Sec. 3.3.
/// @param key 16-byte secret host key.
/// @param tuple Connection tuple without ephemeral source port.
/// @param counter Monotonic collision-avoidance counter.
/// @return Randomised ephemeral port inside `[49152, 65535]`.
/// @satisfies VICTORIOS-NET-002-01
inline uint16_t selectRfc6056Port(const uint8_t key[16], const SynTuple& tuple, uint32_t counter) noexcept
{
    constexpr uint16_t kMinPort = 49152U;
    constexpr uint32_t kSpan    = 16384U;
    if (key == nullptr) {
        return kMinPort;
    }
    uint8_t msg[16] {};
    tuple.encode(counter, msg);
    const uint64_t h = victorios::crypto::sipHash24(key, victorios::types::Span<const uint8_t>(msg, sizeof(msg)));
    return static_cast<uint16_t>(kMinPort + (h % kSpan));
}

} // namespace victorios::net
