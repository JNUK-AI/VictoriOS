#pragma once

#include "victorios/crypto/ChaChaPoly1305.hpp"
#include "victorios/crypto/MlKem768.hpp"
#include "victorios/types/Freestanding.hpp"

#include <stddef.h>
#include <stdint.h>

namespace victorios::crypto {

/// @brief Canonical `FIPS` 204 `ML-DSA-65` public key (`1952` bytes).
/// @satisfies VICTORIOS-CRYPTO-003-02
struct MlDsa65PublicKey {
    /// @brief Encoded public key byte size.
    static constexpr size_t kSize = 1952U;
    /// @brief Serialised `rho || t1` public key bytes.
    uint8_t bytes[kSize] {};
};

/// @brief Canonical `FIPS` 204 `ML-DSA-65` secret key (`4032` bytes).
/// @satisfies VICTORIOS-CRYPTO-003-02
struct MlDsa65SecretKey {
    /// @brief Encoded secret key byte size.
    static constexpr size_t kSize = 4032U;
    /// @brief Serialised `rho || K || tr || s1 || s2 || t0` secret key bytes.
    uint8_t bytes[kSize] {};

    /// @brief Default constructor leaving key zeroed.
    constexpr MlDsa65SecretKey() noexcept = default;

    /// @brief Zero secret key material on scope exit.
    ~MlDsa65SecretKey() noexcept
    {
        ChaCha20Block::wipeSecret(bytes, sizeof(bytes));
    }

    /// @brief Deleted copy constructor preventing duplication of signing keys.
    MlDsa65SecretKey(const MlDsa65SecretKey&) = delete;
    /// @brief Deleted copy assignment preventing duplication of signing keys.
    MlDsa65SecretKey& operator=(const MlDsa65SecretKey&) = delete;
    /// @brief Deleted move constructor preventing accidental transfer of signing keys.
    MlDsa65SecretKey(MlDsa65SecretKey&&) = delete;
    /// @brief Deleted move assignment preventing accidental transfer of signing keys.
    MlDsa65SecretKey& operator=(MlDsa65SecretKey&&) = delete;
};

/// @brief Canonical `FIPS` 204 `ML-DSA-65` signature (`3309` bytes).
/// @satisfies VICTORIOS-CRYPTO-003-02
struct MlDsa65Signature {
    /// @brief Encoded signature byte size.
    static constexpr size_t kSize = 3309U;
    /// @brief Serialised `cTilde || z || h` signature bytes.
    uint8_t bytes[kSize] {};
};

/// @brief Internal constant-time polynomial and packing helpers for `FIPS` 204 `ML-DSA-65`.
/// @satisfies VICTORIOS-CRYPTO-003-02
struct DsaOps {
    static constexpr int32_t kQ      = 8380417; ///< `ML-DSA` prime modulus `q = 8380417`.
    static constexpr size_t kK       = 6U; ///< `ML-DSA-65` rows `k = 6`.
    static constexpr size_t kL       = 5U; ///< `ML-DSA-65` columns `l = 5`.
    static constexpr size_t kN       = 256U; ///< Polynomial degree `n = 256`.
    static constexpr uint32_t kD     = 13U; ///< Dropped bits `d = 13`.
    static constexpr size_t kTau     = 49U; ///< Challenge weight `tau = 49`.
    static constexpr int32_t kEta    = 4; ///< Secret bound `eta = 4`.
    static constexpr int32_t kBeta   = 196; ///< `beta = tau * eta = 196`.
    static constexpr int32_t kGamma1 = 524288; ///< Masking range `gamma1 = 2^19`.
    static constexpr int32_t kGamma2 = 261888; ///< Decomposition divisor `gamma2 = (q - 1) / 32 = 261888`.
    static constexpr size_t kOmega   = 55U; ///< Maximum hint ones count `omega = 55`.

    /// @brief Polynomial modulo `8380417` with signed 32-bit coefficients.
    /// @satisfies VICTORIOS-CRYPTO-003-02
    struct Poly {
        /// @brief Polynomial coefficients.
        int32_t c[kN] {};
    };

    /// @brief Arithmetic right shift. @param v Value. @param bits Shift `[1, 31]`. @return Shifted value.
    static constexpr int32_t asr32(int32_t v, unsigned int bits) noexcept
    {
        return (v >= 0) ? static_cast<int32_t>(static_cast<uint32_t>(v) >> bits)
                        : -static_cast<int32_t>((static_cast<uint32_t>(-v - 1) >> bits) + 1U);
    }

    /// @brief Compute `1753^bitrev8(idx) mod q`. @param idx Index `[0, 255]`. @return Twiddle factor.
    static constexpr int32_t dsaZeta(size_t idx) noexcept
    {
        size_t br = 0U;
        for (size_t b = 0U; b < 8U; ++b)
            br = (br << 1U) | ((idx >> b) & 1U);
        int64_t res  = 1;
        int64_t base = 1753;
        for (size_t e = br; e > 0U; e >>= 1U) {
            if ((e & 1U) != 0U)
                res = (res * base) % kQ;
            base = (base * base) % kQ;
        }
        return static_cast<int32_t>(res);
    }

    /// @brief Reduce `a` into `[-q, q)`. @param a Input integer. @return Reduced value.
    static constexpr int32_t reduce32(int32_t a) noexcept
    {
        return a - (asr32(a + static_cast<int32_t>(1U << 22U), 23U) * kQ);
    }

