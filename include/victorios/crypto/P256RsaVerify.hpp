#pragma once

#include "victorios/crypto/ChaChaPoly1305.hpp"
#include "victorios/crypto/KdfHmacArgon2.hpp"
#include "victorios/types/Freestanding.hpp"

#include <stddef.h>
#include <stdint.h>

namespace victorios::crypto {

/// @brief Canonical `NIST` `P-256` uncompressed affine public key (little-endian 32-bit limbs).
/// @satisfies VICTORIOS-CRYPTO-002-02
struct P256PublicKey {
    /// @brief Affine X coordinate in `[0, p-1]`.
    uint32_t x[8] {};
    /// @brief Affine Y coordinate in `[0, p-1]`.
    uint32_t y[8] {};

    /// @brief `P-256` field prime `p`.
    static constexpr uint32_t kP[8] { 0xFFFFFFFFU, 0xFFFFFFFFU, 0xFFFFFFFFU, 0x00000000U, 0x00000000U, 0x00000000U,
        0x00000001U, 0xFFFFFFFFU };
    /// @brief `P-256` group order `n`.
    static constexpr uint32_t kN[8] { 0xFC632551U, 0xF3B9CAC2U, 0xA7179E84U, 0xBCE6FAADU, 0xFFFFFFFFU, 0xFFFFFFFFU,
        0x00000000U, 0xFFFFFFFFU };
    /// @brief `P-256` curve coefficient `b`.
    static constexpr uint32_t kB[8] { 0x27D2604BU, 0x3BCE3C3EU, 0xCC53B0F6U, 0x651D06B0U, 0x769886BCU, 0xB3EBBD55U,
        0xAA3A93E7U, 0x5AC635D8U };
    /// @brief `P-256` generator X coordinate.
    static constexpr uint32_t kGx[8] { 0xD898C296U, 0xF4A13945U, 0x2DEB33A0U, 0x77037D81U, 0x63A440F2U, 0xF8BCE6E5U,
        0xE12C4247U, 0x6B17D1F2U };
    /// @brief `P-256` generator Y coordinate.
    static constexpr uint32_t kGy[8] { 0x37BF51F5U, 0xCBB64068U, 0x6B315ECEU, 0x2BCE3357U, 0x7C0F9E16U, 0x8EE7EB4AU,
        0xFE1A7F9BU, 0x4FE342E2U };

    /// @brief Jacobian projective point on `P-256`.
    /// @satisfies VICTORIOS-CRYPTO-002-02
    struct JacPoint {
        /// @brief Projective X limb array.
        uint32_t x[8] {};
        /// @brief Projective Y limb array.
        uint32_t y[8] {};
        /// @brief Projective Z limb array.
        uint32_t z[8] {};
        /// @brief True when representing the point at infinity.
        bool infinity { true };
    };

    /// @brief Compare two 256-bit unsigned values (`a < b`).
    /// @param a First operand.
    /// @param b Second operand.
    /// @return True if `a < b`.
    static constexpr bool lt256(const uint32_t a[8], const uint32_t b[8]) noexcept
    {
        for (int i = 7; i >= 0; --i) {
            if (a[i] < b[i])
                return true;
            if (a[i] > b[i])
                return false;
        }
        return false;
    }

    /// @brief Check whether a 256-bit unsigned value equals zero.
    /// @param a Input value.
    /// @return True when all limbs are zero.
    static constexpr bool isZero256(const uint32_t a[8]) noexcept
    {
        uint32_t acc = 0U;
        for (size_t i = 0U; i < 8U; ++i)
            acc |= a[i];
        return acc == 0U;
    }

    /// @brief Add two 256-bit integers modulo `m`.
    /// @param a First operand.
    /// @param b Second operand.
    /// @param m Modulus.
    /// @param out Result `(a + b) mod m`.
    VICTORIOS_ALLOW_UNSIGNED_WRAP
    static constexpr void addMod(
        const uint32_t a[8], const uint32_t b[8], const uint32_t m[8], uint32_t out[8]) noexcept
    {
        uint64_t carry = 0ULL;
        for (size_t i = 0U; i < 8U; ++i) {
            const uint64_t s = static_cast<uint64_t>(a[i]) + b[i] + carry;
            out[i]           = static_cast<uint32_t>(s & 0xFFFFFFFFULL);
            carry            = s >> 32U;
        }
        if ((carry != 0ULL) || !lt256(out, m)) {
            int64_t borrow = 0;
            for (size_t i = 0U; i < 8U; ++i) {
                const int64_t d = static_cast<int64_t>(out[i]) - static_cast<int64_t>(m[i]) - borrow;
                out[i]          = static_cast<uint32_t>(d);
                borrow          = (d < 0) ? 1 : 0;
            }
        }
    }

