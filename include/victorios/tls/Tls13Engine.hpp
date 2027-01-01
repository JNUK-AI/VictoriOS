#pragma once

#include "victorios/crypto/ChaChaPoly1305.hpp"
#include "victorios/crypto/KdfHmacArgon2.hpp"
#include "victorios/crypto/MlKem768.hpp"
#include "victorios/tls/X509DerVerifier.hpp"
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
    /// @brief Hybrid `ServerHello` validated and awaiting handshake key derivation.
    HandshakeReady = 2U,
    /// @brief Handshake keys active and awaiting `EncryptedExtensions`.
    WaitEncryptedExtensions = 3U,
    /// @brief Awaiting peer `Certificate` message.
    WaitCertificate = 4U,
    /// @brief Peer certificate verified and awaiting `CertificateVerify`.
    WaitCertificateVerify = 5U,
    /// @brief `CertificateVerify` validated and awaiting server `Finished`.
    WaitFinished = 6U,
    /// @brief Authenticated application traffic keys active.
    Connected = 7U,
    /// @brief Terminal fail-closed state after downgrade or authentication error.
    Failed = 8U
};

/// @brief Compact bounded `TLS 1.3` session state holding derived traffic keys and transcript state.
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
    /// @brief Handshake secret held only until application keys are armed.
    uint8_t handshakeSecret[32] {};
    /// @brief Server `Finished` `HMAC-SHA256` verification key.
    uint8_t serverFinishedKey[32] {};
    /// @brief Running handshake transcript `SHA-256` digest.
    uint8_t transcriptHash[32] {};
    /// @brief Verified leaf `Ed25519` public key for `CertificateVerify`.
    uint8_t peerSubjectPub[32] {};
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

    /// @brief Encode `RFC 8446` `HKDF-Expand-Label` using prefix `"tls13 "`.
    /// @param secret 32-byte input pseudorandom key.
    /// @param label Short ASCII label excluding `"tls13 "`.
    /// @param context Optional transcript context digest.
    /// @param out Output keying material buffer.
    /// @return True when label and context fit bounded `HkdfLabel` encoding.
    static bool hkdfExpandLabel(const uint8_t secret[32], victorios::types::StringView label,
        victorios::types::Span<const uint8_t> context, victorios::types::Span<uint8_t> out) noexcept
    {
        if ((secret == nullptr) || (label.size() > 64U) || (context.size() > 64U) || (out.size() > 65535U)) {
            return false;
        }
        static constexpr char kPrefix[6] { 't', 'l', 's', '1', '3', ' ' };
        uint8_t info[140] {};
        size_t pos  = 0U;
        info[pos++] = static_cast<uint8_t>((out.size() >> 8U) & 0xFFU);
        info[pos++] = static_cast<uint8_t>(out.size() & 0xFFU);
        info[pos++] = static_cast<uint8_t>(6U + label.size());
        for (size_t i = 0U; i < 6U; ++i) {
            info[pos++] = static_cast<uint8_t>(kPrefix[i]);
        }
        for (size_t i = 0U; i < label.size(); ++i) {
            info[pos++] = static_cast<uint8_t>(label[i]);
        }
        info[pos++] = static_cast<uint8_t>(context.size());
        for (size_t i = 0U; i < context.size(); ++i) {
            info[pos++] = context[i];
        }
        return victorios::crypto::hkdfExpand(
            victorios::types::Span<const uint8_t>(secret, 32U), victorios::types::Span<const uint8_t>(info, pos), out);
    }

    /// @brief Fold a handshake message tag and payload into `transcriptHash`.
    /// @param msgType `RFC 8446` handshake message type byte.
    /// @param body Handshake message payload bytes.
    void foldTranscript(uint8_t msgType, victorios::types::Span<const uint8_t> body) noexcept
    {
        victorios::crypto::Sha2::Ctx256 ctx;
        ctx.update(victorios::types::Span<const uint8_t>(transcriptHash, 32U));
        ctx.update(victorios::types::Span<const uint8_t>(&msgType, 1U));
        if ((body.data() != nullptr) && (body.size() > 0U)) {
            ctx.update(body);
        }
        uint8_t nextHash[32] {};
        ctx.finalize(nextHash);
        for (size_t i = 0U; i < 32U; ++i) {
            transcriptHash[i] = nextHash[i];
        }
    }

    /// @brief Derive traffic key and IV pair from a 32-byte traffic secret.
    /// @param trafficSecret 32-byte traffic secret.
    /// @param keyOut Output 32-byte `ChaCha20` key.
    /// @param ivOut Output 12-byte base IV.
    /// @return True when both labels expand cleanly.
    static bool expandTrafficPair(const uint8_t trafficSecret[32], uint8_t keyOut[32], uint8_t ivOut[12]) noexcept
    {
        return hkdfExpandLabel(trafficSecret, "key", {}, victorios::types::Span<uint8_t>(keyOut, 32U))
            && hkdfExpandLabel(trafficSecret, "iv", {}, victorios::types::Span<uint8_t>(ivOut, 12U));
    }

    /// @brief Strip trailing zero padding and copy authenticated `TLSInnerPlaintext` payload.
    /// @param inner Decrypted inner plaintext buffer.
    /// @param innerLen Byte count inside `inner`.
    /// @param plaintextOut Caller destination buffer.
    /// @param contentTypeOut Optional output receiving the inner `ContentType` byte.
    /// @return True when a valid delimiter was found and payload copied.
    static bool unpackInnerPlaintext(const uint8_t inner[1025], size_t innerLen,
        victorios::types::Span<uint8_t> plaintextOut, uint8_t* contentTypeOut) noexcept
    {
        size_t contentEnd = innerLen;
        while ((contentEnd > 0U) && (inner[contentEnd - 1U] == 0U)) {
            --contentEnd;
        }
        if (contentEnd == 0U) {
            return false;
        }
        const uint8_t delim = inner[contentEnd - 1U];
        const size_t ptLen  = contentEnd - 1U;
        if ((contentTypeOut == nullptr) && (delim != 0x17U)) {
            return false;
        }
        if (plaintextOut.size() < ptLen) {
            return false;
        }
        for (size_t i = 0U; i < ptLen; ++i) {
            plaintextOut[i] = inner[i];
        }
        if (contentTypeOut != nullptr) {
            *contentTypeOut = delim;
        }
        return true;
    }

    /// @brief Zeroise all sensitive traffic keys and transition to `TlsState::Failed`.
    void wipe() noexcept
    {
        victorios::crypto::ChaCha20Block::wipeSecret(clientWriteKey, sizeof(clientWriteKey));
        victorios::crypto::ChaCha20Block::wipeSecret(serverWriteKey, sizeof(serverWriteKey));
        victorios::crypto::ChaCha20Block::wipeSecret(clientWriteIv, sizeof(clientWriteIv));
        victorios::crypto::ChaCha20Block::wipeSecret(serverWriteIv, sizeof(serverWriteIv));
        victorios::crypto::ChaCha20Block::wipeSecret(handshakeSecret, sizeof(handshakeSecret));
        victorios::crypto::ChaCha20Block::wipeSecret(serverFinishedKey, sizeof(serverFinishedKey));
        victorios::crypto::ChaCha20Block::wipeSecret(transcriptHash, sizeof(transcriptHash));
        victorios::crypto::ChaCha20Block::wipeSecret(peerSubjectPub, sizeof(peerSubjectPub));
        victorios::crypto::ChaCha20Block::wipeSecret(clientRandom, sizeof(clientRandom));
        sendSeq = 0ULL;
        recvSeq = 0ULL;
        state   = TlsState::Failed;
    }
};

