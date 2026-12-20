#pragma once

#include <stddef.h>
#include <stdint.h>

namespace victorios::sys {

/// @brief Maximum byte count accepted by `getentropy` in a single request.
inline constexpr size_t kMaxGetEntropyBytes = 256U;

/// @brief Freestanding pseudo-random entropy pool using SplitMix64 mixing.
class EntropyPool {
public:
    /// @brief Construct an entropy pool with a non-zero default seed.
    constexpr EntropyPool() noexcept = default;

    /// @brief Mix `seed` into the internal pool state.
    /// @param seed Fresh entropy word (for example timestamp counter or timer ticks).
    constexpr void reseed(uint64_t seed) noexcept
    {
        m_state ^= seed + 0x9E3779B97F4A7C15ULL + (m_state << 6U) + (m_state >> 2U);
    }

    /// @brief Generate the next 64-bit pseudo-random word.
    /// @return Mixed 64-bit value.
    constexpr uint64_t nextU64() noexcept
    {
        m_state += 0x9E3779B97F4A7C15ULL;
        uint64_t z = m_state;
        z = (z ^ (z >> 30U)) * 0xBF58476D1CE4E5B9ULL;
        z = (z ^ (z >> 27U)) * 0x94D049BB133111EBULL;
        return z ^ (z >> 31U);
    }

    /// @brief Fill `dst[0..len)` with random bytes (at most `kMaxGetEntropyBytes`).
    /// @param dst Output byte buffer.
    /// @param len Requested byte count (`<= 256`).
    /// @return True on success, or false when `dst` is null or `len` exceeds `256`.
    constexpr bool fillBytes(uint8_t* dst, size_t len) noexcept
    {
        if (dst == nullptr || len > kMaxGetEntropyBytes)
            return false;
        size_t offset = 0U;
        while (offset < len) {
            uint64_t word = nextU64();
            for (size_t b = 0U; b < 8U && offset < len; ++b) {
                dst[offset++] = static_cast<uint8_t>(word & 0xFFU);
                word >>= 8U;
            }
        }
        return true;
    }

private:
    /// @brief Internal 64-bit mixing state initialized to a non-zero constant.
    uint64_t m_state { 0xD1B54A32D192ED03ULL };
};

} // namespace victorios::sys
