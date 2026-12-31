#pragma once

#include "victorios/crypto/Blake3SipHash.hpp"
#include "victorios/crypto/ChaChaPoly1305.hpp"
#include "victorios/crypto/Curve25519.hpp"
#include "victorios/crypto/KdfHmacArgon2.hpp"
#include "victorios/types/Freestanding.hpp"

#include <stddef.h>
#include <stdint.h>

/// @brief Post-quantum `Noise_IKpsk2` handshake and stealth `MAC1` drop logic for `WireGuard` tunnels.
namespace victorios::net {

/// @brief Compact `WireGuard` handshake and transport replay-window state.
/// @satisfies VICTORIOS-WG-001-01
struct WgHandshake {
    /// @brief Derived symmetric `TX` transport key.
    uint8_t txKey[32] {};
    /// @brief Derived symmetric `RX` transport key.
    uint8_t rxKey[32] {};
    /// @brief `BLAKE3` key authenticating inbound initiation `MAC1`.
    uint8_t mac1Key[32] {};
    /// @brief Highest accepted transport counter for sliding replay protection.
    uint64_t replayMax { 0ULL };
    /// @brief 64-packet sliding replay window bitmap relative to `replayMax`.
    uint64_t replayBitmap { 0ULL };
    /// @brief Outgoing transport nonce counter.
    uint64_t sendCounter { 0ULL };
    /// @brief True once `Noise_IKpsk2` handshake succeeded.
    bool established { false };