/// @brief Build the 130-byte `RFC 8446` server `CertificateVerify` signing input.
/// @param transcript32 32-byte handshake transcript hash.
/// @param out130 Output buffer receiving 64 spaces, context string, zero byte, and hash.
/// @satisfies VICTORIOS-TLS-001-04
inline void buildTls13CertVerifyInput(const uint8_t transcript32[32], uint8_t out130[130]) noexcept
{
    static constexpr char kCtx[34] = "TLS 1.3, server CertificateVerify";
    for (size_t i = 0U; i < 64U; ++i) {
        out130[i] = 0x20U;
    }
    for (size_t i = 0U; i < 33U; ++i) {
        out130[64U + i] = static_cast<uint8_t>(kCtx[i]);
    }
    out130[97] = 0x00U;
    for (size_t i = 0U; i < 32U; ++i) {
        out130[98U + i] = transcript32[i];
    }
}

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

/// @brief Derive `TLS 1.3` handshake traffic keys from hybrid secrets without activating application records.
/// @param session Session in `HandshakeReady`.
/// @param mlkemSs 32-byte `ML-KEM-768` shared secret.
/// @param x25519Ss 32-byte `X25519` shared secret.
/// @param helloTranscript 32-byte `ClientHello`/`ServerHello` transcript hash.
/// @return True on success and transitions to `WaitEncryptedExtensions`.
/// @satisfies VICTORIOS-TLS-001-04
inline bool deriveHandshakeKeys(TlsSession& session, const uint8_t mlkemSs[32], const uint8_t x25519Ss[32],
    const uint8_t helloTranscript[32]) noexcept
{
    if ((session.state != TlsState::HandshakeReady) || (mlkemSs == nullptr) || (x25519Ss == nullptr)
        || (helloTranscript == nullptr)) {
        session.wipe();
        return false;
    }
    uint8_t combined[32] {};
    if (!victorios::crypto::x25519MlKem768Combine(mlkemSs, x25519Ss, combined)) {
        session.wipe();
        return false;
    }
    uint8_t cHs[32] {};
    uint8_t sHs[32] {};
    const victorios::types::Span<const uint8_t> thSpan(helloTranscript, 32U);
    victorios::crypto::hkdfExtract(
        thSpan, victorios::types::Span<const uint8_t>(combined, 32U), session.handshakeSecret);
    const bool ok = TlsSession::hkdfExpandLabel(
                        session.handshakeSecret, "c hs traffic", thSpan, victorios::types::Span<uint8_t>(cHs, 32U))
        && TlsSession::hkdfExpandLabel(
            session.handshakeSecret, "s hs traffic", thSpan, victorios::types::Span<uint8_t>(sHs, 32U))
        && TlsSession::expandTrafficPair(cHs, session.clientWriteKey, session.clientWriteIv)
        && TlsSession::expandTrafficPair(sHs, session.serverWriteKey, session.serverWriteIv)
        && TlsSession::hkdfExpandLabel(
            sHs, "finished", {}, victorios::types::Span<uint8_t>(session.serverFinishedKey, 32U));
    victorios::crypto::ChaCha20Block::wipeSecret(combined, sizeof(combined));
    victorios::crypto::ChaCha20Block::wipeSecret(cHs, sizeof(cHs));
    victorios::crypto::ChaCha20Block::wipeSecret(sHs, sizeof(sHs));
    if (!ok) {
        session.wipe();
        return false;
    }
    for (size_t i = 0U; i < 32U; ++i) {
        session.transcriptHash[i] = helloTranscript[i];
    }
    session.sendSeq = 0ULL;
    session.recvSeq = 0ULL;
    session.state   = TlsState::WaitEncryptedExtensions;
    return true;
}

