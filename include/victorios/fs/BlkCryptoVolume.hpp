#pragma once

#include "victorios/crypto/Aes256Gcm.hpp"
#include "victorios/crypto/Blake3SipHash.hpp"
#include "victorios/mm/Zeroize.hpp"
#include "victorios/types/Freestanding.hpp"

#include <stddef.h>
#include <stdint.h>

/// @brief Authenticated `XTS-AES-256` sector encryption and keyed `BLAKE3` tags for block storage.
namespace victorios::fs {

/// @brief Standard persistent storage sector size in bytes (`512 B` = `32` `AES` blocks).
/// @satisfies VICTORIOS-BLK-002-01
inline constexpr size_t kBlkCryptoSectorBytes = 512U;

/// @brief `AES` cipher block size in bytes.
/// @satisfies VICTORIOS-BLK-002-01
inline constexpr size_t kBlkAesBlockBytes = 16U;

/// @brief `BLAKE3` keyed sector authentication tag size in bytes.
/// @satisfies VICTORIOS-BLK-002-01
inline constexpr size_t kBlkMerkleTagBytes = 32U;

/// @brief Non-copyable volume key slot holding distinct `XTS` keys, Merkle key, and generation counter.
/// @satisfies VICTORIOS-BLK-002-01
struct VolumeKeySlot {
    /// @brief Primary `AES`-256 data-encryption key (`K1`).
    uint8_t dataKey[32] {};
    /// @brief Secondary `AES`-256 tweak-encryption key (`K2`).
    uint8_t tweakKey[32] {};
    /// @brief Keyed `BLAKE3` sector integrity key.
    uint8_t merkleKey[32] {};
    /// @brief Monotonic volume generation bound into sector Merkle tags.
    uint64_t generation { 0ULL };
    /// @brief True while active unsealed key material resides in this slot.
    bool active { false };

    /// @brief Default-construct an inactive zeroised volume key slot.
    constexpr VolumeKeySlot() noexcept = default;
    /// @brief Destroy the slot and zeroise all key bytes.
    ~VolumeKeySlot() noexcept
    {
        clear();
    }
    /// @brief Deleted copy constructor preventing accidental secret duplication.
    VolumeKeySlot(const VolumeKeySlot&) = delete;
    /// @brief Deleted copy assignment preventing accidental secret duplication.
    VolumeKeySlot& operator=(const VolumeKeySlot&) = delete;
    /// @brief Deleted move constructor preserving single-owner zeroisation.
    VolumeKeySlot(VolumeKeySlot&&) = delete;
    /// @brief Deleted move assignment preserving single-owner zeroisation.
    VolumeKeySlot& operator=(VolumeKeySlot&&) = delete;

    /// @brief Return true when a 32-byte key contains at least one non-zero byte.
    /// @param key Candidate 32-byte key array.
    /// @return True if key is non-zero.
    static bool isNonZeroKey(const uint8_t key[32]) noexcept
    {
        unsigned int acc = 0U;
        for (size_t i = 0U; i < 32U; ++i) {
            acc |= static_cast<unsigned int>(key[i]);
        }
        return acc != 0U;
    }

    /// @brief Zeroise all secret keys, reset generation, and deactivate the slot.
    void clear() noexcept
    {
        victorios::mm::zeroizeBytes(dataKey, sizeof(dataKey));
        victorios::mm::zeroizeBytes(tweakKey, sizeof(tweakKey));
        victorios::mm::zeroizeBytes(merkleKey, sizeof(merkleKey));
        generation = 0ULL;
        active     = false;
    }

    /// @brief Advance the monotonic volume generation counter for rollback protection.
    /// @param nextGen Proposed generation (`>= generation`).
    /// @return True when active and generation moved monotonically forward or stayed equal.
    bool advanceGeneration(uint64_t nextGen) noexcept
    {
        if (!active || (nextGen < generation)) {
            return false;
        }
        generation = nextGen;
        return true;
    }

