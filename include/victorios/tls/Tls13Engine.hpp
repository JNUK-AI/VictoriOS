#pragma once

#include "victorios/crypto/ChaChaPoly1305.hpp"
#include "victorios/crypto/KdfHmacArgon2.hpp"
#include "victorios/crypto/MlKem768.hpp"
#include "victorios/types/Freestanding.hpp"

#include <stddef.h>
#include <stdint.h>

/// @brief `RFC 8446` `TLS 1.3`-only handshake engine with hybrid `X25519MLKEM768` key exchange.
namespace victorios::tls {

/// @brief Protocol version constant mandated for `TLS 1.3`.
/// @satisfies VICTORIOS-TLS-001-01
inline constexpr uint16_t kTlsVersion13 = 0x0304U;

/// @brief Named group code point for hybrid `X25519MLKEM768`.
/// @satisfies VICTORIOS-TLS-001-01
inline constexpr uint16_t kGroupX25519MlKem768 = 0x11ECU;

/// @brief Cipher suite identifier for `TLS_CHACHA20_POLY1305_SHA256`.
/// @satisfies VICTORIOS-TLS-001-01
inline constexpr uint16_t kCipherChacha20Poly1305 = 0x1303U;

/// @brief Handshake state machine states for `TLS 1.3`.
/// @satisfies VICTORIOS-TLS-001-01
enum class TlsState : uint8_t {
    /// @brief Initial idle state before `ClientHello`.
    Start = 0U,
    /// @brief `ClientHello` encoded and awaiting `ServerHello`.
    WaitServerHello = 1U,
    /// @brief Hybrid shared secret derived and awaiting encrypted handshake completion.
    HandshakeReady = 2U,
    /// @brief Application traffic keys active.
    Connected = 3U,
    /// @brief Terminal fail-closed state after downgrade or authentication error.
    Failed = 4U
};

/// @brief Compact bounded `TLS 1.3` session state holding derived traffic keys and nonces.
/// @satisfies VICTORIOS-TLS-001-01
struct TlsSession {
    /// @brief Active handshake state.
    TlsState state { TlsState::Start };
    /// @brief Negotiated cipher suite identifier.
    uint16_t cipherSuite { kCipherChacha20Poly1305 };
    /// @brief Outgoing `ChaCha20-Poly1305` traffic key.
    uint8_t clientWriteKey[32] {};
    /// @brief Incoming `ChaCha20-Poly1305` traffic key.
    uint8_t serverWriteKey[32] {};
    /// @brief Outgoing 12-byte base IV.
    uint8_t clientWriteIv[12] {};
    /// @brief Incoming 12-byte base IV.
    uint8_t serverWriteIv[12] {};
    /// @brief Outgoing record sequence counter.
    uint64_t sendSeq { 0ULL };
    /// @brief Incoming record sequence counter.
    uint64_t recvSeq { 0ULL };
    /// @brief Client random bytes bound to transcript.
    uint8_t clientRandom[32] {};

    /// @brief Build a per-record 12-byte nonce by XOR-ing `seq` into `baseIv`.
    /// @param baseIv Static traffic base IV.
    /// @param seq Record sequence counter.
    /// @param outNonce Output 12-byte record nonce.
    static constexpr void computeRecordNonce(const uint8_t baseIv[12], uint64_t seq, uint8_t outNonce[12]) noexcept
    {
        for (size_t i = 0U; i < 12U; ++i) {
            outNonce[i] = baseIv[i];
        }
        for (size_t i = 0U; i < 8U; ++i) {
            const uint8_t byte = static_cast<uint8_t>((seq >> (i * 8U)) & 0xFFULL);
            outNonce[11U - i]  = static_cast<uint8_t>(static_cast<unsigned int>(outNonce[11U - i]) ^ byte);
        }
    }

