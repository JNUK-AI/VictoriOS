#pragma once

#include "victorios/crypto/ChaChaPoly1305.hpp"
#include "victorios/types/Freestanding.hpp"

#include <stddef.h>
#include <stdint.h>

namespace victorios::crypto {

/// @brief `FIPS` 202 `Keccak`-f[1600] sponge implementing `SHA3`-256, `SHA3`-512, `SHAKE128`, and `SHAKE256`.
/// @satisfies VICTORIOS-CRYPTO-003-01
struct KeccakSponge {
    /// @brief 25-lane 1600-bit `Keccak` state.
    uint64_t st[25] {};
    /// @brief Rate in bytes (`168` for `SHAKE128`, `136` for `SHA3`-256/`SHAKE256`, `72` for `SHA3`-512).
    size_t rate { 136U };
    /// @brief Current byte offset inside the active rate block.
    size_t pos { 0U };
    /// @brief Domain separation byte (`0x06` for `SHA3`, `0x1F` for `SHAKE`).
    uint8_t domain { 0x06U };

    /// @brief Reset the sponge state for a chosen rate and domain byte.
    /// @param rateBytes Sponge rate in bytes.
    /// @param domainByte `FIPS` 202 domain separation suffix.
    constexpr void init(size_t rateBytes, uint8_t domainByte) noexcept
    {
        for (size_t i = 0U; i < 25U; ++i)
            st[i] = 0ULL;
        rate   = rateBytes;
        pos    = 0U;
        domain = domainByte;
    }

    /// @brief Absorb arbitrary bytes into the sponge.
    /// @param data Input byte span.
    void absorb(victorios::types::Span<const uint8_t> data) noexcept
    {
        for (size_t i = 0U; i < data.size(); ++i) {
            const size_t lane  = pos >> 3U;
            const size_t shift = (pos & 7U) << 3U;
            st[lane] ^= static_cast<uint64_t>(data[i]) << shift;
            ++pos;
            if (pos == rate) {
                keccakF1600(st);
                pos = 0U;
            }
        }
    }

    /// @brief Finalise absorption with `FIPS` 202 padding.
    void finalizeAbsorb() noexcept
    {
        const size_t lane  = pos >> 3U;
        const size_t shift = (pos & 7U) << 3U;
        st[lane] ^= static_cast<uint64_t>(domain) << shift;
        const size_t lastLane  = (rate - 1U) >> 3U;
        const size_t lastShift = ((rate - 1U) & 7U) << 3U;
        st[lastLane] ^= 0x80ULL << lastShift;
        keccakF1600(st);
        pos = 0U;
    }

    /// @brief Squeeze arbitrary output bytes from the sponge.
    /// @param out Output byte span.
    void squeeze(victorios::types::Span<uint8_t> out) noexcept
    {
        for (size_t i = 0U; i < out.size(); ++i) {
            if (pos == rate) {
                keccakF1600(st);
                pos = 0U;
            }
            const size_t lane  = pos >> 3U;
            const size_t shift = (pos & 7U) << 3U;
            out[i]             = static_cast<uint8_t>((st[lane] >> shift) & 0xFFULL);
            ++pos;
        }
    }

    /// @brief Compute a one-shot `SHA3`-256 digest.
    /// @param in Input bytes.
    /// @param out Output 32-byte digest.
    static void sha3_256(victorios::types::Span<const uint8_t> in, uint8_t out[32]) noexcept
    {
        KeccakSponge sp;
        sp.init(136U, 0x06U);
        sp.absorb(in);
        sp.finalizeAbsorb();
        sp.squeeze(victorios::types::Span<uint8_t>(out, 32U));
        ChaCha20Block::wipeSecret(sp.st, sizeof(sp.st));
    }

    /// @brief Compute a one-shot `SHA3`-512 digest.
    /// @param in Input bytes.
    /// @param out Output 64-byte digest.
    static void sha3_512(victorios::types::Span<const uint8_t> in, uint8_t out[64]) noexcept
    {
        KeccakSponge sp;
        sp.init(72U, 0x06U);
        sp.absorb(in);
        sp.finalizeAbsorb();
        sp.squeeze(victorios::types::Span<uint8_t>(out, 64U));
        ChaCha20Block::wipeSecret(sp.st, sizeof(sp.st));
    }

    /// @brief Rotate a 64-bit lane left by `r` bits.
    /// @param x Lane value.
    /// @param r Rotation count `[1, 63]`.
    /// @return Rotated lane.
    static constexpr uint64_t rotl64(uint64_t x, uint8_t r) noexcept
    {
        const unsigned int shift = static_cast<unsigned int>(r);
        return (x << shift) | (x >> (64U - shift));
    }

