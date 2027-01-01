#pragma once

#include "victorios/mm/EdacConfig.hpp"
#include "victorios/mm/PageTableWalk.hpp"
#include "victorios/types/Freestanding.hpp"

#include <stddef.h>
#include <stdint.h>

namespace victorios::mm {

/// @brief Concept providing cache-line flushing across a 4 kB page before reading `DRAM`.
/// @tparam T Concrete flush policy type.
template <typename T>
concept CacheFlushPolicy = requires(const void* ptr) {
    { T::flushPage4K(ptr) } -> victorios::types::SameAs<void>;
};

/// @brief No-op cache flush policy for host unit tests and bounded model checking.
/// @satisfies VICTORIOS-EDAC-002-03
struct NullCacheFlushPolicy {
    /// @brief Ignore the flush request on host builds without hardware `CLFLUSH`.
    /// @param ptr Unused page pointer.
    static void flushPage4K(const void* ptr) noexcept
    {
        (void)ptr;
    }
};

static_assert(CacheFlushPolicy<NullCacheFlushPolicy>, "NullCacheFlushPolicy must satisfy CacheFlushPolicy");

/// @brief Compute leaf page flags for sealing a tracked user page.
/// @param origFlags Original unsealed leaf page flags.
/// @param enforce Active enforcement mode (`ScrubRo`, `ColdSeal`, or `StrictTrap`).
/// @return Sealed leaf page flags obeying `W^X` and carrying `kFlagEdacSealed`.
/// @satisfies VICTORIOS-EDAC-002-03
constexpr uint64_t computeSealedPteFlags(uint64_t origFlags, EdacEnforce enforce) noexcept
{
    if (enforce == EdacEnforce::StrictTrap)
        return (origFlags & ~kFlagPresent) | kFlagEdacSealed;
    return (origFlags & ~kFlagWritable) | kFlagEdacSealed | kFlagPresent;
}

/// @brief Action chosen by the two-phase idle `ColdSeal` re-seal state machine.
/// @satisfies VICTORIOS-EDAC-002-03
enum class ColdSealAction : uint8_t {
    /// @brief No page-table update required.
    None = 0U,
    /// @brief Clear the hardware dirty bit and shoot down stale `TLB` entries.
    ClearDirtyAndFlush = 1U,
    /// @brief Write-protect the page, shoot down `TLB` entries, and re-encode `EDAC` metadata.
    ProtectFlushAndEncode = 2U
};

/// @brief Advance the two-phase idle `ColdSeal` re-seal state machine for one writable page.
/// @param dirtyBitSet True when the hardware `Dirty` bit is set in the leaf page-table entry.
/// @param idleStrikes In/out count of consecutive clean checks observed while unsealed.
/// @return Next `ColdSealAction` to apply under the page-table lock.
/// @satisfies VICTORIOS-EDAC-002-03
constexpr ColdSealAction stepColdSealIdle(bool dirtyBitSet, uint8_t& idleStrikes) noexcept
{
    if (dirtyBitSet || (idleStrikes == 0U)) {
        idleStrikes = 1U;
        return ColdSealAction::ClearDirtyAndFlush;
    }
    idleStrikes = 0U;
    return ColdSealAction::ProtectFlushAndEncode;
}

/// @brief Compute leaf page flags for temporarily unsealing a tracked user page.
/// @param origFlags Original unsealed leaf page flags saved when registering the page.
/// @return Unsealed leaf page flags with `kFlagPresent` set and `kFlagEdacSealed` and `kFlagDirty` cleared.
/// @satisfies VICTORIOS-EDAC-002-03
constexpr uint64_t computeUnsealedPteFlags(uint64_t origFlags) noexcept
{
    return (origFlags & ~(kFlagEdacSealed | kFlagDirty)) | kFlagPresent;
}

/// @brief Bounded per-thread window of `strict_trap` pages unsealed for one instruction.
/// @satisfies VICTORIOS-EDAC-002-03
class EdacStepWindow {
public:
    /// @brief Maximum distinct pages one `x86_64` instruction can touch simultaneously.
    static constexpr size_t kMaxStepPages = 8U;

    /// @brief Construct an empty single-step window.
    constexpr EdacStepWindow() noexcept = default;

    /// @brief Record a tracked page slot unsealed for the active single-stepped instruction.
    /// @param slotIdx Index inside `EdacPageTracker`.
    /// @param pageVirt 4 kB-aligned virtual address of the unsealed page.
    /// @param currentTf True when user `RFLAGS.TF` was already set before the first fault.
    /// @return True when already recorded or appended cleanly, or false when full.
    constexpr bool beginOrExtend(uint32_t slotIdx, uint64_t pageVirt, bool currentTf = false) noexcept
    {
        for (size_t i = 0U; i < m_count; ++i) {
            if ((m_slots[i] == slotIdx) && (m_virts[i] == pageVirt)) {
                return true;
            }
        }
        if (m_count >= kMaxStepPages) {
            return false;
        }
        if (m_count == 0U) {
            m_userHadTf = currentTf;
        }
        m_slots[m_count] = slotIdx;
        m_virts[m_count] = pageVirt;
        ++m_count;
        return true;
    }

    /// @brief Return true when user code already had `RFLAGS.TF` set before this window opened.
    /// @return Saved user trap flag state.
    constexpr bool userHadTf() const noexcept
    {
        return m_userHadTf;
    }

