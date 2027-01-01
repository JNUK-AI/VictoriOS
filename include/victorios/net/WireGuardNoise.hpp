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

/// @brief Maximum transport messages allowed before mandatory rekey (`WireGuard` `Reject-After-Messages`).
/// @satisfies VICTORIOS-WG-001-01
inline constexpr uint64_t kWgRejectAfterMessages = 0xFFFFFFFFFFFFFFF0ULL;

/// @brief Input static, ephemeral, peer, and `ML-KEM-768` pre-shared key material for `Noise_IKpsk2`.
/// @satisfies VICTORIOS-WG-001-01
struct WgKexMaterial {
    /// @brief Local 32-byte static `X25519` private scalar.
    uint8_t staticScalar[32] {};
    /// @brief Local 32-byte ephemeral `X25519` private scalar.
    uint8_t ephemeralScalar[32] {};
    /// @brief Peer 32-byte static `X25519` public key.
    uint8_t peerStaticPub[32] {};
    /// @brief Secret 32-byte `ML-KEM-768` post-quantum pre-shared key (distinct from `mac1Key`).
    uint8_t mlkemSecret[32] {};

    /// @brief Zeroise all private scalars and post-quantum secret material.
    void wipe() noexcept
    {
        victorios::crypto::ChaCha20Block::wipeSecret(staticScalar, sizeof(staticScalar));
        victorios::crypto::ChaCha20Block::wipeSecret(ephemeralScalar, sizeof(ephemeralScalar));
        victorios::crypto::ChaCha20Block::wipeSecret(mlkemSecret, sizeof(mlkemSecret));
    }
};

/// @brief Wire representation of a `WireGuard` initiation message body and `MAC1` tag.
/// @satisfies VICTORIOS-WG-001-01
struct WgInitiationFrame {
    /// @brief Initiator 32-byte ephemeral `X25519` public key.
    uint8_t ephemeralPub[32] {};
    /// @brief Monotonic `TAI64N`-style timestamp guarding against initiation replay.
    uint64_t tai64nTimestamp { 0ULL };
    /// @brief Trailing 16-byte `MAC1` tag authenticated under responder public `mac1Key`.
    uint8_t mac1[16] {};

    /// @brief Serialise the 40-byte initiation body authenticated by `MAC1`.
    /// @param out40 Output 40-byte body buffer (`[ephemeralPub:32][BE64(tai64n):8]`).
    void encodeBody(uint8_t out40[40]) const noexcept
    {
        for (size_t i = 0U; i < 32U; ++i) {
            out40[i] = ephemeralPub[i];
        }
        for (size_t i = 0U; i < 8U; ++i) {
            out40[32U + i] = static_cast<uint8_t>((tai64nTimestamp >> ((7U - i) * 8U)) & 0xFFULL);
        }
    }
};

/// @brief Compact `WireGuard` handshake and transport replay-window state.
/// @satisfies VICTORIOS-WG-001-01
struct WgHandshake {
    /// @brief Derived symmetric `TX` transport key.
    uint8_t txKey[32] {};
    /// @brief Derived symmetric `RX` transport key.
    uint8_t rxKey[32] {};
    /// @brief Public-key-derived `BLAKE3` key authenticating inbound initiation `MAC1`.
    uint8_t mac1Key[32] {};
    /// @brief Highest accepted transport counter for sliding replay protection.
    uint64_t replayMax { 0ULL };
    /// @brief 64-packet sliding replay window bitmap relative to `replayMax`.
    uint64_t replayBitmap { 0ULL };
    /// @brief Highest accepted initiation `TAI64N` timestamp preventing initiation replay.
    uint64_t lastTai64n { 0ULL };
    /// @brief Outgoing transport nonce counter.
    uint64_t sendCounter { 0ULL };
    /// @brief True once `Noise_IKpsk2` handshake succeeded.
    bool established { false };

