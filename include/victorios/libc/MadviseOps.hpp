#pragma once

#include "victorios/abi/Syscall.hpp"

#include <stddef.h>
#include <stdint.h>

/// @brief Pure memory-advice (`madvise`) argument and canonical-range validators.
namespace victorios::libc {

/// @brief Standard normal paging advice (`MADV_NORMAL`).
/// @satisfies VICTORIOS-CXXABI-004-01
inline constexpr int kMadvNormal = 0;

/// @brief Random-access paging advice (`MADV_RANDOM`).
/// @satisfies VICTORIOS-CXXABI-004-01
inline constexpr int kMadvRandom = 1;

/// @brief Sequential-access paging advice (`MADV_SEQUENTIAL`).
/// @satisfies VICTORIOS-CXXABI-004-01
inline constexpr int kMadvSequential = 2;

/// @brief Read-ahead paging advice (`MADV_WILLNEED`).
/// @satisfies VICTORIOS-CXXABI-004-01
inline constexpr int kMadvWillNeed = 3;

/// @brief Discardable-pages advice (`MADV_DONTNEED`).
/// @satisfies VICTORIOS-CXXABI-004-01
inline constexpr int kMadvDontNeed = 4;

/// @brief Return true when `advice` matches one supported `MADV_*` code.
/// @satisfies VICTORIOS-CXXABI-004-01
/// @param advice Caller memory-advice selector.
/// @return True when `advice` falls in `[kMadvNormal, kMadvDontNeed]`.
constexpr bool isValidMadviseAdvice(int advice) noexcept
{
    return (advice >= kMadvNormal) && (advice <= kMadvDontNeed);
}

/// @brief Validate `madvise` page alignment, canonical bounds, and advice code.
/// @satisfies VICTORIOS-CXXABI-004-01
/// @param addr Starting virtual byte address.
/// @param len Byte length of the advised range.
/// @param advice Caller memory-advice selector.
/// @return True when all `madvise` invariants hold cleanly.
constexpr bool isValidMadviseRequest(uint64_t addr, size_t len, int advice) noexcept
{
    constexpr uint64_t kPageMask = 0xFFFULL;
    if (!isValidMadviseAdvice(advice) || ((addr & kPageMask) != 0ULL)) {
        return false;
    }
    if (len == 0U) {
        return addr < victorios::abi::kUserCanonicalLimit;
    }
    if ((addr == 0ULL) || (addr >= victorios::abi::kUserCanonicalLimit)) {
        return false;
    }
    return static_cast<uint64_t>(len) <= (victorios::abi::kUserCanonicalLimit - addr);
}

} // namespace victorios::libc
