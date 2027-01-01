#pragma once

#include "victorios/arch/AesNiHw.hpp"
#include "victorios/crypto/ChaChaPoly1305.hpp"
#include "victorios/types/Freestanding.hpp"

#include <stddef.h>
#include <stdint.h>

namespace victorios::crypto {

/// @brief Byte size of an `AES`-256 key.
inline constexpr size_t kAes256KeyBytes = 32U;
/// @brief Byte size of a standard `GCM` initialisation vector (`IV`).
inline constexpr size_t kAesGcmIvBytes = 12U;
/// @brief Byte size of one `AES` block and `GCM` tag.
inline constexpr size_t kAesGcmTagBytes = 16U;

/// @brief Constant-time `AES`-256 round-key schedule with table-free S-box expansion.
/// @satisfies VICTORIOS-CRYPTO-001-02
struct Aes256Key {
    /// @brief Expanded round keys (15 round keys of 16 bytes).
    uint8_t roundKeys[240] {};

    /// @brief Default constructor leaving schedule zeroed.
    constexpr Aes256Key() noexcept = default;

    /// @brief Zero expanded round keys when leaving scope.
    ~Aes256Key() noexcept
    {
        ChaCha20Block::wipeSecret(roundKeys, sizeof(roundKeys));
    }

    /// @brief Deleted copy constructor preventing duplication of round keys.
    Aes256Key(const Aes256Key&) = delete;
    /// @brief Deleted copy assignment preventing duplication of round keys.
    Aes256Key& operator=(const Aes256Key&) = delete;
    /// @brief Deleted move constructor preventing accidental transfer of round keys.
    Aes256Key(Aes256Key&&) = delete;
    /// @brief Deleted move assignment preventing accidental transfer of round keys.
    Aes256Key& operator=(Aes256Key&&) = delete;

    /// @brief Compute the `FIPS` 197 `AES` S-box in constant time via Galois field inversion.
    /// @param input Input byte.
    /// @return Substituted byte with zero lookup tables and zero branches.
    static constexpr uint8_t sboxBitsliced(uint8_t input) noexcept
    {
        uint8_t x = input;
        x         = gf256Mul(x, x);
        uint8_t r = x;
        for (size_t i = 0U; i < 6U; ++i) {
            x = gf256Mul(x, x);
            r = gf256Mul(r, x);
        }
        return affineTransform(r);
    }

    /// @brief Expand a 32-byte `AES`-256 key using table-free constant-time S-box evaluation.
    /// @param key Input 32-byte key.
    void init(const uint8_t key[kAes256KeyBytes]) noexcept
    {
        for (size_t i = 0U; i < kAes256KeyBytes; ++i)
            roundKeys[i] = key[i];
        uint8_t rcon = 0x01U;
        for (size_t i = 32U; i < 240U; i += 4U) {
            uint8_t temp[4] { roundKeys[i - 4U], roundKeys[i - 3U], roundKeys[i - 2U], roundKeys[i - 1U] };
            const size_t mod32 = i & 31U;
            if (mod32 == 0U) {
                const uint8_t t = temp[0];
                temp[0]         = static_cast<uint8_t>(
                    static_cast<unsigned int>(sboxBitsliced(temp[1])) ^ static_cast<unsigned int>(rcon));
                temp[1] = sboxBitsliced(temp[2]);
                temp[2] = sboxBitsliced(temp[3]);
                temp[3] = sboxBitsliced(t);
                rcon    = gf256Xtime(rcon);
            } else if (mod32 == 16U) {
                for (size_t j = 0U; j < 4U; ++j)
                    temp[j] = sboxBitsliced(temp[j]);
            } else {
                // Plain copy for intermediate `AES`-256 words.
            }
            for (size_t j = 0U; j < 4U; ++j)
                roundKeys[i + j] = static_cast<uint8_t>(
                    static_cast<unsigned int>(roundKeys[i - 32U + j]) ^ static_cast<unsigned int>(temp[j]));
        }
    }