    /// @brief Populate the slot rejecting null, all-zero, or equal `XTS` key pairs (`K1 == K2`).
    /// @param k1 32-byte data-encryption key.
    /// @param k2 32-byte tweak-encryption key (must differ from `k1`).
    /// @param mk 32-byte keyed `BLAKE3` authentication key.
    /// @return True when keys are non-zero, `K1 != K2`, and the slot becomes active.
    bool load(const uint8_t k1[32], const uint8_t k2[32], const uint8_t mk[32]) noexcept
    {
        if ((k1 == nullptr) || (k2 == nullptr) || (mk == nullptr)) {
            return false;
        }
        if (!isNonZeroKey(k1) || !isNonZeroKey(k2) || !isNonZeroKey(mk) || victorios::crypto::ctEqual(k1, k2, 32U)) {
            clear();
            return false;
        }
        for (size_t i = 0U; i < 32U; ++i) {
            dataKey[i]   = k1[i];
            tweakKey[i]  = k2[i];
            merkleKey[i] = mk[i];
        }
        generation = 0ULL;
        active     = true;
        return true;
    }
};

/// @brief Internal table-free inverse `AES`-256 block cipher and `GF(2^128)` `XTS` tweak helpers.
/// @satisfies VICTORIOS-BLK-002-01
struct XtsOps {
    /// @brief Compute the multiplicative inverse in `GF(2^8)` modulo `0x11B` in constant time.
    /// @param input Input byte.
    /// @return Multiplicative inverse byte (`0` maps to `0`).
    static constexpr uint8_t gf256Inv(uint8_t input) noexcept
    {
        uint8_t x = victorios::crypto::Aes256Key::gf256Mul(input, input);
        uint8_t r = x;
        for (size_t i = 0U; i < 6U; ++i) {
            x = victorios::crypto::Aes256Key::gf256Mul(x, x);
            r = victorios::crypto::Aes256Key::gf256Mul(r, x);
        }
        return r;
    }

    /// @brief Rotate-and-xor helper for `AES` inverse `S`-box evaluation.
    /// @param val Input byte.
    /// @param shift Left rotation count in `[1, 7]`.
    /// @return Rotated byte.
    static constexpr uint8_t rotl8(uint8_t val, unsigned int shift) noexcept
    {
        const unsigned int u = static_cast<unsigned int>(val);
        return static_cast<uint8_t>(((u << shift) | (u >> (8U - shift))) & 0xFFU);
    }

    /// @brief Return the bitwise `XOR` of two bytes without signed promotion.
    /// @param lhs First byte.
    /// @param rhs Second byte.
    /// @return `lhs ^ rhs`.
    static constexpr uint8_t xor8(uint8_t lhs, uint8_t rhs) noexcept
    {
        return static_cast<uint8_t>(static_cast<unsigned int>(lhs) ^ static_cast<unsigned int>(rhs));
    }

    /// @brief Compute the `AES` inverse `S`-box value via constant-time `GF(2^8)` arithmetic.
    /// @param x Input byte.
    /// @return Inverse substituted byte.
    static uint8_t aesInvSbox(uint8_t x) noexcept
    {
        const uint8_t y = xor8(xor8(rotl8(x, 1U), rotl8(x, 3U)), xor8(rotl8(x, 6U), 0x05U));
        return gf256Inv(y);
    }

    /// @brief Apply inverse `ShiftRows` to a 16-byte `AES` state block.
    /// @param s Mutable 16-byte state block.
    static void invShiftRows(uint8_t s[16]) noexcept
    {
        uint8_t t = s[13];
        s[13]     = s[9];
        s[9]      = s[5];
        s[5]      = s[1];
        s[1]      = t;
        t         = s[2];
        s[2]      = s[10];
        s[10]     = t;
        t         = s[6];
        s[6]      = s[14];
        s[14]     = t;
        t         = s[3];
        s[3]      = s[7];
        s[7]      = s[11];
        s[11]     = s[15];
        s[15]     = t;
    }

