#pragma once

#include "victorios/crypto/ChaChaPoly1305.hpp"
#include "victorios/types/Freestanding.hpp"

#include <stddef.h>
#include <stdint.h>

namespace victorios::crypto {

/// @brief Bounded configuration for `RFC` 9106 `Argon2id` password-based key derivation.
/// @satisfies VICTORIOS-CRYPTO-001-04
struct Argon2Params {
    static constexpr uint32_t kMaxBlocks = 64U; ///< Hard ceiling on `1024 B` memory blocks in `argon2idDerive`.
    uint32_t timeCost { 2U }; ///< Number of iterations (passes over memory).
    uint32_t memoryBlocks { 32U }; ///< Total `1024 B` memory blocks allocated by the caller workspace.
    uint32_t parallelism { 1U }; ///< Parallelism lane count (`1..4`).
};

/// @brief Streaming `FIPS` 180-4 `SHA`-256 and `SHA`-512 implementation with zero heap usage.
/// @satisfies VICTORIOS-CRYPTO-001-04
struct Sha2 {
    static constexpr size_t kSha256Bytes = 32U; ///< `SHA`-256 digest length in bytes.
    static constexpr size_t kSha512Bytes = 64U; ///< `SHA`-512 digest length in bytes.

    /// @brief Load a big-endian 32-bit word. @param p Source pointer. @return Decoded word.
    static constexpr uint32_t loadBe32(const uint8_t* p) noexcept
    {
        return (static_cast<uint32_t>(p[0]) << 24U) | (static_cast<uint32_t>(p[1]) << 16U)
            | (static_cast<uint32_t>(p[2]) << 8U) | static_cast<uint32_t>(p[3]);
    }
    /// @brief Store a big-endian 32-bit word. @param p Destination pointer. @param v Word value.
    static constexpr void storeBe32(uint8_t* p, uint32_t v) noexcept
    {
        p[0] = static_cast<uint8_t>((v >> 24U) & 0xFFU);
        p[1] = static_cast<uint8_t>((v >> 16U) & 0xFFU);
        p[2] = static_cast<uint8_t>((v >> 8U) & 0xFFU);
        p[3] = static_cast<uint8_t>(v & 0xFFU);
    }
    /// @brief Load a big-endian 64-bit word. @param p Source pointer. @return Decoded word.
    static constexpr uint64_t loadBe64(const uint8_t* p) noexcept
    {
        return (static_cast<uint64_t>(loadBe32(p)) << 32U) | static_cast<uint64_t>(loadBe32(p + 4U));
    }
    /// @brief Store a big-endian 64-bit word. @param p Destination pointer. @param v Word value.
    static constexpr void storeBe64(uint8_t* p, uint64_t v) noexcept
    {
        storeBe32(p, static_cast<uint32_t>(v >> 32U));
        storeBe32(p + 4U, static_cast<uint32_t>(v & 0xFFFFFFFFULL));
    }