    /// @brief Subtract two 256-bit integers modulo `m`.
    /// @param a First operand.
    /// @param b Second operand.
    /// @param m Modulus.
    /// @param out Result `(a - b) mod m`.
    VICTORIOS_ALLOW_UNSIGNED_WRAP
    static constexpr void subMod(
        const uint32_t a[8], const uint32_t b[8], const uint32_t m[8], uint32_t out[8]) noexcept
    {
        int64_t borrow = 0;
        for (size_t i = 0U; i < 8U; ++i) {
            const int64_t d = static_cast<int64_t>(a[i]) - static_cast<int64_t>(b[i]) - borrow;
            out[i]          = static_cast<uint32_t>(d);
            borrow          = (d < 0) ? 1 : 0;
        }
        if (borrow != 0) {
            uint64_t carry = 0ULL;
            for (size_t i = 0U; i < 8U; ++i) {
                const uint64_t s = static_cast<uint64_t>(out[i]) + m[i] + carry;
                out[i]           = static_cast<uint32_t>(s & 0xFFFFFFFFULL);
                carry            = s >> 32U;
            }
        }
    }

    /// @brief Multiply two 256-bit integers modulo `m` via double-and-add (zero `__uint128_t`).
    /// @param a First operand.
    /// @param b Second operand.
    /// @param m Modulus.
    /// @param out Result `(a * b) mod m`.
    static constexpr void mulMod(
        const uint32_t a[8], const uint32_t b[8], const uint32_t m[8], uint32_t out[8]) noexcept
    {
        uint32_t acc[8] {};
        uint32_t cur[8] {};
        for (size_t i = 0U; i < 8U; ++i)
            cur[i] = a[i];
        for (unsigned int bit = 0U; bit < 256U; ++bit) {
            if (((b[bit >> 5U] >> (bit & 31U)) & 1U) != 0U)
                addMod(acc, cur, m, acc);
            addMod(cur, cur, m, cur);
        }
        for (size_t i = 0U; i < 8U; ++i)
            out[i] = acc[i];
    }

    /// @brief Compute modular inverse `a^(m-2) mod m` by binary exponentiation.
    /// @param a Input non-zero operand.
    /// @param m Prime modulus.
    /// @param out Result `a^-1 mod m`.
    static constexpr void invMod(const uint32_t a[8], const uint32_t m[8], uint32_t out[8]) noexcept
    {
        uint32_t exp[8] {};
        uint32_t two[8] { 2U };
        subMod(m, two, m, exp);
        uint32_t res[8] { 1U };
        uint32_t base[8] {};
        for (size_t i = 0U; i < 8U; ++i)
            base[i] = a[i];
        for (unsigned int bit = 0U; bit < 256U; ++bit) {
            if (((exp[bit >> 5U] >> (bit & 31U)) & 1U) != 0U)
                mulMod(res, base, m, res);
            mulMod(base, base, m, base);
        }
        for (size_t i = 0U; i < 8U; ++i)
            out[i] = res[i];
    }

    /// @brief Load a 32-byte big-endian integer into 8 little-endian limbs.
    /// @param src 32-byte big-endian input.
    /// @param dst Output 8-limb array.
    static constexpr void loadBe256(const uint8_t src[32], uint32_t dst[8]) noexcept
    {
        for (size_t i = 0U; i < 8U; ++i)
            dst[7U - i] = Sha2::loadBe32(src + (i * 4U));
    }

