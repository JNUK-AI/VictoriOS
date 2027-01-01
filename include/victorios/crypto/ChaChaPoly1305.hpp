#pragma once

#include "victorios/types/Freestanding.hpp"

#include <stddef.h>
#include <stdint.h>

#ifndef VICTORIOS_ALLOW_UNSIGNED_WRAP
#if defined(__clang__)
#define VICTORIOS_ALLOW_UNSIGNED_WRAP [[clang::no_sanitize("unsigned-integer-overflow")]]
#else
#define VICTORIOS_ALLOW_UNSIGNED_WRAP
#endif
#endif

/// @brief Zero-STL constant-time classical and post-quantum cryptography primitives.
namespace victorios::crypto {

/// @brief Key size in bytes for `ChaCha20` and `XChaCha20`.
inline constexpr size_t kChaChaKeyBytes = 32U;
/// @brief Nonce size in bytes for `RFC` 8439 `ChaCha20`-`Poly1305`.
inline constexpr size_t kChaChaNonceBytes = 12U;
/// @brief Extended nonce size in bytes for `XChaCha20`-`Poly1305`.
inline constexpr size_t kXChaChaNonceBytes = 24U;
/// @brief Tag size in bytes for `Poly1305`.
inline constexpr size_t kPoly1305TagBytes = 16U;

/// @brief Compare two byte arrays in constant time without early exit.
/// @param lhs First byte array pointer.
/// @param rhs Second byte array pointer.
/// @param len Number of bytes to compare.
/// @return True when both buffers are non-null and identical.
/// @satisfies VICTORIOS-CRYPTO-001-01
inline bool ctEqual(const uint8_t* lhs, const uint8_t* rhs, size_t len) noexcept
{
    if ((lhs == nullptr) || (rhs == nullptr))
        return false;
    unsigned int diff = 0U;
    for (size_t i = 0U; i < len; ++i)
        diff |= static_cast<unsigned int>(lhs[i]) ^ static_cast<unsigned int>(rhs[i]);
    return diff == 0U;
}

/// @brief `RFC` 8439 `ChaCha20` block, `HChaCha20` subkey derivation, and constant-time utilities.
/// @satisfies VICTORIOS-CRYPTO-001-01
struct ChaCha20Block {
    /// @brief Output byte size of one `ChaCha20` block.
    static constexpr size_t kBlockBytes = 64U;
    /// @brief Maximum plaintext byte length permitted by `RFC` 8439 (`2^38 - 64`).
    static constexpr uint64_t kMaxPlaintextBytes = 0x3FFFFFFFFC0ULL;

    /// @brief Overwrite sensitive memory using volatile stores to prevent compiler elision.
    /// @param ptr Start of sensitive buffer, ignored when null.
    /// @param len Byte length to zero.
    // misra-cpp23-exempt: MISRA-M23-020 (constexpr-cpp23) - mutates ptr through volatile pointer
    static void wipeSecret(void* ptr, size_t len) noexcept
    {
        if ((ptr == nullptr) || (len == 0U))
            return;
        volatile uint8_t* dst = static_cast<volatile uint8_t*>(ptr);
        for (size_t i = 0U; i < len; ++i)
            dst[i] = 0U;
    }

    /// @brief Select one of two bytes in constant time based on a boolean mask (`0` or `1`).
    /// @param a Value returned when `chooseB` is `0`.
    /// @param b Value returned when `chooseB` is `1`.
    /// @param chooseB Selection flag (`0U` or `1U`).
    /// @return Selected byte value.
    VICTORIOS_ALLOW_UNSIGNED_WRAP
    static constexpr uint8_t ctSelectU8(uint8_t a, uint8_t b, uint8_t chooseB) noexcept
    {
        const unsigned int mask = 0U - static_cast<unsigned int>(chooseB & 1U);
        const unsigned int ua   = static_cast<unsigned int>(a);
        const unsigned int ub   = static_cast<unsigned int>(b);
        return static_cast<uint8_t>((ua & ~mask) | (ub & mask));
    }