    /// @brief Incremental `SHA`-256 context.
    /// @satisfies VICTORIOS-CRYPTO-001-04
    struct Ctx256 {
        /// @brief Hash state words.
        uint32_t h[8] { 0x6A09E667U, 0xBB67AE85U, 0x3C6EF372U, 0xA54FF53AU, 0x510E527FU, 0x9B05688CU, 0x1F83D9ABU,
            0x5BE0CD19U };
        uint8_t buf[64] {}; ///< Partial 64-byte block buffer.
        size_t bufLen { 0U }; ///< Valid byte count inside `buf`.
        uint64_t totalLen { 0ULL }; ///< Total message bytes absorbed.
        /// @brief Absorb bytes into the `SHA`-256 context. @param data Input span.
        void update(victorios::types::Span<const uint8_t> data) noexcept
        {
            totalLen += data.size();
            for (size_t i = 0U; i < data.size(); ++i) {
                buf[bufLen++] = data[i];
                if (bufLen == 64U) {
                    compress256(h, buf);
                    bufLen = 0U;
                }
            }
        }
        /// @brief Finalise and write the 32-byte `SHA`-256 digest. @param out Output buffer receiving 32 bytes.
        void finalize(uint8_t out[kSha256Bytes]) noexcept
        {
            const uint64_t bits = totalLen * 8ULL;
            buf[bufLen++]       = 0x80U;
            if (bufLen > 56U) {
                while (bufLen < 64U)
                    buf[bufLen++] = 0U;
                compress256(h, buf);
                bufLen = 0U;
            }
            while (bufLen < 56U)
                buf[bufLen++] = 0U;
            storeBe64(buf + 56U, bits);
            compress256(h, buf);
            for (size_t i = 0U; i < 8U; ++i)
                storeBe32(out + (i * 4U), h[i]);
            ChaCha20Block::wipeSecret(buf, sizeof(buf));
            ChaCha20Block::wipeSecret(h, sizeof(h));
        }
    };
    /// @brief Incremental `SHA`-512 context.
    /// @satisfies VICTORIOS-CRYPTO-001-04
    struct Ctx512 {
        /// @brief Hash state words.
        uint64_t h[8] { 0x6A09E667F3BCC908ULL, 0xBB67AE8584CAA73BULL, 0x3C6EF372FE94F82BULL, 0xA54FF53A5F1D36F1ULL,
            0x510E527FADE682D1ULL, 0x9B05688C2B3E6C1FULL, 0x1F83D9ABFB41BD6BULL, 0x5BE0CD19137E2179ULL };
        uint8_t buf[128] {}; ///< Partial 128-byte block buffer.
        size_t bufLen { 0U }; ///< Valid byte count inside `buf`.
        uint64_t totalLen { 0ULL }; ///< Total message bytes absorbed.
        /// @brief Absorb bytes into the `SHA`-512 context. @param data Input span.
        void update(victorios::types::Span<const uint8_t> data) noexcept
        {
            totalLen += data.size();
            for (size_t i = 0U; i < data.size(); ++i) {
                buf[bufLen++] = data[i];
                if (bufLen == 128U) {
                    compress512(h, buf);
                    bufLen = 0U;
                }
            }
        }
        /// @brief Finalise and write the 64-byte `SHA`-512 digest. @param out Output buffer receiving 64 bytes.
        void finalize(uint8_t out[kSha512Bytes]) noexcept
        {
            const uint64_t bitsLo = totalLen << 3U;
            const uint64_t bitsHi = totalLen >> 61U;
            buf[bufLen++]         = 0x80U;
            if (bufLen > 112U) {
                while (bufLen < 128U)
                    buf[bufLen++] = 0U;
                compress512(h, buf);
                bufLen = 0U;
            }
            while (bufLen < 112U)
                buf[bufLen++] = 0U;
            storeBe64(buf + 112U, bitsHi);
            storeBe64(buf + 120U, bitsLo);
            compress512(h, buf);
            for (size_t i = 0U; i < 8U; ++i)
                storeBe64(out + (i * 8U), h[i]);
            ChaCha20Block::wipeSecret(buf, sizeof(buf));
            ChaCha20Block::wipeSecret(h, sizeof(h));
        }
    };
    /// @brief Compute a one-shot `SHA`-256 digest. @param msg Input bytes. @param out Output 32-byte digest.
    static void sha256(victorios::types::Span<const uint8_t> msg, uint8_t out[kSha256Bytes]) noexcept
    {
        Ctx256 ctx;
        ctx.update(msg);
        ctx.finalize(out);
    }
    /// @brief Compute a one-shot `SHA`-512 digest. @param msg Input bytes. @param out Output 64-byte digest.
    static void sha512(victorios::types::Span<const uint8_t> msg, uint8_t out[kSha512Bytes]) noexcept
    {
        Ctx512 ctx;
        ctx.update(msg);
        ctx.finalize(out);
    }
    /// @brief Run `HMAC`-`SHA`-256. @param macIn Key. @param partA A. @param partB B. @param partC C. @param out Tag.
    static void hmac256Parts(victorios::types::Span<const uint8_t> macIn, victorios::types::Span<const uint8_t> partA,
        victorios::types::Span<const uint8_t> partB, victorios::types::Span<const uint8_t> partC,
        uint8_t out[kSha256Bytes]) noexcept
    {
        uint8_t pad[64] {};
        const size_t inLen = macIn.size();
        if (inLen > 64U)
            sha256(macIn, pad);
        else {
            for (size_t i = 0U; i < inLen; ++i)
                pad[i] = macIn[i];
        }
        uint8_t ipad[64] {};
        uint8_t opad[64] {};
        for (size_t i = 0U; i < 64U; ++i) {
            ipad[i] = static_cast<uint8_t>(static_cast<unsigned int>(pad[i]) ^ 0x36U);
            opad[i] = static_cast<uint8_t>(static_cast<unsigned int>(pad[i]) ^ 0x5CU);
        }
        uint8_t inner[32] {};
        Ctx256 ctx;
        ctx.update(victorios::types::Span<const uint8_t>(ipad, sizeof(ipad)));
        ctx.update(partA);
        ctx.update(partB);
        ctx.update(partC);
        ctx.finalize(inner);
        Ctx256 outer;
        outer.update(victorios::types::Span<const uint8_t>(opad, sizeof(opad)));
        outer.update(victorios::types::Span<const uint8_t>(inner, sizeof(inner)));
        outer.finalize(out);
        ChaCha20Block::wipeSecret(pad, sizeof(pad));
        ChaCha20Block::wipeSecret(ipad, sizeof(ipad));
        ChaCha20Block::wipeSecret(opad, sizeof(opad));
        ChaCha20Block::wipeSecret(inner, sizeof(inner));
    }

private:
    /// @brief Rotate 32-bit word right. @param v Word. @param n Shift `[1, 31]`. @return Rotated word.
    static constexpr uint32_t rotr32(uint32_t v, uint32_t n) noexcept
    {
        return (v >> n) | (v << (32U - n));
    }
    /// @brief Rotate 64-bit word right. @param v Word. @param n Shift `[1, 63]`. @return Rotated word.
    static constexpr uint64_t rotr64(uint64_t v, uint32_t n) noexcept
    {
        return (v >> n) | (v << (64U - n));
    }
    /// @brief Execute one `SHA`-256 round. @param v State. @param kw Round constant plus word.
    VICTORIOS_ALLOW_UNSIGNED_WRAP static constexpr void round256(uint32_t v[8], uint32_t kw) noexcept
    {
        const uint32_t s1    = rotr32(v[4], 6U) ^ rotr32(v[4], 11U) ^ rotr32(v[4], 25U);
        const uint32_t t1    = v[7] + s1 + ((v[4] & v[5]) ^ (~v[4] & v[6])) + kw;
        const uint32_t s0    = rotr32(v[0], 2U) ^ rotr32(v[0], 13U) ^ rotr32(v[0], 22U);
        const uint32_t mj    = (v[0] & v[1]) ^ (v[0] & v[2]) ^ (v[1] & v[2]);
        const uint32_t next4 = v[3] + t1;
        const uint32_t next0 = t1 + s0 + mj;
        v[7]                 = v[6];
        v[6]                 = v[5];
        v[5]                 = v[4];
        v[4]                 = next4;
        v[3]                 = v[2];
        v[2]                 = v[1];
        v[1]                 = v[0];
        v[0]                 = next0;
    }