    /// @brief Run one `Keccak`-f[1600] round (`theta`, `rho`, `pi`, `chi`, `iota`).
    /// @param s 25-lane state array updated in place.
    /// @param rc Round constant for `iota`.
    static void keccakRound(uint64_t s[25], uint64_t rc) noexcept
    {
        // clang-format off
        static constexpr uint8_t kRot[24] { 1, 3, 6, 10, 15, 21, 28, 36, 45, 55, 2, 14, 27, 41, 56, 8, 25, 43, 62, 18, 39, 61, 20, 44 };
        static constexpr uint8_t kPi[24] { 10, 7, 11, 17, 18, 3, 5, 16, 8, 21, 24, 4, 15, 23, 19, 13, 12, 2, 20, 14, 22, 9, 6, 1 };
        // clang-format on
        uint64_t bc[5] {};
        for (size_t i = 0U; i < 5U; ++i)
            bc[i] = s[i] ^ s[i + 5U] ^ s[i + 10U] ^ s[i + 15U] ^ s[i + 20U];
        for (size_t i = 0U; i < 5U; ++i) {
            const uint64_t t = bc[(i + 4U) % 5U] ^ rotl64(bc[(i + 1U) % 5U], 1U);
            for (size_t j = 0U; j < 25U; j += 5U)
                s[j + i] ^= t;
        }
        uint64_t t = s[1];
        for (size_t i = 0U; i < 24U; ++i) {
            const size_t j   = kPi[i];
            const uint64_t u = s[j];
            s[j]             = rotl64(t, kRot[i]);
            t                = u;
        }
        for (size_t j = 0U; j < 25U; j += 5U) {
            for (size_t i = 0U; i < 5U; ++i)
                bc[i] = s[j + i];
            for (size_t i = 0U; i < 5U; ++i)
                s[j + i] ^= (~bc[(i + 1U) % 5U]) & bc[(i + 2U) % 5U];
        }
        s[0] ^= rc;
    }

    /// @brief Execute the 24-round `Keccak`-f[1600] permutation.
    /// @param s 25-lane state array updated in place.
    static void keccakF1600(uint64_t s[25]) noexcept
    {
        // clang-format off
        static constexpr uint64_t kRc[24] {
            0x0000000000000001ULL, 0x0000000000008082ULL, 0x800000000000808AULL, 0x8000000080008000ULL,
            0x000000000000808BULL, 0x0000000080000001ULL, 0x8000000080008081ULL, 0x8000000000008009ULL,
            0x000000000000008AULL, 0x0000000000000088ULL, 0x0000000080008009ULL, 0x000000008000000AULL,
            0x000000008000808BULL, 0x800000000000008BULL, 0x8000000000008089ULL, 0x8000000000008003ULL,
            0x8000000000008002ULL, 0x8000000000000080ULL, 0x000000000000800AULL, 0x800000008000000AULL,
            0x8000000080008081ULL, 0x8000000000008080ULL, 0x0000000080000001ULL, 0x8000000080008008ULL,
        };
        // clang-format on
        for (size_t round = 0U; round < 24U; ++round)
            keccakRound(s, kRc[round]);
    }
};

/// @brief Canonical `FIPS` 203 `ML-KEM-768` encapsulation key (`1184` bytes).
/// @satisfies VICTORIOS-CRYPTO-003-01
struct MlKem768PublicKey {
    /// @brief Encoded public key byte size.
    static constexpr size_t kSize = 1184U;
    /// @brief Serialised `t_hat || rho` encapsulation key bytes.
    uint8_t bytes[kSize] {};
};

/// @brief Canonical `FIPS` 203 `ML-KEM-768` decapsulation key (`2400` bytes).
/// @satisfies VICTORIOS-CRYPTO-003-01
struct MlKem768SecretKey {
    /// @brief Encoded secret key byte size.
    static constexpr size_t kSize = 2400U;
    /// @brief Serialised `s_hat || ek || H(ek) || z` decapsulation key bytes.
    uint8_t bytes[kSize] {};

    /// @brief Default constructor leaving key zeroed.
    constexpr MlKem768SecretKey() noexcept = default;

    /// @brief Zero secret key material on scope exit.
    ~MlKem768SecretKey() noexcept
    {
        ChaCha20Block::wipeSecret(bytes, sizeof(bytes));
    }

    /// @brief Deleted copy constructor preventing duplication of secret keys.
    MlKem768SecretKey(const MlKem768SecretKey&) = delete;
    /// @brief Deleted copy assignment preventing duplication of secret keys.
    MlKem768SecretKey& operator=(const MlKem768SecretKey&) = delete;
    /// @brief Deleted move constructor preventing accidental transfer of secret keys.
    MlKem768SecretKey(MlKem768SecretKey&&) = delete;
    /// @brief Deleted move assignment preventing accidental transfer of secret keys.
    MlKem768SecretKey& operator=(MlKem768SecretKey&&) = delete;
};

/// @brief Internal constant-time polynomial and `NTT` helpers for `FIPS` 203 `ML-KEM-768`.
/// @satisfies VICTORIOS-CRYPTO-003-01
struct KemOps {
    /// @brief `ML-KEM` prime modulus `q = 3329`.
    static constexpr int32_t kQ = 3329;
    /// @brief `ML-KEM-768` module rank `k = 3`.
    static constexpr size_t kRank = 3U;
    /// @brief Polynomial degree `n = 256`.
    static constexpr size_t kN = 256U;
    /// @brief Ciphertext byte size (`1088` bytes).
    static constexpr size_t kCtBytes = 1088U;

    /// @brief Single `Z_q[X]/(X^256 + 1)` polynomial with signed 16-bit coefficients.
    /// @satisfies VICTORIOS-CRYPTO-003-01
    struct Poly {
        /// @brief Polynomial coefficients.
        int16_t c[kN] {};
    };