    /// @brief Reduce canonically into `[0, q-1]`. @param a Input value. @return Canonical value.
    static constexpr int32_t caddQ(int32_t a) noexcept
    {
        int32_t r = reduce32(a);
        r += (r < 0) ? kQ : 0;
        r -= kQ;
        r += (r < 0) ? kQ : 0;
        return r;
    }

    /// @brief Execute forward `ML-DSA` `NTT` in place.
    /// @param p Polynomial updated in place.
    // misra-cpp23-exempt: MISRA-M23-020 (constexpr-cpp23) - mutates polynomial by reference
    static void ntt(Poly& p) noexcept
    {
        size_t k = 0U;
        for (size_t len = 128U; len > 0U; len >>= 1U) {
            for (size_t start = 0U; start < kN; start += (2U * len)) {
                const int64_t zeta = dsaZeta(++k);
                for (size_t j = start; j < (start + len); ++j) {
                    const int32_t t = static_cast<int32_t>((zeta * p.c[j + len]) % kQ);
                    p.c[j + len]    = reduce32(p.c[j] - t);
                    p.c[j]          = reduce32(p.c[j] + t);
                }
            }
        }
    }

    /// @brief Execute inverse `ML-DSA` `NTT` in place.
    /// @param p Polynomial updated in place.
    // misra-cpp23-exempt: MISRA-M23-020 (constexpr-cpp23) - mutates polynomial by reference
    static void invNtt(Poly& p) noexcept
    {
        size_t k = 256U;
        for (size_t len = 1U; len < kN; len <<= 1U) {
            for (size_t start = 0U; start < kN; start += (2U * len)) {
                const int64_t zeta = static_cast<int64_t>(kQ) - dsaZeta(--k);
                for (size_t j = start; j < (start + len); ++j) {
                    const int32_t t = p.c[j];
                    p.c[j]          = reduce32(t + p.c[j + len]);
                    p.c[j + len]    = static_cast<int32_t>((zeta * (t - p.c[j + len])) % kQ);
                }
            }
        }
        for (size_t i = 0U; i < kN; ++i)
            p.c[i] = reduce32(static_cast<int32_t>((static_cast<int64_t>(p.c[i]) * 8347681LL) % kQ));
    }

    /// @brief Pointwise accumulate `a * b` in `NTT` domain into `out`.
    /// @param a First polynomial.
    /// @param b Second polynomial.
    /// @param out Output accumulator.
    static void pointwiseMulAdd(const Poly& a, const Poly& b, Poly& out) noexcept
    {
        for (size_t i = 0U; i < kN; ++i)
            out.c[i] = reduce32(out.c[i] + static_cast<int32_t>((static_cast<int64_t>(a.c[i]) * b.c[i]) % kQ));
    }

    /// @brief Split `r` into `(r1, r0)`. @param r Input. @param r1 High bits. @param r0 Low bits.
    // misra-cpp23-exempt: MISRA-M23-020 (constexpr-cpp23) - writes output pair by reference
    static constexpr void power2Round(int32_t r, int32_t& r1, int32_t& r0) noexcept
    {
        const uint32_t c = static_cast<uint32_t>(caddQ(r));
        const uint32_t h = (c + (1U << (kD - 1U)) - 1U) >> kD;
        r1               = static_cast<int32_t>(h);
        r0               = static_cast<int32_t>(c) - static_cast<int32_t>(h << kD);
    }

    /// @brief Branchless `Decompose(a)`. @param a Input. @param a1 High part. @param a0 Low part.
    // misra-cpp23-exempt: MISRA-M23-020 (constexpr-cpp23) - writes output pair by reference
    static constexpr void decompose(int32_t a, int32_t& a1, int32_t& a0) noexcept
    {
        const uint32_t c = static_cast<uint32_t>(caddQ(a));
        uint32_t hi      = (c + 127U) >> 7U;
        hi               = ((hi * 1025U) + (1U << 21U)) >> 22U;
        hi &= 15U;
        int32_t lo = static_cast<int32_t>(c) - static_cast<int32_t>(hi * static_cast<uint32_t>(2 * kGamma2));
        lo -= (lo > ((kQ - 1) / 2)) ? kQ : 0;
        a1 = static_cast<int32_t>(hi);
        a0 = lo;
    }

    /// @brief Compute `MakeHint(z, r)`. @param z Offset. @param r Base. @return Hint bit.
    static constexpr int32_t makeHint(int32_t z, int32_t r) noexcept
    {
        int32_t r1 = 0;
        int32_t r0 = 0;
        int32_t v1 = 0;
        int32_t v0 = 0;
        decompose(r, r1, r0);
        decompose(r + z, v1, v0);
        return (r1 != v1) ? 1 : 0;
    }

    /// @brief Apply `UseHint(h, r)`. @param h Hint bit. @param r Base value. @return High bits.
    static constexpr int32_t useHint(int32_t h, int32_t r) noexcept
    {
        int32_t a1 = 0;
        int32_t a0 = 0;
        decompose(r, a1, a0);
        if (h == 0)
            return a1;
        const uint32_t u = static_cast<uint32_t>(a1);
        return static_cast<int32_t>((a0 > 0) ? ((u + 1U) & 15U) : ((u + 15U) & 15U));
    }