    /// @brief Load a little-endian 32-bit unsigned integer from four bytes.
    /// @param src Source four-byte pointer.
    /// @return Decoded 32-bit word.
    static constexpr uint32_t loadLe32(const uint8_t* src) noexcept
    {
        return static_cast<uint32_t>(src[0]) | (static_cast<uint32_t>(src[1]) << 8U)
            | (static_cast<uint32_t>(src[2]) << 16U) | (static_cast<uint32_t>(src[3]) << 24U);
    }

    /// @brief Store a 32-bit unsigned integer into four little-endian bytes.
    /// @param dst Destination four-byte pointer.
    /// @param value Word value to encode.
    static constexpr void storeLe32(uint8_t* dst, uint32_t value) noexcept
    {
        dst[0] = static_cast<uint8_t>(value & 0xFFU);
        dst[1] = static_cast<uint8_t>((value >> 8U) & 0xFFU);
        dst[2] = static_cast<uint8_t>((value >> 16U) & 0xFFU);
        dst[3] = static_cast<uint8_t>((value >> 24U) & 0xFFU);
    }

    /// @brief Store a 64-bit unsigned integer into eight little-endian bytes.
    /// @param dst Destination eight-byte pointer.
    /// @param value Word value to encode.
    static constexpr void storeLe64(uint8_t* dst, uint64_t value) noexcept
    {
        storeLe32(dst, static_cast<uint32_t>(value & 0xFFFFFFFFULL));
        storeLe32(dst + 4U, static_cast<uint32_t>(value >> 32U));
    }

    /// @brief Compute one 64-byte `RFC` 8439 `ChaCha20` keystream block.
    /// @param key Eight little-endian 32-bit key words.
    /// @param counter 32-bit block counter.
    /// @param nonce Three little-endian 32-bit nonce words.
    /// @param out Output buffer receiving 64 keystream bytes.
    VICTORIOS_ALLOW_UNSIGNED_WRAP
    static void computeBlock(
        const uint32_t key[8], uint32_t counter, const uint32_t nonce[3], uint8_t out[kBlockBytes]) noexcept
    {
        uint32_t state[16] {
            0x61707865U,
            0x3320646EU,
            0x79622D32U,
            0x6B206574U,
            key[0],
            key[1],
            key[2],
            key[3],
            key[4],
            key[5],
            key[6],
            key[7],
            counter,
            nonce[0],
            nonce[1],
            nonce[2],
        };
        uint32_t work[16] {};
        for (size_t i = 0U; i < 16U; ++i)
            work[i] = state[i];
        runTwentyRounds(work);
        for (size_t i = 0U; i < 16U; ++i)
            storeLe32(out + (i * 4U), work[i] + state[i]);
        wipeSecret(work, sizeof(work));
        wipeSecret(state, sizeof(state));
    }

    /// @brief Derive a 32-byte `HChaCha20` subkey from a 32-byte key and 16-byte nonce prefix.
    /// @param key Input 32-byte key.
    /// @param nonce16 Input 16-byte nonce prefix.
    /// @param subkeyOut Output 32-byte derived subkey.
    VICTORIOS_ALLOW_UNSIGNED_WRAP
    static void hChaCha20(const uint8_t key[32], const uint8_t nonce16[16], uint8_t subkeyOut[32]) noexcept
    {
        uint32_t work[16] {
            0x61707865U,
            0x3320646EU,
            0x79622D32U,
            0x6B206574U,
            loadLe32(key),
            loadLe32(key + 4U),
            loadLe32(key + 8U),
            loadLe32(key + 12U),
            loadLe32(key + 16U),
            loadLe32(key + 20U),
            loadLe32(key + 24U),
            loadLe32(key + 28U),
            loadLe32(nonce16),
            loadLe32(nonce16 + 4U),
            loadLe32(nonce16 + 8U),
            loadLe32(nonce16 + 12U),
        };
        runTwentyRounds(work);
        for (size_t i = 0U; i < 4U; ++i)
            storeLe32(subkeyOut + (i * 4U), work[i]);
        for (size_t i = 0U; i < 4U; ++i)
            storeLe32(subkeyOut + 16U + (i * 4U), work[12U + i]);
        wipeSecret(work, sizeof(work));
    }

