#pragma once

#include "victorios/crypto/ChaChaPoly1305.hpp"
#include "victorios/crypto/Curve25519.hpp"
#include "victorios/crypto/KdfHmacArgon2.hpp"
#include "victorios/types/Freestanding.hpp"

#include <stddef.h>
#include <stdint.h>

/// @brief Bounded `RFC 4253` `SSH` transport key exchange, `Ed25519` host auth, and `ChaCha20-Poly1305` framing.
namespace victorios::tls {

/// @brief Maximum bounded `SSH` packet payload size supported in Ring-3 memory.
/// @satisfies VICTORIOS-TLS-002-01
inline constexpr size_t kSshMaxPacketBytes = 1024U;

/// @brief Bounded `SSH` transport session state with directional `C2S`/`S2C` keys.
/// @satisfies VICTORIOS-TLS-002-01
struct SshKexState {
    /// @brief Outgoing directional `ChaCha20-Poly1305` key.
    uint8_t txKey[32] {};
    /// @brief Incoming directional `ChaCha20-Poly1305` key.
    uint8_t rxKey[32] {};
    /// @brief Bound `KEX` session identifier digest.
    uint8_t sessionId[32] {};
    /// @brief Derived outgoing packet sequence number.
    uint64_t sendSeq { 0ULL };
    /// @brief Derived incoming packet sequence number.
    uint64_t recvSeq { 0ULL };
    /// @brief True once `Curve25519` `KEX` derived directional keys.
    bool kexDerived { false };
    /// @brief True once `Ed25519` host signature verification succeeded.
    bool established { false };

    /// @brief Build the domain-separated 48-byte host-key `KEX` signing payload.
    /// @param sessionIdIn 32-byte `KEX` exchange hash.
    /// @param out48 Output 48-byte domain-separated message.
    static void buildHostKexPayload(const uint8_t sessionIdIn[32], uint8_t out48[48]) noexcept
    {
        static constexpr char kTag[16] = "SSH-HOST-KEX-V1";
        for (size_t i = 0U; i < 16U; ++i) {
            out48[i] = static_cast<uint8_t>(kTag[i]);
        }
        for (size_t i = 0U; i < 32U; ++i) {
            out48[16U + i] = sessionIdIn[i];
        }
    }

    /// @brief Zeroise derived session key material and reset sequence counters.
    void wipe() noexcept
    {
        victorios::crypto::ChaCha20Block::wipeSecret(txKey, sizeof(txKey));
        victorios::crypto::ChaCha20Block::wipeSecret(rxKey, sizeof(rxKey));
        victorios::crypto::ChaCha20Block::wipeSecret(sessionId, sizeof(sessionId));
        sendSeq     = 0ULL;
        recvSeq     = 0ULL;
        kexDerived  = false;
        established = false;
    }
};

/// @brief Bounded `RFC 4252` `publickey` user-authentication request parameters.
/// @satisfies VICTORIOS-TLS-002-01
struct SshUserAuthRequest {
    /// @brief Monitor-held 32-byte `SSH` session identifier.
    const uint8_t* sessionId { nullptr };
    /// @brief Authenticated username (`1..64` printable bytes without null bytes).
    victorios::types::StringView username {};
    /// @brief Authorised client `Ed25519` public key (`32` bytes).
    const uint8_t* userPub { nullptr };

    /// @brief Validate bounded printable username characters with no null or whitespace bytes.
    /// @param name Candidate username string view.
    /// @return True when `name` is `1..64` printable ASCII bytes.
    static constexpr bool isValidUsername(victorios::types::StringView name) noexcept
    {
        if ((name.size() == 0U) || (name.size() > 64U)) {
            return false;
        }
        for (size_t i = 0U; i < name.size(); ++i) {
            const unsigned int ch = static_cast<unsigned int>(static_cast<unsigned char>(name[i]));
            if ((ch <= 0x20U) || (ch >= 0x7FU)) {
                return false;
            }
        }
        return true;
    }

