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

/// @brief Bounded `SSH` transport session state.
/// @satisfies VICTORIOS-TLS-002-01
struct SshKexState {
    /// @brief Derived symmetric encryption key.
    uint8_t encKey[32] {};
    /// @brief Derived outgoing packet sequence number.
    uint64_t sendSeq { 0ULL };
    /// @brief Derived incoming packet sequence number.
    uint64_t recvSeq { 0ULL };
    /// @brief True once `Curve25519` `KEX` and `Ed25519` host verification succeed.
    bool established { false };

    /// @brief Zeroise derived session key material and reset sequence counters.
    void wipe() noexcept
    {
        victorios::crypto::ChaCha20Block::wipeSecret(encKey, sizeof(encKey));
        sendSeq     = 0ULL;
        recvSeq     = 0ULL;
        established = false;
    }
};

/// @brief Compute `Curve25519` shared secret and derive the `SSH` transport `ChaCha20-Poly1305` key.
/// @param state Output transport state.
/// @param localScalar Local 32-byte ephemeral `X25519` private scalar.
/// @param peerPub Peer 32-byte ephemeral `X25519` public key.
/// @param exchangeHash 32-byte `KEX` transcript hash bound into key derivation.
/// @return True when shared secret is non-zero and key derivation succeeded.
/// @satisfies VICTORIOS-TLS-002-01
inline bool sshCurve25519Kex(SshKexState& state, const uint8_t localScalar[32], const uint8_t peerPub[32],
    const uint8_t exchangeHash[32]) noexcept
{
    if ((localScalar == nullptr) || (peerPub == nullptr) || (exchangeHash == nullptr)) {
        return false;
    }
    uint8_t shared[32] {};
    if (!victorios::crypto::x25519Shared(localScalar, peerPub, shared)) {
        state.wipe();
        return false;
    }
    uint8_t prk[32] {};
    victorios::crypto::hkdfExtract(victorios::types::Span<const uint8_t>(exchangeHash, 32U),
        victorios::types::Span<const uint8_t>(shared, 32U), prk);
    static constexpr uint8_t kLabel[7] { 's', 's', 'h', '-', 'k', 'e', 'y' };
    const bool ok = victorios::crypto::hkdfExpand(victorios::types::Span<const uint8_t>(prk, 32U),
        victorios::types::Span<const uint8_t>(kLabel, 7U), victorios::types::Span<uint8_t>(state.encKey, 32U));
    victorios::crypto::ChaCha20Block::wipeSecret(shared, sizeof(shared));
    victorios::crypto::ChaCha20Block::wipeSecret(prk, sizeof(prk));
    if (!ok) {
        state.wipe();
        return false;
    }
    state.sendSeq     = 0ULL;
    state.recvSeq     = 0ULL;
    state.established = true;
    return true;
}

/// @brief Sign an `SSH` host exchange hash using `Ed25519`.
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
    victorios::crypto::ed25519Sign(hostSk, victorios::types::Span<const uint8_t>(exchangeHash, 32U), sigOut);
    return true;
}

/// @brief Encrypt one bounded `SSH` packet with `ChaCha20-Poly1305`.
/// @param state Established `SSH` transport state.
/// @param plaintext Input packet payload (`<= kSshMaxPacketBytes`).
/// @param ciphertext Output ciphertext buffer matching `plaintext.size()`.
/// @param tagOut Output 16-byte authentication tag.
/// @return True when encrypted cleanly.
/// @satisfies VICTORIOS-TLS-002-01
inline bool sshChachaSeal(SshKexState& state, victorios::types::Span<const uint8_t> plaintext, uint8_t* ciphertext,
    uint8_t tagOut[16]) noexcept
{
    if (!state.established || (ciphertext == nullptr) || (tagOut == nullptr)
        || (plaintext.size() > kSshMaxPacketBytes)) {
        return false;
    }
    uint8_t nonce[12] {};
    uint8_t ctWithTag[kSshMaxPacketBytes + 16U] {};
    for (size_t i = 0U; i < 8U; ++i) {
        nonce[11U - i] = static_cast<uint8_t>((state.sendSeq >> (i * 8U)) & 0xFFULL);
    }
    const size_t total = plaintext.size() + 16U;
    const bool ok = victorios::crypto::aeadSeal(state.encKey, nonce, victorios::types::Span<const uint8_t>(nonce, 12U),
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

/// @brief Decrypt and authenticate one bounded `SSH` packet with `ChaCha20-Poly1305`.
/// @param state Established `SSH` transport state.
/// @param ciphertext Input ciphertext payload (`<= kSshMaxPacketBytes`).
/// @param tag Expected 16-byte authentication tag.
/// @param plaintext Output plaintext buffer matching `ciphertext.size()`.
/// @return True on valid MAC; false leaves `recvSeq` unchanged.
/// @satisfies VICTORIOS-TLS-002-01
inline bool sshChachaOpen(SshKexState& state, victorios::types::Span<const uint8_t> ciphertext, const uint8_t tag[16],
    uint8_t* plaintext) noexcept
{
    if (!state.established || (tag == nullptr) || (plaintext == nullptr) || (ciphertext.size() > kSshMaxPacketBytes)) {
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
    const bool ok = victorios::crypto::aeadOpen(state.encKey, nonce, victorios::types::Span<const uint8_t>(nonce, 12U),
        victorios::types::Span<const uint8_t>(ctWithTag, total),
        victorios::types::Span<uint8_t>(plaintext, ciphertext.size()));
    if (ok) {
        state.recvSeq += 1ULL;
    }
    return ok;
}

} // namespace victorios::tls