    /// @brief Compress one 64-byte block into a `SHA`-256 state. @param state State words. @param block 64-byte block.
    VICTORIOS_ALLOW_UNSIGNED_WRAP static void compress256(uint32_t state[8], const uint8_t block[64]) noexcept
    {
        // clang-format off
        static constexpr uint32_t k[64] {
            0x428A2F98U, 0x71374491U, 0xB5C0FBCFU, 0xE9B5DBA5U, 0x3956C25BU, 0x59F111F1U, 0x923F82A4U, 0xAB1C5ED5U,
            0xD807AA98U, 0x12835B01U, 0x243185BEU, 0x550C7DC3U, 0x72BE5D74U, 0x80DEB1FEU, 0x9BDC06A7U, 0xC19BF174U,
            0xE49B69C1U, 0xEFBE4786U, 0x0FC19DC6U, 0x240CA1CCU, 0x2DE92C6FU, 0x4A7484AAU, 0x5CB0A9DCU, 0x76F988DAU,
            0x983E5152U, 0xA831C66DU, 0xB00327C8U, 0xBF597FC7U, 0xC6E00BF3U, 0xD5A79147U, 0x06CA6351U, 0x14292967U,
            0x27B70A85U, 0x2E1B2138U, 0x4D2C6DFCU, 0x53380D13U, 0x650A7354U, 0x766A0ABBU, 0x81C2C92EU, 0x92722C85U,
            0xA2BFE8A1U, 0xA81A664BU, 0xC24B8B70U, 0xC76C51A3U, 0xD192E819U, 0xD6990624U, 0xF40E3585U, 0x106AA070U,
            0x19A4C116U, 0x1E376C08U, 0x2748774CU, 0x34B0BCB5U, 0x391C0CB3U, 0x4ED8AA4AU, 0x5B9CCA4FU, 0x682E6FF3U,
            0x748F82EEU, 0x78A5636FU, 0x84C87814U, 0x8CC70208U, 0x90BEFFFAU, 0xA4506CEBU, 0xBEF9A3F7U, 0xC67178F2U,
        };
        // clang-format on
        uint32_t w[64] {};
        for (size_t i = 0U; i < 16U; ++i)
            w[i] = loadBe32(block + (i * 4U));
        for (size_t i = 16U; i < 64U; ++i) {
            const uint32_t s0 = rotr32(w[i - 15U], 7U) ^ rotr32(w[i - 15U], 18U) ^ (w[i - 15U] >> 3U);
            const uint32_t s1 = rotr32(w[i - 2U], 17U) ^ rotr32(w[i - 2U], 19U) ^ (w[i - 2U] >> 10U);
            w[i]              = w[i - 16U] + s0 + w[i - 7U] + s1;
        }
        uint32_t v[8] {};
        for (size_t i = 0U; i < 8U; ++i)
            v[i] = state[i];
        for (size_t i = 0U; i < 64U; ++i)
            round256(v, k[i] + w[i]);
        for (size_t i = 0U; i < 8U; ++i)
            state[i] += v[i];
        ChaCha20Block::wipeSecret(w, sizeof(w));
        ChaCha20Block::wipeSecret(v, sizeof(v));
    }

    /// @brief Execute one `SHA`-512 round. @param v State. @param kw Round constant plus word.
    VICTORIOS_ALLOW_UNSIGNED_WRAP static constexpr void round512(uint64_t v[8], uint64_t kw) noexcept
    {
        const uint64_t s1    = rotr64(v[4], 14U) ^ rotr64(v[4], 18U) ^ rotr64(v[4], 41U);
        const uint64_t t1    = v[7] + s1 + ((v[4] & v[5]) ^ (~v[4] & v[6])) + kw;
        const uint64_t s0    = rotr64(v[0], 28U) ^ rotr64(v[0], 34U) ^ rotr64(v[0], 39U);
        const uint64_t mj    = (v[0] & v[1]) ^ (v[0] & v[2]) ^ (v[1] & v[2]);
        const uint64_t next4 = v[3] + t1;
        const uint64_t next0 = t1 + s0 + mj;
        v[7]                 = v[6];
        v[6]                 = v[5];
        v[5]                 = v[4];
        v[4]                 = next4;
        v[3]                 = v[2];
        v[2]                 = v[1];
        v[1]                 = v[0];
        v[0]                 = next0;
    }