    /// @brief Derive `WireGuard` `MAC1` key from responder static public key (`"mac1----"` domain).
    /// @param responderStaticPub 32-byte responder static `X25519` public key.
    /// @param outMac1Key Output 32-byte `MAC1` key.
    static void deriveMac1Key(const uint8_t responderStaticPub[32], uint8_t outMac1Key[32]) noexcept
    {
        static constexpr uint8_t kDomain[8] { 'm', 'a', 'c', '1', '-', '-', '-', '-' };
        uint8_t buf[40] {};
        for (size_t i = 0U; i < 8U; ++i) {
            buf[i] = kDomain[i];
        }
        for (size_t i = 0U; i < 32U; ++i) {
            buf[8U + i] = responderStaticPub[i];
        }
        victorios::crypto::blake3Hash(victorios::types::Span<const uint8_t>(buf, sizeof(buf)), outMac1Key);
    }

    /// @brief Derive directional `i2r` and `r2i` keys from hybrid `DH`, `ML-KEM`, and transcript data.
    /// @param dhPair Concatenated 64-byte static-static and ephemeral-static `X25519` outputs.
    /// @param mlkemSecret 32-byte secret `ML-KEM-768` pre-shared key.
    /// @param body40 Encoded initiation body binding ephemeral key and timestamp.
    /// @param i2rOut Output initiator-to-responder key.
    /// @param r2iOut Output responder-to-initiator key.
    /// @return True when both directional keys derived cleanly.
    static bool deriveDirectionalKeys(const uint8_t dhPair[64], const uint8_t mlkemSecret[32], const uint8_t body40[40],
        uint8_t i2rOut[32], uint8_t r2iOut[32]) noexcept
    {
        uint8_t salt[72] {};
        for (size_t i = 0U; i < 32U; ++i) {
            salt[i] = mlkemSecret[i];
        }
        for (size_t i = 0U; i < 40U; ++i) {
            salt[32U + i] = body40[i];
        }
        uint8_t prk[32] {};
        victorios::crypto::hkdfExtract(victorios::types::Span<const uint8_t>(salt, sizeof(salt)),
            victorios::types::Span<const uint8_t>(dhPair, 64U), prk);
        static constexpr uint8_t kI2r[6] { 'w', 'g', '-', 'i', '2', 'r' };
        static constexpr uint8_t kR2i[6] { 'w', 'g', '-', 'r', '2', 'i' };
        const victorios::types::Span<const uint8_t> prkSpan(prk, 32U);
        const bool ok = victorios::crypto::hkdfExpand(prkSpan, victorios::types::Span<const uint8_t>(kI2r, 6U),
                            victorios::types::Span<uint8_t>(i2rOut, 32U))
            && victorios::crypto::hkdfExpand(
                prkSpan, victorios::types::Span<const uint8_t>(kR2i, 6U), victorios::types::Span<uint8_t>(r2iOut, 32U));
        victorios::crypto::ChaCha20Block::wipeSecret(salt, sizeof(salt));
        victorios::crypto::ChaCha20Block::wipeSecret(prk, sizeof(prk));
        return ok;
    }

    /// @brief Check whether `counter` is fresh without mutating replay-window state.
    /// @param counter Candidate transport packet counter.
    /// @return True when `counter` lies inside the accepted window and was not seen.
    bool isCounterFresh(uint64_t counter) const noexcept
    {
        if (counter >= kWgRejectAfterMessages) {
            return false;
        }
        if ((counter == 0ULL) && (replayBitmap == 0ULL) && (replayMax == 0ULL)) {
            return true;
        }
        if (counter > replayMax) {
            return true;
        }
        const uint64_t delta = replayMax - counter;
        if (delta >= 64ULL) {
            return false;
        }
        return (replayBitmap & (1ULL << delta)) == 0ULL;
    }