    /// @brief Apply `ChaCha20` keystream XOR starting from block counter `1`.
    /// @param key 32-byte encryption key.
    /// @param nonce 12-byte `RFC` 8439 nonce.
    /// @param input Input plaintext or ciphertext bytes.
    /// @param output Output buffer of length equal to `input.size()`.
    static void xorKeystream(const uint8_t key[32], const uint8_t nonce[12],
        victorios::types::Span<const uint8_t> input, victorios::types::Span<uint8_t> output) noexcept
    {
        uint32_t k[8] {};
        uint32_t n[3] {};
        for (size_t i = 0U; i < 8U; ++i)
            k[i] = loadLe32(key + (i * 4U));
        for (size_t i = 0U; i < 3U; ++i)
            n[i] = loadLe32(nonce + (i * 4U));
        uint8_t block[kBlockBytes] {};
        size_t offset    = 0U;
        uint32_t counter = 1U;
        while (offset < input.size()) {
            computeBlock(k, counter, n, block);
            ++counter;
            const size_t rem  = input.size() - offset;
            const size_t take = rem < kBlockBytes ? rem : kBlockBytes;
            for (size_t i = 0U; i < take; ++i)
                output[offset + i] = static_cast<uint8_t>(
                    static_cast<unsigned int>(input[offset + i]) ^ static_cast<unsigned int>(block[i]));
            offset += take;
        }
        wipeSecret(block, sizeof(block));
        wipeSecret(k, sizeof(k));
        wipeSecret(n, sizeof(n));
    }

private:
    /// @brief Rotate a 32-bit word left by `bits` positions.
    /// @param value Input 32-bit word.
    /// @param bits Rotation count in `[1, 31]`.
    /// @return Rotated 32-bit word.
    static constexpr uint32_t rotl32(uint32_t value, uint32_t bits) noexcept
    {
        return (value << bits) | (value >> (32U - bits));
    }

    /// @brief Execute one `RFC` 8439 `ChaCha20` quarter-round in place.
    /// @param a First word.
    /// @param b Second word.
    /// @param c Third word.
    /// @param d Fourth word.
    // misra-cpp23-exempt: MISRA-M23-020 (constexpr-cpp23) - mutates words through reference
    VICTORIOS_ALLOW_UNSIGNED_WRAP
    static constexpr void quarterRound(uint32_t& a, uint32_t& b, uint32_t& c, uint32_t& d) noexcept
    {
        a += b;
        d ^= a;
        d = rotl32(d, 16U);
        c += d;
        b ^= c;
        b = rotl32(b, 12U);
        a += b;
        d ^= a;
        d = rotl32(d, 8U);
        c += d;
        b ^= c;
        b = rotl32(b, 7U);
    }

    /// @brief Run ten double rounds (twenty rounds total) on a `ChaCha20` state matrix.
    /// @param work Working 16-word state array modified in place.
    static constexpr void runTwentyRounds(uint32_t work[16]) noexcept
    {
        for (size_t round = 0U; round < 10U; ++round) {
            quarterRound(work[0], work[4], work[8], work[12]);
            quarterRound(work[1], work[5], work[9], work[13]);
            quarterRound(work[2], work[6], work[10], work[14]);
            quarterRound(work[3], work[7], work[11], work[15]);
            quarterRound(work[0], work[5], work[10], work[15]);
            quarterRound(work[1], work[6], work[11], work[12]);
            quarterRound(work[2], work[7], work[8], work[13]);
            quarterRound(work[3], work[4], work[9], work[14]);
        }
    }
};

/// @brief Constant-time 5x26-bit limb `RFC` 8439 `Poly1305` message authentication code.
/// @satisfies VICTORIOS-CRYPTO-001-01
class Poly1305State {
public:
    /// @brief Construct an uninitialised `Poly1305` state.
    constexpr Poly1305State() noexcept = default;

