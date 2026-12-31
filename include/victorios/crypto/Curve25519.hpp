#pragma once

#include "victorios/crypto/ChaChaPoly1305.hpp"
#include "victorios/crypto/KdfHmacArgon2.hpp"
#include "victorios/types/Freestanding.hpp"

#include <stddef.h>
#include <stdint.h>

namespace victorios::crypto {

/// @brief Constant-time field element modulo $2^{255}-19$ using 16 signed 64-bit limbs.
/// @satisfies VICTORIOS-CRYPTO-002-01
struct Fe25519 {
    /// @brief Signed limb representation in base $2^{16}$.
    int64_t v[16] {};

    /// @brief Default-construct the zero field element.
    constexpr Fe25519() noexcept = default;

    /// @brief Construct a field element with limb zero set to `low`.
    /// @param low Initial value for limb zero.
    constexpr explicit Fe25519(int64_t low) noexcept
        : v { low }
    {
    }

    /// @brief Add two field elements limb-wise.
    /// @param a First operand.
    /// @param b Second operand.
    /// @return Sum `a + b`.
    static constexpr Fe25519 add(const Fe25519& a, const Fe25519& b) noexcept
    {
        Fe25519 out;
        for (size_t i = 0U; i < 16U; ++i)
            out.v[i] = a.v[i] + b.v[i];
        return out;
    }

    /// @brief Subtract two field elements limb-wise.
    /// @param a First operand.
    /// @param b Second operand.
    /// @return Difference `a - b`.
    static constexpr Fe25519 sub(const Fe25519& a, const Fe25519& b) noexcept
    {
        Fe25519 out;
        for (size_t i = 0U; i < 16U; ++i)
            out.v[i] = a.v[i] - b.v[i];
        return out;
    }

    /// @brief Arithmetic right shift for signed 64-bit limbs without signed bitwise ops.
    /// @param value Input signed value.
    /// @param bits Shift count in `[1, 62]`.
    /// @return Floor division `value / 2^bits`.
    static constexpr int64_t asr64(int64_t value, unsigned int bits) noexcept
    {
        return (value >= 0) ? static_cast<int64_t>(static_cast<uint64_t>(value) >> bits)
                            : -static_cast<int64_t>((static_cast<uint64_t>(-value - 1LL) >> bits) + 1ULL);
    }

    /// @brief Propagate carries in base $2^{16}$ with reduction `2^256 == 38 (mod p)`.
    /// @param a Field element updated in place.
    // misra-cpp23-exempt: MISRA-M23-020 (constexpr-cpp23) - mutates field element by reference
    static constexpr void carry(Fe25519& a) noexcept
    {
        for (size_t i = 0U; i < 16U; ++i) {
            const int64_t c = asr64(a.v[i], 16U);
            a.v[i] -= c * 65536LL;
            if (i < 15U)
                a.v[i + 1U] += c;
            else
                a.v[0] += c * 38LL;
        }
    }

    /// @brief Multiply two field elements modulo $2^{255}-19$.
    /// @param a First operand.
    /// @param b Second operand.
    /// @return Reduced product `a * b`.
    static constexpr Fe25519 mul(const Fe25519& a, const Fe25519& b) noexcept
    {
        int64_t t[31] {};
        for (size_t i = 0U; i < 16U; ++i) {
            for (size_t j = 0U; j < 16U; ++j)
                t[i + j] += a.v[i] * b.v[j];
        }
        for (size_t i = 0U; i < 15U; ++i)
            t[i] += 38LL * t[i + 16U];
        Fe25519 out;
        for (size_t i = 0U; i < 16U; ++i)
            out.v[i] = t[i];
        carry(out);
        carry(out);
        return out;
    }

    /// @brief Square a field element modulo $2^{255}-19$.
    /// @param a Operand.
    /// @return Reduced square `a * a`.
    static constexpr Fe25519 sq(const Fe25519& a) noexcept
    {
        return mul(a, a);
    }