    /// @brief Apply inverse `MixColumns` to a 16-byte `AES` state block.
    /// @param s Mutable 16-byte state block.
    static void invMixColumns(uint8_t s[16]) noexcept
    {
        for (size_t c = 0U; c < 4U; ++c) {
            const size_t i  = c * 4U;
            const uint8_t a = s[i];
            const uint8_t b = s[i + 1U];
            const uint8_t d = s[i + 2U];
            const uint8_t e = s[i + 3U];
            s[i]            = xor8(xor8(victorios::crypto::Aes256Key::gf256Mul(a, 0x0EU),
                                       victorios::crypto::Aes256Key::gf256Mul(b, 0x0BU)),
                xor8(victorios::crypto::Aes256Key::gf256Mul(d, 0x0DU),
                    victorios::crypto::Aes256Key::gf256Mul(e, 0x09U)));
            s[i + 1U]       = xor8(xor8(victorios::crypto::Aes256Key::gf256Mul(a, 0x09U),
                                       victorios::crypto::Aes256Key::gf256Mul(b, 0x0EU)),
                xor8(victorios::crypto::Aes256Key::gf256Mul(d, 0x0BU),
                    victorios::crypto::Aes256Key::gf256Mul(e, 0x0DU)));
            s[i + 2U]       = xor8(xor8(victorios::crypto::Aes256Key::gf256Mul(a, 0x0DU),
                                       victorios::crypto::Aes256Key::gf256Mul(b, 0x09U)),
                xor8(victorios::crypto::Aes256Key::gf256Mul(d, 0x0EU),
                    victorios::crypto::Aes256Key::gf256Mul(e, 0x0BU)));
            s[i + 3U]       = xor8(xor8(victorios::crypto::Aes256Key::gf256Mul(a, 0x0BU),
                                       victorios::crypto::Aes256Key::gf256Mul(d, 0x09U)),
                xor8(victorios::crypto::Aes256Key::gf256Mul(b, 0x0DU),
                    victorios::crypto::Aes256Key::gf256Mul(e, 0x0EU)));
        }
    }

    /// @brief Decrypt one 16-byte block using constant-time table-free `AES`-256.
    /// @param sched Expanded `AES`-256 key schedule.
    /// @param in Input ciphertext block.
    /// @param out Output plaintext block.
    static void aesDecryptBlock(
        const victorios::crypto::Aes256Key& sched, const uint8_t in[16], uint8_t out[16]) noexcept
    {
        uint8_t s[16] {};
        for (size_t i = 0U; i < 16U; ++i) {
            s[i] = xor8(in[i], sched.roundKeys[224U + i]);
        }
        for (size_t r = 13U; r >= 1U; --r) {
            invShiftRows(s);
            for (size_t i = 0U; i < 16U; ++i) {
                s[i] = aesInvSbox(s[i]);
            }
            for (size_t i = 0U; i < 16U; ++i) {
                s[i] = xor8(s[i], sched.roundKeys[(r * 16U) + i]);
            }
            invMixColumns(s);
        }
        invShiftRows(s);
        for (size_t i = 0U; i < 16U; ++i) {
            out[i] = xor8(aesInvSbox(s[i]), sched.roundKeys[i]);
        }
        victorios::mm::zeroizeBytes(s, sizeof(s));
    }

    /// @brief Multiply a 16-byte little-endian `XTS` tweak by `x` in `GF(2^128)`.
    /// @param tweak Mutable 16-byte tweak block.
    static void gfMulX(uint8_t tweak[16]) noexcept
    {
        unsigned int carry = 0U;
        for (size_t i = 0U; i < 16U; ++i) {
            const unsigned int val       = static_cast<unsigned int>(tweak[i]);
            const unsigned int nextCarry = (val >> 7U) & 1U;
            tweak[i]                     = static_cast<uint8_t>(((val << 1U) | carry) & 0xFFU);
            carry                        = nextCarry;
        }
        tweak[0] = xor8(tweak[0], static_cast<uint8_t>(0x87U * carry));
    }