    /// @brief Arithmetic right shift on signed 32-bit values without signed bitwise ops.
    /// @param v Input signed value.
    /// @param bits Shift count in `[1, 31]`.
    /// @return Sign-extended right-shifted value.
    static constexpr int32_t asr32(int32_t v, unsigned int bits) noexcept
    {
        return (v >= 0) ? static_cast<int32_t>(static_cast<uint32_t>(v) >> bits)
                        : -static_cast<int32_t>((static_cast<uint32_t>(-v - 1) >> bits) + 1U);
    }

    /// @brief Compute `17^bitrev7(idx) mod 3329` at compile time.
    /// @param idx Twiddle factor index `[0, 127]`.
    /// @return Twiddle factor in `[0, 3328]`.
    static constexpr int16_t kemZeta(size_t idx) noexcept
    {
        size_t br = 0U;
        for (size_t b = 0U; b < 7U; ++b)
            br = (br << 1U) | ((idx >> b) & 1U);
        int32_t res  = 1;
        int32_t base = 17;
        for (size_t e = br; e > 0U; e >>= 1U) {
            if ((e & 1U) != 0U)
                res = (res * base) % kQ;
            base = (base * base) % kQ;
        }
        return static_cast<int16_t>(res);
    }

    /// @brief Perform constant-time Barrett reduction modulo `q = 3329` (no division).
    /// @param a Input integer.
    /// @return Reduced integer near zero.
    static constexpr int16_t barrettReduce(int16_t a) noexcept
    {
        const int32_t v = static_cast<int32_t>((1U << 26U) + static_cast<uint32_t>(kQ / 2)) / kQ;
        const int32_t t
            = asr32(static_cast<int32_t>((static_cast<int64_t>(v) * a) + static_cast<int64_t>(1U << 25U)), 26U);
        return static_cast<int16_t>(static_cast<int32_t>(a) - (t * kQ));
    }

    /// @brief Reduce a residue conditionally into `[0, 3328]` in constant time.
    /// @param a Input integer in `[-q, 2q)`.
    /// @return Canonical integer in `[0, 3328]`.
    static constexpr int16_t csubQ(int16_t a) noexcept
    {
        int32_t r = barrettReduce(a);
        r += (r < 0) ? kQ : 0;
        r -= kQ;
        r += (r < 0) ? kQ : 0;
        return static_cast<int16_t>(r);
    }

    /// @brief Perform `FIPS` 203 `Compress_d(x)` using exact branchless multiply-shift.
    /// @param x Canonical coefficient in `[0, 3328]`.
    /// @param d Bit width (`1`, `4`, or `10`).
    /// @return Compressed value in `[0, 2^d - 1]`.
    static constexpr uint32_t compressD(int16_t x, uint32_t d) noexcept
    {
        const uint32_t u = static_cast<uint32_t>(csubQ(x));
        const uint64_t t = (static_cast<uint64_t>(u) << d) + 1664ULL;
        const uint32_t q = static_cast<uint32_t>((t * 322542ULL) >> 30U);
        return q & ((1U << d) - 1U);
    }

    /// @brief Perform `FIPS` 203 `Decompress_d(y)` using shift rounding.
    /// @param y Compressed value in `[0, 2^d - 1]`.
    /// @param d Bit width (`1`, `4`, or `10`).
    /// @return Decompressed coefficient in `[0, 3328]`.
    static constexpr int16_t decompressD(uint32_t y, uint32_t d) noexcept
    {
        const uint32_t num = (y * static_cast<uint32_t>(kQ)) + (1U << (d - 1U));
        return static_cast<int16_t>(num >> d);
    }

    /// @brief Execute forward `ML-KEM` `NTT` in place.
    /// @param p Polynomial updated in place.
    // misra-cpp23-exempt: MISRA-M23-020 (constexpr-cpp23) - mutates polynomial by reference
    static void ntt(Poly& p) noexcept
    {
        size_t k = 1U;
        for (size_t len = 128U; len >= 2U; len >>= 1U) {
            for (size_t start = 0U; start < kN; start += (2U * len)) {
                const int32_t zeta = kemZeta(k++);
                for (size_t j = start; j < (start + len); ++j) {
                    const int16_t t = static_cast<int16_t>((zeta * p.c[j + len]) % kQ);
                    p.c[j + len]    = static_cast<int16_t>(p.c[j] - t);
                    p.c[j]          = static_cast<int16_t>(p.c[j] + t);
                }
            }
        }
        for (size_t i = 0U; i < kN; ++i)
            p.c[i] = barrettReduce(p.c[i]);
    }

