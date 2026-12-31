#pragma once

#include "victorios/crypto/Blake3SipHash.hpp"
#include "victorios/types/Freestanding.hpp"

#include <stddef.h>
#include <stdint.h>

/// @brief Per-boot kernel section `KASLR` offset derivation and overlap verification.
namespace victorios::boot {

/// @brief Number of independently randomised higher-half kernel sections (`.text`, `.rodata`, `.data`, `.bss`).
/// @satisfies VICTORIOS-MM-004-03
inline constexpr size_t kKaslrSectionCount = 4U;

/// @brief Page alignment granularity for `KASLR` section placement (`4096 B`).
/// @satisfies VICTORIOS-MM-004-03
inline constexpr uint64_t kKaslrPageAlign = 4096ULL;

/// @brief Maximum random guard gap in pages inserted between adjacent kernel sections (`256` pages = `1 MB`).
/// @satisfies VICTORIOS-MM-004-03
inline constexpr uint64_t kKaslrMaxGapPages = 256ULL;

/// @brief Randomised page-aligned offsets and byte sizes for the four kernel sections.
/// @satisfies VICTORIOS-MM-004-03
struct KaslrSectionMap {
    /// @brief Page-aligned virtual offsets relative to the higher-half kernel base.
    uint64_t offsets[kKaslrSectionCount] {};
    /// @brief Exact page-rounded byte sizes of each section.
    uint64_t sizes[kKaslrSectionCount] {};
    /// @brief True once `deriveKaslrOffsets` populated a valid non-overlapping map.
    bool valid { false };
};

/// @brief Verify that all four kernel sections are page-aligned, non-empty, and strictly non-overlapping.
/// @param map Candidate `KASLR` section layout descriptor.
/// @return True when every section satisfies alignment, non-overflow, and pairwise disjointness.
/// @satisfies VICTORIOS-MM-004-03
constexpr bool verifyNoSectionOverlap(const KaslrSectionMap& map) noexcept
{
    if (!map.valid) {
        return false;
    }
    for (size_t i = 0U; i < kKaslrSectionCount; ++i) {
        if ((map.sizes[i] == 0ULL) || ((map.offsets[i] & (kKaslrPageAlign - 1ULL)) != 0ULL)
            || ((map.sizes[i] & (kKaslrPageAlign - 1ULL)) != 0ULL)) {
            return false;
        }
        if (map.offsets[i] > (UINT64_MAX - map.sizes[i])) {
            return false;
        }
        const uint64_t endI = map.offsets[i] + map.sizes[i];
        for (size_t j = i + 1U; j < kKaslrSectionCount; ++j) {
            if (map.offsets[j] > (UINT64_MAX - map.sizes[j])) {
                return false;
            }
            const uint64_t endJ = map.offsets[j] + map.sizes[j];
            if ((map.offsets[i] < endJ) && (map.offsets[j] < endI)) {
                return false;
            }
        }
    }
    return true;
}

/// @brief Derive collision-free, page-aligned per-boot `KASLR` offsets from 32-byte boot entropy.
/// @param bootEntropy 32-byte hardware boot entropy buffer.
/// @param sectionSizes Raw byte sizes for `.text`, `.rodata`, `.data`, and `.bss`.
/// @param outMap Output randomised `KASLR` section layout map.
/// @return True when valid non-overlapping offsets were derived.
/// @satisfies VICTORIOS-MM-004-03
inline bool deriveKaslrOffsets(
    const uint8_t bootEntropy[32], const uint64_t sectionSizes[kKaslrSectionCount], KaslrSectionMap& outMap) noexcept
{
    outMap = KaslrSectionMap {};
    if ((bootEntropy == nullptr) || (sectionSizes == nullptr)) {
        return false;
    }
    uint8_t digest[victorios::crypto::kBlake3OutBytes] {};
    victorios::crypto::blake3Hash(victorios::types::Span<const uint8_t>(bootEntropy, 32U), digest);

    uint64_t cursor = 0ULL;
    for (size_t i = 0U; i < kKaslrSectionCount; ++i) {
        if (sectionSizes[i] == 0ULL) {
            return false;
        }
        const uint64_t rounded = (sectionSizes[i] + kKaslrPageAlign - 1ULL) & ~(kKaslrPageAlign - 1ULL);
        const uint64_t gapSeed
            = static_cast<uint64_t>(digest[i * 2U]) | (static_cast<uint64_t>(digest[(i * 2U) + 1U]) << 8U);
        const uint64_t gapPages = (gapSeed % kKaslrMaxGapPages) + 1ULL;
        const uint64_t gapBytes = gapPages * kKaslrPageAlign;
        if ((cursor > (UINT64_MAX - gapBytes)) || ((cursor + gapBytes) > (UINT64_MAX - rounded))) {
            return false;
        }
        cursor += gapBytes;
        outMap.offsets[i] = cursor;
        outMap.sizes[i]   = rounded;
        cursor += rounded;
    }
    outMap.valid = true;
    return verifyNoSectionOverlap(outMap);
}

} // namespace victorios::boot
