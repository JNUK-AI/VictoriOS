#pragma once

#include <stddef.h>
#include <stdint.h>

#ifndef VICTORIOS_ALLOW_UNSIGNED_WRAP
#if defined(__clang__)
#define VICTORIOS_ALLOW_UNSIGNED_WRAP [[clang::no_sanitize("unsigned-integer-overflow")]]
#else
#define VICTORIOS_ALLOW_UNSIGNED_WRAP
#endif
#endif

namespace victorios::sys {

/// @brief Maximum byte count accepted by `getentropy` in a single request.
inline constexpr size_t kMaxGetEntropyBytes = 256U;

/// @brief Key size in bytes for the 256-bit `ChaCha20` `CSPRNG`.
inline constexpr size_t kEntropyKeyBytes = 32U;

/// @brief Nonce size in bytes for the `RFC` 8439 `ChaCha20` `CSPRNG`.
inline constexpr size_t kEntropyNonceBytes = 12U;

/// @brief Block output size in bytes for `ChaCha20`.
inline constexpr size_t kChaChaBlockBytes = 64U;

/// @brief Freestanding `RFC` 8439 256-bit `ChaCha20` `CSPRNG` with fast key erasure.
/// @satisfies POSIX-2024-SEC-001-02
/// @satisfies VICTORIOS-CRYPTO-004-01
class EntropyPool {
public:
    /// @brief Construct an entropy pool with domain-separated initial constants.
    constexpr EntropyPool() noexcept = default;

    /// @brief Compute one 64-byte `RFC` 8439 `ChaCha20` block.
    /// @param key Eight 32-bit little-endian key words.
    /// @param counter 32-bit block counter value.
    /// @param nonce Three 32-bit little-endian nonce words.
    /// @param out Output buffer receiving 64 keystream bytes.
    VICTORIOS_ALLOW_UNSIGNED_WRAP
    static constexpr void chacha20Block(
        const uint32_t key[8], uint32_t counter, const uint32_t nonce[3], uint8_t out[kChaChaBlockBytes]) noexcept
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

        for (size_t i = 0U; i < 16U; ++i)
            storeLe32(out + i * 4U, work[i] + state[i]);
    }

    /// @brief Mix arbitrary seed bytes into the 256-bit `ChaCha20` state.
    /// @param seed Pointer to seed bytes.
    /// @param len Byte length of `seed`.
    void reseedBytes(const uint8_t* seed, size_t len) noexcept
    {
        if ((seed == nullptr) || (len == 0U))
            return;
        size_t offset = 0U;
        while (offset < len) {
            uint8_t chunk[kEntropyKeyBytes] {};
            const size_t rem  = len - offset;
            const size_t take = rem < kEntropyKeyBytes ? rem : kEntropyKeyBytes;
            for (size_t i = 0U; i < take; ++i)
                chunk[i] = seed[offset + i];
            offset += take;

            for (size_t w = 0U; w < 8U; ++w)
                key_[w] ^= loadLe32(chunk + w * 4U);
            nonce_[0] ^= static_cast<uint32_t>(reseedCount_ & 0xFFFFFFFFULL);
            nonce_[1] ^= static_cast<uint32_t>(reseedCount_ >> 32U);
            nonce_[2] ^= static_cast<uint32_t>(len);

            uint8_t block[kChaChaBlockBytes] {};
            chacha20Block(key_, 0U, nonce_, block);
            for (size_t w = 0U; w < 8U; ++w)
                key_[w] = loadLe32(block + w * 4U);
            for (size_t w = 0U; w < 3U; ++w)
                nonce_[w] = loadLe32(block + 32U + w * 4U);
            wipeBytes(block, sizeof(block));
            wipeBytes(chunk, sizeof(chunk));
            ++reseedCount_;
        }
    }

    /// @brief Mix a 64-bit seed word into the 256-bit `ChaCha20` state.
    /// @param seed Fresh entropy word (for example timestamp counter or timer ticks).
    void reseed(uint64_t seed) noexcept
    {
        uint8_t bytes[8] {};
        for (size_t i = 0U; i < 8U; ++i)
            bytes[i] = static_cast<uint8_t>((seed >> (i * 8U)) & 0xFFU);
        reseedBytes(bytes, sizeof(bytes));
        wipeBytes(bytes, sizeof(bytes));
    }