    /// @brief Zero sensitive key and accumulator limbs on destruction.
    ~Poly1305State() noexcept
    {
        clear();
    }

    /// @brief Deleted copy constructor preventing duplication of one-time MAC keys.
    Poly1305State(const Poly1305State&) = delete;
    /// @brief Deleted copy assignment preventing duplication of one-time MAC keys.
    Poly1305State& operator=(const Poly1305State&) = delete;
    /// @brief Deleted move constructor preventing accidental transfer of MAC keys.
    Poly1305State(Poly1305State&&) = delete;
    /// @brief Deleted move assignment preventing accidental transfer of MAC keys.
    Poly1305State& operator=(Poly1305State&&) = delete;

    /// @brief Initialise `Poly1305` with a 32-byte one-time key (`r || s`).
    /// @param key One-time 32-byte key.
    void init(const uint8_t key[32]) noexcept
    {
        r_[0] = (ChaCha20Block::loadLe32(key)) & 0x3FFFFFFU;
        r_[1] = (ChaCha20Block::loadLe32(key + 3U) >> 2U) & 0x3FFFF03U;
        r_[2] = (ChaCha20Block::loadLe32(key + 6U) >> 4U) & 0x3FFC0FFU;
        r_[3] = (ChaCha20Block::loadLe32(key + 9U) >> 6U) & 0x3F03FFFU;
        r_[4] = (ChaCha20Block::loadLe32(key + 12U) >> 8U) & 0x00FFFFFU;
        for (size_t i = 0U; i < 4U; ++i)
            pad_[i] = ChaCha20Block::loadLe32(key + 16U + (i * 4U));
        for (size_t i = 0U; i < 5U; ++i)
            h_[i] = 0U;
        bufLen_ = 0U;
    }

    /// @brief Absorb arbitrary message bytes into the `Poly1305` accumulator.
    /// @param data Input bytes to authenticate.
    void update(victorios::types::Span<const uint8_t> data) noexcept
    {
        size_t offset = 0U;
        if (bufLen_ > 0U) {
            const size_t need = 16U - bufLen_;
            const size_t take = data.size() < need ? data.size() : need;
            for (size_t i = 0U; i < take; ++i)
                buf_[bufLen_ + i] = data[i];
            bufLen_ += take;
            offset += take;
            if (bufLen_ == 16U) {
                processBlock(buf_, false);
                bufLen_ = 0U;
            }
        }
        while ((data.size() - offset) >= 16U) {
            processBlock(data.data() + offset, false);
            offset += 16U;
        }
        const size_t rem = data.size() - offset;
        for (size_t i = 0U; i < rem; ++i)
            buf_[i] = data[offset + i];
        bufLen_ = rem;
    }

    /// @brief Zero-pad the accumulated input length up to a 16-byte boundary.
    /// @param length Total bytes absorbed in the current `AEAD` section.
    void padToBlock(size_t length) noexcept
    {
        const size_t rem = length & 15U;
        if (rem == 0U)
            return;
        uint8_t zeros[16] {};
        update(victorios::types::Span<const uint8_t>(zeros, 16U - rem));
    }

    /// @brief Finalise and emit the 16-byte `Poly1305` authentication tag, then zero state.
    /// @param tagOut Output 16-byte tag buffer.
    VICTORIOS_ALLOW_UNSIGNED_WRAP
    void finalize(uint8_t tagOut[kPoly1305TagBytes]) noexcept
    {
        if (bufLen_ > 0U) {
            buf_[bufLen_] = 1U;
            for (size_t i = bufLen_ + 1U; i < 16U; ++i)
                buf_[i] = 0U;
            processBlock(buf_, true);
        }
        reduceFinal();
        uint32_t f[4] {};
        uint64_t c = 0ULL;
        const uint32_t words[4] {
            (h_[0]) | (h_[1] << 26U),
            (h_[1] >> 6U) | (h_[2] << 20U),
            (h_[2] >> 12U) | (h_[3] << 14U),
            (h_[3] >> 18U) | (h_[4] << 8U),
        };
        for (size_t i = 0U; i < 4U; ++i) {
            c += static_cast<uint64_t>(words[i]) + static_cast<uint64_t>(pad_[i]);
            f[i] = static_cast<uint32_t>(c & 0xFFFFFFFFULL);
            c >>= 32U;
        }
        for (size_t i = 0U; i < 4U; ++i)
            ChaCha20Block::storeLe32(tagOut + (i * 4U), f[i]);
        clear();
    }