    /// @brief Conditionally swap two field elements in constant time.
    /// @param a First operand.
    /// @param b Second operand.
    /// @param swap Swap flag (`0` or `1`).
    // misra-cpp23-exempt: MISRA-M23-020 (constexpr-cpp23) - swaps operands in place
    VICTORIOS_ALLOW_UNSIGNED_WRAP
    static constexpr void cswap(Fe25519& a, Fe25519& b, uint64_t swap) noexcept
    {
        const uint64_t mask = 0ULL - (swap & 1ULL);
        for (size_t i = 0U; i < 16U; ++i) {
            const uint64_t ua = static_cast<uint64_t>(a.v[i]);
            const uint64_t ub = static_cast<uint64_t>(b.v[i]);
            const uint64_t t  = mask & (ua ^ ub);
            a.v[i]            = static_cast<int64_t>(ua ^ t);
            b.v[i]            = static_cast<int64_t>(ub ^ t);
        }
    }

    /// @brief Compute `a^((p - 5) / 8)` = `a^(2^252 - 3)` for `Ed25519` decoding.
    /// @param a Base element.
    /// @return Powered element.
    static constexpr Fe25519 pow2523(const Fe25519& a) noexcept
    {
        Fe25519 c = a;
        for (int i = 250; i >= 0; --i) {
            c = sq(c);
            if (i != 1)
                c = mul(c, a);
        }
        return c;
    }

    /// @brief Compute multiplicative inverse `a^(p - 2) mod p` in constant time.
    /// @param a Input element.
    /// @return Inverse element (zero when `a == 0`).
    static constexpr Fe25519 inv(const Fe25519& a) noexcept
    {
        Fe25519 c = a;
        for (int i = 253; i >= 0; --i) {
            c = sq(c);
            if ((i != 2) && (i != 4))
                c = mul(c, a);
        }
        return c;
    }

    /// @brief Unpack 32 little-endian bytes into a field element.
    /// @param src 32-byte input buffer.
    /// @param maskTopBit True for `X25519` (`RFC` 7748) masking of bit 255.
    /// @return Unpacked field element.
    static constexpr Fe25519 unpack(const uint8_t src[32], bool maskTopBit = true) noexcept
    {
        Fe25519 out;
        for (size_t i = 0U; i < 16U; ++i) {
            const unsigned int lo = static_cast<unsigned int>(src[2U * i]);
            const unsigned int hi = static_cast<unsigned int>(src[(2U * i) + 1U]);
            out.v[i]              = static_cast<int64_t>(lo | (hi << 8U));
        }
        if (maskTopBit)
            out.v[15] = static_cast<int64_t>(static_cast<uint64_t>(out.v[15]) & 0x7FFFULL);
        return out;
    }

    /// @brief Canonicalise modulo $2^{255}-19$ and pack into 32 little-endian bytes.
    /// @param dst Output 32-byte buffer.
    VICTORIOS_ALLOW_UNSIGNED_WRAP
    constexpr void pack(uint8_t dst[32]) const noexcept
    {
        Fe25519 t = *this;
        carry(t);
        carry(t);
        carry(t);
        Fe25519 m;
        for (size_t j = 0U; j < 2U; ++j) {
            m.v[0] = t.v[0] - 0xFFEDLL;
            for (size_t i = 1U; i < 15U; ++i) {
                const uint64_t prev = static_cast<uint64_t>(m.v[i - 1U]);
                m.v[i]              = t.v[i] - 0xFFFFLL - static_cast<int64_t>((prev >> 16U) & 1ULL);
                m.v[i - 1U]         = static_cast<int64_t>(prev & 0xFFFFULL);
            }
            const uint64_t prev14 = static_cast<uint64_t>(m.v[14]);
            m.v[15]               = t.v[15] - 0x7FFFLL - static_cast<int64_t>((prev14 >> 16U) & 1ULL);
            const uint64_t borrow = (static_cast<uint64_t>(m.v[15]) >> 16U) & 1ULL;
            m.v[14]               = static_cast<int64_t>(prev14 & 0xFFFFULL);
            cswap(t, m, 1ULL - borrow);
        }
        for (size_t i = 0U; i < 16U; ++i) {
            const uint64_t word = static_cast<uint64_t>(t.v[i]);
            dst[2U * i]         = static_cast<uint8_t>(word & 0xFFULL);
            dst[(2U * i) + 1U]  = static_cast<uint8_t>((word >> 8U) & 0xFFULL);
        }
    }