    /// @brief Generate `len` random bytes with fast-key-erasure backtracking resistance.
    /// @param dst Output byte buffer.
    /// @param len Requested byte count (`<= 256`).
    /// @return True on success, or false when `len` exceeds `256` or `dst` is null for non-zero `len`.
    bool fillBytes(uint8_t* dst, size_t len) noexcept
    {
        if (len > kMaxGetEntropyBytes)
            return false;
        if (len == 0U)
            return dst != nullptr;
        if (dst == nullptr)
            return false;

        uint8_t keyBlock[kChaChaBlockBytes] {};
        chacha20Block(key_, 0U, nonce_, keyBlock);
        uint32_t nextKey[8] {};
        uint32_t nextNonce[3] {};
        for (size_t w = 0U; w < 8U; ++w)
            nextKey[w] = loadLe32(keyBlock + w * 4U);
        for (size_t w = 0U; w < 3U; ++w)
            nextNonce[w] = loadLe32(keyBlock + 32U + w * 4U);

        uint8_t outBlock[kChaChaBlockBytes] {};
        size_t offset    = 0U;
        uint32_t counter = 1U;
        while (offset < len) {
            chacha20Block(key_, counter++, nonce_, outBlock);
            const size_t rem  = len - offset;
            const size_t take = rem < kChaChaBlockBytes ? rem : kChaChaBlockBytes;
            for (size_t i = 0U; i < take; ++i)
                dst[offset + i] = outBlock[i];
            offset += take;
        }

        for (size_t w = 0U; w < 8U; ++w)
            key_[w] = nextKey[w];
        for (size_t w = 0U; w < 3U; ++w)
            nonce_[w] = nextNonce[w];
        wipeBytes(outBlock, sizeof(outBlock));
        wipeBytes(keyBlock, sizeof(keyBlock));
        return true;
    }

    /// @brief Generate the next 64-bit random word using fast key erasure.
    /// @return Cryptographically mixed 64-bit value.
    uint64_t nextU64() noexcept
    {
        uint8_t buf[8] {};
        // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best-effort entropy fill on fallback path
        (void)fillBytes(buf, sizeof(buf));
        uint64_t val = 0ULL;
        for (size_t i = 0U; i < 8U; ++i)
            val |= static_cast<uint64_t>(buf[i]) << (i * 8U);
        wipeBytes(buf, sizeof(buf));
        return val;
    }

    /// @brief Generate the next 32-bit random word using fast key erasure.
    /// @return Cryptographically mixed 32-bit value.
    uint32_t nextU32() noexcept
    {
        uint8_t buf[4] {};
        // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - best-effort entropy fill on fallback path
        (void)fillBytes(buf, sizeof(buf));
        const uint32_t val = loadLe32(buf);
        wipeBytes(buf, sizeof(buf));
        return val;
    }

    /// @brief Reseed from `x86_64` `RDSEED` hardware entropy with bounded retry limit.
    /// @param maxRetries Maximum hardware retry attempts (`1..64`).
    /// @return True when hardware entropy was mixed into the pool, or false when unavailable.
    bool reseedFromRdseed(uint32_t maxRetries = 16U) noexcept
    {
        if (maxRetries == 0U)
            return false;
        const uint32_t limit = maxRetries > 64U ? 64U : maxRetries;
#if defined(__x86_64__) && !defined(__ESBMC__) && !defined(CPROVER)
        uint32_t eax = 7U;
        uint32_t ebx = 0U;
        uint32_t ecx = 0U;
        uint32_t edx = 0U;
        asm volatile("cpuid" : "+a"(eax), "=b"(ebx), "+c"(ecx), "=d"(edx) : : "cc");
        if ((ebx & (1U << 18U)) == 0U)
            return false;
        for (uint32_t i = 0U; i < limit; ++i) {
            uint64_t val = 0ULL;
            uint8_t ok   = 0U;
            asm volatile("rdseed %0; setc %1" : "=r"(val), "=qm"(ok) : : "cc");
            if (ok != 0U) {
                reseed(val);
                return true;
            }
        }
        return false;
#else
        (void)limit;
        return false;
#endif
    }

    /// @brief Mix an interrupt timestamp jitter sample and vector number into the pool.
    /// @param tscDelta Timestamp counter delta measured on interrupt entry.
    /// @param irqVector Hardware interrupt vector identifier.
    void mixIrqJitter(uint64_t tscDelta, uint32_t irqVector) noexcept
    {
        const size_t slot = static_cast<size_t>(jitterCount_ & 7ULL);
        jitterAccum_[slot] ^= tscDelta ^ (static_cast<uint64_t>(irqVector) << 32U);
        ++jitterCount_;
        if ((jitterCount_ & 7ULL) == 0ULL) {
            uint8_t fold[64] {};
            for (size_t i = 0U; i < 8U; ++i) {
                for (size_t b = 0U; b < 8U; ++b)
                    fold[(i * 8U) + b] = static_cast<uint8_t>((jitterAccum_[i] >> (b * 8U)) & 0xFFULL);
            }
            reseedBytes(fold, sizeof(fold));
            wipeBytes(fold, sizeof(fold));
            for (size_t i = 0U; i < 8U; ++i)
                jitterAccum_[i] = 0ULL;
        }
    }