    /// @brief Wipe all key material, partial buffers, and accumulator limbs.
    void clear() noexcept
    {
        ChaCha20Block::wipeSecret(r_, sizeof(r_));
        ChaCha20Block::wipeSecret(h_, sizeof(h_));
        ChaCha20Block::wipeSecret(pad_, sizeof(pad_));
        ChaCha20Block::wipeSecret(buf_, sizeof(buf_));
        bufLen_ = 0U;
    }

private:
    /// @brief Absorb one 16-byte block modulo $2^{130}-5$.
    /// @param block 16-byte input block.
    /// @param isFinal True when high bit `2^128` is already encoded in the buffer.
    VICTORIOS_ALLOW_UNSIGNED_WRAP
    void processBlock(const uint8_t block[16], bool isFinal) noexcept
    {
        const uint32_t hibit = isFinal ? 0U : (1U << 24U);
        h_[0] += ChaCha20Block::loadLe32(block) & 0x3FFFFFFU;
        h_[1] += (ChaCha20Block::loadLe32(block + 3U) >> 2U) & 0x3FFFFFFU;
        h_[2] += (ChaCha20Block::loadLe32(block + 6U) >> 4U) & 0x3FFFFFFU;
        h_[3] += (ChaCha20Block::loadLe32(block + 9U) >> 6U) & 0x3FFFFFFU;
        h_[4] += (ChaCha20Block::loadLe32(block + 12U) >> 8U) | hibit;

        const uint64_t s1 = static_cast<uint64_t>(r_[1]) * 5ULL;
        const uint64_t s2 = static_cast<uint64_t>(r_[2]) * 5ULL;
        const uint64_t s3 = static_cast<uint64_t>(r_[3]) * 5ULL;
        const uint64_t s4 = static_cast<uint64_t>(r_[4]) * 5ULL;

        uint64_t d0 = static_cast<uint64_t>(h_[0]) * r_[0] + static_cast<uint64_t>(h_[1]) * s4
            + static_cast<uint64_t>(h_[2]) * s3 + static_cast<uint64_t>(h_[3]) * s2 + static_cast<uint64_t>(h_[4]) * s1;
        uint64_t d1 = static_cast<uint64_t>(h_[0]) * r_[1] + static_cast<uint64_t>(h_[1]) * r_[0]
            + static_cast<uint64_t>(h_[2]) * s4 + static_cast<uint64_t>(h_[3]) * s3 + static_cast<uint64_t>(h_[4]) * s2;
        uint64_t d2 = static_cast<uint64_t>(h_[0]) * r_[2] + static_cast<uint64_t>(h_[1]) * r_[1]
            + static_cast<uint64_t>(h_[2]) * r_[0] + static_cast<uint64_t>(h_[3]) * s4
            + static_cast<uint64_t>(h_[4]) * s3;
        uint64_t d3 = static_cast<uint64_t>(h_[0]) * r_[3] + static_cast<uint64_t>(h_[1]) * r_[2]
            + static_cast<uint64_t>(h_[2]) * r_[1] + static_cast<uint64_t>(h_[3]) * r_[0]
            + static_cast<uint64_t>(h_[4]) * s4;
        uint64_t d4 = static_cast<uint64_t>(h_[0]) * r_[4] + static_cast<uint64_t>(h_[1]) * r_[3]
            + static_cast<uint64_t>(h_[2]) * r_[2] + static_cast<uint64_t>(h_[3]) * r_[1]
            + static_cast<uint64_t>(h_[4]) * r_[0];

        uint64_t c = d0 >> 26U;
        h_[0]      = static_cast<uint32_t>(d0 & 0x3FFFFFFULL);
        d1 += c;
        c     = d1 >> 26U;
        h_[1] = static_cast<uint32_t>(d1 & 0x3FFFFFFULL);
        d2 += c;
        c     = d2 >> 26U;
        h_[2] = static_cast<uint32_t>(d2 & 0x3FFFFFFULL);
        d3 += c;
        c     = d3 >> 26U;
        h_[3] = static_cast<uint32_t>(d3 & 0x3FFFFFFULL);
        d4 += c;
        c     = d4 >> 26U;
        h_[4] = static_cast<uint32_t>(d4 & 0x3FFFFFFULL);
        h_[0] += static_cast<uint32_t>(c * 5ULL);
        c = h_[0] >> 26U;
        h_[0] &= 0x3FFFFFFU;
        h_[1] += static_cast<uint32_t>(c);
    }