    /// @brief Compare two field elements in constant time via canonical byte packing.
    /// @param a First element.
    /// @param b Second element.
    /// @return True when both represent the same residue modulo $2^{255}-19$.
    static constexpr bool equal(const Fe25519& a, const Fe25519& b) noexcept
    {
        uint8_t ba[32] {};
        uint8_t bb[32] {};
        a.pack(ba);
        b.pack(bb);
        unsigned int diff = 0U;
        for (size_t i = 0U; i < 32U; ++i)
            diff |= static_cast<unsigned int>(ba[i]) ^ static_cast<unsigned int>(bb[i]);
        return diff == 0U;
    }

    /// @brief Negate a field element modulo `p`.
    /// @param a Input element.
    /// @return Negated element `-a`.
    static constexpr Fe25519 neg(const Fe25519& a) noexcept
    {
        Fe25519 out;
        for (size_t i = 0U; i < 16U; ++i)
            out.v[i] = -a.v[i];
        return out;
    }

    /// @brief Return the constant `d = -121665/121666 mod p` of twisted Edwards curve `Ed25519`.
    /// @return Field element `d`.
    static constexpr Fe25519 edwardsD() noexcept
    {
        // clang-format off
        constexpr uint8_t kD[32] {
            0xA3U, 0x78U, 0x59U, 0x13U, 0xCAU, 0x4DU, 0xEBU, 0x75U,
            0xABU, 0xD8U, 0x41U, 0x41U, 0x4DU, 0x0AU, 0x70U, 0x00U,
            0x98U, 0xE8U, 0x79U, 0x77U, 0x79U, 0x40U, 0xC7U, 0x8CU,
            0x73U, 0xFEU, 0x6FU, 0x2BU, 0xEEU, 0x6CU, 0x03U, 0x52U,
        };
        // clang-format on
        return unpack(kD, false);
    }

    /// @brief Return the constant `sqrt(-1) = 2^((p-1)/4) mod p`.
    /// @return Field element `I`.
    static constexpr Fe25519 sqrtM1() noexcept
    {
        // clang-format off
        constexpr uint8_t kI[32] {
            0xB0U, 0xA0U, 0x0EU, 0x4AU, 0x27U, 0x1BU, 0xEEU, 0xC4U,
            0x78U, 0xE4U, 0x2FU, 0xADU, 0x06U, 0x18U, 0x43U, 0x2FU,
            0xA7U, 0xD7U, 0xFBU, 0x3DU, 0x99U, 0x00U, 0x4DU, 0x2BU,
            0x0BU, 0xDFU, 0xC1U, 0x4FU, 0x80U, 0x24U, 0x83U, 0x2BU,
        };
        // clang-format on
        return unpack(kI, false);
    }