    /// @brief Sample `A[row][col]` from `SHAKE128`. @param rho Seed. @param row Row. @param col Col. @param out Poly.
    static void expandAEntry(const uint8_t rho[32], uint8_t row, uint8_t col, Poly& out) noexcept
    {
        uint8_t seed[34] {};
        for (size_t i = 0U; i < 32U; ++i)
            seed[i] = rho[i];
        seed[32] = col;
        seed[33] = row;
        KeccakSponge sp;
        sp.init(168U, 0x1FU);
        sp.absorb(victorios::types::Span<const uint8_t>(seed, 34U));
        sp.finalizeAbsorb();
        size_t count = 0U;
        uint8_t buf[168] {};
        while (count < kN) {
            sp.squeeze(victorios::types::Span<uint8_t>(buf, sizeof(buf)));
            for (size_t i = 0U; (i + 3U <= sizeof(buf)) && (count < kN); i += 3U) {
                const uint32_t val = (static_cast<uint32_t>(buf[i]) | (static_cast<uint32_t>(buf[i + 1U]) << 8U)
                                         | (static_cast<uint32_t>(buf[i + 2U]) << 16U))
                    & 0x7FFFFFU;
                if (val < static_cast<uint32_t>(kQ))
                    out.c[count++] = static_cast<int32_t>(val);
            }
        }
    }

    /// @brief Sample secret poly in `[-4, 4]`. @param rhoPrime Seed. @param nonce Counter. @param out Poly.
    static void sampleEta4(const uint8_t rhoPrime[64], uint16_t nonce, Poly& out) noexcept
    {
        uint8_t seed[66] {};
        for (size_t i = 0U; i < 64U; ++i)
            seed[i] = rhoPrime[i];
        seed[64] = static_cast<uint8_t>(static_cast<unsigned int>(nonce) & 0xFFU);
        seed[65] = static_cast<uint8_t>((static_cast<unsigned int>(nonce) >> 8U) & 0xFFU);
        KeccakSponge sp;
        sp.init(136U, 0x1FU);
        sp.absorb(victorios::types::Span<const uint8_t>(seed, 66U));
        sp.finalizeAbsorb();
        size_t count = 0U;
        uint8_t buf[136] {};
        while (count < kN) {
            sp.squeeze(victorios::types::Span<uint8_t>(buf, sizeof(buf)));
            for (size_t i = 0U; (i < sizeof(buf)) && (count < kN); ++i) {
                const uint32_t t0 = static_cast<uint32_t>(buf[i]) & 0x0FU;
                const uint32_t t1 = static_cast<uint32_t>(buf[i]) >> 4U;
                if (t0 < 9U)
                    out.c[count++] = kEta - static_cast<int32_t>(t0);
                if ((t1 < 9U) && (count < kN))
                    out.c[count++] = kEta - static_cast<int32_t>(t1);
            }
        }
        ChaCha20Block::wipeSecret(seed, sizeof(seed));
    }

    /// @brief Sample challenge poly `c`. @param cTilde Digest. @param out Poly.
    static void sampleInBall(const uint8_t cTilde[48], Poly& out) noexcept
    {
        for (size_t i = 0U; i < kN; ++i)
            out.c[i] = 0;
        KeccakSponge sp;
        sp.init(136U, 0x1FU);
        sp.absorb(victorios::types::Span<const uint8_t>(cTilde, 48U));
        sp.finalizeAbsorb();
        uint8_t buf[136] {};
        sp.squeeze(victorios::types::Span<uint8_t>(buf, sizeof(buf)));
        uint64_t signs = 0ULL;
        for (size_t i = 0U; i < 8U; ++i)
            signs |= static_cast<uint64_t>(buf[i]) << (i * 8U);
        size_t pos = 8U;
        for (size_t i = kN - kTau; i < kN; ++i) {
            uint8_t j = 0U;
            do {
                if (pos >= sizeof(buf)) {
                    sp.squeeze(victorios::types::Span<uint8_t>(buf, sizeof(buf)));
                    pos = 0U;
                }
                j = buf[pos++];
            } while (j > i);
            out.c[i] = out.c[j];
            out.c[j] = 1 - static_cast<int32_t>(2ULL * (signs & 1ULL));
            signs >>= 1U;
        }
    }

    /// @brief Pack 10-bit `t1` poly. @param p Poly. @param out 320-byte buffer.
    static void packT1(const Poly& p, uint8_t out[320]) noexcept
    {
        for (size_t i = 0U; i < 64U; ++i) {
            const uint32_t a   = static_cast<uint32_t>(p.c[4U * i]) & 0x3FFU;
            const uint32_t b   = static_cast<uint32_t>(p.c[(4U * i) + 1U]) & 0x3FFU;
            const uint32_t c   = static_cast<uint32_t>(p.c[(4U * i) + 2U]) & 0x3FFU;
            const uint32_t d   = static_cast<uint32_t>(p.c[(4U * i) + 3U]) & 0x3FFU;
            out[5U * i]        = static_cast<uint8_t>(a & 0xFFU);
            out[(5U * i) + 1U] = static_cast<uint8_t>((a >> 8U) | ((b & 0x3FU) << 2U));
            out[(5U * i) + 2U] = static_cast<uint8_t>((b >> 6U) | ((c & 0x0FU) << 4U));
            out[(5U * i) + 3U] = static_cast<uint8_t>((c >> 4U) | ((d & 0x03U) << 6U));
            out[(5U * i) + 4U] = static_cast<uint8_t>(d >> 2U);
        }
    }