    /// @brief Initialise the encrypted `IEEE 1619` tweak block from `lba`.
    /// @param slot Active volume key slot.
    /// @param lba 64-bit sector logical block address.
    /// @param tweakOut Output 16-byte encrypted tweak block.
    static void initEncryptedTweak(const VolumeKeySlot& slot, uint64_t lba, uint8_t tweakOut[16]) noexcept
    {
        uint8_t raw[16] {};
        for (size_t b = 0U; b < 8U; ++b) {
            raw[b] = static_cast<uint8_t>((lba >> (b * 8U)) & 0xFFU);
        }
        victorios::crypto::Aes256Key k2Sched;
        k2Sched.init(slot.tweakKey);
        victorios::crypto::AesGcmOps::aesEncryptDispatch(k2Sched, raw, tweakOut);
        victorios::mm::zeroizeBytes(raw, sizeof(raw));
    }
};

/// @brief Zeroise all active keys inside `slot` and mark it inactive.
/// @param slot Volume key slot to wipe.
/// @satisfies VICTORIOS-BLK-002-01
inline void zeroiseVolumeKey(VolumeKeySlot& slot) noexcept
{
    slot.clear();
}

/// @brief Compute a 32-byte keyed `BLAKE3` tag binding `lba`, `slot.generation`, and `sectorBytes`.
/// @param slot Active volume key slot providing `merkleKey` and `generation`.
/// @param lba 64-bit sector logical block address.
/// @param sectorBytes 512-byte encrypted sector buffer.
/// @param tagOut Output 32-byte authentication tag.
/// @return True when `slot` is active and inputs are valid.
/// @satisfies VICTORIOS-BLK-002-01
inline bool computeSectorMerkleTag(const VolumeKeySlot& slot, uint64_t lba,
    const uint8_t sectorBytes[kBlkCryptoSectorBytes], uint8_t tagOut[kBlkMerkleTagBytes]) noexcept
{
    if (!slot.active || (sectorBytes == nullptr) || (tagOut == nullptr)) {
        return false;
    }
    uint8_t meta[16] {};
    for (size_t b = 0U; b < 8U; ++b) {
        meta[b]      = static_cast<uint8_t>((lba >> (b * 8U)) & 0xFFU);
        meta[8U + b] = static_cast<uint8_t>((slot.generation >> (b * 8U)) & 0xFFU);
    }
    victorios::crypto::Blake3Hasher hasher;
    hasher.initKeyed(slot.merkleKey);
    hasher.update(victorios::types::Span<const uint8_t>(meta, sizeof(meta)));
    hasher.update(victorios::types::Span<const uint8_t>(sectorBytes, kBlkCryptoSectorBytes));
    hasher.finalize(tagOut);
    hasher.clear();
    return true;
}

/// @brief Encrypt one 512-byte sector using `IEEE 1619` `XTS-AES-256`.
/// @param slot Active volume key slot.
/// @param lba 64-bit sector logical block address.
/// @param plain Input 512-byte plaintext sector.
/// @param cipher Output 512-byte ciphertext sector.
/// @return True when `slot` is active and encryption completed.
/// @satisfies VICTORIOS-BLK-002-01
inline bool xtsEncryptSector(const VolumeKeySlot& slot, uint64_t lba, const uint8_t plain[kBlkCryptoSectorBytes],
    uint8_t cipher[kBlkCryptoSectorBytes]) noexcept
{
    if (!slot.active || (plain == nullptr) || (cipher == nullptr)) {
        return false;
    }
    victorios::crypto::Aes256Key k1Sched;
    k1Sched.init(slot.dataKey);
    uint8_t tweak[16] {};
    XtsOps::initEncryptedTweak(slot, lba, tweak);
    uint8_t tmp[16] {};
    for (size_t off = 0U; off < kBlkCryptoSectorBytes; off += kBlkAesBlockBytes) {
        for (size_t i = 0U; i < 16U; ++i) {
            tmp[i] = XtsOps::xor8(plain[off + i], tweak[i]);
        }
        victorios::crypto::AesGcmOps::aesEncryptDispatch(k1Sched, tmp, cipher + off);
        for (size_t i = 0U; i < 16U; ++i) {
            cipher[off + i] = XtsOps::xor8(cipher[off + i], tweak[i]);
        }
        XtsOps::gfMulX(tweak);
    }
    victorios::mm::zeroizeBytes(tweak, sizeof(tweak));
    victorios::mm::zeroizeBytes(tmp, sizeof(tmp));
    return true;
}

/// @brief Decrypt one 512-byte sector using `IEEE 1619` `XTS-AES-256`.
/// @param slot Active volume key slot.
/// @param lba 64-bit sector logical block address.
/// @param cipher Input 512-byte ciphertext sector.
/// @param plain Output 512-byte plaintext sector.
/// @return True when `slot` is active and decryption completed.
/// @satisfies VICTORIOS-BLK-002-01
inline bool xtsDecryptSector(const VolumeKeySlot& slot, uint64_t lba, const uint8_t cipher[kBlkCryptoSectorBytes],
    uint8_t plain[kBlkCryptoSectorBytes]) noexcept
{
    if (!slot.active || (cipher == nullptr) || (plain == nullptr)) {
        return false;
    }
    victorios::crypto::Aes256Key k1Sched;
    k1Sched.init(slot.dataKey);
    uint8_t tweak[16] {};
    XtsOps::initEncryptedTweak(slot, lba, tweak);
    uint8_t tmp[16] {};
    for (size_t off = 0U; off < kBlkCryptoSectorBytes; off += kBlkAesBlockBytes) {
        for (size_t i = 0U; i < 16U; ++i) {
            tmp[i] = XtsOps::xor8(cipher[off + i], tweak[i]);
        }
        XtsOps::aesDecryptBlock(k1Sched, tmp, plain + off);
        for (size_t i = 0U; i < 16U; ++i) {
            plain[off + i] = XtsOps::xor8(plain[off + i], tweak[i]);
        }
        XtsOps::gfMulX(tweak);
    }
    victorios::mm::zeroizeBytes(tweak, sizeof(tweak));
    victorios::mm::zeroizeBytes(tmp, sizeof(tmp));
    return true;
}

/// @brief Verify the keyed `BLAKE3` Merkle tag of an encrypted sector in constant time.
/// @param slot Active volume key slot.
/// @param lba 64-bit sector logical block address.
/// @param sectorBytes Encrypted 512-byte sector buffer.
/// @param expectedTag Expected 32-byte authentication tag.
/// @return True only when the slot is active and tags match identically.
/// @satisfies VICTORIOS-BLK-002-01
inline bool verifySectorMerkleTag(const VolumeKeySlot& slot, uint64_t lba,
    const uint8_t sectorBytes[kBlkCryptoSectorBytes], const uint8_t expectedTag[kBlkMerkleTagBytes]) noexcept
{
    if (!slot.active || (sectorBytes == nullptr) || (expectedTag == nullptr)) {
        return false;
    }
    uint8_t actual[kBlkMerkleTagBytes] {};
    if (!computeSectorMerkleTag(slot, lba, sectorBytes, actual)) {
        return false;
    }
    const bool ok = victorios::crypto::ctEqual(actual, expectedTag, kBlkMerkleTagBytes);
    victorios::mm::zeroizeBytes(actual, sizeof(actual));
    return ok;
}

/// @brief Encrypt one 512-byte sector and emit its generation-bound `BLAKE3` authentication tag.
/// @param slot Active volume key slot.
/// @param lba 64-bit sector logical block address.
/// @param plain Input 512-byte plaintext sector.
/// @param cipher Output 512-byte ciphertext sector.
/// @param tagOut Output 32-byte authentication tag.
/// @return True when encryption and tagging both succeeded.
/// @satisfies VICTORIOS-BLK-002-03
inline bool xtsEncryptAndTagSector(const VolumeKeySlot& slot, uint64_t lba, const uint8_t plain[kBlkCryptoSectorBytes],
    uint8_t cipher[kBlkCryptoSectorBytes], uint8_t tagOut[kBlkMerkleTagBytes]) noexcept
{
    if (!xtsEncryptSector(slot, lba, plain, cipher)) {
        return false;
    }
    if (!computeSectorMerkleTag(slot, lba, cipher, tagOut)) {
        victorios::mm::zeroizeBytes(cipher, kBlkCryptoSectorBytes);
        return false;
    }
    return true;
}

/// @brief Authenticate a sector's generation-bound Merkle tag before decrypting into `plainOut`.
/// @param slot Active volume key slot.
/// @param lba 64-bit sector logical block address.
/// @param cipher Input 512-byte ciphertext sector.
/// @param expectedTag Expected 32-byte authentication tag.
/// @param plainOut Output 512-byte plaintext sector (zeroised on authentication failure).
/// @return True only when tag verification passed and decryption completed.
/// @satisfies VICTORIOS-BLK-002-03
inline bool xtsVerifyAndDecryptSector(const VolumeKeySlot& slot, uint64_t lba,
    const uint8_t cipher[kBlkCryptoSectorBytes], const uint8_t expectedTag[kBlkMerkleTagBytes],
    uint8_t plainOut[kBlkCryptoSectorBytes]) noexcept
{
    if (plainOut == nullptr) {
        return false;
    }
    if (!verifySectorMerkleTag(slot, lba, cipher, expectedTag)) {
        victorios::mm::zeroizeBytes(plainOut, kBlkCryptoSectorBytes);
        return false;
    }
    return xtsDecryptSector(slot, lba, cipher, plainOut);
}

} // namespace victorios::fs