    /// @brief Execute inverse `ML-KEM` `NTT` in place.
    /// @param p Polynomial updated in place.
    // misra-cpp23-exempt: MISRA-M23-020 (constexpr-cpp23) - mutates polynomial by reference
    static void invNtt(Poly& p) noexcept
    {
        size_t k = 127U;
        for (size_t len = 2U; len <= 128U; len <<= 1U) {
            for (size_t start = 0U; start < kN; start += (2U * len)) {
                const int32_t zeta = kemZeta(k--);
                for (size_t j = start; j < (start + len); ++j) {
                    const int16_t t = p.c[j];
                    p.c[j]          = barrettReduce(static_cast<int16_t>(t + p.c[j + len]));
                    p.c[j + len]    = static_cast<int16_t>((zeta * static_cast<int32_t>(p.c[j + len] - t)) % kQ);
                }
            }
        }
        for (size_t i = 0U; i < kN; ++i)
            p.c[i] = csubQ(static_cast<int16_t>((static_cast<int32_t>(p.c[i]) * 3303) % kQ));
    }

    /// @brief Multiply two polynomials in `NTT` domain (`basemul`).
    /// @param a First `NTT` polynomial.
    /// @param b Second `NTT` polynomial.
    /// @param out Output `NTT` polynomial accumulated in place.
    static void baseMulAdd(const Poly& a, const Poly& b, Poly& out) noexcept
    {
        for (size_t i = 0U; i < 64U; ++i) {
            const int32_t zeta = kemZeta(64U + i);
            const size_t i0    = i * 4U;
            const int32_t r0   = (static_cast<int32_t>(a.c[i0]) * b.c[i0])
                + (((static_cast<int32_t>(a.c[i0 + 1U]) * b.c[i0 + 1U]) % kQ) * zeta);
            const int32_t r1
                = (static_cast<int32_t>(a.c[i0]) * b.c[i0 + 1U]) + (static_cast<int32_t>(a.c[i0 + 1U]) * b.c[i0]);
            const int32_t r2 = (static_cast<int32_t>(a.c[i0 + 2U]) * b.c[i0 + 2U])
                - (((static_cast<int32_t>(a.c[i0 + 3U]) * b.c[i0 + 3U]) % kQ) * zeta);
            const int32_t r3 = (static_cast<int32_t>(a.c[i0 + 2U]) * b.c[i0 + 3U])
                + (static_cast<int32_t>(a.c[i0 + 3U]) * b.c[i0 + 2U]);
            out.c[i0]      = static_cast<int16_t>((out.c[i0] + r0) % kQ);
            out.c[i0 + 1U] = static_cast<int16_t>((out.c[i0 + 1U] + r1) % kQ);
            out.c[i0 + 2U] = static_cast<int16_t>((out.c[i0 + 2U] + r2) % kQ);
            out.c[i0 + 3U] = static_cast<int16_t>((out.c[i0 + 3U] + r3) % kQ);
        }
    }

    /// @brief Sample a uniform `NTT` polynomial from `SHAKE128(rho || x || y)`.
    /// @param rho 32-byte public seed.
    /// @param x Column index byte.
    /// @param y Row index byte.
    /// @param out Output polynomial.
    static void sampleNtt(const uint8_t rho[32], uint8_t x, uint8_t y, Poly& out) noexcept
    {
        uint8_t seed[34] {};
        for (size_t i = 0U; i < 32U; ++i)
            seed[i] = rho[i];
        seed[32] = x;
        seed[33] = y;
        KeccakSponge sp;
        sp.init(168U, 0x1FU);
        sp.absorb(victorios::types::Span<const uint8_t>(seed, 34U));
        sp.finalizeAbsorb();
        size_t count = 0U;
        uint8_t buf[168] {};
        while (count < kN) {
            sp.squeeze(victorios::types::Span<uint8_t>(buf, sizeof(buf)));
            for (size_t i = 0U; (i + 3U <= sizeof(buf)) && (count < kN); i += 3U) {
                const uint16_t d1 = static_cast<uint16_t>(
                    static_cast<unsigned int>(buf[i]) | ((static_cast<unsigned int>(buf[i + 1U]) & 0x0FU) << 8U));
                const uint16_t d2 = static_cast<uint16_t>(
                    (static_cast<unsigned int>(buf[i + 1U]) >> 4U) | (static_cast<unsigned int>(buf[i + 2U]) << 4U));
                if (d1 < static_cast<uint16_t>(kQ))
                    out.c[count++] = static_cast<int16_t>(d1);
                if ((d2 < static_cast<uint16_t>(kQ)) && (count < kN))
                    out.c[count++] = static_cast<int16_t>(d2);
            }
        }
    }

    /// @brief Sample a centred binomial polynomial `CBD_2` from `SHAKE256(sigma || nonce)`.
    /// @param sigma 32-byte noise seed.
    /// @param nonce Domain counter byte.
    /// @param out Output polynomial.
    static void sampleCbd2(const uint8_t sigma[32], uint8_t nonce, Poly& out) noexcept
    {
        uint8_t seed[33] {};
        for (size_t i = 0U; i < 32U; ++i)
            seed[i] = sigma[i];
        seed[32] = nonce;
        uint8_t prf[128] {};
        KeccakSponge sp;
        sp.init(136U, 0x1FU);
        sp.absorb(victorios::types::Span<const uint8_t>(seed, 33U));
        sp.finalizeAbsorb();
        sp.squeeze(victorios::types::Span<uint8_t>(prf, sizeof(prf)));
        for (size_t i = 0U; i < kN; ++i) {
            const unsigned int byte = static_cast<unsigned int>(prf[i >> 1U]);
            const unsigned int nib  = (byte >> ((i & 1U) * 4U)) & 0x0FU;
            const int16_t a         = static_cast<int16_t>((nib & 1U) + ((nib >> 1U) & 1U));
            const int16_t b         = static_cast<int16_t>(((nib >> 2U) & 1U) + ((nib >> 3U) & 1U));
            out.c[i]                = static_cast<int16_t>(a - b);
        }
        ChaCha20Block::wipeSecret(prf, sizeof(prf));
        ChaCha20Block::wipeSecret(seed, sizeof(seed));
    }