    /// @brief Multiply a byte by `x` modulo `0x11B` in constant time.
    /// @param a Input byte in `GF(2^8)`.
    /// @return Product `x * a mod 0x11B`.
    VICTORIOS_ALLOW_UNSIGNED_WRAP
    static constexpr uint8_t gf256Xtime(uint8_t a) noexcept
    {
        const unsigned int ua   = static_cast<unsigned int>(a);
        const unsigned int mask = 0U - ((ua >> 7U) & 1U);
        return static_cast<uint8_t>(((ua << 1U) ^ (mask & 0x1BU)) & 0xFFU);
    }

    /// @brief Multiply two bytes in `GF(2^8)` modulo `0x11B` using branchless peasant multiplication.
    /// @param a First operand.
    /// @param b Second operand.
    /// @return Product in `GF(2^8)`.
    VICTORIOS_ALLOW_UNSIGNED_WRAP
    static constexpr uint8_t gf256Mul(uint8_t a, uint8_t b) noexcept
    {
        unsigned int p  = 0U;
        unsigned int aa = static_cast<unsigned int>(a);
        unsigned int bb = static_cast<unsigned int>(b);
        for (size_t i = 0U; i < 8U; ++i) {
            const unsigned int mask = 0U - (bb & 1U);
            p ^= aa & mask;
            const unsigned int hi = 0U - ((aa >> 7U) & 1U);
            aa                    = ((aa << 1U) ^ (hi & 0x1BU)) & 0xFFU;
            bb >>= 1U;
        }
        return static_cast<uint8_t>(p);
    }

private:
    /// @brief Rotate an 8-bit integer left by `bits` positions.
    /// @param v Input byte.
    /// @param bits Rotation count in `[1, 7]`.
    /// @return Rotated byte.
    static constexpr uint8_t rotl8(uint8_t v, uint8_t bits) noexcept
    {
        const unsigned int uv = static_cast<unsigned int>(v);
        const unsigned int ub = static_cast<unsigned int>(bits);
        return static_cast<uint8_t>(((uv << ub) | (uv >> (8U - ub))) & 0xFFU);
    }