    /// @brief Unpack 10-bit `t1` poly. @param in 320-byte buffer. @param out Poly.
    static void unpackT1(const uint8_t in[320], Poly& out) noexcept
    {
        for (size_t i = 0U; i < 64U; ++i) {
            const uint32_t b0    = in[5U * i];
            const uint32_t b1    = in[(5U * i) + 1U];
            const uint32_t b2    = in[(5U * i) + 2U];
            const uint32_t b3    = in[(5U * i) + 3U];
            const uint32_t b4    = in[(5U * i) + 4U];
            out.c[4U * i]        = static_cast<int32_t>((b0 | (b1 << 8U)) & 0x3FFU);
            out.c[(4U * i) + 1U] = static_cast<int32_t>(((b1 >> 2U) | (b2 << 6U)) & 0x3FFU);
            out.c[(4U * i) + 2U] = static_cast<int32_t>(((b2 >> 4U) | (b3 << 4U)) & 0x3FFU);
            out.c[(4U * i) + 3U] = static_cast<int32_t>(((b3 >> 6U) | (b4 << 2U)) & 0x3FFU);
        }
    }

    /// @brief Pack 4-bit `eta=4` poly. @param p Poly. @param out 128-byte buffer.
    static void packEta4(const Poly& p, uint8_t out[128]) noexcept
    {
        for (size_t i = 0U; i < 128U; ++i) {
            const uint32_t t0 = static_cast<uint32_t>(kEta - p.c[2U * i]) & 0x0FU;
            const uint32_t t1 = static_cast<uint32_t>(kEta - p.c[(2U * i) + 1U]) & 0x0FU;
            out[i]            = static_cast<uint8_t>(t0 | (t1 << 4U));
        }
    }

    /// @brief Unpack 4-bit `eta=4` poly. @param in 128-byte buffer. @param out Poly.
    static void unpackEta4(const uint8_t in[128], Poly& out) noexcept
    {
        for (size_t i = 0U; i < 128U; ++i) {
            const unsigned int byte = static_cast<unsigned int>(in[i]);
            out.c[2U * i]           = kEta - static_cast<int32_t>(byte & 0x0FU);
            out.c[(2U * i) + 1U]    = kEta - static_cast<int32_t>(byte >> 4U);
        }
    }

    /// @brief Pack 13-bit `t0` poly. @param p Poly. @param out 416-byte buffer.
    static void packT0(const Poly& p, uint8_t out[416]) noexcept
    {
        for (size_t i = 0U; i < 416U; ++i)
            out[i] = 0U;
        size_t bitPos = 0U;
        for (size_t i = 0U; i < kN; ++i) {
            const uint32_t val = static_cast<uint32_t>(static_cast<int32_t>(1U << (kD - 1U)) - p.c[i]) & 0x1FFFU;
            for (size_t b = 0U; b < kD; ++b) {
                out[bitPos >> 3U] = static_cast<uint8_t>(
                    static_cast<unsigned int>(out[bitPos >> 3U]) | (((val >> b) & 1U) << (bitPos & 7U)));
                ++bitPos;
            }
        }
    }

    /// @brief Unpack 13-bit `t0` poly. @param in 416-byte buffer. @param out Poly.
    static void unpackT0(const uint8_t in[416], Poly& out) noexcept
    {
        size_t bitPos = 0U;
        for (size_t i = 0U; i < kN; ++i) {
            uint32_t val = 0U;
            for (size_t b = 0U; b < kD; ++b) {
                val |= ((static_cast<uint32_t>(in[bitPos >> 3U]) >> (bitPos & 7U)) & 1U) << b;
                ++bitPos;
            }
            out.c[i] = static_cast<int32_t>(1U << (kD - 1U)) - static_cast<int32_t>(val);
        }
    }

    /// @brief Pack 20-bit `z` poly. @param p Poly. @param out 640-byte buffer.
    static void packZ(const Poly& p, uint8_t out[640]) noexcept
    {
        for (size_t i = 0U; i < 128U; ++i) {
            const uint32_t t0  = static_cast<uint32_t>(kGamma1 - p.c[2U * i]);
            const uint32_t t1  = static_cast<uint32_t>(kGamma1 - p.c[(2U * i) + 1U]);
            out[5U * i]        = static_cast<uint8_t>(t0);
            out[(5U * i) + 1U] = static_cast<uint8_t>(t0 >> 8U);
            out[(5U * i) + 2U] = static_cast<uint8_t>((t0 >> 16U) | (t1 << 4U));
            out[(5U * i) + 3U] = static_cast<uint8_t>(t1 >> 4U);
            out[(5U * i) + 4U] = static_cast<uint8_t>(t1 >> 12U);
        }
    }