    /// @brief Reduce a 64-byte little-endian integer modulo the `Ed25519` group order `L`.
    /// @param out Output 32-byte canonical scalar (`< L`).
    /// @param in Input 64-byte scalar.
    static constexpr void reduceScalarModL(uint8_t out[32], const uint8_t in[64]) noexcept
    {
        // clang-format off
        constexpr int64_t kL[32] {
            0xED, 0xD3, 0xF5, 0x5C, 0x1A, 0x63, 0x12, 0x58,
            0xD6, 0x9C, 0xF7, 0xA2, 0xDE, 0xF9, 0xDE, 0x14,
            0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
            0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x10,
        };
        // clang-format on
        int64_t x[64] {};
        for (size_t i = 0U; i < 64U; ++i)
            x[i] = static_cast<int64_t>(in[i]);
        for (int i = 63; i >= 32; --i) {
            int64_t carryVal = 0;
            for (int k = 0; k < 20; ++k) {
                const int j = i - 32 + k;
                x[j] += carryVal - 16LL * x[i] * kL[k];
                carryVal = asr64(x[j] + 128LL, 8U);
                x[j] -= carryVal * 256LL;
            }
            x[i - 12] += carryVal;
            x[i] = 0;
        }
        int64_t carryVal = 0;
        for (size_t j = 0U; j < 32U; ++j) {
            x[j] += carryVal - (asr64(x[31], 4U) * kL[j]);
            carryVal = asr64(x[j], 8U);
            x[j]     = static_cast<int64_t>(static_cast<uint64_t>(x[j]) & 0xFFULL);
        }
        for (size_t j = 0U; j < 32U; ++j)
            x[j] -= carryVal * kL[j];
        for (size_t i = 0U; i < 32U; ++i) {
            x[i + 1U] += asr64(x[i], 8U);
            out[i] = static_cast<uint8_t>(static_cast<uint64_t>(x[i]) & 0xFFULL);
        }
    }

    /// @brief Check whether a 32-byte little-endian scalar is strictly less than `L`.
    /// @param s 32-byte scalar.
    /// @return True when `0 <= s < L`.
    static constexpr bool isCanonicalScalar(const uint8_t s[32]) noexcept
    {
        // clang-format off
        constexpr uint8_t kL[32] {
            0xEDU, 0xD3U, 0xF5U, 0x5CU, 0x1AU, 0x63U, 0x12U, 0x58U,
            0xD6U, 0x9CU, 0xF7U, 0xA2U, 0xDEU, 0xF9U, 0xDEU, 0x14U,
            0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U,
            0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x10U,
        };
        // clang-format on
        for (int i = 31; i >= 0; --i) {
            if (s[i] < kL[i])
                return true;
            if (s[i] > kL[i])
                return false;
        }
        return false;
    }

    /// @brief Compute `(r + k * a) mod L` for `Ed25519` signing.
    /// @param r 32-byte nonce scalar.
    /// @param k 32-byte challenge scalar.
    /// @param a 32-byte clamped private scalar.
    /// @param out Output 32-byte signature scalar `S`.
    static constexpr void scalarMulAddModL(
        const uint8_t r[32], const uint8_t k[32], const uint8_t a[32], uint8_t out[32]) noexcept
    {
        uint64_t wide[64] {};
        for (size_t i = 0U; i < 32U; ++i)
            wide[i] = static_cast<uint64_t>(r[i]);
        for (size_t i = 0U; i < 32U; ++i) {
            for (size_t j = 0U; j < 32U; ++j)
                wide[i + j] += static_cast<uint64_t>(k[i]) * static_cast<uint64_t>(a[j]);
        }
        uint8_t bytes[64] {};
        uint64_t c = 0ULL;
        for (size_t i = 0U; i < 64U; ++i) {
            const uint64_t sum = wide[i] + c;
            bytes[i]           = static_cast<uint8_t>(sum & 0xFFULL);
            c                  = sum >> 8U;
        }
        reduceScalarModL(out, bytes);
    }
};

/// @brief Extended twisted Edwards curve point `(X:Y:Z:T)` on `Ed25519`.
/// @satisfies VICTORIOS-CRYPTO-002-01
struct Ed25519Point {
    /// @brief Projective X coordinate.
    Fe25519 x {};
    /// @brief Projective Y coordinate.
    Fe25519 y { 1LL };
    /// @brief Projective Z coordinate.
    Fe25519 z { 1LL };
    /// @brief Extended coordinate `T = X*Y/Z`.
    Fe25519 t {};

    /// @brief Construct the curve identity point `(0, 1, 1, 0)`.
    constexpr Ed25519Point() noexcept = default;