    /// @brief Apply the `FIPS` 197 affine transformation over `GF(2)`.
    /// @param x Multiplicative inverse byte (or zero for input zero).
    /// @return Final S-box output byte.
    static constexpr uint8_t affineTransform(uint8_t x) noexcept
    {
        const unsigned int r = static_cast<unsigned int>(x) ^ static_cast<unsigned int>(rotl8(x, 1U))
            ^ static_cast<unsigned int>(rotl8(x, 2U)) ^ static_cast<unsigned int>(rotl8(x, 3U))
            ^ static_cast<unsigned int>(rotl8(x, 4U)) ^ 0x63U;
        return static_cast<uint8_t>(r & 0xFFU);
    }
};

/// @brief Report whether hardware `AES`-`NI` and `PCLMULQDQ` acceleration is available.
/// @return True when hardware instructions can execute `AES` block encryption.
/// @satisfies VICTORIOS-CRYPTO-001-02
inline bool hasHardwareAesNi() noexcept
{
    return victorios::arch::AesNiHw::hasAesNiAndPclmul();
}

/// @brief Encrypt one 16-byte `AES`-256 block using pure constant-time software arithmetic.
/// @param key Expanded `AES`-256 key schedule.
/// @param in Plaintext 16-byte block.
/// @param out Ciphertext 16-byte block.
/// @satisfies VICTORIOS-CRYPTO-001-02
inline void aesEncryptBlockBitsliced(const Aes256Key& key, const uint8_t in[16], uint8_t out[16]) noexcept
{
    uint8_t s[16] {};
    for (size_t i = 0U; i < 16U; ++i)
        s[i] = static_cast<uint8_t>(static_cast<unsigned int>(in[i]) ^ static_cast<unsigned int>(key.roundKeys[i]));
    for (size_t round = 1U; round <= 14U; ++round) {
        for (size_t i = 0U; i < 16U; ++i)
            s[i] = Aes256Key::sboxBitsliced(s[i]);
        uint8_t t[16] { s[0], s[5], s[10], s[15], s[4], s[9], s[14], s[3], s[8], s[13], s[2], s[7], s[12], s[1], s[6],
            s[11] };
        if (round < 14U) {
            for (size_t c = 0U; c < 16U; c += 4U) {
                const unsigned int a0 = static_cast<unsigned int>(t[c]);
                const unsigned int a1 = static_cast<unsigned int>(t[c + 1U]);
                const unsigned int a2 = static_cast<unsigned int>(t[c + 2U]);
                const unsigned int a3 = static_cast<unsigned int>(t[c + 3U]);
                const unsigned int xr = a0 ^ a1 ^ a2 ^ a3;
                t[c]                  = static_cast<uint8_t>(
                    a0 ^ xr ^ static_cast<unsigned int>(Aes256Key::gf256Xtime(static_cast<uint8_t>(a0 ^ a1))));
                t[c + 1U] = static_cast<uint8_t>(
                    a1 ^ xr ^ static_cast<unsigned int>(Aes256Key::gf256Xtime(static_cast<uint8_t>(a1 ^ a2))));
                t[c + 2U] = static_cast<uint8_t>(
                    a2 ^ xr ^ static_cast<unsigned int>(Aes256Key::gf256Xtime(static_cast<uint8_t>(a2 ^ a3))));
                t[c + 3U] = static_cast<uint8_t>(
                    a3 ^ xr ^ static_cast<unsigned int>(Aes256Key::gf256Xtime(static_cast<uint8_t>(a3 ^ a0))));
            }
        }
        const size_t rk = round * 16U;
        for (size_t i = 0U; i < 16U; ++i)
            s[i] = static_cast<uint8_t>(
                static_cast<unsigned int>(t[i]) ^ static_cast<unsigned int>(key.roundKeys[rk + i]));
        ChaCha20Block::wipeSecret(t, sizeof(t));
    }
    for (size_t i = 0U; i < 16U; ++i)
        out[i] = s[i];
    ChaCha20Block::wipeSecret(s, sizeof(s));
}

/// @brief Internal constant-time helpers for `AES`-256-`GCM` and `GHASH`.
/// @satisfies VICTORIOS-CRYPTO-001-02
struct AesGcmOps {
    /// @brief Maximum plaintext byte length permitted by `NIST` `SP` 800-38D (`2^36 - 32`).
    static constexpr uint64_t kMaxPlaintextBytes = 0xFFFFFFFE0ULL;
    /// @brief Maximum additional authenticated data byte length (`2^61 - 1`).
    static constexpr uint64_t kMaxAadBytes = 0x1FFFFFFFFFFFFFFFULL;

    /// @brief Load a big-endian 64-bit word from eight bytes.
    /// @param p Source pointer.
    /// @return Decoded 64-bit word.
    static uint64_t gcmLoadBe64(const uint8_t* p) noexcept
    {
        return (static_cast<uint64_t>(p[0]) << 56U) | (static_cast<uint64_t>(p[1]) << 48U)
            | (static_cast<uint64_t>(p[2]) << 40U) | (static_cast<uint64_t>(p[3]) << 32U)
            | (static_cast<uint64_t>(p[4]) << 24U) | (static_cast<uint64_t>(p[5]) << 16U)
            | (static_cast<uint64_t>(p[6]) << 8U) | static_cast<uint64_t>(p[7]);
    }

    /// @brief Store a big-endian 64-bit word to eight bytes.
    /// @param p Destination pointer.
    /// @param v Word value.
    static void gcmStoreBe64(uint8_t* p, uint64_t v) noexcept
    {
        for (size_t i = 0U; i < 8U; ++i)
            p[i] = static_cast<uint8_t>((v >> (56U - (i * 8U))) & 0xFFULL);
    }