    /// @brief Compress one 128-byte block into a `SHA`-512 state.
    /// @param state Eight-word state array.
    /// @param block Input 128-byte block.
    VICTORIOS_ALLOW_UNSIGNED_WRAP
    static void compress512(uint64_t state[8], const uint8_t block[128]) noexcept
    {
        // clang-format off
        static constexpr uint64_t k[80] {
            0x428A2F98D728AE22ULL, 0x7137449123EF65CDULL, 0xB5C0FBCFEC4D3B2FULL, 0xE9B5DBA58189DBBCULL,
            0x3956C25BF348B538ULL, 0x59F111F1B605D019ULL, 0x923F82A4AF194F9BULL, 0xAB1C5ED5DA6D8118ULL,
            0xD807AA98A3030242ULL, 0x12835B0145706FBEULL, 0x243185BE4EE4B28CULL, 0x550C7DC3D5FFB4E2ULL,
            0x72BE5D74F27B896FULL, 0x80DEB1FE3B1696B1ULL, 0x9BDC06A725C71235ULL, 0xC19BF174CF692694ULL,
            0xE49B69C19EF14AD2ULL, 0xEFBE4786384F25E3ULL, 0x0FC19DC68B8CD5B5ULL, 0x240CA1CC77AC9C65ULL,
            0x2DE92C6F592B0275ULL, 0x4A7484AA6EA6E483ULL, 0x5CB0A9DCBD41FBD4ULL, 0x76F988DA831153B5ULL,
            0x983E5152EE66DFABULL, 0xA831C66D2DB43210ULL, 0xB00327C898FB213FULL, 0xBF597FC7BEEF0EE4ULL,
            0xC6E00BF33DA88FC2ULL, 0xD5A79147930AA725ULL, 0x06CA6351E003826FULL, 0x142929670A0E6E70ULL,
            0x27B70A8546D22FFCULL, 0x2E1B21385C26C926ULL, 0x4D2C6DFC5AC42AEDULL, 0x53380D139D95B3DFULL,
            0x650A73548BAF63DEULL, 0x766A0ABB3C77B2A8ULL, 0x81C2C92E47EDAEE6ULL, 0x92722C851482353BULL,
            0xA2BFE8A14CF10364ULL, 0xA81A664BBC423001ULL, 0xC24B8B70D0F89791ULL, 0xC76C51A30654BE30ULL,
            0xD192E819D6EF5218ULL, 0xD69906245565A910ULL, 0xF40E35855771202AULL, 0x106AA07032BBD1B8ULL,
            0x19A4C116B8D2D0C8ULL, 0x1E376C085141AB53ULL, 0x2748774CDF8EEB99ULL, 0x34B0BCB5E19B48A8ULL,
            0x391C0CB3C5C95A63ULL, 0x4ED8AA4AE3418ACBULL, 0x5B9CCA4F7763E373ULL, 0x682E6FF3D6B2B8A3ULL,
            0x748F82EE5DEFB2FCULL, 0x78A5636F43172F60ULL, 0x84C87814A1F0AB72ULL, 0x8CC702081A6439ECULL,
            0x90BEFFFA23631E28ULL, 0xA4506CEBDE82BDE9ULL, 0xBEF9A3F7B2C67915ULL, 0xC67178F2E372532BULL,
            0xCA273ECEEA26619CULL, 0xD186B8C721C0C207ULL, 0xEADA7DD6CDE0EB1EULL, 0xF57D4F7FEE6ED178ULL,
            0x06F067AA72176FBAULL, 0x0A637DC5A2C898A6ULL, 0x113F9804BEF90DAEULL, 0x1B710B35131C471BULL,
            0x28DB77F523047D84ULL, 0x32CAAB7B40C72493ULL, 0x3C9EBE0A15C9BEBCULL, 0x431D67C49C100D4CULL,
            0x4CC5D4BECB3E42B6ULL, 0x597F299CFC657E2AULL, 0x5FCB6FAB3AD6FAECULL, 0x6C44198C4A475817ULL,
        };
        // clang-format on
        uint64_t w[80] {};
        for (size_t i = 0U; i < 16U; ++i)
            w[i] = loadBe64(block + (i * 8U));
        for (size_t i = 16U; i < 80U; ++i) {
            const uint64_t s0 = rotr64(w[i - 15U], 1U) ^ rotr64(w[i - 15U], 8U) ^ (w[i - 15U] >> 7U);
            const uint64_t s1 = rotr64(w[i - 2U], 19U) ^ rotr64(w[i - 2U], 61U) ^ (w[i - 2U] >> 6U);
            w[i]              = w[i - 16U] + s0 + w[i - 7U] + s1;
        }
        uint64_t v[8] {};
        for (size_t i = 0U; i < 8U; ++i)
            v[i] = state[i];
        for (size_t i = 0U; i < 80U; ++i)
            round512(v, k[i] + w[i]);
        for (size_t i = 0U; i < 8U; ++i)
            state[i] += v[i];
        ChaCha20Block::wipeSecret(w, sizeof(w));
        ChaCha20Block::wipeSecret(v, sizeof(v));
    }
};

/// @brief Compute `RFC` 2104 `HMAC`-`SHA`-256.
/// @param key Secret key span.
/// @param message Input message span.
/// @param out Output 32-byte tag buffer.
/// @satisfies VICTORIOS-CRYPTO-001-04
inline void hmacSha256(victorios::types::Span<const uint8_t> key, victorios::types::Span<const uint8_t> message,
    uint8_t out[Sha2::kSha256Bytes]) noexcept
{
    Sha2::hmac256Parts(key, message, {}, {}, out);
}

/// @brief Compute `RFC` 2104 `HMAC`-`SHA`-512.
/// @param key Secret key span.
/// @param message Input message span.
/// @param out Output 64-byte tag buffer.
/// @satisfies VICTORIOS-CRYPTO-001-04
inline void hmacSha512(victorios::types::Span<const uint8_t> key, victorios::types::Span<const uint8_t> message,
    uint8_t out[Sha2::kSha512Bytes]) noexcept
{
    uint8_t kPad[128] {};
    if (key.size() > 128U) {
        Sha2::sha512(key, kPad);
    } else {
        for (size_t i = 0U; i < key.size(); ++i)
            kPad[i] = key[i];
    }
    uint8_t ipad[128] {};
    uint8_t opad[128] {};
    for (size_t i = 0U; i < 128U; ++i) {
        ipad[i] = static_cast<uint8_t>(static_cast<unsigned int>(kPad[i]) ^ 0x36U);
        opad[i] = static_cast<uint8_t>(static_cast<unsigned int>(kPad[i]) ^ 0x5CU);
    }
    uint8_t inner[64] {};
    Sha2::Ctx512 ctx;
    ctx.update(victorios::types::Span<const uint8_t>(ipad, sizeof(ipad)));
    ctx.update(message);
    ctx.finalize(inner);
    Sha2::Ctx512 outer;
    outer.update(victorios::types::Span<const uint8_t>(opad, sizeof(opad)));
    outer.update(victorios::types::Span<const uint8_t>(inner, sizeof(inner)));
    outer.finalize(out);
    ChaCha20Block::wipeSecret(kPad, sizeof(kPad));
    ChaCha20Block::wipeSecret(ipad, sizeof(ipad));
    ChaCha20Block::wipeSecret(opad, sizeof(opad));
    ChaCha20Block::wipeSecret(inner, sizeof(inner));
}

/// @brief Compute `RFC` 5869 `HKDF`-Extract using `HMAC`-`SHA`-256.
/// @param salt Optional salt bytes (empty uses 32 zero bytes).
/// @param ikm Input keying material.
/// @param prkOut Output 32-byte pseudorandom key (`PRK`).
/// @satisfies VICTORIOS-CRYPTO-001-04
inline void hkdfExtract(victorios::types::Span<const uint8_t> salt, victorios::types::Span<const uint8_t> ikm,
    uint8_t prkOut[Sha2::kSha256Bytes]) noexcept
{
    uint8_t zeroSalt[Sha2::kSha256Bytes] {};
    const victorios::types::Span<const uint8_t> effSalt
        = salt.empty() ? victorios::types::Span<const uint8_t>(zeroSalt, sizeof(zeroSalt)) : salt;
    hmacSha256(effSalt, ikm, prkOut);
}

/// @brief Compute `RFC` 5869 `HKDF`-Expand using `HMAC`-`SHA`-256.
/// @param prk Pseudorandom key (`PRK`).
/// @param info Optional context bytes.
/// @param okmOut Output keying material buffer (`<= 8160` bytes).
/// @return True on success, or false when output length exceeds `8160` bytes.
/// @satisfies VICTORIOS-CRYPTO-001-04
inline bool hkdfExpand(victorios::types::Span<const uint8_t> prk, victorios::types::Span<const uint8_t> info,
    victorios::types::Span<uint8_t> okmOut) noexcept
{
    const size_t outLen = okmOut.size();
    if (outLen > (255U * Sha2::kSha256Bytes))
        return false;
    uint8_t prev[Sha2::kSha256Bytes] {};
    size_t prevLen = 0U;
    size_t offset  = 0U;
    uint8_t ctr    = 1U;
    while (offset < outLen) {
        Sha2::hmac256Parts(prk, victorios::types::Span<const uint8_t>(prev, prevLen), info,
            victorios::types::Span<const uint8_t>(&ctr, 1U), prev);
        ++ctr;
        prevLen           = sizeof(prev);
        const size_t rem  = outLen - offset;
        const size_t take = rem < sizeof(prev) ? rem : sizeof(prev);
        for (size_t i = 0U; i < take; ++i)
            okmOut[offset + i] = prev[i];
        offset += take;
    }
    ChaCha20Block::wipeSecret(prev, sizeof(prev));
    return true;
}

/// @brief Internal bounded-memory `Argon2id` and `BLAKE2b` operations.
/// @satisfies VICTORIOS-CRYPTO-001-04
struct Argon2Ops {
    /// @brief Rotate a 64-bit word right. @param x Input word. @param b Shift `[1, 63]`. @return Rotated word.
    static constexpr uint64_t rotr64(uint64_t x, uint32_t b) noexcept
    {
        return (x >> b) | (x << (64U - b));
    }