    /// @brief Double a Jacobian point on `P-256` (`a = -3`).
    /// @param pt Input Jacobian point.
    /// @return Doubled point `2 * pt`.
    static constexpr JacPoint pointDouble(const JacPoint& pt) noexcept
    {
        if (pt.infinity || isZero256(pt.y))
            return JacPoint {};
        uint32_t z2[8] {};
        uint32_t t1[8] {};
        uint32_t t2[8] {};
        uint32_t m[8] {};
        uint32_t s[8] {};
        uint32_t y2[8] {};
        uint32_t y4[8] {};
        uint32_t x2[8] {};
        mulMod(pt.z, pt.z, kP, z2);
        subMod(pt.x, z2, kP, t1);
        addMod(pt.x, z2, kP, t2);
        mulMod(t1, t2, kP, m);
        addMod(m, m, kP, t1);
        addMod(m, t1, kP, m); // m = 3*(x - z^2)*(x + z^2)
        mulMod(pt.y, pt.y, kP, y2);
        mulMod(pt.x, y2, kP, s);
        addMod(s, s, kP, s);
        addMod(s, s, kP, s); // s = 4*x*y^2
        JacPoint res;
        res.infinity = false;
        mulMod(m, m, kP, x2);
        subMod(x2, s, kP, x2);
        subMod(x2, s, kP, res.x);
        mulMod(y2, y2, kP, y4);
        addMod(y4, y4, kP, y4);
        addMod(y4, y4, kP, y4);
        addMod(y4, y4, kP, y4); // 8*y^4
        subMod(s, res.x, kP, t1);
        mulMod(m, t1, kP, t2);
        subMod(t2, y4, kP, res.y);
        mulMod(pt.y, pt.z, kP, res.z);
        addMod(res.z, res.z, kP, res.z);
        return res;
    }

    /// @brief Add two Jacobian points on `P-256`.
    /// @param p First point.
    /// @param q Second point.
    /// @return Sum `p + q`.
    static constexpr JacPoint pointAdd(const JacPoint& p, const JacPoint& q) noexcept
    {
        if (p.infinity)
            return q;
        if (q.infinity)
            return p;
        uint32_t z1z1[8] {};
        uint32_t z2z2[8] {};
        uint32_t u1[8] {};
        uint32_t u2[8] {};
        uint32_t s1[8] {};
        uint32_t s2[8] {};
        uint32_t h[8] {};
        uint32_t r[8] {};
        mulMod(p.z, p.z, kP, z1z1);
        mulMod(q.z, q.z, kP, z2z2);
        mulMod(p.x, z2z2, kP, u1);
        mulMod(q.x, z1z1, kP, u2);
        mulMod(q.z, z2z2, kP, s1);
        mulMod(p.y, s1, kP, s1);
        mulMod(p.z, z1z1, kP, s2);
        mulMod(q.y, s2, kP, s2);
        subMod(u2, u1, kP, h);
        subMod(s2, s1, kP, r);
        if (isZero256(h))
            return isZero256(r) ? pointDouble(p) : JacPoint {};
        uint32_t h2[8] {};
        uint32_t h3[8] {};
        uint32_t v[8] {};
        uint32_t t[8] {};
        mulMod(h, h, kP, h2);
        mulMod(h2, h, kP, h3);
        mulMod(u1, h2, kP, v);
        JacPoint res;
        res.infinity = false;
        mulMod(r, r, kP, res.x);
        subMod(res.x, h3, kP, res.x);
        subMod(res.x, v, kP, res.x);
        subMod(res.x, v, kP, res.x);
        subMod(v, res.x, kP, t);
        mulMod(r, t, kP, res.y);
        mulMod(s1, h3, kP, t);
        subMod(res.y, t, kP, res.y);
        mulMod(p.z, q.z, kP, t);
        mulMod(t, h, kP, res.z);
        return res;
    }

    /// @brief Multiply a Jacobian point by a 256-bit scalar (verify-only public scalar).
    /// @param pt Base point.
    /// @param k 256-bit scalar.
    /// @return Product `k * pt`.
    static constexpr JacPoint scalarMul(const JacPoint& pt, const uint32_t k[8]) noexcept
    {
        JacPoint acc;
        for (unsigned int bit = 256U; bit > 0U; --bit) {
            const unsigned int idx = bit - 1U;
            acc                    = pointDouble(acc);
            if (((k[idx >> 5U] >> (idx & 31U)) & 1U) != 0U)
                acc = pointAdd(acc, pt);
        }
        return acc;
    }