/// @brief Process server `EncryptedExtensions` and fold it into the handshake transcript.
/// @param session Session currently in `WaitEncryptedExtensions`.
/// @param extBytes Extension payload bytes.
/// @return True on valid state transition to `WaitCertificate`.
/// @satisfies VICTORIOS-TLS-001-04
inline bool processEncryptedExtensions(TlsSession& session, victorios::types::Span<const uint8_t> extBytes) noexcept
{
    if (session.state != TlsState::WaitEncryptedExtensions) {
        session.wipe();
        return false;
    }
    session.foldTranscript(0x08U, extBytes);
    session.state = TlsState::WaitCertificate;
    return true;
}

/// @brief Parse and verify the peer `X.509` leaf certificate before `CertificateVerify`.
/// @param session Session currently in `WaitCertificate`.
/// @param leafDer Canonical `DER` bytes of the server leaf certificate.
/// @param trustedIssuer Parsed trusted issuer `CA` certificate.
/// @param expectedHost Expected DNS hostname for `SAN` matching.
/// @param nowEpoch Current trusted epoch seconds.
/// @return True when certificate validates and session advances to `WaitCertificateVerify`.
/// @satisfies VICTORIOS-TLS-001-04
inline bool processServerCertificate(TlsSession& session, victorios::types::Span<const uint8_t> leafDer,
    const ParsedCert& trustedIssuer, victorios::types::StringView expectedHost, uint64_t nowEpoch) noexcept
{
    if (session.state != TlsState::WaitCertificate) {
        session.wipe();
        return false;
    }
    ParsedCert leaf {};
    if (!parseStrictDerCert(leafDer, leaf) || !verifyCertChain(leafDer, leaf, trustedIssuer, expectedHost, nowEpoch)) {
        session.wipe();
        return false;
    }
    for (size_t i = 0U; i < 32U; ++i) {
        session.peerSubjectPub[i] = leaf.subjectPub[i];
    }
    session.foldTranscript(0x0BU, leafDer);
    session.state = TlsState::WaitCertificateVerify;
    return true;
}