    /// @brief Multiply two elements in `GF(2^128)` modulo `x^128 + x^7 + x^2 + x + 1`.
    /// @param yHi High 64 bits of accumulator updated in place.
    /// @param yLo Low 64 bits of accumulator updated in place.
    /// @param hHi High 64 bits of hash subkey.
    /// @param hLo Low 64 bits of hash subkey.
    // misra-cpp23-exempt: MISRA-M23-020 (constexpr-cpp23) - mutates accumulator words by reference
    VICTORIOS_ALLOW_UNSIGNED_WRAP
    static void gcmMulGf128(uint64_t& yHi, uint64_t& yLo, uint64_t hHi, uint64_t hLo) noexcept
    {
        uint64_t zHi = 0ULL;
        uint64_t zLo = 0ULL;
        uint64_t vHi = hHi;
        uint64_t vLo = hLo;
        for (size_t i = 0U; i < 128U; ++i) {
            const uint64_t word = (i < 64U) ? yHi : yLo;
            const uint64_t bit  = (word >> (63U - (i & 63U))) & 1ULL;
            const uint64_t mask = 0ULL - bit;
            zHi ^= vHi & mask;
            zLo ^= vLo & mask;
            const uint64_t lsbMask = 0ULL - (vLo & 1ULL);
            const uint64_t carry   = (vHi & 1ULL) << 63U;
            vHi                    = (vHi >> 1U) ^ (lsbMask & 0xE100000000000000ULL);
            vLo                    = (vLo >> 1U) | carry;
        }
        yHi = zHi;
        yLo = zLo;
    }

    /// @brief Absorb a byte span into the running `GHASH` accumulator with zero padding.
    /// @param yHi High 64 bits of accumulator.
    /// @param yLo Low 64 bits of accumulator.
    /// @param hHi High 64 bits of hash subkey.
    /// @param hLo Low 64 bits of hash subkey.
    /// @param span Input bytes to absorb.
    // misra-cpp23-exempt: MISRA-M23-020 (constexpr-cpp23) - mutates accumulator words by reference
    static void gcmAbsorbSpan(
        uint64_t& yHi, uint64_t& yLo, uint64_t hHi, uint64_t hLo, victorios::types::Span<const uint8_t> span) noexcept
    {
        for (size_t off = 0U; off < span.size(); off += 16U) {
            uint8_t block[16] {};
            const size_t rem  = span.size() - off;
            const size_t take = rem < 16U ? rem : 16U;
            for (size_t i = 0U; i < take; ++i)
                block[i] = span[off + i];
            yHi ^= gcmLoadBe64(block);
            yLo ^= gcmLoadBe64(block + 8U);
            gcmMulGf128(yHi, yLo, hHi, hLo);
        }
    }

    /// @brief Encrypt one 16-byte block using hardware `AES`-`NI` or software fallback.
    /// @param sched Expanded `AES`-256 key schedule.
    /// @param in Input block.
    /// @param out Output block.
    static void aesEncryptDispatch(const Aes256Key& sched, const uint8_t in[16], uint8_t out[16]) noexcept
    {
        if (!victorios::arch::AesNiHw::encryptBlockHw(sched.roundKeys, in, out))
            aesEncryptBlockBitsliced(sched, in, out);
    }

    /// @brief Apply `AES`-256-`CTR` keystream starting at counter value `2`.
    /// @param sched Expanded `AES`-256 key schedule.
    /// @param iv 12-byte `GCM` initialisation vector.
    /// @param input Input plaintext or ciphertext span.
    /// @param output Output buffer of length equal to `input.size()`.
    static void aesGcmCtrXor(const Aes256Key& sched, const uint8_t iv[kAesGcmIvBytes],
        victorios::types::Span<const uint8_t> input, victorios::types::Span<uint8_t> output) noexcept
    {
        uint8_t counter[16] {};
        for (size_t i = 0U; i < 12U; ++i)
            counter[i] = iv[i];
        uint32_t ctr = 2U;
        uint8_t ks[16] {};
        for (size_t off = 0U; off < input.size(); off += 16U) {
            counter[12] = static_cast<uint8_t>((ctr >> 24U) & 0xFFU);
            counter[13] = static_cast<uint8_t>((ctr >> 16U) & 0xFFU);
            counter[14] = static_cast<uint8_t>((ctr >> 8U) & 0xFFU);
            counter[15] = static_cast<uint8_t>(ctr & 0xFFU);
            ++ctr;
            aesEncryptDispatch(sched, counter, ks);
            const size_t rem  = input.size() - off;
            const size_t take = rem < 16U ? rem : 16U;
            for (size_t i = 0U; i < take; ++i)
                output[off + i] = static_cast<uint8_t>(
                    static_cast<unsigned int>(input[off + i]) ^ static_cast<unsigned int>(ks[i]));
        }
        ChaCha20Block::wipeSecret(ks, sizeof(ks));
    }