    /// @brief Load a little-endian 64-bit integer. @param p Source bytes. @return Decoded word.
    static constexpr uint64_t loadLe64(const uint8_t* p) noexcept
    {
        uint64_t v = 0ULL;
        for (size_t i = 0U; i < 8U; ++i)
            v |= static_cast<uint64_t>(p[i]) << (i * 8U);
        return v;
    }

    /// @brief Store a little-endian 64-bit integer. @param p Destination bytes. @param v Word value.
    static constexpr void storeLe64(uint8_t* p, uint64_t v) noexcept
    {
        for (size_t i = 0U; i < 8U; ++i)
            p[i] = static_cast<uint8_t>((v >> (i * 8U)) & 0xFFULL);
    }

    /// @brief Execute one `BLAKE2b` mixing round. @param v State. @param idx Indices. @param x Word X. @param y Word Y.
    VICTORIOS_ALLOW_UNSIGNED_WRAP
    static constexpr void b2Mix(uint64_t v[16], const uint8_t idx[4], uint64_t x, uint64_t y) noexcept
    {
        v[idx[0]] += v[idx[1]] + x;
        v[idx[3]] = rotr64(v[idx[3]] ^ v[idx[0]], 32U);
        v[idx[2]] += v[idx[3]];
        v[idx[1]] = rotr64(v[idx[1]] ^ v[idx[2]], 24U);
        v[idx[0]] += v[idx[1]] + y;
        v[idx[3]] = rotr64(v[idx[3]] ^ v[idx[0]], 16U);
        v[idx[2]] += v[idx[3]];
        v[idx[1]] = rotr64(v[idx[1]] ^ v[idx[2]], 63U);
    }

    /// @brief Compress one 128-byte `BLAKE2b` block. @param h State. @param blk Block. @param totalBytes Bytes. @param
    /// isLast Final flag.
    VICTORIOS_ALLOW_UNSIGNED_WRAP
    static void blake2bCompress(uint64_t h[8], const uint8_t blk[128], uint64_t totalBytes, bool isLast) noexcept
    {
        // clang-format off
        static constexpr uint64_t kIv[8] { 0x6A09E667F3BCC908ULL, 0xBB67AE8584CAA73BULL, 0x3C6EF372FE94F82BULL,
            0xA54FF53A5F1D36F1ULL, 0x510E527FADE682D1ULL, 0x9B05688C2B3E6C1FULL, 0x1F83D9ABFB41BD6BULL, 0x5BE0CD19137E2179ULL };
        static constexpr uint8_t kSig[12][16] {
            { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15 }, { 14, 10, 4, 8, 9, 15, 13, 6, 1, 12, 0, 2, 11, 7, 5, 3 },
            { 11, 8, 12, 0, 5, 2, 15, 13, 10, 14, 3, 6, 7, 1, 9, 4 }, { 7, 9, 3, 1, 13, 12, 11, 14, 2, 6, 5, 10, 4, 0, 15, 8 },
            { 9, 0, 5, 7, 2, 4, 10, 15, 14, 1, 11, 12, 6, 8, 3, 13 }, { 2, 12, 6, 10, 0, 11, 8, 3, 4, 13, 7, 5, 15, 14, 1, 9 },
            { 12, 5, 1, 15, 14, 13, 4, 10, 0, 7, 6, 3, 9, 2, 8, 11 }, { 13, 11, 7, 14, 12, 1, 3, 9, 5, 0, 15, 4, 8, 6, 2, 10 },
            { 6, 15, 14, 9, 11, 3, 0, 8, 12, 2, 13, 7, 1, 4, 10, 5 }, { 10, 2, 8, 4, 7, 6, 1, 5, 15, 11, 9, 14, 3, 12, 13, 0 },
            { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15 }, { 14, 10, 4, 8, 9, 15, 13, 6, 1, 12, 0, 2, 11, 7, 5, 3 },
        };
        static constexpr uint8_t kIdx[8][4] { { 0, 4, 8, 12 }, { 1, 5, 9, 13 }, { 2, 6, 10, 14 }, { 3, 7, 11, 15 },
            { 0, 5, 10, 15 }, { 1, 6, 11, 12 }, { 2, 7, 8, 13 }, { 3, 4, 9, 14 } };
        // clang-format on
        uint64_t m[16] {};
        uint64_t v[16] {};
        for (size_t i = 0U; i < 16U; ++i)
            m[i] = loadLe64(blk + (i * 8U));
        for (size_t i = 0U; i < 8U; ++i) {
            v[i]      = h[i];
            v[i + 8U] = kIv[i];
        }
        v[12] ^= totalBytes;
        if (isLast)
            v[14] = ~v[14];
        for (size_t r = 0U; r < 12U; ++r) {
            for (size_t j = 0U; j < 8U; ++j)
                b2Mix(v, kIdx[j], m[kSig[r][j * 2U]], m[kSig[r][(j * 2U) + 1U]]);
        }
        for (size_t i = 0U; i < 8U; ++i)
            h[i] ^= v[i] ^ v[i + 8U];
    }