    /// @brief Mix boot entropy, timestamp jitter, and optional `RDSEED` hardware entropy.
    /// @param bootPool Optional pointer to boot-time entropy bytes.
    /// @param bootLen Byte length of `bootPool`.
    /// @param tscSample Interrupt timestamp delta.
    /// @param irqVector Interrupt vector number.
    void reseedMultiPool(const uint8_t* bootPool, size_t bootLen, uint64_t tscSample, uint32_t irqVector) noexcept
    {
        if ((bootPool != nullptr) && (bootLen > 0U))
            reseedBytes(bootPool, bootLen);
        mixIrqJitter(tscSample, irqVector);
        reseed(tscSample ^ (static_cast<uint64_t>(irqVector) << 17U));
        if (!reseedFromRdseed(8U))
            reseed(tscSample ^ 0x9E3779B97F4A7C15ULL);
    }

    /// @brief Return total count of seed absorption rounds performed.
    /// @return Monotonic reseed counter.
    constexpr uint64_t reseedCount() const noexcept
    {
        return reseedCount_;
    }

    /// @brief Return total count of interrupt jitter samples absorbed.
    /// @return Monotonic jitter sample counter.
    constexpr uint64_t jitterEventCount() const noexcept
    {
        return jitterCount_;
    }

private:
    /// @brief Rotate a 32-bit integer left by `bits` positions.
    /// @param v Input 32-bit word.
    /// @param bits Rotation count in `[1, 31]`.
    /// @return Rotated 32-bit word.
    static constexpr uint32_t rotl32(uint32_t v, uint32_t bits) noexcept
    {
        return (v << bits) | (v >> (32U - bits));
    }

    /// @brief Execute one `RFC` 8439 `ChaCha20` quarter-round in place.
    /// @param a First state word.
    /// @param b Second state word.
    /// @param c Third state word.
    /// @param d Fourth state word.
    // misra-cpp23-exempt: MISRA-M23-020 (constexpr-cpp23) - mutates a through pointer, reference, or compound operator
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

    /// @brief Load a little-endian 32-bit word from `src`.
    /// @param src Source four-byte pointer.
    /// @return Decoded 32-bit unsigned integer.
    static constexpr uint32_t loadLe32(const uint8_t* src) noexcept
    {
        return static_cast<uint32_t>(src[0]) | (static_cast<uint32_t>(src[1]) << 8U)
            | (static_cast<uint32_t>(src[2]) << 16U) | (static_cast<uint32_t>(src[3]) << 24U);
    }

    /// @brief Store a little-endian 32-bit word into `dst`.
    /// @param dst Destination four-byte pointer.
    /// @param val Word value to serialise.
    static constexpr void storeLe32(uint8_t* dst, uint32_t val) noexcept
    {
        dst[0] = static_cast<uint8_t>(val & 0xFFU);
        dst[1] = static_cast<uint8_t>((val >> 8U) & 0xFFU);
        dst[2] = static_cast<uint8_t>((val >> 16U) & 0xFFU);
        dst[3] = static_cast<uint8_t>((val >> 24U) & 0xFFU);
    }

    /// @brief Clear sensitive stack bytes using volatile stores.
    /// @param ptr Start of byte buffer to clear.
    /// @param len Byte count to overwrite with zero.
    // misra-cpp23-exempt: MISRA-M23-020 (constexpr-cpp23) - mutates ptr through volatile pointer
    static void wipeBytes(uint8_t* ptr, size_t len) noexcept
    {
        volatile uint8_t* vptr = ptr;
        for (size_t i = 0U; i < len; ++i)
            vptr[i] = 0U;
    }

    /// @brief 256-bit `ChaCha20` secret key state initialised to non-zero domain constants.
    uint32_t key_[8] {
        0x243F6A88U,
        0x85A308D3U,
        0x13198A2EU,
        0x03707344U,
        0xA4093822U,
        0x299F31D0U,
        0x082EFA98U,
        0xEC4E6C89U,
    };
    /// @brief 96-bit `ChaCha20` nonce state rotated on every draw and reseed.
    uint32_t nonce_[3] { 0x452821E6U, 0x38D01377U, 0xBE5466CFU };
    /// @brief Count of seed absorption operations performed since construction.
    uint64_t reseedCount_ { 0ULL };
    /// @brief Rolling eight-slot interrupt jitter accumulator flushed into the pool every eight events.
    uint64_t jitterAccum_[8] {};
    /// @brief Total interrupt jitter events received since construction.
    uint64_t jitterCount_ { 0ULL };
};

} // namespace victorios::sys