    /// @brief Perform constant-time final carry propagation and conditional subtraction of $2^{130}-5$.
    VICTORIOS_ALLOW_UNSIGNED_WRAP
    void reduceFinal() noexcept
    {
        uint32_t c = h_[1] >> 26U;
        h_[1] &= 0x3FFFFFFU;
        h_[2] += c;
        c = h_[2] >> 26U;
        h_[2] &= 0x3FFFFFFU;
        h_[3] += c;
        c = h_[3] >> 26U;
        h_[3] &= 0x3FFFFFFU;
        h_[4] += c;
        c = h_[4] >> 26U;
        h_[4] &= 0x3FFFFFFU;
        h_[0] += c * 5U;
        c = h_[0] >> 26U;
        h_[0] &= 0x3FFFFFFU;
        h_[1] += c;

        uint32_t g[5] {};
        g[0] = h_[0] + 5U;
        c    = g[0] >> 26U;
        g[0] &= 0x3FFFFFFU;
        g[1] = h_[1] + c;
        c    = g[1] >> 26U;
        g[1] &= 0x3FFFFFFU;
        g[2] = h_[2] + c;
        c    = g[2] >> 26U;
        g[2] &= 0x3FFFFFFU;
        g[3] = h_[3] + c;
        c    = g[3] >> 26U;
        g[3] &= 0x3FFFFFFU;
        g[4] = h_[4] + c - (1U << 26U);

        const uint32_t mask = (g[4] >> 31U) - 1U;
        for (size_t i = 0U; i < 5U; ++i)
            h_[i] = (h_[i] & ~mask) | (g[i] & mask);
    }