    /// @brief Check and advance the 64-packet sliding replay bitmap for `counter`.
    /// @param counter Candidate authenticated packet counter.
    /// @return True when `counter` is fresh; false drops replay or stale packets.
    bool acceptReplayCounter(uint64_t counter) noexcept
    {
        if (!isCounterFresh(counter)) {
            return false;
        }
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
        replayBitmap |= (1ULL << (replayMax - counter));
        return true;
    }

    /// @brief Zeroise transport keys, counters, and established flag.
    void wipe() noexcept
    {
        victorios::crypto::ChaCha20Block::wipeSecret(txKey, sizeof(txKey));
        victorios::crypto::ChaCha20Block::wipeSecret(rxKey, sizeof(rxKey));
        replayMax    = 0ULL;
        replayBitmap = 0ULL;
        sendCounter  = 0ULL;
        established  = false;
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

/// @brief Build a `Noise_IKpsk2` initiation mixing static, ephemeral `X25519`, and secret `ML-KEM-768` pre-shared key.
/// @param hs Initiator handshake state receiving `txKey = i2r` and `rxKey = r2i`.
/// @param keys Initiator static, ephemeral, peer static, and `ML-KEM-768` secret inputs.
/// @param tai64nNow Monotonic initiation timestamp (`> 0`).
/// @param outFrame Output initiation frame carrying `ephemeralPub`, timestamp, and `MAC1`.
/// @return True when keys and initiation frame were produced cleanly.
/// @satisfies VICTORIOS-WG-001-01
inline bool wgNoiseInitiation(
    WgHandshake& hs, const WgKexMaterial& keys, uint64_t tai64nNow, WgInitiationFrame& outFrame) noexcept
{
    hs.wipe();
    outFrame = WgInitiationFrame {};
    if (tai64nNow == 0ULL) {
        return false;
    }
    static constexpr uint8_t kBase9[32] { 9U };
    uint8_t dhPair[64] {};
    const bool dhOk = victorios::crypto::x25519Shared(keys.ephemeralScalar, kBase9, outFrame.ephemeralPub)
        && victorios::crypto::x25519Shared(keys.staticScalar, keys.peerStaticPub, dhPair)
        && victorios::crypto::x25519Shared(keys.ephemeralScalar, keys.peerStaticPub, dhPair + 32U);
    if (!dhOk) {
        victorios::crypto::ChaCha20Block::wipeSecret(dhPair, sizeof(dhPair));
        return false;
    }
    outFrame.tai64nTimestamp = tai64nNow;
    uint8_t body[40] {};
    outFrame.encodeBody(body);
    WgHandshake::deriveMac1Key(keys.peerStaticPub, hs.mac1Key);
    uint8_t macDigest[32] {};
    victorios::crypto::blake3KeyedHash(
        hs.mac1Key, victorios::types::Span<const uint8_t>(body, sizeof(body)), macDigest);
    for (size_t i = 0U; i < 16U; ++i) {
        outFrame.mac1[i] = macDigest[i];
    }
    const bool ok = WgHandshake::deriveDirectionalKeys(dhPair, keys.mlkemSecret, body, hs.txKey, hs.rxKey);
    victorios::crypto::ChaCha20Block::wipeSecret(dhPair, sizeof(dhPair));
    hs.established = ok;
    return ok;
}

/// @brief Complete responder `Noise_IKpsk2` verification, rejecting replayed timestamps and swapping `TX`/`RX`.
/// @param hs Responder handshake state receiving `txKey = r2i` and `rxKey = i2r`.
/// @param frame Received initiation frame body and `MAC1` tag.
/// @param responderKeys Responder static key, initiator static pub, and secret `ML-KEM-768` pre-shared key.
/// @return True when `MAC1` and timestamp verified and responder transport keys were installed.
/// @satisfies VICTORIOS-WG-001-01
inline bool wgNoiseResponse(
    WgHandshake& hs, const WgInitiationFrame& frame, const WgKexMaterial& responderKeys) noexcept
{
    uint8_t body[40] {};
    frame.encodeBody(body);
    if (!wgVerifyMac1(hs, victorios::types::Span<const uint8_t>(body, sizeof(body)), frame.mac1)) {
        return false;
    }
    if (frame.tai64nTimestamp <= hs.lastTai64n) {
        return false;
    }
    uint8_t dhPair[64] {};
    uint8_t nextRx[32] {};
    uint8_t nextTx[32] {};
    const bool dhOk = victorios::crypto::x25519Shared(responderKeys.staticScalar, responderKeys.peerStaticPub, dhPair)
        && victorios::crypto::x25519Shared(responderKeys.staticScalar, frame.ephemeralPub, dhPair + 32U);
    const bool ok = dhOk && WgHandshake::deriveDirectionalKeys(dhPair, responderKeys.mlkemSecret, body, nextRx, nextTx);
    victorios::crypto::ChaCha20Block::wipeSecret(dhPair, sizeof(dhPair));
    if (!ok) {
        victorios::crypto::ChaCha20Block::wipeSecret(nextRx, sizeof(nextRx));
        victorios::crypto::ChaCha20Block::wipeSecret(nextTx, sizeof(nextTx));
        return false;
    }
    hs.wipe();
    for (size_t i = 0U; i < 32U; ++i) {
        hs.rxKey[i] = nextRx[i];
        hs.txKey[i] = nextTx[i];
    }
    victorios::crypto::ChaCha20Block::wipeSecret(nextRx, sizeof(nextRx));
    victorios::crypto::ChaCha20Block::wipeSecret(nextTx, sizeof(nextTx));
    hs.lastTai64n  = frame.tai64nTimestamp;
    hs.established = true;
    return true;
}

/// @brief Seal one authenticated `WireGuard` Layer-3 transport payload with `ChaCha20-Poly1305`.
/// @param hs Established handshake state whose `sendCounter` increments monotonically.
/// @param plaintext Input Layer-3 packet payload (`<= 1024` bytes).
/// @param ciphertext Output ciphertext buffer matching `plaintext.size()`.
/// @param tagOut Output 16-byte authentication tag.
/// @return True when encrypted cleanly; wipes state at `kWgRejectAfterMessages`.
/// @satisfies VICTORIOS-WG-001-01
inline bool wgTransportSeal(
    WgHandshake& hs, victorios::types::Span<const uint8_t> plaintext, uint8_t* ciphertext, uint8_t tagOut[16]) noexcept
{
    if (!hs.established || (ciphertext == nullptr) || (tagOut == nullptr) || (plaintext.size() > 1024U)) {
        return false;
    }
    if (hs.sendCounter >= kWgRejectAfterMessages) {
        hs.wipe();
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

/// @brief Open one `WireGuard` transport payload, rejecting replays before decrypting into caller memory.
/// @param hs Established handshake state maintaining sliding replay bitmap.
/// @param counter Sender transport packet counter.
/// @param ciphertext Input ciphertext bytes (`<= 1024` bytes).
/// @param tag Expected 16-byte authentication tag.
/// @param plaintext Output plaintext buffer matching `ciphertext.size()`.
/// @return True when replay counter is fresh and MAC verifies.
/// @satisfies VICTORIOS-WG-001-01
inline bool wgTransportOpen(WgHandshake& hs, uint64_t counter, victorios::types::Span<const uint8_t> ciphertext,
    const uint8_t tag[16], uint8_t* plaintext) noexcept
{
    if (!hs.established || (tag == nullptr) || (plaintext == nullptr) || (ciphertext.size() > 1024U)) {
        return false;
    }
    if (!hs.isCounterFresh(counter)) {
        victorios::crypto::ChaCha20Block::wipeSecret(plaintext, ciphertext.size());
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
        victorios::crypto::ChaCha20Block::wipeSecret(plaintext, ciphertext.size());
        return false;
    }
    return hs.acceptReplayCounter(counter);
}

} // namespace victorios::net