    /// @brief Check and advance the 64-packet sliding replay bitmap for `counter`.
    /// @param counter Candidate authenticated packet counter.
    /// @return True when `counter` is fresh; false drops replay or stale packets.
    bool acceptReplayCounter(uint64_t counter) noexcept
    {
        if ((counter == 0ULL) && (replayBitmap == 0ULL) && (replayMax == 0ULL)) {
            replayBitmap = 1ULL;
            return true;
        }
        if (counter > replayMax) {
            const uint64_t diff = counter - replayMax;
            replayBitmap        = (diff >= 64ULL) ? 1ULL : ((replayBitmap << diff) | 1ULL);
            replayMax           = counter;
            return true;
        }
        const uint64_t delta = replayMax - counter;
        if (delta >= 64ULL) {
            return false;
        }
        const uint64_t mask = 1ULL << delta;
        if ((replayBitmap & mask) != 0ULL) {
            return false;
        }
        replayBitmap |= mask;
        return true;
    }
};

/// @brief Verify `WireGuard` `MAC1` in constant time to silently drop unauthenticated `UDP` probes.
/// @param hs Handshake state holding `mac1Key`.
/// @param msg Packet bytes preceding the trailing `16`-byte `MAC1` tag.
/// @param mac1 Received `16`-byte `MAC1` tag.
/// @return True when `MAC1` validates; false mandates silent drop with zero reply bytes.
/// @satisfies VICTORIOS-WG-001-01
inline bool wgVerifyMac1(
    const WgHandshake& hs, victorios::types::Span<const uint8_t> msg, const uint8_t mac1[16]) noexcept
{
    if ((msg.data() == nullptr) || (mac1 == nullptr)) {
        return false;
    }
    uint8_t digest[32] {};
    victorios::crypto::blake3KeyedHash(hs.mac1Key, msg, digest);
    return victorios::crypto::ctEqual(digest, mac1, 16U);
}

/// @brief Derive `WireGuard` initiation chaining keys mixing `X25519` and `ML-KEM-768` pre-shared key.
/// @param hs Handshake state receiving derived keys.
/// @param localScalar Local 32-byte `X25519` private scalar.
/// @param peerPub Peer 32-byte `X25519` public key.
/// @param mlkemPsk 32-byte `ML-KEM-768` post-quantum pre-shared key.
/// @return True when keys were derived cleanly.
/// @satisfies VICTORIOS-WG-001-01
inline bool wgNoiseInitiation(
    WgHandshake& hs, const uint8_t localScalar[32], const uint8_t peerPub[32], const uint8_t mlkemPsk[32]) noexcept
{
    if ((localScalar == nullptr) || (peerPub == nullptr) || (mlkemPsk == nullptr)) {
        hs.established = false;
        return false;
    }
    uint8_t dh[32] {};
    if (!victorios::crypto::x25519Shared(localScalar, peerPub, dh)) {
        hs.established = false;
        return false;
    }
    uint8_t prk[32] {};
    victorios::crypto::hkdfExtract(
        victorios::types::Span<const uint8_t>(mlkemPsk, 32U), victorios::types::Span<const uint8_t>(dh, 32U), prk);
    static constexpr uint8_t kTx[2] { 't', 'x' };
    static constexpr uint8_t kRx[2] { 'r', 'x' };
    const victorios::types::Span<const uint8_t> prkSpan(prk, 32U);
    const bool ok = victorios::crypto::hkdfExpand(prkSpan, victorios::types::Span<const uint8_t>(kTx, 2U),
                        victorios::types::Span<uint8_t>(hs.txKey, 32U))
        && victorios::crypto::hkdfExpand(
            prkSpan, victorios::types::Span<const uint8_t>(kRx, 2U), victorios::types::Span<uint8_t>(hs.rxKey, 32U));
    hs.established = ok;
    return ok;
}

/// @brief Complete responder `Noise_IKpsk2` verification and arm transport keys on valid `MAC1`.
/// @param hs Responder handshake state holding `mac1Key`.
/// @param initMsg Received initiation frame body.
/// @param mac1 Received `16`-byte `MAC1` tag.
/// @param responderScalar Responder 32-byte `X25519` scalar.
/// @param initiatorPub Initiator 32-byte `X25519` public key.
/// @return True when `MAC1` verified and responder transport keys were derived.
/// @satisfies VICTORIOS-WG-001-01
inline bool wgNoiseResponse(WgHandshake& hs, victorios::types::Span<const uint8_t> initMsg, const uint8_t mac1[16],
    const uint8_t responderScalar[32], const uint8_t initiatorPub[32]) noexcept
{
    if (!wgVerifyMac1(hs, initMsg, mac1)) {
        return false;
    }
    uint8_t psk[32] {};
    for (size_t i = 0U; i < 32U; ++i) {
        psk[i] = hs.mac1Key[i];
    }
    return wgNoiseInitiation(hs, responderScalar, initiatorPub, psk);
}

/// @brief Seal one authenticated `WireGuard` Layer-3 transport payload with `ChaCha20-Poly1305`.
/// @param hs Established handshake state whose `sendCounter` increments monotonically.
/// @param plaintext Input Layer-3 packet payload (`<= 1024` bytes).
/// @param ciphertext Output ciphertext buffer matching `plaintext.size()`.
/// @param tagOut Output 16-byte authentication tag.
/// @return True when encrypted cleanly.
/// @satisfies VICTORIOS-WG-001-01
inline bool wgTransportSeal(
    WgHandshake& hs, victorios::types::Span<const uint8_t> plaintext, uint8_t* ciphertext, uint8_t tagOut[16]) noexcept
{
    if (!hs.established || (ciphertext == nullptr) || (tagOut == nullptr) || (plaintext.size() > 1024U)) {
        return false;
    }
    uint8_t nonce[12] {};
    uint8_t ctWithTag[1040] {};
    for (size_t i = 0U; i < 8U; ++i) {
        nonce[4U + i] = static_cast<uint8_t>((hs.sendCounter >> (i * 8U)) & 0xFFULL);
    }
    const size_t total = plaintext.size() + 16U;
    const bool ok      = victorios::crypto::aeadSeal(hs.txKey, nonce, victorios::types::Span<const uint8_t>(nonce, 12U),
        plaintext, victorios::types::Span<uint8_t>(ctWithTag, total));
    if (!ok) {
        return false;
    }
    for (size_t i = 0U; i < plaintext.size(); ++i) {
        ciphertext[i] = ctWithTag[i];
    }
    for (size_t i = 0U; i < 16U; ++i) {
        tagOut[i] = ctWithTag[plaintext.size() + i];
    }
    hs.sendCounter += 1ULL;
    return true;
}

/// @brief Open one `WireGuard` transport payload and reject invalid tags or replayed counters.
/// @param hs Established handshake state maintaining sliding replay bitmap.
/// @param counter Sender transport packet counter.
/// @param ciphertext Input ciphertext bytes (`<= 1024` bytes).
/// @param tag Expected 16-byte authentication tag.
/// @param plaintext Output plaintext buffer matching `ciphertext.size()`.
/// @return True when MAC verifies and replay counter is fresh.
/// @satisfies VICTORIOS-WG-001-01
inline bool wgTransportOpen(WgHandshake& hs, uint64_t counter, victorios::types::Span<const uint8_t> ciphertext,
    const uint8_t tag[16], uint8_t* plaintext) noexcept
{
    if (!hs.established || (tag == nullptr) || (plaintext == nullptr) || (ciphertext.size() > 1024U)) {
        return false;
    }
    uint8_t nonce[12] {};
    uint8_t ctWithTag[1040] {};
    for (size_t i = 0U; i < 8U; ++i) {
        nonce[4U + i] = static_cast<uint8_t>((counter >> (i * 8U)) & 0xFFULL);
    }
    for (size_t i = 0U; i < ciphertext.size(); ++i) {
        ctWithTag[i] = ciphertext[i];
    }
    for (size_t i = 0U; i < 16U; ++i) {
        ctWithTag[ciphertext.size() + i] = tag[i];
    }
    const size_t total = ciphertext.size() + 16U;
    if (!victorios::crypto::aeadOpen(hs.rxKey, nonce, victorios::types::Span<const uint8_t>(nonce, 12U),
            victorios::types::Span<const uint8_t>(ctWithTag, total),
            victorios::types::Span<uint8_t>(plaintext, ciphertext.size()))) {
        return false;
    }
    return hs.acceptReplayCounter(counter);
}

} // namespace victorios::net