    /// @brief Encode a polynomial using 12-bit canonical coefficients (`384` bytes).
    /// @param p Input polynomial.
    /// @param out Output 384-byte buffer.
    static void polyEncode12(const Poly& p, uint8_t out[384]) noexcept
    {
        for (size_t i = 0U; i < 128U; ++i) {
            const unsigned int t0 = static_cast<unsigned int>(static_cast<uint16_t>(csubQ(p.c[2U * i])));
            const unsigned int t1 = static_cast<unsigned int>(static_cast<uint16_t>(csubQ(p.c[(2U * i) + 1U])));
            out[3U * i]           = static_cast<uint8_t>(t0 & 0xFFU);
            out[(3U * i) + 1U]    = static_cast<uint8_t>(((t0 >> 8U) & 0x0FU) | ((t1 & 0x0FU) << 4U));
            out[(3U * i) + 2U]    = static_cast<uint8_t>((t1 >> 4U) & 0xFFU);
        }
    }

    /// @brief Decode 384 bytes into a polynomial and verify every coefficient is `< 3329`.
    /// @param in Input 384-byte buffer.
    /// @param out Output polynomial.
    /// @return True when all 256 coefficients are strictly canonical (`< 3329`).
    static bool polyDecode12Checked(const uint8_t in[384], Poly& out) noexcept
    {
        for (size_t i = 0U; i < 128U; ++i) {
            const uint16_t t0 = static_cast<uint16_t>(
                static_cast<unsigned int>(in[3U * i]) | ((static_cast<unsigned int>(in[(3U * i) + 1U]) & 0x0FU) << 8U));
            const uint16_t t1 = static_cast<uint16_t>((static_cast<unsigned int>(in[(3U * i) + 1U]) >> 4U)
                | (static_cast<unsigned int>(in[(3U * i) + 2U]) << 4U));
            if ((t0 >= static_cast<uint16_t>(kQ)) || (t1 >= static_cast<uint16_t>(kQ)))
                return false;
            out.c[2U * i]        = static_cast<int16_t>(t0);
            out.c[(2U * i) + 1U] = static_cast<int16_t>(t1);
        }
        return true;
    }

    /// @brief Pack compressed `du=10` ciphertext vector `u` (`960` bytes) and `dv=4` `v` (`128` bytes).
    /// @param u Vector of 3 compressed polynomials.
    /// @param v Scalar polynomial `v`.
    /// @param ct Output 1088-byte ciphertext buffer.
    static void packCiphertext(const Poly u[kRank], const Poly& v, uint8_t ct[kCtBytes]) noexcept
    {
        for (size_t r = 0U; r < kRank; ++r) {
            uint8_t* dst = ct + (r * 320U);
            for (size_t i = 0U; i < 64U; ++i) {
                const uint32_t t0  = compressD(u[r].c[4U * i], 10U);
                const uint32_t t1  = compressD(u[r].c[(4U * i) + 1U], 10U);
                const uint32_t t2  = compressD(u[r].c[(4U * i) + 2U], 10U);
                const uint32_t t3  = compressD(u[r].c[(4U * i) + 3U], 10U);
                dst[5U * i]        = static_cast<uint8_t>(t0 & 0xFFU);
                dst[(5U * i) + 1U] = static_cast<uint8_t>(((t0 >> 8U) & 0x03U) | ((t1 & 0x3FU) << 2U));
                dst[(5U * i) + 2U] = static_cast<uint8_t>(((t1 >> 6U) & 0x0FU) | ((t2 & 0x0FU) << 4U));
                dst[(5U * i) + 3U] = static_cast<uint8_t>(((t2 >> 4U) & 0x3FU) | ((t3 & 0x03U) << 6U));
                dst[(5U * i) + 4U] = static_cast<uint8_t>((t3 >> 2U) & 0xFFU);
            }
        }
        uint8_t* vDst = ct + 960U;
        for (size_t i = 0U; i < 128U; ++i) {
            const uint32_t t0 = compressD(v.c[2U * i], 4U);
            const uint32_t t1 = compressD(v.c[(2U * i) + 1U], 4U);
            vDst[i]           = static_cast<uint8_t>((t0 & 0x0FU) | ((t1 & 0x0FU) << 4U));
        }
    }