    /// @brief Unpack and norm-check `z`. @param in 640-byte buffer. @param out Poly. @return True if in range.
    static bool unpackZChecked(const uint8_t in[640], Poly& out) noexcept
    {
        for (size_t i = 0U; i < 128U; ++i) {
            const uint32_t t0 = (static_cast<uint32_t>(in[5U * i]) | (static_cast<uint32_t>(in[(5U * i) + 1U]) << 8U)
                                    | (static_cast<uint32_t>(in[(5U * i) + 2U]) << 16U))
                & 0xFFFFFU;
            const uint32_t t1
                = ((static_cast<uint32_t>(in[(5U * i) + 2U]) >> 4U) | (static_cast<uint32_t>(in[(5U * i) + 3U]) << 4U)
                      | (static_cast<uint32_t>(in[(5U * i) + 4U]) << 12U))
                & 0xFFFFFU;
            const int32_t z0 = kGamma1 - static_cast<int32_t>(t0);
            const int32_t z1 = kGamma1 - static_cast<int32_t>(t1);
            if ((z0 >= (kGamma1 - kBeta)) || (z0 <= -(kGamma1 - kBeta)) || (z1 >= (kGamma1 - kBeta))
                || (z1 <= -(kGamma1 - kBeta)))
                return false;
            out.c[2U * i]        = z0;
            out.c[(2U * i) + 1U] = z1;
        }
        return true;
    }

    /// @brief Expand masking poly `y`. @param rhoPrime Seed. @param kappa Counter. @param out Poly.
    static void expandMask(const uint8_t rhoPrime[64], uint16_t kappa, Poly& out) noexcept
    {
        uint8_t seed[66] {};
        for (size_t i = 0U; i < 64U; ++i)
            seed[i] = rhoPrime[i];
        seed[64] = static_cast<uint8_t>(static_cast<unsigned int>(kappa) & 0xFFU);
        seed[65] = static_cast<uint8_t>((static_cast<unsigned int>(kappa) >> 8U) & 0xFFU);
        uint8_t buf[640] {};
        KeccakSponge sp;
        sp.init(136U, 0x1FU);
        sp.absorb(victorios::types::Span<const uint8_t>(seed, 66U));
        sp.finalizeAbsorb();
        sp.squeeze(victorios::types::Span<uint8_t>(buf, sizeof(buf)));
        for (size_t i = 0U; i < 128U; ++i) {
            const uint32_t t0 = (static_cast<uint32_t>(buf[5U * i]) | (static_cast<uint32_t>(buf[(5U * i) + 1U]) << 8U)
                                    | (static_cast<uint32_t>(buf[(5U * i) + 2U]) << 16U))
                & 0xFFFFFU;
            const uint32_t t1
                = ((static_cast<uint32_t>(buf[(5U * i) + 2U]) >> 4U) | (static_cast<uint32_t>(buf[(5U * i) + 3U]) << 4U)
                      | (static_cast<uint32_t>(buf[(5U * i) + 4U]) << 12U))
                & 0xFFFFFU;
            out.c[2U * i]        = kGamma1 - static_cast<int32_t>(t0);
            out.c[(2U * i) + 1U] = kGamma1 - static_cast<int32_t>(t1);
        }
        ChaCha20Block::wipeSecret(seed, sizeof(seed));
        ChaCha20Block::wipeSecret(buf, sizeof(buf));
    }

    /// @brief Pack 4-bit `w1` poly. @param p Poly. @param out 128-byte buffer.
    static void packW1(const Poly& p, uint8_t out[128]) noexcept
    {
        for (size_t i = 0U; i < 128U; ++i)
            out[i] = static_cast<uint8_t>((static_cast<uint32_t>(p.c[2U * i]) & 0x0FU)
                | ((static_cast<uint32_t>(p.c[(2U * i) + 1U]) & 0x0FU) << 4U));
    }

    /// @brief Check infinity norm `|c| < bound`. @param p Poly. @param bound Limit. @return True if bounded.
    static constexpr bool checkNorm(const Poly& p, int32_t bound) noexcept
    {
        uint32_t bad = 0U;
        for (size_t i = 0U; i < kN; ++i) {
            const int32_t absVal = (p.c[i] < 0) ? -p.c[i] : p.c[i];
            bad |= static_cast<uint32_t>(bound - 1 - absVal);
        }
        return (bad & 0x80000000U) == 0U;
    }

    /// @brief Compute `mu`. @param tr Public hash. @param msg Message. @param muOut 64-byte output.
    static void computeMu(const uint8_t tr[64], victorios::types::Span<const uint8_t> msg, uint8_t muOut[64]) noexcept
    {
        const uint8_t prefix[2] { 0U, 0U };
        KeccakSponge sp;
        sp.init(136U, 0x1FU);
        sp.absorb(victorios::types::Span<const uint8_t>(tr, 64U));
        sp.absorb(victorios::types::Span<const uint8_t>(prefix, 2U));
        sp.absorb(msg);
        sp.finalizeAbsorb();
        sp.squeeze(victorios::types::Span<uint8_t>(muOut, 64U));
    }

    /// @brief Squeeze challenge `cTilde`. @param mu Digest. @param w1Packed High bits. @param out 48-byte output.
    static void hashChallenge(const uint8_t mu[64], const uint8_t w1Packed[768], uint8_t out[48]) noexcept
    {
        KeccakSponge cSp;
        cSp.init(136U, 0x1FU);
        cSp.absorb(victorios::types::Span<const uint8_t>(mu, 64U));
        cSp.absorb(victorios::types::Span<const uint8_t>(w1Packed, 768U));
        cSp.finalizeAbsorb();
        cSp.squeeze(victorios::types::Span<uint8_t>(out, 48U));
    }