    /// @brief Return the `RFC` 8032 `Ed25519` base point `B`.
    /// @return Base point `B` in extended coordinates.
    static constexpr Ed25519Point basePoint() noexcept
    {
        // clang-format off
        constexpr uint8_t kBx[32] {
            0x1AU, 0xD5U, 0x25U, 0x8FU, 0x60U, 0x2DU, 0x56U, 0xC9U,
            0xB2U, 0xA7U, 0x25U, 0x95U, 0x60U, 0xC7U, 0x2CU, 0x69U,
            0x5CU, 0xDCU, 0xD6U, 0xFDU, 0x31U, 0xE2U, 0xA4U, 0xC0U,
            0xFEU, 0x53U, 0x6EU, 0xCDU, 0xD3U, 0x36U, 0x69U, 0x21U,
        };
        constexpr uint8_t kBy[32] {
            0x58U, 0x66U, 0x66U, 0x66U, 0x66U, 0x66U, 0x66U, 0x66U,
            0x66U, 0x66U, 0x66U, 0x66U, 0x66U, 0x66U, 0x66U, 0x66U,
            0x66U, 0x66U, 0x66U, 0x66U, 0x66U, 0x66U, 0x66U, 0x66U,
            0x66U, 0x66U, 0x66U, 0x66U, 0x66U, 0x66U, 0x66U, 0x66U,
        };
        // clang-format on
        Ed25519Point b;
        b.x = Fe25519::unpack(kBx, false);
        b.y = Fe25519::unpack(kBy, false);
        b.z = Fe25519(1LL);
        b.t = Fe25519::mul(b.x, b.y);
        return b;
    }

    /// @brief Add two extended `Ed25519` points using unified complete formulas.
    /// @param p First point.
    /// @param q Second point.
    /// @return Sum `p + q`.
    static constexpr Ed25519Point pointAdd(const Ed25519Point& p, const Ed25519Point& q) noexcept
    {
        const Fe25519 d2 = Fe25519::mul(Fe25519(2LL), Fe25519::edwardsD());
        const Fe25519 a  = Fe25519::mul(Fe25519::sub(p.y, p.x), Fe25519::sub(q.y, q.x));
        const Fe25519 b  = Fe25519::mul(Fe25519::add(p.y, p.x), Fe25519::add(q.y, q.x));
        const Fe25519 c  = Fe25519::mul(Fe25519::mul(p.t, q.t), d2);
        const Fe25519 d  = Fe25519::mul(Fe25519::mul(p.z, q.z), Fe25519(2LL));
        const Fe25519 e  = Fe25519::sub(b, a);
        const Fe25519 f  = Fe25519::sub(d, c);
        const Fe25519 g  = Fe25519::add(d, c);
        const Fe25519 h  = Fe25519::add(b, a);
        Ed25519Point r;
        r.x = Fe25519::mul(e, f);
        r.y = Fe25519::mul(g, h);
        r.t = Fe25519::mul(e, h);
        r.z = Fe25519::mul(f, g);
        return r;
    }

    /// @brief Conditionally swap two extended points in constant time.
    /// @param a First point.
    /// @param b Second point.
    /// @param swap Swap flag (`0` or `1`).
    // misra-cpp23-exempt: MISRA-M23-020 (constexpr-cpp23) - swaps points in place
    static constexpr void pointCswap(Ed25519Point& a, Ed25519Point& b, uint64_t swap) noexcept
    {
        Fe25519::cswap(a.x, b.x, swap);
        Fe25519::cswap(a.y, b.y, swap);
        Fe25519::cswap(a.z, b.z, swap);
        Fe25519::cswap(a.t, b.t, swap);
    }

    /// @brief Constant-time 256-bit Montgomery ladder scalar multiplication on `Ed25519`.
    /// @param base Base point.
    /// @param scalar 32-byte little-endian scalar.
    /// @return Product `scalar * base`.
    static constexpr Ed25519Point scalarMul(const Ed25519Point& base, const uint8_t scalar[32]) noexcept
    {
        Ed25519Point r0;
        Ed25519Point r1 = base;
        for (unsigned int i = 256U; i > 0U; --i) {
            const unsigned int idx = i - 1U;
            const uint64_t bit     = (static_cast<uint64_t>(scalar[idx >> 3U]) >> (idx & 7U)) & 1ULL;
            pointCswap(r0, r1, bit);
            r1 = pointAdd(r0, r1);
            r0 = pointAdd(r0, r0);
            pointCswap(r0, r1, bit);
        }
        return r0;
    }