    /// @brief Unpack ciphertext `ct` into decompressed polynomials `u[3]` and `v`.
    /// @param ct Input 1088-byte ciphertext.
    /// @param u Output vector of 3 polynomials.
    /// @param v Output polynomial `v`.
    static void unpackCiphertext(const uint8_t ct[kCtBytes], Poly u[kRank], Poly& v) noexcept
    {
        for (size_t r = 0U; r < kRank; ++r) {
            const uint8_t* src = ct + (r * 320U);
            for (size_t i = 0U; i < 64U; ++i) {
                const uint32_t b0     = static_cast<uint32_t>(src[5U * i]);
                const uint32_t b1     = static_cast<uint32_t>(src[(5U * i) + 1U]);
                const uint32_t b2     = static_cast<uint32_t>(src[(5U * i) + 2U]);
                const uint32_t b3     = static_cast<uint32_t>(src[(5U * i) + 3U]);
                const uint32_t b4     = static_cast<uint32_t>(src[(5U * i) + 4U]);
                u[r].c[4U * i]        = decompressD((b0 | (b1 << 8U)) & 0x3FFU, 10U);
                u[r].c[(4U * i) + 1U] = decompressD(((b1 >> 2U) | (b2 << 6U)) & 0x3FFU, 10U);
                u[r].c[(4U * i) + 2U] = decompressD(((b2 >> 4U) | (b3 << 4U)) & 0x3FFU, 10U);
                u[r].c[(4U * i) + 3U] = decompressD(((b3 >> 6U) | (b4 << 2U)) & 0x3FFU, 10U);
            }
        }
        const uint8_t* vSrc = ct + 960U;
        for (size_t i = 0U; i < 128U; ++i) {
            v.c[2U * i]        = decompressD(static_cast<uint32_t>(vSrc[i]) & 0x0FU, 4U);
            v.c[(2U * i) + 1U] = decompressD((static_cast<uint32_t>(vSrc[i]) >> 4U) & 0x0FU, 4U);
        }
    }

    /// @brief Run `K-PKE.Encrypt` deterministically for `ML-KEM-768`.
    /// @param ekBytes Validated 1184-byte encapsulation key.
    /// @param m 32-byte message seed.
    /// @param coins 32-byte randomness seed `r`.
    /// @param ct Output 1088-byte ciphertext.
    static void kpkeEncrypt(
        const uint8_t ekBytes[1184], const uint8_t m[32], const uint8_t coins[32], uint8_t ct[kCtBytes]) noexcept
    {
        Poly tHat[kRank] {};
        for (size_t i = 0U; i < kRank; ++i) {
            if (!polyDecode12Checked(ekBytes + (i * 384U), tHat[i]))
                return;
        }
        const uint8_t* rho = ekBytes + 1152U;
        Poly rVec[kRank] {};
        Poly e1[kRank] {};
        Poly e2 {};
        uint8_t nonce = 0U;
        for (size_t i = 0U; i < kRank; ++i) {
            sampleCbd2(coins, nonce++, rVec[i]);
            ntt(rVec[i]);
        }
        for (size_t i = 0U; i < kRank; ++i)
            sampleCbd2(coins, nonce++, e1[i]);
        sampleCbd2(coins, nonce, e2);
        Poly u[kRank] {};
        for (size_t i = 0U; i < kRank; ++i) {
            for (size_t j = 0U; j < kRank; ++j) {
                Poly a;
                sampleNtt(rho, static_cast<uint8_t>(i), static_cast<uint8_t>(j), a);
                baseMulAdd(a, rVec[j], u[i]);
            }
            invNtt(u[i]);
            for (size_t c = 0U; c < kN; ++c)
                u[i].c[c] = static_cast<int16_t>(u[i].c[c] + e1[i].c[c]);
        }
        Poly v {};
        for (size_t i = 0U; i < kRank; ++i)
            baseMulAdd(tHat[i], rVec[i], v);
        invNtt(v);
        for (size_t i = 0U; i < 32U; ++i) {
            for (size_t b = 0U; b < 8U; ++b) {
                const uint32_t bit = (static_cast<uint32_t>(m[i]) >> b) & 1U;
                const size_t idx   = (i * 8U) + b;
                v.c[idx]           = static_cast<int16_t>(v.c[idx] + e2.c[idx] + decompressD(bit, 1U));
            }
        }
        packCiphertext(u, v, ct);
        ChaCha20Block::wipeSecret(rVec, sizeof(rVec));
    }

    /// @brief Validate decapsulation secret vector, embedded `ek`, and `SHA3-256(ek)` binding (`FIPS` 203).
    /// @param decapsIn Candidate 2400-byte decapsulation key.
    /// @param sHatOut Output decoded secret polynomials.
    /// @return True when `sHat`, embedded `ek`, and `H(ek)` are canonical and match.
    static bool validateDecapsInputs(const MlKem768SecretKey& decapsIn, Poly sHatOut[3]) noexcept
    {
        for (size_t i = 0U; i < 3U; ++i) {
            if (!polyDecode12Checked(decapsIn.bytes + (i * 384U), sHatOut[i])) {
                return false;
            }
        }
        Poly ekPoly;
        for (size_t i = 0U; i < 3U; ++i) {
            if (!polyDecode12Checked(decapsIn.bytes + 1152U + (i * 384U), ekPoly)) {
                return false;
            }
        }
        uint8_t ekHash[32] {};
        KeccakSponge::sha3_256(victorios::types::Span<const uint8_t>(decapsIn.bytes + 1152U, 1184U), ekHash);
        return ctEqual(ekHash, decapsIn.bytes + 2336U, 32U);
    }