    /// @brief Compute and pack `t` rows. @param rhoPrime Seed. @param s1Hat Secret. @param pk Public. @param sk
    /// Private.
    static void keyGenPackMatrixRows(
        const uint8_t rhoPrime[64], const Poly s1Hat[5], MlDsa65PublicKey& pk, MlDsa65SecretKey& sk) noexcept
    {
        for (size_t i = 0U; i < 6U; ++i) {
            Poly s2;
            sampleEta4(rhoPrime, static_cast<uint16_t>(5U + i), s2);
            packEta4(s2, sk.bytes + 768U + (i * 128U));
            Poly t {};
            for (size_t j = 0U; j < 5U; ++j) {
                Poly a;
                expandAEntry(pk.bytes, static_cast<uint8_t>(i), static_cast<uint8_t>(j), a);
                pointwiseMulAdd(a, s1Hat[j], t);
            }
            invNtt(t);
            Poly t1;
            Poly t0;
            for (size_t c = 0U; c < 256U; ++c)
                power2Round(t.c[c] + s2.c[c], t1.c[c], t0.c[c]);
            packT1(t1, pk.bytes + 32U + (i * 320U));
            packT0(t0, sk.bytes + 1536U + (i * 416U));
        }
    }

    /// @brief Unpack secret `NTT` vectors. @param sk Key. @param s1Hat Vec1. @param s2Hat Vec2. @param t0Hat Low.
    static void unpackSecretVectors(const MlDsa65SecretKey& sk, Poly s1Hat[5], Poly s2Hat[6], Poly t0Hat[6]) noexcept
    {
        for (size_t j = 0U; j < 5U; ++j) {
            unpackEta4(sk.bytes + 128U + (j * 128U), s1Hat[j]);
            ntt(s1Hat[j]);
        }
        for (size_t i = 0U; i < 6U; ++i) {
            unpackEta4(sk.bytes + 768U + (i * 128U), s2Hat[i]);
            ntt(s2Hat[i]);
            unpackT0(sk.bytes + 1536U + (i * 416U), t0Hat[i]);
            ntt(t0Hat[i]);
        }
    }

    /// @brief Build row hints. @param wRow W. @param s2t0 Pair. @param cPoly C. @param hDst Out. @param hCount Count.
    /// @return True if ok.
    static bool makeRowHints(
        const Poly& wRow, const Poly s2t0[2], const Poly& cPoly, uint8_t* hDst, size_t& hCount) noexcept
    {
        Poly cs2 {};
        Poly ct0 {};
        pointwiseMulAdd(cPoly, s2t0[0], cs2);
        invNtt(cs2);
        pointwiseMulAdd(cPoly, s2t0[1], ct0);
        invNtt(ct0);
        Poly rSub;
        for (size_t c = 0U; c < 256U; ++c) {
            int32_t r1 = 0;
            int32_t r0 = 0;
            decompose(wRow.c[c] - cs2.c[c], r1, r0);
            rSub.c[c] = r0;
        }
        if (!checkNorm(rSub, kGamma2 - kBeta) || !checkNorm(ct0, kGamma2))
            return false;
        for (size_t c = 0U; c < 256U; ++c) {
            if (makeHint(-ct0.c[c], wRow.c[c] - cs2.c[c] + ct0.c[c]) != 0) {
                if (hCount >= kOmega)
                    return false;
                hDst[hCount++] = static_cast<uint8_t>(c);
            }
        }
        return true;
    }

    /// @brief Build `w1` for signing. @param rho Seed. @param yHat Mask. @param wOut W. @param w1Packed Out.
    static void signBuildW1(const uint8_t rho[32], const Poly yHat[5], Poly wOut[6], uint8_t w1Packed[768]) noexcept
    {
        for (size_t i = 0U; i < 6U; ++i) {
            for (size_t j = 0U; j < 5U; ++j) {
                Poly a;
                expandAEntry(rho, static_cast<uint8_t>(i), static_cast<uint8_t>(j), a);
                pointwiseMulAdd(a, yHat[j], wOut[i]);
            }
            invNtt(wOut[i]);
            Poly w1;
            int32_t dummy = 0;
            for (size_t c = 0U; c < 256U; ++c)
                decompose(wOut[i].c[c], w1.c[c], dummy);
            packW1(w1, w1Packed + (i * 128U));
        }
    }

    /// @brief Zeroise temporary signing polynomials. @param s1 Secret one. @param s2 Secret two. @param t0 Low bits.
    /// @param y Mask. @param yh Transform.
    static void wipeSignPolys(Poly s1[5], Poly s2[6], Poly t0[6], Poly y[5], Poly yh[5]) noexcept
    {
        ChaCha20Block::wipeSecret(s1, sizeof(Poly) * 5U);
        ChaCha20Block::wipeSecret(s2, sizeof(Poly) * 6U);
        ChaCha20Block::wipeSecret(t0, sizeof(Poly) * 6U);
        ChaCha20Block::wipeSecret(y, sizeof(Poly) * 5U);
        ChaCha20Block::wipeSecret(yh, sizeof(Poly) * 5U);
    }