    /// @brief Initialise Jacobian generator and public key points for verification.
    /// @param pub Validated public key.
    /// @param gOut Generator point output.
    /// @param qOut Public key point output.
    // misra-cpp23-exempt: MISRA-M23-020 (constexpr-cpp23) - populates output points by reference
    static constexpr void initJacPair(const P256PublicKey& pub, JacPoint& gOut, JacPoint& qOut) noexcept
    {
        gOut.infinity = false;
        gOut.z[0]     = 1U;
        qOut.infinity = false;
        qOut.z[0]     = 1U;
        for (size_t i = 0U; i < 8U; ++i) {
            gOut.x[i] = kGx[i];
            gOut.y[i] = kGy[i];
            qOut.x[i] = pub.x[i];
            qOut.y[i] = pub.y[i];
        }
    }
};

/// @brief Canonical `RSA` public key supporting `2048`-bit to `4096`-bit moduli without heap usage.
/// @satisfies VICTORIOS-CRYPTO-002-02
struct RsaPublicKey {
    /// @brief Maximum supported limb count (`4096 / 32 = 128`).
    static constexpr size_t kMaxLimbs = 128U;
    /// @brief Little-endian 32-bit modulus limbs.
    uint32_t n[kMaxLimbs] {};
    /// @brief Active limb count (`64`, `96`, or `128`).
    size_t limbCount { 0U };
    /// @brief Public exponent (odd integer `>= 3`, typically `65537`).
    uint32_t exponent { 0U };
    /// @brief Montgomery constant `-n[0]^-1 mod 2^32`.
    uint32_t n0Inv { 0U };

    /// @brief Compute `-x^-1 mod 2^32` using Newton iterations.
    /// @param x Odd 32-bit integer.
    /// @return Montgomery inverse constant.
    VICTORIOS_ALLOW_UNSIGNED_WRAP
    static constexpr uint32_t computeN0Inv(uint32_t x) noexcept
    {
        uint32_t inv = 1U;
        for (size_t i = 0U; i < 5U; ++i)
            inv *= (2U - (x * inv));
        return 0U - inv;
    }

    /// @brief Compare two big integers (`a < b`).
    /// @param a First operand.
    /// @param b Second operand.
    /// @param limbs Number of 32-bit limbs.
    /// @return True when `a < b`.
    static constexpr bool ltBig(const uint32_t* a, const uint32_t* b, size_t limbs) noexcept
    {
        for (size_t i = limbs; i > 0U; --i) {
            const size_t idx = i - 1U;
            if (a[idx] < b[idx])
                return true;
            if (a[idx] > b[idx])
                return false;
        }
        return false;
    }

    /// @brief Perform Montgomery multiplication `a * b * R^-1 mod n`.
    /// @param a First operand (`< n`).
    /// @param b Second operand (`< n`).
    /// @param out Output buffer of `limbCount` limbs.
    VICTORIOS_ALLOW_UNSIGNED_WRAP
    void montMul(const uint32_t* a, const uint32_t* b, uint32_t* out) const noexcept
    {
        uint32_t t[kMaxLimbs + 2U] {};
        for (size_t i = 0U; i < limbCount; ++i) {
            uint64_t carry = 0ULL;
            for (size_t j = 0U; j < limbCount; ++j) {
                const uint64_t s = static_cast<uint64_t>(t[j]) + (static_cast<uint64_t>(a[i]) * b[j]) + carry;
                t[j]             = static_cast<uint32_t>(s & 0xFFFFFFFFULL);
                carry            = s >> 32U;
            }
            const uint64_t sum = static_cast<uint64_t>(t[limbCount]) + carry;
            t[limbCount]       = static_cast<uint32_t>(sum & 0xFFFFFFFFULL);
            t[limbCount + 1U]  = static_cast<uint32_t>(sum >> 32U);
            const uint32_t m   = t[0] * n0Inv;
            uint64_t redCarry  = (static_cast<uint64_t>(t[0]) + (static_cast<uint64_t>(m) * n[0])) >> 32U;
            for (size_t j = 1U; j < limbCount; ++j) {
                const uint64_t s = static_cast<uint64_t>(t[j]) + (static_cast<uint64_t>(m) * n[j]) + redCarry;
                t[j - 1U]        = static_cast<uint32_t>(s & 0xFFFFFFFFULL);
                redCarry         = s >> 32U;
            }
            const uint64_t top = static_cast<uint64_t>(t[limbCount]) + redCarry;
            t[limbCount - 1U]  = static_cast<uint32_t>(top & 0xFFFFFFFFULL);
            t[limbCount]       = static_cast<uint32_t>(t[limbCount + 1U] + static_cast<uint32_t>(top >> 32U));
            t[limbCount + 1U]  = 0U;
        }
        if ((t[limbCount] != 0U) || !ltBig(t, n, limbCount)) {
            int64_t borrow = 0;
            for (size_t i = 0U; i < limbCount; ++i) {
                const int64_t d = static_cast<int64_t>(t[i]) - static_cast<int64_t>(n[i]) - borrow;
                out[i]          = static_cast<uint32_t>(d);
                borrow          = (d < 0) ? 1 : 0;
            }
        } else {
            for (size_t i = 0U; i < limbCount; ++i)
                out[i] = t[i];
        }
    }