    /// @brief Derive `GHASH` subkey `H` and masked initial counter block `J0`.
    /// @param sched Expanded `AES`-256 key schedule.
    /// @param iv 12-byte `GCM` initialisation vector.
    /// @param hOut Output 16-byte hash subkey.
    /// @param j0Out Output 16-byte initial counter encryption.
    static void aesGcmPrepare(
        const Aes256Key& sched, const uint8_t iv[kAesGcmIvBytes], uint8_t hOut[16], uint8_t j0Out[16]) noexcept
    {
        uint8_t zeros[16] {};
        aesEncryptDispatch(sched, zeros, hOut);
        uint8_t j0[16] {};
        for (size_t i = 0U; i < 12U; ++i)
            j0[i] = iv[i];
        j0[15] = 1U;
        aesEncryptDispatch(sched, j0, j0Out);
    }
};

/// @brief Compute constant-time `GHASH` over `aad` and `ct` in `GF(2^128)`.
/// @param h Hash subkey `AES_K(0^128)`.
/// @param aad Additional authenticated data bytes.
/// @param ct Ciphertext bytes.
/// @param out Output 16-byte `GHASH` digest.
/// @satisfies VICTORIOS-CRYPTO-001-02
VICTORIOS_ALLOW_UNSIGNED_WRAP
inline void gcmGhash(const uint8_t h[16], victorios::types::Span<const uint8_t> aad,
    victorios::types::Span<const uint8_t> ct, uint8_t out[16]) noexcept
{
    const uint64_t hHi = AesGcmOps::gcmLoadBe64(h);
    const uint64_t hLo = AesGcmOps::gcmLoadBe64(h + 8U);
    uint64_t yHi       = 0ULL;
    uint64_t yLo       = 0ULL;
    AesGcmOps::gcmAbsorbSpan(yHi, yLo, hHi, hLo, aad);
    AesGcmOps::gcmAbsorbSpan(yHi, yLo, hHi, hLo, ct);
    yHi ^= static_cast<uint64_t>(aad.size()) * 8ULL;
    yLo ^= static_cast<uint64_t>(ct.size()) * 8ULL;
    AesGcmOps::gcmMulGf128(yHi, yLo, hHi, hLo);
    AesGcmOps::gcmStoreBe64(out, yHi);
    AesGcmOps::gcmStoreBe64(out + 8U, yLo);
}

/// @brief Encrypt and authenticate with `AES`-256-`GCM` (`NIST` `SP` 800-38D).
/// @param key 32-byte secret key.
/// @param iv 12-byte unique initialisation vector.
/// @param aad Additional authenticated data bytes.
/// @param plaintext Input plaintext bytes.
/// @param ctWithTag Output buffer sized `plaintext.size() + 16`.
/// @return True on success, or false on invalid output buffer size.
/// @satisfies VICTORIOS-CRYPTO-001-02
inline bool aesGcmSeal(const uint8_t key[kAes256KeyBytes], const uint8_t iv[kAesGcmIvBytes],
    victorios::types::Span<const uint8_t> aad, victorios::types::Span<const uint8_t> plaintext,
    victorios::types::Span<uint8_t> ctWithTag) noexcept
{
    const size_t ptLen  = plaintext.size();
    const size_t outLen = ctWithTag.size();
    const size_t aadLen = aad.size();
    const bool ptrOk    = (key != nullptr) && (iv != nullptr);
    if (!ptrOk || (static_cast<uint64_t>(ptLen) > AesGcmOps::kMaxPlaintextBytes)
        || (static_cast<uint64_t>(aadLen) > AesGcmOps::kMaxAadBytes) || (outLen < kAesGcmTagBytes)
        || ((outLen - kAesGcmTagBytes) != ptLen)) {
        return false;
    }
    Aes256Key sched;
    sched.init(key);
    uint8_t h[16] {};
    uint8_t j0Mask[16] {};
    AesGcmOps::aesGcmPrepare(sched, iv, h, j0Mask);
    const victorios::types::Span<uint8_t> ctOut(ctWithTag.data(), plaintext.size());
    AesGcmOps::aesGcmCtrXor(sched, iv, plaintext, ctOut);
    uint8_t tag[16] {};
    gcmGhash(h, aad, victorios::types::Span<const uint8_t>(ctOut.data(), ctOut.size()), tag);
    for (size_t i = 0U; i < 16U; ++i)
        ctWithTag[plaintext.size() + i]
            = static_cast<uint8_t>(static_cast<unsigned int>(tag[i]) ^ static_cast<unsigned int>(j0Mask[i]));
    ChaCha20Block::wipeSecret(h, sizeof(h));
    ChaCha20Block::wipeSecret(j0Mask, sizeof(j0Mask));
    ChaCha20Block::wipeSecret(tag, sizeof(tag));
    return true;
}

/// @brief Authenticate and decrypt with `AES`-256-`GCM` (`NIST` `SP` 800-38D).
/// @param key 32-byte secret key.
/// @param iv 12-byte unique initialisation vector.
/// @param aad Additional authenticated data bytes.
/// @param ctWithTag Input ciphertext followed by 16-byte tag.
/// @param ptOut Output buffer sized `ctWithTag.size() - 16`.
/// @return True when authentication succeeds, or false after zeroing `ptOut`.
/// @satisfies VICTORIOS-CRYPTO-001-02
inline bool aesGcmOpen(const uint8_t key[kAes256KeyBytes], const uint8_t iv[kAesGcmIvBytes],
    victorios::types::Span<const uint8_t> aad, victorios::types::Span<const uint8_t> ctWithTag,
    victorios::types::Span<uint8_t> ptOut) noexcept
{
    const size_t inLen  = ctWithTag.size();
    const size_t aadLen = aad.size();
    const bool ptrOk    = (key != nullptr) && (iv != nullptr);
    if (!ptrOk || (inLen < kAesGcmTagBytes) || (static_cast<uint64_t>(aadLen) > AesGcmOps::kMaxAadBytes))
        return false;
    const size_t ctLen = inLen - kAesGcmTagBytes;
    if ((static_cast<uint64_t>(ctLen) > AesGcmOps::kMaxPlaintextBytes) || (ptOut.size() != ctLen))
        return false;
    Aes256Key sched;
    sched.init(key);
    uint8_t h[16] {};
    uint8_t j0Mask[16] {};
    AesGcmOps::aesGcmPrepare(sched, iv, h, j0Mask);
    uint8_t expected[16] {};
    const victorios::types::Span<const uint8_t> ct(ctWithTag.data(), ctLen);
    gcmGhash(h, aad, ct, expected);
    for (size_t i = 0U; i < 16U; ++i)
        expected[i]
            = static_cast<uint8_t>(static_cast<unsigned int>(expected[i]) ^ static_cast<unsigned int>(j0Mask[i]));
    const bool valid = ctEqual(expected, ctWithTag.data() + ctLen, kAesGcmTagBytes);
    ChaCha20Block::wipeSecret(h, sizeof(h));
    ChaCha20Block::wipeSecret(j0Mask, sizeof(j0Mask));
    ChaCha20Block::wipeSecret(expected, sizeof(expected));
    if (!valid) {
        ChaCha20Block::wipeSecret(ptOut.data(), ptOut.size());
        return false;
    }
    AesGcmOps::aesGcmCtrXor(sched, iv, ct, ptOut);
    return true;
}

} // namespace victorios::crypto