    /// @brief Query whether one or more pages await re-sealing on the next `#DB` trap.
    /// @return True when the step window is non-empty.
    constexpr bool isStepping() const noexcept
    {
        return m_count != 0U;
    }

    /// @brief Return the number of recorded pages in this step window.
    /// @return Count in `[0, kMaxStepPages]`.
    constexpr size_t count() const noexcept
    {
        return m_count;
    }

    /// @brief Return the tracker slot index at position `idx`.
    /// @param idx Entry index in `[0, count())`.
    /// @return Recorded tracker slot index, or `0` when out of bounds.
    constexpr uint32_t slotAt(size_t idx) const noexcept
    {
        return idx < m_count ? m_slots[idx] : 0U;
    }

    /// @brief Return the virtual page address at position `idx`.
    /// @param idx Entry index in `[0, count())`.
    /// @return Recorded 4 kB-aligned virtual page address, or `0` when out of bounds.
    constexpr uint64_t virtAt(size_t idx) const noexcept
    {
        return idx < m_count ? m_virts[idx] : 0ULL;
    }

    /// @brief Clear all recorded entries and saved trap flag after re-sealing completes.
    constexpr void reset() noexcept
    {
        for (size_t i = 0U; i < kMaxStepPages; ++i) {
            m_slots[i] = 0U;
            m_virts[i] = 0ULL;
        }
        m_count     = 0U;
        m_userHadTf = false;
    }

private:
    /// @brief Tracker slot indices awaiting re-sealing.
    uint32_t m_slots[kMaxStepPages] {};
    /// @brief Virtual page addresses corresponding one-to-one with `m_slots`.
    uint64_t m_virts[kMaxStepPages] {};
    /// @brief Active entry count in `[0, kMaxStepPages]`.
    size_t m_count { 0U };
    /// @brief True when user `RFLAGS.TF` was already set when entering this window.
    bool m_userHadTf { false };
};

/// @brief Boot-time `DRAM` pattern screener using volatile accesses and optional `CLFLUSH`.
/// @tparam Flush Cache-flush backend satisfying `CacheFlushPolicy`.
/// @tparam WordsPerFrame Number of 64-bit words verified per frame.
/// @satisfies VICTORIOS-EDAC-002-03
template <CacheFlushPolicy Flush = NullCacheFlushPolicy, size_t WordsPerFrame = kPageSize4K / sizeof(uint64_t)>
class DramFrameScreener {
    static_assert((WordsPerFrame > 0U) && (WordsPerFrame <= (kPageSize4K / sizeof(uint64_t))),
        "WordsPerFrame must be in [1, 512]");

public:
    /// @brief Number of 64-bit words verified inside a physical frame.
    static constexpr size_t kWordsPerFrame = WordsPerFrame;

    /// @brief Test one mapped 4 kB frame with the configured screening mode and leave it zeroed.
    /// @param pageVirt Writable virtual address pointing to the 4096-byte frame.
    /// @param mode Screening intensity (`Off`, `Quick`, or `MarchClflush`).
    /// @return True when every pattern read back identically, or false on any bit defect.
    static bool screenFrame(void* pageVirt, EdacBootScreen mode) noexcept
    {
        if (mode == EdacBootScreen::Off)
            return true;
        if (pageVirt == nullptr)
            return false;
        if (mode == EdacBootScreen::Quick) {
            return testConstantPattern(pageVirt, 0x5555555555555555ULL)
                && testConstantPattern(pageVirt, 0xAAAAAAAAAAAAAAAAULL) && testConstantPattern(pageVirt, 0ULL);
        }
        return testConstantPattern(pageVirt, 0ULL) && testConstantPattern(pageVirt, ~0ULL)
            && testConstantPattern(pageVirt, 0x5555555555555555ULL)
            && testConstantPattern(pageVirt, 0xAAAAAAAAAAAAAAAAULL) && testWalkingBitPattern(pageVirt)
            && testConstantPattern(pageVirt, 0ULL);
    }

private:
    /// @brief Write, flush, and read back one uniform 64-bit pattern across a 4 kB frame.
    /// @param pageVirt Writable 4096-byte page pointer.
    /// @param pattern 64-bit test pattern.
    /// @return True when all 512 words read back unchanged.
    static bool testConstantPattern(void* pageVirt, uint64_t pattern) noexcept
    {
        volatile uint64_t* words = static_cast<volatile uint64_t*>(pageVirt);
        for (size_t i = 0U; i < kWordsPerFrame; ++i)
            words[i] = pattern;
        Flush::flushPage4K(pageVirt);
        for (size_t i = 0U; i < kWordsPerFrame; ++i) {
            if (words[i] != pattern)
                return false;
        }
        return true;
    }

    /// @brief Write, flush, and read back a rotating walking-one pattern across a 4 kB frame.
    /// @param pageVirt Writable 4096-byte page pointer.
    /// @return True when all 512 words read back unchanged.
    static bool testWalkingBitPattern(void* pageVirt) noexcept
    {
        volatile uint64_t* words = static_cast<volatile uint64_t*>(pageVirt);
        for (size_t i = 0U; i < kWordsPerFrame; ++i)
            words[i] = 1ULL << (i & 63U);
        Flush::flushPage4K(pageVirt);
        for (size_t i = 0U; i < kWordsPerFrame; ++i) {
            if (words[i] != (1ULL << (i & 63U)))
                return false;
        }
        return true;
    }
};

} // namespace victorios::mm