    /// @brief Re-encrypt decoded message and apply constant-time implicit rejection.
    /// @param dk Secret key containing `ek`, `H(ek)`, and `z`.
    /// @param ct Original input ciphertext.
    /// @param mPrime Decoded 32-byte candidate message.
    /// @param ssOut Output 32-byte shared secret.
    static void implicitRejectSelect(
        const MlKem768SecretKey& dk, const uint8_t ct[1088], const uint8_t mPrime[32], uint8_t ssOut[32]) noexcept
    {
        uint8_t gIn[64] {};
        for (size_t i = 0U; i < 32U; ++i) {
            gIn[i]       = mPrime[i];
            gIn[32U + i] = dk.bytes[2336U + i];
        }
        uint8_t kr[64] {};
        KeccakSponge::sha3_512(victorios::types::Span<const uint8_t>(gIn, 64U), kr);
        uint8_t ctPrime[1088] {};
        kpkeEncrypt(dk.bytes + 1152U, mPrime, kr + 32U, ctPrime);
        const uint8_t match = ctEqual(ct, ctPrime, 1088U) ? static_cast<uint8_t>(1U) : static_cast<uint8_t>(0U);
        uint8_t jBuf[32U + 1088U] {};
        for (size_t i = 0U; i < 32U; ++i)
            jBuf[i] = dk.bytes[2368U + i];
        for (size_t i = 0U; i < 1088U; ++i)
            jBuf[32U + i] = ct[i];
        uint8_t kBar[32] {};
        KeccakSponge sp;
        sp.init(136U, 0x1FU);
        sp.absorb(victorios::types::Span<const uint8_t>(jBuf, sizeof(jBuf)));
        sp.finalizeAbsorb();
        sp.squeeze(victorios::types::Span<uint8_t>(kBar, 32U));
        for (size_t i = 0U; i < 32U; ++i)
            ssOut[i] = ChaCha20Block::ctSelectU8(kBar[i], kr[i], match);
        ChaCha20Block::wipeSecret(kr, sizeof(kr));
        ChaCha20Block::wipeSecret(kBar, sizeof(kBar));
    }
};

/// @brief Generate an `FIPS` 203 `ML-KEM-768` keypair from two 32-byte seeds.
/// @param d 32-byte `K-PKE` seed.
/// @param z 32-byte implicit-rejection seed.
/// @param ek Output 1184-byte encapsulation key.
/// @param dk Output 2400-byte decapsulation key.
/// @satisfies VICTORIOS-CRYPTO-003-01
inline void mlKem768KeyGen(
    const uint8_t d[32], const uint8_t z[32], MlKem768PublicKey& ek, MlKem768SecretKey& dk) noexcept
{
    uint8_t dWithK[33] {};
    for (size_t i = 0U; i < 32U; ++i)
        dWithK[i] = d[i];
    dWithK[32] = 3U;
    uint8_t gOut[64] {};
    KeccakSponge::sha3_512(victorios::types::Span<const uint8_t>(dWithK, 33U), gOut);
    const uint8_t* rho   = gOut;
    const uint8_t* sigma = gOut + 32U;
    KemOps::Poly sHat[3] {};
    KemOps::Poly eHat[3] {};
    uint8_t nonce = 0U;
    for (size_t i = 0U; i < 3U; ++i) {
        KemOps::sampleCbd2(sigma, nonce++, sHat[i]);
        KemOps::ntt(sHat[i]);
    }
    for (size_t i = 0U; i < 3U; ++i) {
        KemOps::sampleCbd2(sigma, nonce++, eHat[i]);
        KemOps::ntt(eHat[i]);
    }
    for (size_t i = 0U; i < 3U; ++i) {
        KemOps::Poly tHat {};
        for (size_t j = 0U; j < 3U; ++j) {
            KemOps::Poly a;
            KemOps::sampleNtt(rho, static_cast<uint8_t>(j), static_cast<uint8_t>(i), a);
            KemOps::baseMulAdd(a, sHat[j], tHat);
        }
        for (size_t c = 0U; c < 256U; ++c)
            tHat.c[c] = KemOps::csubQ(static_cast<int16_t>(tHat.c[c] + eHat[i].c[c]));
        KemOps::polyEncode12(tHat, ek.bytes + (i * 384U));
        KemOps::polyEncode12(sHat[i], dk.bytes + (i * 384U));
    }
    for (size_t i = 0U; i < 32U; ++i)
        ek.bytes[1152U + i] = rho[i];
    for (size_t i = 0U; i < 1184U; ++i)
        dk.bytes[1152U + i] = ek.bytes[i];
    KeccakSponge::sha3_256(victorios::types::Span<const uint8_t>(ek.bytes, 1184U), dk.bytes + 2336U);
    for (size_t i = 0U; i < 32U; ++i)
        dk.bytes[2368U + i] = z[i];
    ChaCha20Block::wipeSecret(sHat, sizeof(sHat));
    ChaCha20Block::wipeSecret(eHat, sizeof(eHat));
    ChaCha20Block::wipeSecret(gOut, sizeof(gOut));
}

/// @brief Encapsulate a 32-byte shared secret against a validated `ML-KEM-768` public key.
/// @param ek Encapsulation key checked for canonical coefficients `< 3329`.
/// @param m 32-byte encapsulation randomness.
/// @param ctOut Output 1088-byte ciphertext.
/// @param ssOut Output 32-byte shared secret.
/// @return True on success, or false when `ek` fails the `FIPS` 203 modulus check.
/// @satisfies VICTORIOS-CRYPTO-003-01
inline bool mlKem768Encaps(
    const MlKem768PublicKey& ek, const uint8_t m[32], uint8_t ctOut[1088], uint8_t ssOut[32]) noexcept
{
    KemOps::Poly check;
    for (size_t i = 0U; i < 3U; ++i) {
        if (!KemOps::polyDecode12Checked(ek.bytes + (i * 384U), check))
            return false;
    }
    uint8_t gIn[64] {};
    for (size_t i = 0U; i < 32U; ++i)
        gIn[i] = m[i];
    KeccakSponge::sha3_256(victorios::types::Span<const uint8_t>(ek.bytes, 1184U), gIn + 32U);
    uint8_t kr[64] {};
    KeccakSponge::sha3_512(victorios::types::Span<const uint8_t>(gIn, 64U), kr);
    KemOps::kpkeEncrypt(ek.bytes, m, kr + 32U, ctOut);
    for (size_t i = 0U; i < 32U; ++i)
        ssOut[i] = kr[i];
    ChaCha20Block::wipeSecret(kr, sizeof(kr));
    ChaCha20Block::wipeSecret(gIn, sizeof(gIn));
    return true;
}

/// @brief Decapsulate an `ML-KEM-768` ciphertext with constant-time implicit rejection.
/// @param dk Decapsulation key.
/// @param ct Input 1088-byte ciphertext.
/// @param ssOut Output 32-byte shared secret.
/// @satisfies VICTORIOS-CRYPTO-003-01
inline void mlKem768Decaps(const MlKem768SecretKey& dk, const uint8_t ct[1088], uint8_t ssOut[32]) noexcept
{
    if (ssOut == nullptr) {
        return;
    }
    KemOps::Poly sHat[3] {};
    const bool inputsOk = (ct != nullptr) && KemOps::validateDecapsInputs(dk, sHat);
    if (!inputsOk) {
        ChaCha20Block::wipeSecret(sHat, sizeof(sHat));
        ChaCha20Block::wipeSecret(ssOut, 32U);
        return;
    }
    KemOps::Poly u[3] {};
    KemOps::Poly v {};
    KemOps::unpackCiphertext(ct, u, v);
    KemOps::Poly acc {};
    for (size_t i = 0U; i < 3U; ++i) {
        KemOps::ntt(u[i]);
        KemOps::baseMulAdd(sHat[i], u[i], acc);
    }
    KemOps::invNtt(acc);
    uint8_t mPrime[32] {};
    for (size_t i = 0U; i < 32U; ++i) {
        unsigned int byte = 0U;
        for (size_t b = 0U; b < 8U; ++b) {
            const size_t idx   = (i * 8U) + b;
            const int16_t d    = static_cast<int16_t>(v.c[idx] - acc.c[idx]);
            const uint32_t bit = KemOps::compressD(d, 1U);
            byte |= (bit << b);
        }
        mPrime[i] = static_cast<uint8_t>(byte);
    }
    KemOps::implicitRejectSelect(dk, ct, mPrime, ssOut);
    ChaCha20Block::wipeSecret(sHat, sizeof(sHat));
    ChaCha20Block::wipeSecret(mPrime, sizeof(mPrime));
}

/// @brief Derive a hybrid `X25519MLKEM768` shared secret with domain separation.
/// @param mlkemSs 32-byte `ML-KEM-768` shared secret.
/// @param x25519Ss 32-byte `X25519` shared secret that must not be all zero.
/// @param out Output 32-byte combined shared secret.
/// @return True on success, or false when `x25519Ss` is all zero or pointers are null.
/// @satisfies VICTORIOS-CRYPTO-003-01
inline bool x25519MlKem768Combine(const uint8_t mlkemSs[32], const uint8_t x25519Ss[32], uint8_t out[32]) noexcept
{
    if ((mlkemSs == nullptr) || (x25519Ss == nullptr) || (out == nullptr))
        return false;
    unsigned int nz = 0U;
    for (size_t i = 0U; i < 32U; ++i)
        nz |= static_cast<unsigned int>(x25519Ss[i]);
    if (nz == 0U) {
        ChaCha20Block::wipeSecret(out, 32U);
        return false;
    }
    static constexpr uint8_t kLabel[14] { 'X', '2', '5', '5', '1', '9', 'M', 'L', 'K', 'E', 'M', '7', '6', '8' };
    uint8_t buf[14U + 64U] {};
    for (size_t i = 0U; i < 14U; ++i)
        buf[i] = kLabel[i];
    for (size_t i = 0U; i < 32U; ++i) {
        buf[14U + i] = mlkemSs[i];
        buf[46U + i] = x25519Ss[i];
    }
    KeccakSponge::sha3_256(victorios::types::Span<const uint8_t>(buf, sizeof(buf)), out);
    ChaCha20Block::wipeSecret(buf, sizeof(buf));
    return true;
}

} // namespace victorios::crypto