    /// @brief Compute `base^exponent mod n` in Montgomery domain.
    /// @param base Input integer (`< n`).
    /// @param out Output buffer of `limbCount` limbs.
    void modExp(const uint32_t* base, uint32_t* out) const noexcept
    {
        uint32_t r2[kMaxLimbs] {};
        r2[0] = 1U;
        for (size_t bit = 0U; bit < (limbCount * 64U); ++bit) {
            uint64_t carry = 0ULL;
            for (size_t i = 0U; i < limbCount; ++i) {
                const uint64_t v = (static_cast<uint64_t>(r2[i]) << 1U) + carry;
                r2[i]            = static_cast<uint32_t>(v & 0xFFFFFFFFULL);
                carry            = v >> 32U;
            }
            if ((carry != 0ULL) || !ltBig(r2, n, limbCount)) {
                int64_t borrow = 0;
                for (size_t i = 0U; i < limbCount; ++i) {
                    const int64_t d = static_cast<int64_t>(r2[i]) - static_cast<int64_t>(n[i]) - borrow;
                    r2[i]           = static_cast<uint32_t>(d);
                    borrow          = (d < 0) ? 1 : 0;
                }
            }
        }
        uint32_t montBase[kMaxLimbs] {};
        uint32_t acc[kMaxLimbs] {};
        uint32_t one[kMaxLimbs] { 1U };
        montMul(base, r2, montBase);
        montMul(one, r2, acc);
        bool started = false;
        for (int bit = 31; bit >= 0; --bit) {
            if (started)
                montMul(acc, acc, acc);
            if (((exponent >> static_cast<unsigned int>(bit)) & 1U) != 0U) {
                started = true;
                montMul(acc, montBase, acc);
            }
        }
        montMul(acc, one, out);
    }

    /// @brief Compute `MGF1`-`SHA`-256 mask output for `RSASSA`-`PSS` verification.
    /// @param seed Seed span (typically 32-byte hash `H`).
    /// @param out Output mask buffer.
    static void mgf1Sha256(victorios::types::Span<const uint8_t> seed, victorios::types::Span<uint8_t> out) noexcept
    {
        uint32_t counter = 0U;
        size_t offset    = 0U;
        while (offset < out.size()) {
            uint8_t ctrBytes[4] {};
            Sha2::storeBe32(ctrBytes, counter++);
            Sha2::Ctx256 ctx;
            ctx.update(seed);
            ctx.update(victorios::types::Span<const uint8_t>(ctrBytes, 4U));
            uint8_t block[Sha2::kSha256Bytes] {};
            ctx.finalize(block);
            const size_t rem  = out.size() - offset;
            const size_t take = rem < sizeof(block) ? rem : sizeof(block);
            for (size_t i = 0U; i < take; ++i)
                out[offset + i] = block[i];
            offset += take;
        }
    }