    /// @brief Serialise the domain-separated `RFC 4252` userauth signing transcript.
    /// @param outBuf Destination buffer (`>= 160` bytes).
    /// @param outLen Output valid byte count.
    /// @return True when request fields are valid and encoded cleanly.
    bool encodePayload(uint8_t outBuf[160], size_t& outLen) const noexcept
    {
        outLen = 0U;
        if ((sessionId == nullptr) || (userPub == nullptr) || !isValidUsername(username)) {
            return false;
        }
        static constexpr char kHdr[16] = "SSH-USERAUTH-V1";
        static constexpr char kSvc[25] = "ssh-connection\0publickey";
        size_t pos                     = 0U;
        for (size_t i = 0U; i < 16U; ++i) {
            outBuf[pos++] = static_cast<uint8_t>(kHdr[i]);
        }
        for (size_t i = 0U; i < 32U; ++i) {
            outBuf[pos++] = sessionId[i];
        }
        outBuf[pos++] = static_cast<uint8_t>(username.size());
        for (size_t i = 0U; i < username.size(); ++i) {
            outBuf[pos++] = static_cast<uint8_t>(username[i]);
        }
        for (size_t i = 0U; i < 25U; ++i) {
            outBuf[pos++] = static_cast<uint8_t>(kSvc[i]);
        }
        for (size_t i = 0U; i < 32U; ++i) {
            outBuf[pos++] = userPub[i];
        }
        outLen = pos;
        return true;
    }
};

/// @brief Compute `Curve25519` shared secret and derive directional `SSH` `C2S`/`S2C` keys.
/// @param state Output transport state (remains unestablished until host key verifies).
/// @param isClient True for the client endpoint, false for the server endpoint.
/// @param localScalar Local 32-byte ephemeral `X25519` private scalar.
/// @param peerPub Peer 32-byte ephemeral `X25519` public key.
/// @param exchangeHash 32-byte `KEX` transcript hash bound into key derivation.
/// @return True when shared secret is non-zero and directional keys were derived.
/// @satisfies VICTORIOS-TLS-002-01
inline bool sshCurve25519Kex(SshKexState& state, bool isClient, const uint8_t localScalar[32],
    const uint8_t peerPub[32], const uint8_t exchangeHash[32]) noexcept
{
    state.wipe();
    if ((localScalar == nullptr) || (peerPub == nullptr) || (exchangeHash == nullptr)) {
        return false;
    }
    uint8_t shared[32] {};
    if (!victorios::crypto::x25519Shared(localScalar, peerPub, shared)) {
        return false;
    }
    uint8_t prk[32] {};
    uint8_t c2sKey[32] {};
    uint8_t s2cKey[32] {};
    victorios::crypto::hkdfExtract(victorios::types::Span<const uint8_t>(exchangeHash, 32U),
        victorios::types::Span<const uint8_t>(shared, 32U), prk);
    static constexpr uint8_t kC2s[16] { 's', 's', 'h', '-', 'c', '2', 's', '-', 'c', 'h', 'a', 'c', 'h', 'a', '2',
        '0' };
    static constexpr uint8_t kS2c[16] { 's', 's', 'h', '-', 's', '2', 'c', '-', 'c', 'h', 'a', 'c', 'h', 'a', '2',
        '0' };
    const victorios::types::Span<const uint8_t> prkSpan(prk, 32U);
    const bool ok = victorios::crypto::hkdfExpand(prkSpan, victorios::types::Span<const uint8_t>(kC2s, 16U),
                        victorios::types::Span<uint8_t>(c2sKey, 32U))
        && victorios::crypto::hkdfExpand(
            prkSpan, victorios::types::Span<const uint8_t>(kS2c, 16U), victorios::types::Span<uint8_t>(s2cKey, 32U));
    if (ok) {
        for (size_t i = 0U; i < 32U; ++i) {
            state.txKey[i]     = isClient ? c2sKey[i] : s2cKey[i];
            state.rxKey[i]     = isClient ? s2cKey[i] : c2sKey[i];
            state.sessionId[i] = exchangeHash[i];
        }
        state.kexDerived = true;
    }
    victorios::crypto::ChaCha20Block::wipeSecret(shared, sizeof(shared));
    victorios::crypto::ChaCha20Block::wipeSecret(prk, sizeof(prk));
    victorios::crypto::ChaCha20Block::wipeSecret(c2sKey, sizeof(c2sKey));
    victorios::crypto::ChaCha20Block::wipeSecret(s2cKey, sizeof(s2cKey));
    return ok;
}

/// @brief Sign an `SSH` host exchange hash using `Ed25519` with domain separation.
/// @param hostSk 64-byte `Ed25519` host secret key.
/// @param exchangeHash 32-byte exchange hash digest.
/// @param sigOut Output 64-byte `Ed25519` signature.
/// @return True when inputs are non-null and signature was produced.
/// @satisfies VICTORIOS-TLS-002-01
inline bool sshEd25519HostSign(const uint8_t hostSk[64], const uint8_t exchangeHash[32], uint8_t sigOut[64]) noexcept
{
    if ((hostSk == nullptr) || (exchangeHash == nullptr) || (sigOut == nullptr)) {
        return false;
    }
    uint8_t payload[48] {};
    SshKexState::buildHostKexPayload(exchangeHash, payload);
    victorios::crypto::ed25519Sign(hostSk, victorios::types::Span<const uint8_t>(payload, sizeof(payload)), sigOut);
    return true;
}

/// @brief Verify the domain-separated `SSH` host signature before enabling transport encryption.
/// @param state Key-derived transport state transitioning to `established`.
/// @param trustedHostPub 32-byte trusted `Ed25519` host public key.
/// @param hostSig64 64-byte `Ed25519` host signature over `sessionId`.
/// @return True when signature verifies; false wipes `state` fail-closed.
/// @satisfies VICTORIOS-TLS-002-01
inline bool sshVerifyHostAndEstablish(
    SshKexState& state, const uint8_t trustedHostPub[32], const uint8_t hostSig64[64]) noexcept
{
    if (!state.kexDerived || (trustedHostPub == nullptr) || (hostSig64 == nullptr)) {
        state.wipe();
        return false;
    }
    uint8_t payload[48] {};
    SshKexState::buildHostKexPayload(state.sessionId, payload);
    const bool ok = victorios::crypto::ed25519Verify(
        trustedHostPub, victorios::types::Span<const uint8_t>(payload, sizeof(payload)), hostSig64);
    if (!ok) {
        state.wipe();
        return false;
    }
    state.established = true;
    return true;
}

/// @brief Sign a bounded `RFC 4252` user-authentication request using a client `Ed25519` key.
/// @param userSk 64-byte client `Ed25519` secret key.
/// @param req User-authentication request bound to `sessionId` and `username`.
/// @param sigOut Output 64-byte `Ed25519` signature.
/// @return True when encoded and signed cleanly.
/// @satisfies VICTORIOS-TLS-002-01
inline bool sshSignUserAuth(const uint8_t userSk[64], const SshUserAuthRequest& req, uint8_t sigOut[64]) noexcept
{
    if ((userSk == nullptr) || (sigOut == nullptr)) {
        return false;
    }
    uint8_t payload[160] {};
    size_t len = 0U;
    if (!req.encodePayload(payload, len)) {
        return false;
    }
    victorios::crypto::ed25519Sign(userSk, victorios::types::Span<const uint8_t>(payload, len), sigOut);
    return true;
}

/// @brief Verify a bounded `RFC 4252` client user-authentication signature.
/// @param req User-authentication request bound to monitor `sessionId` and `username`.
/// @param sig64 Candidate 64-byte client `Ed25519` signature.
/// @return True when signature verifies against `req.userPub`.
/// @satisfies VICTORIOS-TLS-002-01
inline bool sshVerifyUserAuth(const SshUserAuthRequest& req, const uint8_t sig64[64]) noexcept
{
    if (sig64 == nullptr) {
        return false;
    }
    uint8_t payload[160] {};
    size_t len = 0U;
    if (!req.encodePayload(payload, len)) {
        return false;
    }
    return victorios::crypto::ed25519Verify(req.userPub, victorios::types::Span<const uint8_t>(payload, len), sig64);
}

/// @brief Encrypt one bounded `SSH` packet with directional `txKey` and `ChaCha20-Poly1305`.
/// @param state Established `SSH` transport state.
/// @param plaintext Input packet payload (`<= kSshMaxPacketBytes`).
/// @param ciphertext Output ciphertext buffer matching `plaintext.size()`.
/// @param tagOut Output 16-byte authentication tag.
/// @return True when encrypted cleanly; wipes state on sequence exhaustion.
/// @satisfies VICTORIOS-TLS-002-01
inline bool sshChachaSeal(SshKexState& state, victorios::types::Span<const uint8_t> plaintext, uint8_t* ciphertext,
    uint8_t tagOut[16]) noexcept
{
    if (!state.established || (ciphertext == nullptr) || (tagOut == nullptr)
        || (plaintext.size() > kSshMaxPacketBytes)) {
        return false;
    }
    if (state.sendSeq == UINT64_MAX) {
        state.wipe();
        return false;
    }
    uint8_t nonce[12] {};
    uint8_t ctWithTag[kSshMaxPacketBytes + 16U] {};
    for (size_t i = 0U; i < 8U; ++i) {
        nonce[11U - i] = static_cast<uint8_t>((state.sendSeq >> (i * 8U)) & 0xFFULL);
    }
    const size_t total = plaintext.size() + 16U;
    const bool ok = victorios::crypto::aeadSeal(state.txKey, nonce, victorios::types::Span<const uint8_t>(nonce, 12U),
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
    state.sendSeq += 1ULL;
    return true;
}

/// @brief Decrypt and authenticate one bounded `SSH` packet with directional `rxKey`.
/// @param state Established `SSH` transport state.
/// @param ciphertext Input ciphertext payload (`<= kSshMaxPacketBytes`).
/// @param tag Expected 16-byte authentication tag.
/// @param plaintext Output plaintext buffer matching `ciphertext.size()`.
/// @return True on valid MAC; false wipes `plaintext` and leaves `recvSeq` unchanged.
/// @satisfies VICTORIOS-TLS-002-01
inline bool sshChachaOpen(SshKexState& state, victorios::types::Span<const uint8_t> ciphertext, const uint8_t tag[16],
    uint8_t* plaintext) noexcept
{
    if (!state.established || (tag == nullptr) || (plaintext == nullptr) || (ciphertext.size() > kSshMaxPacketBytes)) {
        return false;
    }
    if (state.recvSeq == UINT64_MAX) {
        state.wipe();
        return false;
    }
    uint8_t nonce[12] {};
    uint8_t ctWithTag[kSshMaxPacketBytes + 16U] {};
    for (size_t i = 0U; i < 8U; ++i) {
        nonce[11U - i] = static_cast<uint8_t>((state.recvSeq >> (i * 8U)) & 0xFFULL);
    }
    for (size_t i = 0U; i < ciphertext.size(); ++i) {
        ctWithTag[i] = ciphertext[i];
    }
    for (size_t i = 0U; i < 16U; ++i) {
        ctWithTag[ciphertext.size() + i] = tag[i];
    }
    const size_t total = ciphertext.size() + 16U;
    const bool ok = victorios::crypto::aeadOpen(state.rxKey, nonce, victorios::types::Span<const uint8_t>(nonce, 12U),
        victorios::types::Span<const uint8_t>(ctWithTag, total),
        victorios::types::Span<uint8_t>(plaintext, ciphertext.size()));
    if (ok) {
        state.recvSeq += 1ULL;
    } else {
        victorios::crypto::ChaCha20Block::wipeSecret(plaintext, ciphertext.size());
    }
    return ok;
}

} // namespace victorios::tls