    /// @brief Execute one signing attempt. @param sk Key. @param mu Mu. @param rhoPrime Seed. @param kappa Ctr. @param
    /// sig Sig. @return True if valid.
    static bool signAttempt(const MlDsa65SecretKey& sk, const uint8_t mu[64], const uint8_t rhoPrime[64],
        uint16_t kappa, MlDsa65Signature& sig) noexcept
    {
        Poly s1Hat[5] {};
        Poly s2Hat[6] {};
        Poly t0Hat[6] {};
        unpackSecretVectors(sk, s1Hat, s2Hat, t0Hat);
        Poly y[5] {};
        Poly yHat[5] {};
        for (size_t j = 0U; j < 5U; ++j) {
            expandMask(rhoPrime, static_cast<uint16_t>(kappa + j), y[j]);
            yHat[j] = y[j];
            ntt(yHat[j]);
        }
        Poly w[6] {};
        uint8_t w1Packed[768] {};
        signBuildW1(sk.bytes, yHat, w, w1Packed);
        hashChallenge(mu, w1Packed, sig.bytes);
        Poly cPoly;
        sampleInBall(sig.bytes, cPoly);
        ntt(cPoly);
        bool ok = true;
        for (size_t j = 0U; (j < 5U) && ok; ++j) {
            Poly z {};
            pointwiseMulAdd(cPoly, s1Hat[j], z);
            invNtt(z);
            for (size_t c = 0U; c < 256U; ++c)
                z.c[c] = reduce32(y[j].c[c] + z.c[c]);
            ok = checkNorm(z, kGamma1 - kBeta);
            if (ok)
                packZ(z, sig.bytes + 48U + (j * 640U));
            ChaCha20Block::wipeSecret(&z, sizeof(z));
        }
        size_t hCount = 0U;
        uint8_t* hDst = sig.bytes + 3248U;
        for (size_t i = 0U; (i < 61U) && ok; ++i)
            hDst[i] = 0U;
        for (size_t i = 0U; (i < 6U) && ok; ++i) {
            const Poly pair[2] { s2Hat[i], t0Hat[i] };
            ok               = makeRowHints(w[i], pair, cPoly, hDst, hCount);
            hDst[kOmega + i] = static_cast<uint8_t>(hCount);
        }
        wipeSignPolys(s1Hat, s2Hat, t0Hat, y, yHat);
        if (!ok)
            ChaCha20Block::wipeSecret(sig.bytes, sizeof(sig.bytes));
        return ok;
    }