    /// @brief Incremental `BLAKE2b` state avoiding input truncation.
    /// @satisfies VICTORIOS-CRYPTO-001-05
    struct B2State {
        // clang-format off
        /// @brief Running `BLAKE2b` chaining state.
        uint64_t h[8] { 0x6A09E667F3BCC908ULL, 0xBB67AE8584CAA73BULL, 0x3C6EF372FE94F82BULL, 0xA54FF53A5F1D36F1ULL,
            0x510E527FADE682D1ULL, 0x9B05688C2B3E6C1FULL, 0x1F83D9ABFB41BD6BULL, 0x5BE0CD19137E2179ULL };
        // clang-format on
        /// @brief Pending block buffer.
        uint8_t blk[128] {};
        /// @brief Buffered byte count in `blk`.
        size_t pos { 0U };
        /// @brief Total bytes compressed.
        uint64_t total { 0ULL };
        /// @brief Output digest byte length.
        size_t outLen { 64U };
        /// @brief Initialise state. @param digestLen Output length.
        VICTORIOS_ALLOW_UNSIGNED_WRAP void init(size_t digestLen) noexcept
        {
            outLen = digestLen;
            h[0] ^= 0x01010000ULL ^ static_cast<uint64_t>(digestLen);
        }
        /// @brief Absorb bytes. @param data Pointer. @param len Length.
        VICTORIOS_ALLOW_UNSIGNED_WRAP void update(const uint8_t* data, size_t len) noexcept
        {
            for (size_t i = 0U; i < len; ++i) {
                if (pos == 128U) {
                    total += 128ULL;
                    blake2bCompress(h, blk, total, false);
                    pos = 0U;
                }
                blk[pos++] = data[i];
            }
        }
        /// @brief Absorb little-endian 32-bit word. @param v Word value.
        void updateU32(uint32_t v) noexcept
        {
            uint8_t b[4] {};
            ChaCha20Block::storeLe32(b, v);
            update(b, 4U);
        }
        /// @brief Finalise and wipe state. @param dst Output buffer.
        VICTORIOS_ALLOW_UNSIGNED_WRAP void finish(uint8_t* dst) noexcept
        {
            for (size_t i = pos; i < 128U; ++i) {
                blk[i] = 0U;
            }
            total += static_cast<uint64_t>(pos);
            blake2bCompress(h, blk, total, true);
            uint8_t raw[64] {};
            for (size_t i = 0U; i < 8U; ++i) {
                storeLe64(raw + (i * 8U), h[i]);
            }
            for (size_t i = 0U; i < outLen; ++i) {
                dst[i] = raw[i];
            }
            ChaCha20Block::wipeSecret(raw, sizeof(raw));
            ChaCha20Block::wipeSecret(blk, sizeof(blk));
            ChaCha20Block::wipeSecret(h, sizeof(h));
        }
    };

    /// @brief Compute `RFC` 7693 `BLAKE2b` hash. @param in Input. @param inLen Length. @param digest Out. @param outLen
    /// Out length.
    static void blake2bHash(const uint8_t* in, size_t inLen, uint8_t* digest, size_t outLen) noexcept
    {
        B2State st;
        st.init(outLen);
        st.update(in, inLen);
        st.finish(digest);
    }

    /// @brief Variable-length `Argon2` `H'` hash. @param in Input. @param inLen Length. @param dst Out. @param dstLen
    /// Out length.
    static void argon2HPrime(const uint8_t* in, size_t inLen, uint8_t* dst, size_t dstLen) noexcept
    {
        uint8_t hdr[1028] {};
        ChaCha20Block::storeLe32(hdr, static_cast<uint32_t>(dstLen));
        const size_t copy = inLen < 1024U ? inLen : 1024U;
        for (size_t i = 0U; i < copy; ++i)
            hdr[4U + i] = in[i];
        if (dstLen <= 64U) {
            blake2bHash(hdr, 4U + copy, dst, dstLen);
            ChaCha20Block::wipeSecret(hdr, sizeof(hdr));
            return;
        }
        uint8_t cur[64] {};
        blake2bHash(hdr, 4U + copy, cur, 64U);
        size_t pos = 0U;
        while ((dstLen - pos) > 64U) {
            for (size_t i = 0U; i < 32U; ++i)
                dst[pos + i] = cur[i];
            pos += 32U;
            blake2bHash(cur, 64U, cur, 64U);
        }
        blake2bHash(cur, 64U, dst + pos, dstLen - pos);
        ChaCha20Block::wipeSecret(cur, sizeof(cur));
        ChaCha20Block::wipeSecret(hdr, sizeof(hdr));
    }

    /// @brief Execute one `Argon2` `BlaMka` quarter-round. @param a First. @param b Second. @param c Third. @param d
    /// Fourth.
    // misra-cpp23-exempt: MISRA-M23-020 (constexpr-cpp23) - mutates words through reference
    VICTORIOS_ALLOW_UNSIGNED_WRAP
    static constexpr void blamkaG(uint64_t& a, uint64_t& b, uint64_t& c, uint64_t& d) noexcept
    {
        a = a + b + (2ULL * (a & 0xFFFFFFFFULL) * (b & 0xFFFFFFFFULL));
        d = rotr64(d ^ a, 32U);
        c = c + d + (2ULL * (c & 0xFFFFFFFFULL) * (d & 0xFFFFFFFFULL));
        b = rotr64(b ^ c, 24U);
        a = a + b + (2ULL * (a & 0xFFFFFFFFULL) * (b & 0xFFFFFFFFULL));
        d = rotr64(d ^ a, 16U);
        c = c + d + (2ULL * (c & 0xFFFFFFFFULL) * (d & 0xFFFFFFFFULL));
        b = rotr64(b ^ c, 63U);
    }