/// @brief Verify the server `CertificateVerify` `Ed25519` signature using `RFC 8446` context separation.
/// @param session Session currently in `WaitCertificateVerify`.
/// @param sig64 64-byte `Ed25519` signature over the 130-byte server context block.
/// @return True when valid and session advances to `WaitFinished`.
/// @satisfies VICTORIOS-TLS-001-04
inline bool processCertificateVerify(TlsSession& session, const uint8_t sig64[64]) noexcept
{
    if ((session.state != TlsState::WaitCertificateVerify) || (sig64 == nullptr)) {
        session.wipe();
        return false;
    }
    uint8_t msg130[130] {};
    buildTls13CertVerifyInput(session.transcriptHash, msg130);
    const bool ok = victorios::crypto::ed25519Verify(
        session.peerSubjectPub, victorios::types::Span<const uint8_t>(msg130, sizeof(msg130)), sig64);
    victorios::crypto::ChaCha20Block::wipeSecret(msg130, sizeof(msg130));
    if (!ok) {
        session.wipe();
        return false;
    }
    session.foldTranscript(0x0FU, victorios::types::Span<const uint8_t>(sig64, 64U));
    session.state = TlsState::WaitFinished;
    return true;
}

/// @brief Compute expected server `Finished` verify data for the current transcript.
/// @param session Session currently in `WaitFinished`.
/// @param outVerifyData Output 32-byte `HMAC-SHA256` verify data.
/// @return True when computed cleanly.
/// @satisfies VICTORIOS-TLS-001-04
inline bool computeServerFinished(const TlsSession& session, uint8_t outVerifyData[32]) noexcept
{
    if ((session.state != TlsState::WaitFinished) || (outVerifyData == nullptr)) {
        return false;
    }
    victorios::crypto::hmacSha256(victorios::types::Span<const uint8_t>(session.serverFinishedKey, 32U),
        victorios::types::Span<const uint8_t>(session.transcriptHash, 32U), outVerifyData);
    return true;
}