    /// @brief Encode an extended point into 32 canonical `RFC` 8032 bytes.
    /// @param p Point to encode.
    /// @param out Output 32-byte array.
    static constexpr void pointPack(const Ed25519Point& p, uint8_t out[32]) noexcept
    {
        const Fe25519 zInv = Fe25519::inv(p.z);
        const Fe25519 x    = Fe25519::mul(p.x, zInv);
        const Fe25519 y    = Fe25519::mul(p.y, zInv);
        uint8_t xBytes[32] {};
        x.pack(xBytes);
        y.pack(out);
        out[31] = static_cast<uint8_t>(
            static_cast<unsigned int>(out[31]) | ((static_cast<unsigned int>(xBytes[0]) & 1U) << 7U));
    }

    /// @brief Decode 32 canonical `RFC` 8032 bytes into an extended point.
    /// @param src Input 32-byte encoding.
    /// @param out Decoded point.
    /// @return True when encoding is canonical and lies on `Ed25519`.
    static constexpr bool pointUnpack(const uint8_t src[32], Ed25519Point& out) noexcept
    {
        uint8_t yBuf[32] {};
        for (size_t i = 0U; i < 32U; ++i)
            yBuf[i] = src[i];
        const unsigned int sign = (static_cast<unsigned int>(yBuf[31]) >> 7U) & 1U;
        yBuf[31]                = static_cast<uint8_t>(static_cast<unsigned int>(yBuf[31]) & 0x7FU);
        const Fe25519 y         = Fe25519::unpack(yBuf, false);
        uint8_t canonY[32] {};
        y.pack(canonY);
        unsigned int diff = 0U;
        for (size_t i = 0U; i < 32U; ++i)
            diff |= static_cast<unsigned int>(canonY[i]) ^ static_cast<unsigned int>(yBuf[i]);
        if (diff != 0U)
            return false;
        const Fe25519 y2   = Fe25519::sq(y);
        const Fe25519 num  = Fe25519::sub(y2, Fe25519(1LL));
        const Fe25519 den  = Fe25519::add(Fe25519::mul(Fe25519::edwardsD(), y2), Fe25519(1LL));
        const Fe25519 den3 = Fe25519::mul(Fe25519::sq(den), den);
        const Fe25519 den7 = Fe25519::mul(Fe25519::sq(den3), den);
        Fe25519 x          = Fe25519::mul(Fe25519::mul(num, den3), Fe25519::pow2523(Fe25519::mul(num, den7)));
        if (!Fe25519::equal(Fe25519::mul(Fe25519::sq(x), den), num)) {
            x = Fe25519::mul(x, Fe25519::sqrtM1());
            if (!Fe25519::equal(Fe25519::mul(Fe25519::sq(x), den), num))
                return false;
        }
        uint8_t xBytes[32] {};
        x.pack(xBytes);
        unsigned int xAny = 0U;
        for (size_t i = 0U; i < 32U; ++i)
            xAny |= static_cast<unsigned int>(xBytes[i]);
        if ((xAny == 0U) && (sign != 0U))
            return false;
        if ((static_cast<unsigned int>(xBytes[0]) & 1U) != sign)
            x = Fe25519::neg(x);
        out.x = x;
        out.y = y;
        out.z = Fe25519(1LL);
        out.t = Fe25519::mul(x, y);
        return true;
    }
};

/// @brief Compute constant-time `RFC` 7748 `X25519` shared secret, rejecting low-order points.
/// @param scalar 32-byte local secret scalar.
/// @param peerPub 32-byte peer public coordinate.
/// @param sharedOut Output 32-byte shared secret (zeroed on failure).
/// @return True when shared secret is non-zero, or false on low-order point or null inputs.
/// @satisfies VICTORIOS-CRYPTO-002-01
inline bool x25519Shared(const uint8_t scalar[32], const uint8_t peerPub[32], uint8_t sharedOut[32]) noexcept
{
    if ((scalar == nullptr) || (peerPub == nullptr) || (sharedOut == nullptr))
        return false;
    uint8_t k[32] {};
    for (size_t i = 0U; i < 32U; ++i)
        k[i] = scalar[i];
    k[0]  = static_cast<uint8_t>(static_cast<unsigned int>(k[0]) & 248U);
    k[31] = static_cast<uint8_t>((static_cast<unsigned int>(k[31]) & 127U) | 64U);

    const Fe25519 x1 = Fe25519::unpack(peerPub, true);
    Fe25519 x2(1LL);
    Fe25519 z2(0LL);
    Fe25519 x3 = x1;
    Fe25519 z3(1LL);
    const Fe25519 a24(121665LL);
    uint64_t swap = 0ULL;
    for (unsigned int t = 255U; t > 0U; --t) {
        const unsigned int idx = t - 1U;
        const uint64_t kt      = (static_cast<uint64_t>(k[idx >> 3U]) >> (idx & 7U)) & 1ULL;
        swap ^= kt;
        Fe25519::cswap(x2, x3, swap);
        Fe25519::cswap(z2, z3, swap);
        swap             = kt;
        const Fe25519 a  = Fe25519::add(x2, z2);
        const Fe25519 aa = Fe25519::sq(a);
        const Fe25519 b  = Fe25519::sub(x2, z2);
        const Fe25519 bb = Fe25519::sq(b);
        const Fe25519 e  = Fe25519::sub(aa, bb);
        const Fe25519 c  = Fe25519::add(x3, z3);
        const Fe25519 d  = Fe25519::sub(x3, z3);
        const Fe25519 da = Fe25519::mul(d, a);
        const Fe25519 cb = Fe25519::mul(c, b);
        x3               = Fe25519::sq(Fe25519::add(da, cb));
        z3               = Fe25519::mul(x1, Fe25519::sq(Fe25519::sub(da, cb)));
        x2               = Fe25519::mul(aa, bb);
        z2               = Fe25519::mul(e, Fe25519::add(aa, Fe25519::mul(a24, e)));
    }
    Fe25519::cswap(x2, x3, swap);
    Fe25519::cswap(z2, z3, swap);
    Fe25519::mul(x2, Fe25519::inv(z2)).pack(sharedOut);
    ChaCha20Block::wipeSecret(k, sizeof(k));
    uint8_t zeros[32] {};
    if (ctEqual(sharedOut, zeros, 32U)) {
        ChaCha20Block::wipeSecret(sharedOut, 32U);
        return false;
    }
    return true;
}

/// @brief Derive an `RFC` 8032 `Ed25519` keypair from a 32-byte seed.
/// @param seed Input 32-byte private seed.
/// @param pubOut Output 32-byte public key.
/// @param skOut Output 64-byte expanded secret key (`seed || pub`).
/// @satisfies VICTORIOS-CRYPTO-002-01
inline void ed25519Keypair(const uint8_t seed[32], uint8_t pubOut[32], uint8_t skOut[64]) noexcept
{
    uint8_t digest[64] {};
    Sha2::sha512(victorios::types::Span<const uint8_t>(seed, 32U), digest);
    digest[0]            = static_cast<uint8_t>(static_cast<unsigned int>(digest[0]) & 248U);
    digest[31]           = static_cast<uint8_t>((static_cast<unsigned int>(digest[31]) & 63U) | 64U);
    const Ed25519Point a = Ed25519Point::scalarMul(Ed25519Point::basePoint(), digest);
    Ed25519Point::pointPack(a, pubOut);
    for (size_t i = 0U; i < 32U; ++i) {
        skOut[i]       = seed[i];
        skOut[32U + i] = pubOut[i];
    }
    ChaCha20Block::wipeSecret(digest, sizeof(digest));
}

/// @brief Sign a message deterministically using `RFC` 8032 `Ed25519`.
/// @param sk Expanded 64-byte secret key (`seed || pub`).
/// @param message Message byte span.
/// @param sigOut Output 64-byte signature (`R || S`).
/// @satisfies VICTORIOS-CRYPTO-002-01
inline void ed25519Sign(
    const uint8_t sk[64], victorios::types::Span<const uint8_t> message, uint8_t sigOut[64]) noexcept
{
    uint8_t az[64] {};
    Sha2::sha512(victorios::types::Span<const uint8_t>(sk, 32U), az);
    az[0]  = static_cast<uint8_t>(static_cast<unsigned int>(az[0]) & 248U);
    az[31] = static_cast<uint8_t>((static_cast<unsigned int>(az[31]) & 63U) | 64U);

    uint8_t nonceHash[64] {};
    Sha2::Ctx512 hNonce;
    hNonce.update(victorios::types::Span<const uint8_t>(az + 32U, 32U));
    hNonce.update(message);
    hNonce.finalize(nonceHash);
    uint8_t r[32] {};
    Fe25519::reduceScalarModL(r, nonceHash);
    const Ed25519Point rPt = Ed25519Point::scalarMul(Ed25519Point::basePoint(), r);
    Ed25519Point::pointPack(rPt, sigOut);

    uint8_t kHash[64] {};
    Sha2::Ctx512 hK;
    hK.update(victorios::types::Span<const uint8_t>(sigOut, 32U));
    hK.update(victorios::types::Span<const uint8_t>(sk + 32U, 32U));
    hK.update(message);
    hK.finalize(kHash);
    uint8_t k[32] {};
    Fe25519::reduceScalarModL(k, kHash);
    Fe25519::scalarMulAddModL(r, k, az, sigOut + 32U);
    ChaCha20Block::wipeSecret(az, sizeof(az));
    ChaCha20Block::wipeSecret(nonceHash, sizeof(nonceHash));
    ChaCha20Block::wipeSecret(r, sizeof(r));
    ChaCha20Block::wipeSecret(kHash, sizeof(kHash));
    ChaCha20Block::wipeSecret(k, sizeof(k));
}

/// @brief Verify an `RFC` 8032 `Ed25519` signature with strict canonical `S < L` enforcement.
/// @param pub 32-byte public key.
/// @param message Message byte span.
/// @param sig 64-byte signature (`R || S`).
/// @return True when the signature is strictly valid and canonical.
/// @satisfies VICTORIOS-CRYPTO-002-01
inline bool ed25519Verify(
    const uint8_t pub[32], victorios::types::Span<const uint8_t> message, const uint8_t sig[64]) noexcept
{
    if ((pub == nullptr) || (sig == nullptr) || !Fe25519::isCanonicalScalar(sig + 32U))
        return false;
    Ed25519Point aPt;
    Ed25519Point rPt;
    if (!Ed25519Point::pointUnpack(pub, aPt) || !Ed25519Point::pointUnpack(sig, rPt))
        return false;
    uint8_t kHash[64] {};
    Sha2::Ctx512 hK;
    hK.update(victorios::types::Span<const uint8_t>(sig, 32U));
    hK.update(victorios::types::Span<const uint8_t>(pub, 32U));
    hK.update(message);
    hK.finalize(kHash);
    uint8_t k[32] {};
    Fe25519::reduceScalarModL(k, kHash);
    const Ed25519Point lhs = Ed25519Point::scalarMul(Ed25519Point::basePoint(), sig + 32U);
    const Ed25519Point rhs = Ed25519Point::pointAdd(rPt, Ed25519Point::scalarMul(aPt, k));
    uint8_t lhsBytes[32] {};
    uint8_t rhsBytes[32] {};
    Ed25519Point::pointPack(lhs, lhsBytes);
    Ed25519Point::pointPack(rhs, rhsBytes);
    return ctEqual(lhsBytes, rhsBytes, 32U);
}

} // namespace victorios::crypto