    /// @brief Execute one `Argon2` `1024 B` block compression. @param x Prev. @param y Ref. @param dst Out. @param
    /// xorMode XOR flag.
    VICTORIOS_ALLOW_UNSIGNED_WRAP
    static void argon2Compress(const uint8_t* x, const uint8_t* y, uint8_t* dst, bool xorMode) noexcept
    {
        uint64_t r[128] {};
        uint64_t t[128] {};
        for (size_t i = 0U; i < 128U; ++i) {
            r[i] = loadLe64(x + (i * 8U)) ^ loadLe64(y + (i * 8U));
            t[i] = r[i];
        }
        for (size_t row = 0U; row < 8U; ++row) {
            uint64_t* q = t + (row * 16U);
            for (size_t i = 0U; i < 4U; ++i)
                blamkaG(q[i], q[i + 4U], q[i + 8U], q[i + 12U]);
            blamkaG(q[0], q[5], q[10], q[15]);
            blamkaG(q[1], q[6], q[11], q[12]);
            blamkaG(q[2], q[7], q[8], q[13]);
            blamkaG(q[3], q[4], q[9], q[14]);
        }
        for (size_t col = 0U; col < 8U; ++col) {
            const size_t b = col * 2U;
            blamkaG(t[b], t[b + 16U], t[b + 32U], t[b + 48U]);
            blamkaG(t[b + 1U], t[b + 17U], t[b + 33U], t[b + 49U]);
            blamkaG(t[b + 64U], t[b + 80U], t[b + 96U], t[b + 112U]);
            blamkaG(t[b + 65U], t[b + 81U], t[b + 97U], t[b + 113U]);
            blamkaG(t[b], t[b + 17U], t[b + 96U], t[b + 113U]);
            blamkaG(t[b + 1U], t[b + 32U], t[b + 97U], t[b + 64U]);
            blamkaG(t[b + 16U], t[b + 33U], t[b + 112U], t[b + 65U]);
            blamkaG(t[b + 48U], t[b + 49U], t[b + 80U], t[b + 81U]);
        }
        for (size_t i = 0U; i < 128U; ++i)
            storeLe64(dst + (i * 8U), r[i] ^ t[i] ^ (xorMode ? loadLe64(dst + (i * 8U)) : 0ULL));
        ChaCha20Block::wipeSecret(r, sizeof(r));
        ChaCha20Block::wipeSecret(t, sizeof(t));
    }

    /// @brief Seed initial `Argon2id` lane blocks. @param password Pwd. @param salt Salt. @param params Params. @param
    /// outLen Len. @param workspace Mem.
    static void argon2InitLanes(victorios::types::Span<const uint8_t> password,
        victorios::types::Span<const uint8_t> salt, const Argon2Params& params, size_t outLen,
        victorios::types::Span<uint8_t> workspace) noexcept
    {
        const uint32_t segLen  = params.memoryBlocks / (4U * params.parallelism);
        const uint32_t laneLen = segLen * 4U;
        B2State st;
        st.init(64U);
        st.updateU32(params.parallelism);
        st.updateU32(static_cast<uint32_t>(outLen));
        st.updateU32(params.memoryBlocks);
        st.updateU32(params.timeCost);
        st.updateU32(0x13U);
        st.updateU32(2U);
        st.updateU32(static_cast<uint32_t>(password.size()));
        st.update(password.data(), password.size());
        st.updateU32(static_cast<uint32_t>(salt.size()));
        st.update(salt.data(), salt.size());
        st.updateU32(0U);
        st.updateU32(0U);
        uint8_t h0[72] {};
        st.finish(h0);
        for (uint32_t lane = 0U; lane < params.parallelism; ++lane) {
            for (uint32_t idx = 0U; idx < 2U; ++idx) {
                ChaCha20Block::storeLe32(h0 + 64U, idx);
                ChaCha20Block::storeLe32(h0 + 68U, lane);
                argon2HPrime(h0, 72U, workspace.data() + ((static_cast<size_t>(lane) * laneLen + idx) * 1024U), 1024U);
            }
        }
        ChaCha20Block::wipeSecret(h0, sizeof(h0));
    }

    /// @brief Compute `RFC` 9106 `refArea` for `sameLane` and cross-lane references.
    /// @param pos Tuple `(pass, slice, lane, idx)`. @param segLen Segment length. @param refLane Ref lane. @return
    /// Area.
    static constexpr uint32_t argon2RefArea(const uint32_t pos[4], uint32_t segLen, uint32_t refLane) noexcept
    {
        const bool sameLane  = (refLane == pos[2]);
        const uint32_t adj   = (sameLane || (pos[3] == 0U)) ? 1U : 0U;
        const uint32_t extra = sameLane ? pos[3] : 0U;
        const uint32_t base  = (pos[0] == 0U) ? (pos[1] * segLen) : (segLen * 3U);
        return (base + extra) - adj;
    }