/// @brief Verify server `Finished` in constant time and arm application traffic keys.
/// @param session Session currently in `WaitFinished`.
/// @param verifyData32 Received 32-byte server `Finished` verify data.
/// @return True when authenticated and session enters `Connected`.
/// @satisfies VICTORIOS-TLS-001-04
inline bool processServerFinished(TlsSession& session, const uint8_t verifyData32[32]) noexcept
{
    uint8_t expected[32] {};
    if (!computeServerFinished(session, expected) || (verifyData32 == nullptr)) {
        session.wipe();
        return false;
    }
    const bool match = victorios::crypto::ctEqual(expected, verifyData32, 32U);
    victorios::crypto::ChaCha20Block::wipeSecret(expected, sizeof(expected));
    if (!match) {
        session.wipe();
        return false;
    }
    session.foldTranscript(0x14U, victorios::types::Span<const uint8_t>(verifyData32, 32U));
    static constexpr uint8_t kZeroSalt[32] {};
    uint8_t masterSecret[32] {};
    uint8_t cAp[32] {};
    uint8_t sAp[32] {};
    victorios::crypto::hkdfExtract(victorios::types::Span<const uint8_t>(session.handshakeSecret, 32U),
        victorios::types::Span<const uint8_t>(kZeroSalt, 32U), masterSecret);
    const victorios::types::Span<const uint8_t> thSpan(session.transcriptHash, 32U);
    const bool ok
        = TlsSession::hkdfExpandLabel(masterSecret, "c ap traffic", thSpan, victorios::types::Span<uint8_t>(cAp, 32U))
        && TlsSession::hkdfExpandLabel(masterSecret, "s ap traffic", thSpan, victorios::types::Span<uint8_t>(sAp, 32U))
        && TlsSession::expandTrafficPair(cAp, session.clientWriteKey, session.clientWriteIv)
        && TlsSession::expandTrafficPair(sAp, session.serverWriteKey, session.serverWriteIv);
    victorios::crypto::ChaCha20Block::wipeSecret(masterSecret, sizeof(masterSecret));
    victorios::crypto::ChaCha20Block::wipeSecret(cAp, sizeof(cAp));
    victorios::crypto::ChaCha20Block::wipeSecret(sAp, sizeof(sAp));
    victorios::crypto::ChaCha20Block::wipeSecret(session.handshakeSecret, sizeof(session.handshakeSecret));
    victorios::crypto::ChaCha20Block::wipeSecret(session.serverFinishedKey, sizeof(session.serverFinishedKey));
    if (!ok) {
        session.wipe();
        return false;
    }
    session.sendSeq = 0ULL;
    session.recvSeq = 0ULL;
    session.state   = TlsState::Connected;
    return true;
}

/// @brief Seal one `TLS 1.3` record with `TLSInnerPlaintext` `ContentType` and exact `AAD` length.
/// @param session Connected session whose `sendSeq` advances monotonically.
/// @param plaintext Input plaintext slice (`<= 1024` bytes).
/// @param ciphertextOut Output buffer sized `plaintext.size() + 1` bytes.
/// @param tagOut Output 16-byte authentication tag.
/// @param contentType Inner record `ContentType` (`0x17` application data by default).
/// @return True when encrypted cleanly; fails closed and wipes on sequence exhaustion.
/// @satisfies VICTORIOS-TLS-001-01
inline bool sealRecord(TlsSession& session, victorios::types::Span<const uint8_t> plaintext,
    victorios::types::Span<uint8_t> ciphertextOut, uint8_t tagOut[16], uint8_t contentType = 0x17U) noexcept
{
    if ((session.state != TlsState::Connected) || (tagOut == nullptr) || (contentType == 0U)
        || (plaintext.size() > 1024U) || (ciphertextOut.size() != (plaintext.size() + 1U))) {
        return false;
    }
    if (session.sendSeq == UINT64_MAX) {
        session.wipe();
        return false;
    }
    const size_t innerLen = plaintext.size() + 1U;
    const size_t recLen   = innerLen + 16U;
    uint8_t inner[1025] {};
    uint8_t ctWithTag[1041] {};
    for (size_t i = 0U; i < plaintext.size(); ++i) {
        inner[i] = plaintext[i];
    }
    inner[plaintext.size()] = contentType;
    uint8_t nonce[12] {};
    TlsSession::computeRecordNonce(session.clientWriteIv, session.sendSeq, nonce);
    const uint8_t header[5] {
        0x17U,
        0x03U,
        0x03U,
        static_cast<uint8_t>((recLen >> 8U) & 0xFFU),
        static_cast<uint8_t>(recLen & 0xFFU),
    };
    const bool ok
        = victorios::crypto::aeadSeal(session.clientWriteKey, nonce, victorios::types::Span<const uint8_t>(header, 5U),
            victorios::types::Span<const uint8_t>(inner, innerLen), victorios::types::Span<uint8_t>(ctWithTag, recLen));
    victorios::crypto::ChaCha20Block::wipeSecret(inner, sizeof(inner));
    if (!ok) {
        return false;
    }
    for (size_t i = 0U; i < innerLen; ++i) {
        ciphertextOut[i] = ctWithTag[i];
    }
    for (size_t i = 0U; i < 16U; ++i) {
        tagOut[i] = ctWithTag[innerLen + i];
    }
    session.sendSeq += 1ULL;
    return true;
}