    /// @brief Clamped multiplier limbs modulo $2^{130}-5$.
    uint32_t r_[5] {};
    /// @brief Running accumulator limbs.
    uint32_t h_[5] {};
    /// @brief One-time additive pad words.
    uint32_t pad_[4] {};
    /// @brief Partial trailing input block buffer.
    uint8_t buf_[16] {};
    /// @brief Number of valid bytes stored in `buf_`.
    size_t bufLen_ { 0U };
};

/// @brief Encrypt and authenticate data with `RFC` 8439 `ChaCha20`-`Poly1305`.
/// @param key 32-byte secret key.
/// @param nonce 12-byte unique nonce.
/// @param aad Additional authenticated data bytes.
/// @param plaintext Input plaintext bytes.
/// @param ctWithTag Output buffer sized `plaintext.size() + 16`.
/// @return True on success, or false on invalid output buffer size.
/// @satisfies VICTORIOS-CRYPTO-001-01
inline bool aeadSeal(const uint8_t key[kChaChaKeyBytes], const uint8_t nonce[kChaChaNonceBytes],
    victorios::types::Span<const uint8_t> aad, victorios::types::Span<const uint8_t> plaintext,
    victorios::types::Span<uint8_t> ctWithTag) noexcept
{
    const size_t ptLen  = plaintext.size();
    const size_t outLen = ctWithTag.size();
    const bool ptrOk    = (key != nullptr) && (nonce != nullptr);
    if (!ptrOk || (static_cast<uint64_t>(ptLen) > ChaCha20Block::kMaxPlaintextBytes) || (outLen < kPoly1305TagBytes)
        || ((outLen - kPoly1305TagBytes) != ptLen)) {
        return false;
    }
    uint32_t k[8] {};
    uint32_t n[3] {};
    for (size_t i = 0U; i < 8U; ++i)
        k[i] = ChaCha20Block::loadLe32(key + (i * 4U));
    for (size_t i = 0U; i < 3U; ++i)
        n[i] = ChaCha20Block::loadLe32(nonce + (i * 4U));
    uint8_t polyBlock[64] {};
    ChaCha20Block::computeBlock(k, 0U, n, polyBlock);
    ChaCha20Block::wipeSecret(k, sizeof(k));
    ChaCha20Block::wipeSecret(n, sizeof(n));

    const victorios::types::Span<uint8_t> ctOut(ctWithTag.data(), plaintext.size());
    ChaCha20Block::xorKeystream(key, nonce, plaintext, ctOut);

    Poly1305State mac;
    mac.init(polyBlock);
    ChaCha20Block::wipeSecret(polyBlock, sizeof(polyBlock));
    mac.update(aad);
    mac.padToBlock(aad.size());
    mac.update(victorios::types::Span<const uint8_t>(ctOut.data(), ctOut.size()));
    mac.padToBlock(ctOut.size());
    uint8_t lengths[16] {};
    ChaCha20Block::storeLe64(lengths, aad.size());
    ChaCha20Block::storeLe64(lengths + 8U, ctOut.size());
    mac.update(victorios::types::Span<const uint8_t>(lengths, sizeof(lengths)));
    mac.finalize(ctWithTag.data() + plaintext.size());
    return true;
}

/// @brief Authenticate and decrypt data with `RFC` 8439 `ChaCha20`-`Poly1305`.
/// @param key 32-byte secret key.
/// @param nonce 12-byte unique nonce.
/// @param aad Additional authenticated data bytes.
/// @param ctWithTag Input ciphertext followed by 16-byte tag.
/// @param ptOut Output buffer sized `ctWithTag.size() - 16`.
/// @return True when authentication succeeds, or false after zeroing `ptOut`.
/// @satisfies VICTORIOS-CRYPTO-001-01
inline bool aeadOpen(const uint8_t key[kChaChaKeyBytes], const uint8_t nonce[kChaChaNonceBytes],
    victorios::types::Span<const uint8_t> aad, victorios::types::Span<const uint8_t> ctWithTag,
    victorios::types::Span<uint8_t> ptOut) noexcept
{
    const size_t inLen = ctWithTag.size();
    const bool ptrOk   = (key != nullptr) && (nonce != nullptr);
    if (!ptrOk || (inLen < kPoly1305TagBytes))
        return false;
    const size_t ctLen = inLen - kPoly1305TagBytes;
    if ((static_cast<uint64_t>(ctLen) > ChaCha20Block::kMaxPlaintextBytes) || (ptOut.size() != ctLen))
        return false;
    uint32_t k[8] {};
    uint32_t n[3] {};
    for (size_t i = 0U; i < 8U; ++i)
        k[i] = ChaCha20Block::loadLe32(key + (i * 4U));
    for (size_t i = 0U; i < 3U; ++i)
        n[i] = ChaCha20Block::loadLe32(nonce + (i * 4U));
    uint8_t polyBlock[64] {};
    ChaCha20Block::computeBlock(k, 0U, n, polyBlock);
    ChaCha20Block::wipeSecret(k, sizeof(k));
    ChaCha20Block::wipeSecret(n, sizeof(n));

    Poly1305State mac;
    mac.init(polyBlock);
    ChaCha20Block::wipeSecret(polyBlock, sizeof(polyBlock));
    mac.update(aad);
    mac.padToBlock(aad.size());
    const victorios::types::Span<const uint8_t> ct(ctWithTag.data(), ctLen);
    mac.update(ct);
    mac.padToBlock(ctLen);
    uint8_t lengths[16] {};
    ChaCha20Block::storeLe64(lengths, aad.size());
    ChaCha20Block::storeLe64(lengths + 8U, ctLen);
    mac.update(victorios::types::Span<const uint8_t>(lengths, sizeof(lengths)));
    uint8_t expectedTag[kPoly1305TagBytes] {};
    mac.finalize(expectedTag);
    const bool valid = ctEqual(expectedTag, ctWithTag.data() + ctLen, kPoly1305TagBytes);
    ChaCha20Block::wipeSecret(expectedTag, sizeof(expectedTag));
    if (!valid) {
        ChaCha20Block::wipeSecret(ptOut.data(), ptOut.size());
        return false;
    }
    ChaCha20Block::xorKeystream(key, nonce, ct, ptOut);
    return true;
}

/// @brief Encrypt and authenticate data with `XChaCha20`-`Poly1305` (24-byte extended nonce).
/// @param key 32-byte secret key.
/// @param nonce 24-byte extended nonce.
/// @param aad Additional authenticated data bytes.
/// @param plaintext Input plaintext bytes.
/// @param ctWithTag Output buffer sized `plaintext.size() + 16`.
/// @return True on success, or false on invalid arguments.
/// @satisfies VICTORIOS-CRYPTO-001-01
inline bool xAeadSeal(const uint8_t key[kChaChaKeyBytes], const uint8_t nonce[kXChaChaNonceBytes],
    victorios::types::Span<const uint8_t> aad, victorios::types::Span<const uint8_t> plaintext,
    victorios::types::Span<uint8_t> ctWithTag) noexcept
{
    if ((key == nullptr) || (nonce == nullptr))
        return false;
    uint8_t subkey[kChaChaKeyBytes] {};
    uint8_t subNonce[kChaChaNonceBytes] {};
    ChaCha20Block::hChaCha20(key, nonce, subkey);
    for (size_t i = 0U; i < 8U; ++i)
        subNonce[4U + i] = nonce[16U + i];
    const bool ok = aeadSeal(subkey, subNonce, aad, plaintext, ctWithTag);
    ChaCha20Block::wipeSecret(subkey, sizeof(subkey));
    ChaCha20Block::wipeSecret(subNonce, sizeof(subNonce));
    return ok;
}

/// @brief Authenticate and decrypt data with `XChaCha20`-`Poly1305` (24-byte extended nonce).
/// @param key 32-byte secret key.
/// @param nonce 24-byte extended nonce.
/// @param aad Additional authenticated data bytes.
/// @param ctWithTag Input ciphertext followed by 16-byte tag.
/// @param ptOut Output buffer sized `ctWithTag.size() - 16`.
/// @return True when authentication succeeds, or false after zeroing `ptOut`.
/// @satisfies VICTORIOS-CRYPTO-001-01
inline bool xAeadOpen(const uint8_t key[kChaChaKeyBytes], const uint8_t nonce[kXChaChaNonceBytes],
    victorios::types::Span<const uint8_t> aad, victorios::types::Span<const uint8_t> ctWithTag,
    victorios::types::Span<uint8_t> ptOut) noexcept
{
    if ((key == nullptr) || (nonce == nullptr))
        return false;
    uint8_t subkey[kChaChaKeyBytes] {};
    uint8_t subNonce[kChaChaNonceBytes] {};
    ChaCha20Block::hChaCha20(key, nonce, subkey);
    for (size_t i = 0U; i < 8U; ++i)
        subNonce[4U + i] = nonce[16U + i];
    const bool ok = aeadOpen(subkey, subNonce, aad, ctWithTag, ptOut);
    ChaCha20Block::wipeSecret(subkey, sizeof(subkey));
    ChaCha20Block::wipeSecret(subNonce, sizeof(subNonce));
    return ok;
}

} // namespace victorios::crypto