    /// @brief Zeroise all sensitive traffic keys and transition to `TlsState::Failed`.
    void wipe() noexcept
    {
        victorios::crypto::ChaCha20Block::wipeSecret(clientWriteKey, sizeof(clientWriteKey));
        victorios::crypto::ChaCha20Block::wipeSecret(serverWriteKey, sizeof(serverWriteKey));
        victorios::crypto::ChaCha20Block::wipeSecret(clientWriteIv, sizeof(clientWriteIv));
        victorios::crypto::ChaCha20Block::wipeSecret(serverWriteIv, sizeof(serverWriteIv));
        victorios::crypto::ChaCha20Block::wipeSecret(clientRandom, sizeof(clientRandom));
        sendSeq = 0ULL;
        recvSeq = 0ULL;
        state   = TlsState::Failed;
    }
};

/// @brief Encode a minimal `TLS 1.3`-only `ClientHello` record header enforcing `X25519MLKEM768`.
/// @param session Session state transitioning from `Start` to `WaitServerHello`.
/// @param random32 Client random entropy bytes.
/// @param outBuf Destination output buffer (requires `>= 40` bytes).
/// @param outCap Capacity of `outBuf` in bytes.
/// @return Bytes written, or `0` on invalid state or insufficient capacity.
/// @satisfies VICTORIOS-TLS-001-01
inline size_t clientHelloEncode(
    TlsSession& session, const uint8_t random32[32], uint8_t* outBuf, size_t outCap) noexcept
{
    if ((session.state != TlsState::Start) || (random32 == nullptr) || (outBuf == nullptr) || (outCap < 40U)) {
        return 0U;
    }
    outBuf[0] = 0x01U;
    outBuf[1] = static_cast<uint8_t>((static_cast<unsigned int>(kTlsVersion13) >> 8U) & 0xFFU);
    outBuf[2] = static_cast<uint8_t>(static_cast<unsigned int>(kTlsVersion13) & 0xFFU);
    outBuf[3] = static_cast<uint8_t>((static_cast<unsigned int>(kGroupX25519MlKem768) >> 8U) & 0xFFU);
    outBuf[4] = static_cast<uint8_t>(static_cast<unsigned int>(kGroupX25519MlKem768) & 0xFFU);
    outBuf[5] = static_cast<uint8_t>((static_cast<unsigned int>(kCipherChacha20Poly1305) >> 8U) & 0xFFU);
    outBuf[6] = static_cast<uint8_t>(static_cast<unsigned int>(kCipherChacha20Poly1305) & 0xFFU);
    outBuf[7] = 0x00U;
    for (size_t i = 0U; i < 32U; ++i) {
        session.clientRandom[i] = random32[i];
        outBuf[8U + i]          = random32[i];
    }
    session.state = TlsState::WaitServerHello;
    return 40U;
}

/// @brief Validate `ServerHello` enforcing `TLS 1.3`, `X25519MLKEM768`, and `ChaCha20-Poly1305`.
/// @param session Session currently in `WaitServerHello`.
/// @param version Peer `supported_versions` selected protocol version.
/// @param group Peer selected key-exchange group identifier.
/// @param cipher Peer selected cipher suite identifier.
/// @return True when all parameters match `TLS 1.3` policy; false transitions to `Failed`.
/// @satisfies VICTORIOS-TLS-001-01
inline bool serverHelloProcess(TlsSession& session, uint16_t version, uint16_t group, uint16_t cipher) noexcept
{
    if (session.state != TlsState::WaitServerHello) {
        session.wipe();
        return false;
    }
    if ((version != kTlsVersion13) || (group != kGroupX25519MlKem768) || (cipher != kCipherChacha20Poly1305)) {
        session.wipe();
        return false;
    }
    session.cipherSuite = cipher;
    session.state       = TlsState::HandshakeReady;
    return true;
}

/// @brief Derive symmetric `TLS 1.3` traffic keys and IVs from hybrid `ML-KEM-768` and `X25519` secrets.
/// @param session Session in `HandshakeReady`.
/// @param mlkemSs 32-byte `ML-KEM-768` shared secret.
/// @param x25519Ss 32-byte `X25519` shared secret.
/// @param transcriptHash 32-byte handshake transcript digest.
/// @return True on success and transitions session to `Connected`.
/// @satisfies VICTORIOS-TLS-001-01
inline bool deriveTrafficKeys(TlsSession& session, const uint8_t mlkemSs[32], const uint8_t x25519Ss[32],
    const uint8_t transcriptHash[32]) noexcept
{
    if ((session.state != TlsState::HandshakeReady) || (mlkemSs == nullptr) || (x25519Ss == nullptr)
        || (transcriptHash == nullptr)) {
        return false;
    }
    uint8_t combined[32] {};
    if (!victorios::crypto::x25519MlKem768Combine(mlkemSs, x25519Ss, combined)) {
        session.wipe();
        return false;
    }
    uint8_t prk[32] {};
    victorios::crypto::hkdfExtract(victorios::types::Span<const uint8_t>(transcriptHash, 32U),
        victorios::types::Span<const uint8_t>(combined, 32U), prk);
    static constexpr uint8_t kCKey[5] { 'c', ' ', 'k', 'e', 'y' };
    static constexpr uint8_t kSKey[5] { 's', ' ', 'k', 'e', 'y' };
    static constexpr uint8_t kCIv[4] { 'c', ' ', 'i', 'v' };
    static constexpr uint8_t kSIv[4] { 's', ' ', 'i', 'v' };
    const victorios::types::Span<const uint8_t> prkSpan(prk, 32U);
    const bool ok = victorios::crypto::hkdfExpand(prkSpan, victorios::types::Span<const uint8_t>(kCKey, 5U),
                        victorios::types::Span<uint8_t>(session.clientWriteKey, 32U))
        && victorios::crypto::hkdfExpand(prkSpan, victorios::types::Span<const uint8_t>(kSKey, 5U),
            victorios::types::Span<uint8_t>(session.serverWriteKey, 32U))
        && victorios::crypto::hkdfExpand(prkSpan, victorios::types::Span<const uint8_t>(kCIv, 4U),
            victorios::types::Span<uint8_t>(session.clientWriteIv, 12U))
        && victorios::crypto::hkdfExpand(prkSpan, victorios::types::Span<const uint8_t>(kSIv, 4U),
            victorios::types::Span<uint8_t>(session.serverWriteIv, 12U));
    victorios::crypto::ChaCha20Block::wipeSecret(combined, sizeof(combined));
    victorios::crypto::ChaCha20Block::wipeSecret(prk, sizeof(prk));
    if (!ok) {
        session.wipe();
        return false;
    }
    session.sendSeq = 0ULL;
    session.recvSeq = 0ULL;
    session.state   = TlsState::Connected;
    return true;
}

/// @brief Seal one `TLS 1.3` application record using `ChaCha20-Poly1305`.
/// @param session Connected session whose `sendSeq` advances monotonically.
/// @param plaintext Input plaintext slice (`<= 1024` bytes).
/// @param ciphertext Output buffer of identical length to `plaintext`.
/// @param tagOut Output 16-byte authentication tag.
/// @return True when encrypted cleanly.
/// @satisfies VICTORIOS-TLS-001-01
inline bool sealRecord(TlsSession& session, victorios::types::Span<const uint8_t> plaintext, uint8_t* ciphertext,
    uint8_t tagOut[16]) noexcept
{
    if ((session.state != TlsState::Connected) || (ciphertext == nullptr) || (tagOut == nullptr)
        || (plaintext.size() > 1024U)) {
        return false;
    }
    uint8_t nonce[12] {};
    uint8_t ctWithTag[1040] {};
    TlsSession::computeRecordNonce(session.clientWriteIv, session.sendSeq, nonce);
    static constexpr uint8_t kHeader[5] { 0x17U, 0x03U, 0x03U, 0x00U, 0x00U };
    const size_t total = plaintext.size() + 16U;
    const bool ok
        = victorios::crypto::aeadSeal(session.clientWriteKey, nonce, victorios::types::Span<const uint8_t>(kHeader, 5U),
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
    session.sendSeq += 1ULL;
    return true;
}

/// @brief Open and authenticate one `TLS 1.3` application record using `ChaCha20-Poly1305`.
/// @param session Connected session whose `recvSeq` advances only on valid tag.
/// @param ciphertext Input ciphertext slice (`<= 1024` bytes).
/// @param tag Expected 16-byte authentication tag.
/// @param plaintext Output buffer of identical length to `ciphertext`.
/// @return True when authenticated cleanly; false leaves `recvSeq` unchanged.
/// @satisfies VICTORIOS-TLS-001-01
inline bool openRecord(TlsSession& session, victorios::types::Span<const uint8_t> ciphertext, const uint8_t tag[16],
    uint8_t* plaintext) noexcept
{
    if ((session.state != TlsState::Connected) || (tag == nullptr) || (plaintext == nullptr)
        || (ciphertext.size() > 1024U)) {
        return false;
    }
    uint8_t nonce[12] {};
    uint8_t ctWithTag[1040] {};
    for (size_t i = 0U; i < ciphertext.size(); ++i) {
        ctWithTag[i] = ciphertext[i];
    }
    for (size_t i = 0U; i < 16U; ++i) {
        ctWithTag[ciphertext.size() + i] = tag[i];
    }
    TlsSession::computeRecordNonce(session.serverWriteIv, session.recvSeq, nonce);
    static constexpr uint8_t kHeader[5] { 0x17U, 0x03U, 0x03U, 0x00U, 0x00U };
    const size_t total = ciphertext.size() + 16U;
    const bool ok      = victorios::crypto::aeadOpen(session.serverWriteKey, nonce,
        victorios::types::Span<const uint8_t>(kHeader, 5U), victorios::types::Span<const uint8_t>(ctWithTag, total),
        victorios::types::Span<uint8_t>(plaintext, ciphertext.size()));
    if (ok) {
        session.recvSeq += 1ULL;
    }
    return ok;
}

} // namespace victorios::tls