/// @brief Open one `TLS 1.3` record authenticating exact `AAD` length and stripping inner `ContentType`.
/// @param session Connected session whose `recvSeq` advances only on valid tag and delimiter.
/// @param ciphertext Input ciphertext slice (`1..1025` bytes including inner `ContentType`).
/// @param tag Expected 16-byte authentication tag.
/// @param plaintextOut Output plaintext buffer.
/// @param contentTypeOut Optional output receiving the decrypted inner `ContentType`.
/// @return True when authenticated cleanly; fails closed and wipes on sequence exhaustion.
/// @satisfies VICTORIOS-TLS-001-01
inline bool openRecord(TlsSession& session, victorios::types::Span<const uint8_t> ciphertext, const uint8_t tag[16],
    victorios::types::Span<uint8_t> plaintextOut, uint8_t* contentTypeOut = nullptr) noexcept
{
    if ((session.state != TlsState::Connected) || (tag == nullptr) || (ciphertext.size() == 0U)
        || (ciphertext.size() > 1025U)) {
        return false;
    }
    if (session.recvSeq == UINT64_MAX) {
        session.wipe();
        return false;
    }
    const size_t innerLen = ciphertext.size();
    const size_t recLen   = innerLen + 16U;
    uint8_t ctWithTag[1041] {};
    uint8_t inner[1025] {};
    for (size_t i = 0U; i < innerLen; ++i) {
        ctWithTag[i] = ciphertext[i];
    }
    for (size_t i = 0U; i < 16U; ++i) {
        ctWithTag[innerLen + i] = tag[i];
    }
    uint8_t nonce[12] {};
    TlsSession::computeRecordNonce(session.serverWriteIv, session.recvSeq, nonce);
    const uint8_t header[5] {
        0x17U,
        0x03U,
        0x03U,
        static_cast<uint8_t>((recLen >> 8U) & 0xFFU),
        static_cast<uint8_t>(recLen & 0xFFU),
    };
    const bool ok
        = victorios::crypto::aeadOpen(session.serverWriteKey, nonce, victorios::types::Span<const uint8_t>(header, 5U),
            victorios::types::Span<const uint8_t>(ctWithTag, recLen), victorios::types::Span<uint8_t>(inner, innerLen));
    const bool valid = ok && TlsSession::unpackInnerPlaintext(inner, innerLen, plaintextOut, contentTypeOut);
    victorios::crypto::ChaCha20Block::wipeSecret(inner, sizeof(inner));
    if (!valid) {
        victorios::crypto::ChaCha20Block::wipeSecret(plaintextOut.data(), plaintextOut.size());
        return false;
    }
    session.recvSeq += 1ULL;
    return true;
}

} // namespace victorios::tls