    /// @brief Step one `Argon2id` block. @param params Params. @param pos Tuple. @param addrBlock Scratch. @param
    /// workspace Mem.
    VICTORIOS_ALLOW_UNSIGNED_WRAP
    static void argon2StepBlock(const Argon2Params& params, const uint32_t pos[4], uint8_t addrBlock[1024],
        victorios::types::Span<uint8_t> workspace) noexcept
    {
        const uint32_t segLen  = params.memoryBlocks / (4U * params.parallelism);
        const uint32_t laneLen = segLen * 4U;
        const uint32_t curOff  = (pos[1] * segLen) + pos[3];
        const uint32_t prevOff = (curOff == 0U) ? (laneLen - 1U) : (curOff - 1U);
        const uint8_t* prevPtr = workspace.data() + ((static_cast<size_t>(pos[2]) * laneLen + prevOff) * 1024U);
        uint64_t j1            = loadLe64(prevPtr);
        if ((pos[0] == 0U) && (pos[1] < 2U)) {
            const uint32_t slot = pos[3] & 127U;
            if ((slot == 0U) || (pos[3] == 2U)) {
                uint8_t inBlk[1024] {};
                uint8_t zeroBlk[1024] {};
                storeLe64(inBlk, pos[0]);
                storeLe64(inBlk + 8U, pos[2]);
                storeLe64(inBlk + 16U, pos[1]);
                storeLe64(inBlk + 24U, static_cast<uint64_t>(laneLen) * params.parallelism);
                storeLe64(inBlk + 32U, params.timeCost);
                storeLe64(inBlk + 40U, 2U);
                storeLe64(inBlk + 48U, (pos[3] / 128U) + 1U);
                argon2Compress(zeroBlk, inBlk, addrBlock, false);
                argon2Compress(zeroBlk, addrBlock, addrBlock, false);
            }
            j1 = loadLe64(addrBlock + (static_cast<size_t>(slot) * 8U));
        }
        const uint32_t refLane
            = ((pos[0] == 0U) && (pos[1] == 0U)) ? pos[2] : static_cast<uint32_t>((j1 >> 32U) % params.parallelism);
        const uint32_t refArea = argon2RefArea(pos, segLen, refLane);
        const uint64_t x       = ((j1 & 0xFFFFFFFFULL) * (j1 & 0xFFFFFFFFULL)) >> 32U;
        const uint64_t y       = (static_cast<uint64_t>(refArea) * x) >> 32U;
        const uint32_t relPos  = refArea - 1U - static_cast<uint32_t>(y);
        const uint32_t refOff  = (pos[0] == 0U) ? relPos : ((((pos[1] + 1U) * segLen) + relPos) % laneLen);
        const uint8_t* refPtr  = workspace.data() + ((static_cast<size_t>(refLane) * laneLen + refOff) * 1024U);
        uint8_t* dstPtr        = workspace.data() + ((static_cast<size_t>(pos[2]) * laneLen + curOff) * 1024U);
        argon2Compress(prevPtr, refPtr, dstPtr, pos[0] > 0U);
    }

    /// @brief Validate bounded `Argon2id` dimensions and caller buffer sizes.
    /// @param params Input `Argon2id` parameters.
    /// @param pwdLen Password byte count.
    /// @param saltLen Salt byte count.
    /// @param wsLen Workspace byte count.
    /// @param outLen Derived key byte count.
    /// @return True when all dimensions and spans obey `RFC` 9106 and memory caps.
    static constexpr bool validateParams(
        const Argon2Params& params, size_t pwdLen, size_t saltLen, size_t wsLen, size_t outLen) noexcept
    {
        const bool okCost = (params.timeCost > 0U) && (params.parallelism > 0U) && (params.parallelism <= 4U);
        const bool okMem
            = (params.memoryBlocks <= Argon2Params::kMaxBlocks) && (params.memoryBlocks >= (8U * params.parallelism));
        const bool okLen = (pwdLen <= 0xFFFFFFFFULL) && (saltLen >= 8U) && (saltLen <= 0xFFFFFFFFULL) && (outLen >= 4U)
            && (outLen <= 64U) && (wsLen >= (static_cast<size_t>(params.memoryBlocks) * 1024U));
        return okCost && okMem && okLen;
    }

    /// @brief Fill `Argon2id` pass. @param params Cfg. @param pass Pass. @param addrBlock Tmp. @param workspace Mem.
    static void argon2FillPass(const Argon2Params& params, uint32_t pass, uint8_t addrBlock[1024],
        victorios::types::Span<uint8_t> workspace) noexcept
    {
        const uint32_t segLen = params.memoryBlocks / (4U * params.parallelism);
        for (uint32_t slice = 0U; slice < 4U; ++slice) {
            for (uint32_t lane = 0U; lane < params.parallelism; ++lane) {
                const uint32_t start = ((pass == 0U) && (slice == 0U)) ? 2U : 0U;
                for (uint32_t idx = start; idx < segLen; ++idx) {
                    const uint32_t pos[4] { pass, slice, lane, idx };
                    argon2StepBlock(params, pos, addrBlock, workspace);
                }
            }
        }
    }
};

/// @brief Derive a key with bounded-memory `RFC` 9106 `Argon2id` using caller-supplied workspace.
/// @param password Input password bytes.
/// @param salt Input salt bytes (`>= 8` bytes).
/// @param params Bounded `Argon2id` parameters (`memoryBlocks <= 64`).
/// @param workspace Caller-owned buffer of at least `memoryBlocks * 1024` bytes (zeroed before return).
/// @param out Output derived key buffer (`4..64` bytes).
/// @return True on success, or false when parameters or buffer sizes violate bounds.
/// @satisfies VICTORIOS-CRYPTO-001-04
inline bool argon2idDerive(victorios::types::Span<const uint8_t> password, victorios::types::Span<const uint8_t> salt,
    const Argon2Params& params, victorios::types::Span<uint8_t> workspace, victorios::types::Span<uint8_t> out) noexcept
{
    if (!Argon2Ops::validateParams(params, password.size(), salt.size(), workspace.size(), out.size()))
        return false;
    Argon2Ops::argon2InitLanes(password, salt, params, out.size(), workspace);
    uint8_t addrBlock[1024] {};
    for (uint32_t pass = 0U; pass < params.timeCost; ++pass)
        Argon2Ops::argon2FillPass(params, pass, addrBlock, workspace);
    const uint32_t segLen  = params.memoryBlocks / (4U * params.parallelism);
    const uint32_t laneLen = segLen * 4U;
    uint8_t finalBlock[1024] {};
    for (uint32_t lane = 0U; lane < params.parallelism; ++lane) {
        const uint8_t* lastPtr = workspace.data() + ((static_cast<size_t>(lane) * laneLen + (laneLen - 1U)) * 1024U);
        for (size_t i = 0U; i < 1024U; ++i)
            finalBlock[i] = static_cast<uint8_t>(
                static_cast<unsigned int>(finalBlock[i]) ^ static_cast<unsigned int>(lastPtr[i]));
    }
    Argon2Ops::argon2HPrime(finalBlock, 1024U, out.data(), out.size());
    ChaCha20Block::wipeSecret(addrBlock, sizeof(addrBlock));
    ChaCha20Block::wipeSecret(finalBlock, sizeof(finalBlock));
    ChaCha20Block::wipeSecret(workspace.data(), static_cast<size_t>(params.memoryBlocks) * 1024U);
    return true;
}

} // namespace victorios::crypto