    /// @brief Verify `EMSA`-`PSS` encoded representative bytes against `message`.
    /// @param em Decoded encoded-message buffer.
    /// @param modBytes Modulus length in bytes.
    /// @param message Message span.
    /// @return True when padding and digest match `RFC` 8017.
    static bool verifyPssEncoded(
        const uint8_t em[512], size_t modBytes, victorios::types::Span<const uint8_t> message) noexcept
    {
        constexpr size_t kHLen = 32U;
        if ((em[modBytes - 1U] != 0xBCU) || ((static_cast<unsigned int>(em[0]) & 0x80U) != 0U))
            return false;
        const size_t dbLen = modBytes - kHLen - 1U;
        uint8_t mask[479] {};
        mgf1Sha256(
            victorios::types::Span<const uint8_t>(em + dbLen, kHLen), victorios::types::Span<uint8_t>(mask, dbLen));
        uint8_t db[479] {};
        for (size_t i = 0U; i < dbLen; ++i)
            db[i] = static_cast<uint8_t>(static_cast<unsigned int>(em[i]) ^ static_cast<unsigned int>(mask[i]));
        db[0]      = static_cast<uint8_t>(static_cast<unsigned int>(db[0]) & 0x7FU);
        size_t idx = 0U;
        while ((idx < dbLen) && (db[idx] == 0U))
            ++idx;
        if ((idx >= dbLen) || (db[idx] != 0x01U) || ((dbLen - idx - 1U) != kHLen))
            return false;
        uint8_t mHash[kHLen] {};
        Sha2::sha256(message, mHash);
        uint8_t zeros8[8] {};
        uint8_t hPrime[kHLen] {};
        Sha2::Ctx256 ctx;
        ctx.update(victorios::types::Span<const uint8_t>(zeros8, sizeof(zeros8)));
        ctx.update(victorios::types::Span<const uint8_t>(mHash, sizeof(mHash)));
        ctx.update(victorios::types::Span<const uint8_t>(db + idx + 1U, dbLen - idx - 1U));
        ctx.finalize(hPrime);
        return ctEqual(hPrime, em + dbLen, kHLen);
    }
};

/// @brief Parse and validate an uncompressed canonical `SEC1` `P-256` public key (`65` bytes).
/// @param sec1 Input `0x04 || X || Y` span.
/// @param out Output validated public key.
/// @return True when key is canonical, non-zero, and satisfies the `P-256` curve equation.
/// @satisfies VICTORIOS-CRYPTO-002-02
inline bool parseCanonicalP256Key(victorios::types::Span<const uint8_t> sec1, P256PublicKey& out) noexcept
{
    if ((sec1.size() != 65U) || (sec1[0] != 0x04U))
        return false;
    P256PublicKey::loadBe256(sec1.data() + 1U, out.x);
    P256PublicKey::loadBe256(sec1.data() + 33U, out.y);
    if (!P256PublicKey::lt256(out.x, P256PublicKey::kP) || !P256PublicKey::lt256(out.y, P256PublicKey::kP))
        return false;
    uint32_t y2[8] {};
    uint32_t x2[8] {};
    uint32_t x3[8] {};
    uint32_t rhs[8] {};
    P256PublicKey::mulMod(out.y, out.y, P256PublicKey::kP, y2);
    P256PublicKey::mulMod(out.x, out.x, P256PublicKey::kP, x2);
    P256PublicKey::mulMod(x2, out.x, P256PublicKey::kP, x3);
    P256PublicKey::subMod(x3, out.x, P256PublicKey::kP, rhs);
    P256PublicKey::subMod(rhs, out.x, P256PublicKey::kP, rhs);
    P256PublicKey::subMod(rhs, out.x, P256PublicKey::kP, rhs);
    P256PublicKey::addMod(rhs, P256PublicKey::kB, P256PublicKey::kP, rhs);
    for (size_t i = 0U; i < 8U; ++i) {
        if (y2[i] != rhs[i])
            return false;
    }
    return true;
}

/// @brief Verify a raw 64-byte (`r || s`) `ECDSA` `P-256` signature over `SHA`-256(message).
/// @param pub Validated `P-256` public key.
/// @param message Message byte span.
/// @param sig64 Raw 64-byte signature (`r || s`).
/// @return True when signature verifies cleanly without heap allocation.
/// @satisfies VICTORIOS-CRYPTO-002-02
inline bool ecdsaP256Verify(const P256PublicKey& pub, victorios::types::Span<const uint8_t> message,
    victorios::types::Span<const uint8_t> sig64) noexcept
{
    if (sig64.size() != 64U)
        return false;
    uint32_t r[8] {};
    uint32_t s[8] {};
    P256PublicKey::loadBe256(sig64.data(), r);
    P256PublicKey::loadBe256(sig64.data() + 32U, s);
    if (P256PublicKey::isZero256(r) || P256PublicKey::isZero256(s))
        return false;
    if (!P256PublicKey::lt256(r, P256PublicKey::kN) || !P256PublicKey::lt256(s, P256PublicKey::kN))
        return false;
    uint8_t digest[32] {};
    Sha2::sha256(message, digest);
    uint32_t e[8] {};
    P256PublicKey::loadBe256(digest, e);
    uint32_t zeroN[8] {};
    P256PublicKey::addMod(e, zeroN, P256PublicKey::kN, e);
    uint32_t w[8] {};
    uint32_t u1[8] {};
    uint32_t u2[8] {};
    P256PublicKey::invMod(s, P256PublicKey::kN, w);
    P256PublicKey::mulMod(e, w, P256PublicKey::kN, u1);
    P256PublicKey::mulMod(r, w, P256PublicKey::kN, u2);
    P256PublicKey::JacPoint g;
    P256PublicKey::JacPoint q;
    P256PublicKey::initJacPair(pub, g, q);
    const P256PublicKey::JacPoint pt
        = P256PublicKey::pointAdd(P256PublicKey::scalarMul(g, u1), P256PublicKey::scalarMul(q, u2));
    if (pt.infinity || P256PublicKey::isZero256(pt.z))
        return false;
    uint32_t zInv[8] {};
    uint32_t zInv2[8] {};
    uint32_t xAff[8] {};
    P256PublicKey::invMod(pt.z, P256PublicKey::kP, zInv);
    P256PublicKey::mulMod(zInv, zInv, P256PublicKey::kP, zInv2);
    P256PublicKey::mulMod(pt.x, zInv2, P256PublicKey::kP, xAff);
    uint32_t zero[8] {};
    P256PublicKey::addMod(xAff, zero, P256PublicKey::kN, xAff);
    for (size_t i = 0U; i < 8U; ++i) {
        if (xAff[i] != r[i])
            return false;
    }
    return true;
}

/// @brief Parse and validate a canonical `RSA` public key (`2048`, `3072`, or `4096` bits).
/// @param modulus Big-endian modulus bytes.
/// @param exponent Public exponent (odd, `>= 3`).
/// @param out Output validated `RSA` public key.
/// @return True when modulus size is supported, canonical (`MSB == 1`), and odd.
/// @satisfies VICTORIOS-CRYPTO-002-02
inline bool parseCanonicalRsaKey(
    victorios::types::Span<const uint8_t> modulus, uint32_t exponent, RsaPublicKey& out) noexcept
{
    const size_t nLen = modulus.size();
    if (((nLen != 256U) && (nLen != 384U) && (nLen != 512U)) || (exponent < 3U) || ((exponent & 1U) == 0U))
        return false;
    if (((modulus[0] & 0x80U) == 0U) || ((modulus[nLen - 1U] & 1U) == 0U))
        return false;
    out.limbCount = nLen / 4U;
    out.exponent  = exponent;
    for (size_t i = 0U; i < RsaPublicKey::kMaxLimbs; ++i)
        out.n[i] = 0U;
    for (size_t i = 0U; i < out.limbCount; ++i)
        out.n[out.limbCount - 1U - i] = Sha2::loadBe32(modulus.data() + (i * 4U));
    out.n0Inv = RsaPublicKey::computeN0Inv(out.n[0]);
    return true;
}

/// @brief Verify an `RFC` 8017 `RSASSA`-`PSS`-`SHA`-256 signature without heap allocation.
/// @param pub Validated `RSA` public key.
/// @param message Message byte span.
/// @param sig Raw big-endian signature matching modulus byte length.
/// @return True when the signature verifies cleanly.
/// @satisfies VICTORIOS-CRYPTO-002-02
inline bool rsaPssSha256Verify(const RsaPublicKey& pub, victorios::types::Span<const uint8_t> message,
    victorios::types::Span<const uint8_t> sig) noexcept
{
    const size_t modBytes = pub.limbCount * 4U;
    if (((modBytes != 256U) && (modBytes != 384U) && (modBytes != 512U)) || (sig.size() != modBytes))
        return false;
    uint32_t s[RsaPublicKey::kMaxLimbs] {};
    for (size_t i = 0U; i < pub.limbCount; ++i)
        s[pub.limbCount - 1U - i] = Sha2::loadBe32(sig.data() + (i * 4U));
    if (!RsaPublicKey::ltBig(s, pub.n, pub.limbCount))
        return false;
    uint32_t mLimbs[RsaPublicKey::kMaxLimbs] {};
    pub.modExp(s, mLimbs);
    uint8_t em[512] {};
    for (size_t i = 0U; i < pub.limbCount; ++i)
        Sha2::storeBe32(em + (i * 4U), mLimbs[pub.limbCount - 1U - i]);
    return RsaPublicKey::verifyPssEncoded(em, modBytes, message);
}

} // namespace victorios::crypto