    /// @brief Verify one row. @param pk Public. @param zHat Z. @param cPoly C. @param rowHints Hints+row. @param
    /// outPacked Out.
    static void verifyComputeRow(const MlDsa65PublicKey& pk, const Poly zHat[5], const Poly& cPoly,
        const uint8_t rowHints[257], uint8_t outPacked[128]) noexcept
    {
        const size_t row = rowHints[256];
        Poly t1;
        unpackT1(pk.bytes + 32U + (row * 320U), t1);
        for (size_t c = 0U; c < 256U; ++c)
            t1.c[c] = static_cast<int32_t>(static_cast<uint32_t>(t1.c[c]) << kD);
        ntt(t1);
        Poly wApprox {};
        for (size_t j = 0U; j < 5U; ++j) {
            Poly a;
            expandAEntry(pk.bytes, static_cast<uint8_t>(row), static_cast<uint8_t>(j), a);
            pointwiseMulAdd(a, zHat[j], wApprox);
        }
        Poly ct1 {};
        pointwiseMulAdd(cPoly, t1, ct1);
        for (size_t c = 0U; c < 256U; ++c)
            wApprox.c[c] = reduce32(wApprox.c[c] - ct1.c[c]);
        invNtt(wApprox);
        Poly w1;
        for (size_t c = 0U; c < 256U; ++c)
            w1.c[c] = useHint(rowHints[c], wApprox.c[c]);
        packW1(w1, outPacked);
    }
};

/// @brief Generate an `FIPS` 204 `ML-DSA-65` keypair from a 32-byte seed.
/// @param seed Input 32-byte seed.
/// @param pk Output 1952-byte public key.
/// @param sk Output 4032-byte secret key.
/// @satisfies VICTORIOS-CRYPTO-003-02
inline void mlDsa65KeyGen(const uint8_t seed[32], MlDsa65PublicKey& pk, MlDsa65SecretKey& sk) noexcept
{
    uint8_t extSeed[34] {};
    for (size_t i = 0U; i < 32U; ++i)
        extSeed[i] = seed[i];
    extSeed[32] = 6U;
    extSeed[33] = 5U;
    uint8_t hOut[128] {};
    KeccakSponge sp;
    sp.init(136U, 0x1FU);
    sp.absorb(victorios::types::Span<const uint8_t>(extSeed, 34U));
    sp.finalizeAbsorb();
    sp.squeeze(victorios::types::Span<uint8_t>(hOut, 128U));
    DsaOps::Poly s1Hat[5] {};
    for (size_t j = 0U; j < 5U; ++j) {
        DsaOps::Poly s1;
        DsaOps::sampleEta4(hOut + 32U, static_cast<uint16_t>(j), s1);
        DsaOps::packEta4(s1, sk.bytes + 128U + (j * 128U));
        s1Hat[j] = s1;
        DsaOps::ntt(s1Hat[j]);
    }
    for (size_t i = 0U; i < 32U; ++i) {
        pk.bytes[i]       = hOut[i];
        sk.bytes[i]       = hOut[i];
        sk.bytes[32U + i] = hOut[96U + i];
    }
    DsaOps::keyGenPackMatrixRows(hOut + 32U, s1Hat, pk, sk);
    KeccakSponge trSp;
    trSp.init(136U, 0x1FU);
    trSp.absorb(victorios::types::Span<const uint8_t>(pk.bytes, sizeof(pk.bytes)));
    trSp.finalizeAbsorb();
    trSp.squeeze(victorios::types::Span<uint8_t>(sk.bytes + 64U, 64U));
    ChaCha20Block::wipeSecret(s1Hat, sizeof(s1Hat));
    ChaCha20Block::wipeSecret(hOut, sizeof(hOut));
}

/// @brief Sign a message using bounded-loop `FIPS` 204 `ML-DSA-65`.
/// @param sk Secret key.
/// @param msg Message bytes.
/// @param rnd 32-byte hedged randomness (all zero for deterministic signing).
/// @param sig Output 3309-byte signature.
/// @return True when signing succeeds within `256` rejection attempts.
/// @satisfies VICTORIOS-CRYPTO-003-02
inline bool mlDsa65Sign(const MlDsa65SecretKey& sk, victorios::types::Span<const uint8_t> msg, const uint8_t rnd[32],
    MlDsa65Signature& sig) noexcept
{
    uint8_t mu[64] {};
    DsaOps::computeMu(sk.bytes + 64U, msg, mu);
    uint8_t rhoPrime[64] {};
    KeccakSponge sp;
    sp.init(136U, 0x1FU);
    sp.absorb(victorios::types::Span<const uint8_t>(sk.bytes + 32U, 32U));
    sp.absorb(victorios::types::Span<const uint8_t>(rnd, 32U));
    sp.absorb(victorios::types::Span<const uint8_t>(mu, 64U));
    sp.finalizeAbsorb();
    sp.squeeze(victorios::types::Span<uint8_t>(rhoPrime, 64U));
    bool signedOk = false;
    for (uint32_t attempt = 0U; attempt < 256U; ++attempt) {
        if (DsaOps::signAttempt(sk, mu, rhoPrime, static_cast<uint16_t>(attempt * 5U), sig)) {
            signedOk = true;
            break;
        }
    }
    ChaCha20Block::wipeSecret(mu, sizeof(mu));
    ChaCha20Block::wipeSecret(rhoPrime, sizeof(rhoPrime));
    if (!signedOk)
        ChaCha20Block::wipeSecret(sig.bytes, sizeof(sig.bytes));
    return signedOk;
}

/// @brief Verify a canonical `FIPS` 204 `ML-DSA-65` signature.
/// @param pk Public key.
/// @param msg Message bytes.
/// @param sig Candidate 3309-byte signature.
/// @return True when norm, hint encoding, and challenge digest all match.
/// @satisfies VICTORIOS-CRYPTO-003-02
inline bool mlDsa65Verify(
    const MlDsa65PublicKey& pk, victorios::types::Span<const uint8_t> msg, const MlDsa65Signature& sig) noexcept
{
    DsaOps::Poly zHat[5] {};
    for (size_t j = 0U; j < 5U; ++j) {
        if (!DsaOps::unpackZChecked(sig.bytes + 48U + (j * 640U), zHat[j]))
            return false;
        DsaOps::ntt(zHat[j]);
    }
    uint8_t tr[64] {};
    KeccakSponge trSp;
    trSp.init(136U, 0x1FU);
    trSp.absorb(victorios::types::Span<const uint8_t>(pk.bytes, sizeof(pk.bytes)));
    trSp.finalizeAbsorb();
    trSp.squeeze(victorios::types::Span<uint8_t>(tr, 64U));
    uint8_t mu[64] {};
    DsaOps::computeMu(tr, msg, mu);
    DsaOps::Poly cPoly;
    DsaOps::sampleInBall(sig.bytes, cPoly);
    DsaOps::ntt(cPoly);
    const uint8_t* hSrc = sig.bytes + 3248U;
    size_t hCursor      = 0U;
    uint8_t w1Packed[768] {};
    for (size_t i = 0U; i < 6U; ++i) {
        const size_t hEnd = hSrc[DsaOps::kOmega + i];
        if ((hEnd < hCursor) || (hEnd > DsaOps::kOmega))
            return false;
        uint8_t rowHints[257] {};
        for (size_t k = hCursor; k < hEnd; ++k) {
            if ((k > hCursor) && (hSrc[k] <= hSrc[k - 1U]))
                return false;
            rowHints[hSrc[k]] = 1U;
        }
        rowHints[256] = static_cast<uint8_t>(i);
        hCursor       = hEnd;
        DsaOps::verifyComputeRow(pk, zHat, cPoly, rowHints, w1Packed + (i * 128U));
    }
    for (size_t k = hCursor; k < DsaOps::kOmega; ++k) {
        if (hSrc[k] != 0U)
            return false;
    }
    uint8_t cPrime[48] {};
    DsaOps::hashChallenge(mu, w1Packed, cPrime);
    return ctEqual(sig.bytes, cPrime, 48U);
}

} // namespace victorios::crypto
