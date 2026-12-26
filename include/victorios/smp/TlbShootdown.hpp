#pragma once

#include <stddef.h>
#include <stdint.h>

namespace victorios::smp {

/// @brief Maximum supported Symmetric Multiprocessing (`SMP`) CPU count.
inline constexpr size_t kMaxSmpCpus = 16U;

/// @brief Valid bitmask covering all `kMaxSmpCpus` processor bits.
inline constexpr uint32_t kAllSmpCpusMask = (1U << kMaxSmpCpus) - 1U;

/// @brief Pure state machine tracking synchronous inter-core `TLB` shootdown requests.
/// @satisfies VICTORIOS-SMP-005
struct TlbShootdownState {
    /// @brief True while a shootdown request awaits remote core acknowledgments.
    bool active { false };
    /// @brief Zero-based CPU index that started the active shootdown.
    uint32_t initiatorCpu { 0U };
    /// @brief Bitmask of target CPUs that have not yet acknowledged invalidation.
    uint32_t pendingMask { 0U };
    /// @brief Target `CR3` physical Page Map Level 4 (`PML4`) address owning invalidated mappings.
    uint64_t cr3 { 0ULL };
    /// @brief Page-aligned virtual start address of the invalidated range.
    uint64_t vaStart { 0ULL };
    /// @brief Positive count of contiguous 4 kB pages invalidated.
    uint64_t pageCount { 0ULL };
    /// @brief Monotonic generation counter preventing stale acknowledgements.
    uint64_t generation { 0ULL };

    /// @brief Start a synchronous shootdown across online cores except `initiator`.
    /// @param initiator Zero-based CPU index starting the shootdown.
    /// @param onlineMask Bitmask of online CPUs participating in invalidation.
    /// @param targetCr3 Physical `CR3` root address for the updated page tables.
    /// @param virtualStart 4 kB-aligned starting virtual address.
    /// @param pages Positive count of 4 kB pages to invalidate.
    /// @return True when the request is armed, or false on invalid or re-entrant input.
    bool begin(
        uint32_t initiator, uint32_t onlineMask, uint64_t targetCr3, uint64_t virtualStart, uint64_t pages) noexcept
    {
        if (__atomic_load_n(&active, __ATOMIC_ACQUIRE) || (initiator >= kMaxSmpCpus) || (pages == 0ULL)
            || ((virtualStart & 0xFFFULL) != 0ULL))
            return false;

        initiatorCpu        = initiator;
        cr3                 = targetCr3;
        vaStart             = virtualStart;
        pageCount           = pages;
        const uint32_t mask = (onlineMask & kAllSmpCpusMask) & ~(1U << initiator);
        // misra-cpp23-exempt: MISRA-M23-039 (best-effort-cleanup) - atomic side effect return value unused
        (void)__atomic_add_fetch(&generation, 1ULL, __ATOMIC_ACQ_REL);
        __atomic_store_n(&pendingMask, mask, __ATOMIC_RELEASE);
        __atomic_store_n(&active, true, __ATOMIC_RELEASE);
        return true;
    }

    /// @brief Return the current monotonic shootdown generation identifier.
    /// @return Current generation number.
    uint64_t currentGeneration() const noexcept
    {
        return __atomic_load_n(&generation, __ATOMIC_ACQUIRE);
    }

    /// @brief Record a single target CPU acknowledgment matching `gen` atomically.
    /// @param cpuId Zero-based CPU index acknowledging invalidation.
    /// @param gen Expected shootdown generation observed when reading the range.
    /// @return True when `cpuId` was pending under `gen` and cleared, or false otherwise.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates state via atomic builtin
    bool acknowledgeGen(uint32_t cpuId, uint64_t gen) noexcept
    {
        if (!__atomic_load_n(&active, __ATOMIC_ACQUIRE) || (cpuId >= kMaxSmpCpus)
            || (__atomic_load_n(&generation, __ATOMIC_ACQUIRE) != gen)) {
            return false;
        }
        const uint32_t bit  = 1U << cpuId;
        const uint32_t prev = __atomic_fetch_and(&pendingMask, ~bit, __ATOMIC_ACQ_REL);
        return (prev & bit) != 0U;
    }

    /// @brief Record a single target CPU acknowledgment atomically.
    /// @param cpuId Zero-based CPU index acknowledging invalidation.
    /// @return True when `cpuId` was pending and cleared, or false otherwise.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates state via atomic builtin
    bool acknowledge(uint32_t cpuId) noexcept
    {
        if (!__atomic_load_n(&active, __ATOMIC_ACQUIRE) || (cpuId >= kMaxSmpCpus))
            return false;
        const uint32_t bit  = 1U << cpuId;
        const uint32_t prev = __atomic_fetch_and(&pendingMask, ~bit, __ATOMIC_ACQ_REL);
        return (prev & bit) != 0U;
    }

    /// @brief Read the active target virtual address using acquire semantics.
    /// @param outVa Output receiving `vaStart` while a shootdown is active.
    /// @return True when a shootdown is active and `outVa` is populated.
    bool targetVa(uint64_t& outVa) const noexcept
    {
        if (!__atomic_load_n(&active, __ATOMIC_ACQUIRE))
            return false;
        outVa = vaStart;
        return true;
    }

    /// @brief Read the active shootdown virtual range and `CR3` using acquire semantics.
    /// @param outVa Output receiving `vaStart` while a shootdown is active.
    /// @param outPages Output receiving `pageCount` while a shootdown is active.
    /// @param outCr3 Output receiving target `CR3` while a shootdown is active.
    /// @return True when a shootdown is active and outputs are populated.
    bool targetRange(uint64_t& outVa, uint64_t& outPages, uint64_t& outCr3) const noexcept
    {
        if (!__atomic_load_n(&active, __ATOMIC_ACQUIRE))
            return false;
        outVa    = vaStart;
        outPages = pageCount;
        outCr3   = cr3;
        return true;
    }

    /// @brief Read the active shootdown range, `CR3`, and generation using acquire semantics.
    /// @param outVa Output receiving `vaStart` while a shootdown is active.
    /// @param outPages Output receiving `pageCount` while a shootdown is active.
    /// @param outCr3 Output receiving target `CR3` while a shootdown is active.
    /// @param outGen Output receiving `generation` while a shootdown is active.
    /// @return True when a shootdown is active and outputs are populated.
    bool targetRangeGen(uint64_t& outVa, uint64_t& outPages, uint64_t& outCr3, uint64_t& outGen) const noexcept
    {
        if (!__atomic_load_n(&active, __ATOMIC_ACQUIRE))
            return false;
        outGen   = __atomic_load_n(&generation, __ATOMIC_ACQUIRE);
        outVa    = vaStart;
        outPages = pageCount;
        outCr3   = cr3;
        return __atomic_load_n(&active, __ATOMIC_ACQUIRE) && (__atomic_load_n(&generation, __ATOMIC_ACQUIRE) == outGen);
    }

    /// @brief Check whether every target CPU acknowledged the active shootdown.
    /// @return True when active and `pendingMask` equals zero.
    bool isComplete() const noexcept
    {
        return __atomic_load_n(&active, __ATOMIC_ACQUIRE) && (__atomic_load_n(&pendingMask, __ATOMIC_ACQUIRE) == 0U);
    }

    /// @brief Clear shootdown state once all target CPUs acknowledge completion.
    /// @return True when finished cleanly, or false while acknowledgments remain pending.
    bool finish() noexcept
    {
        if (!isComplete())
            return false;
        reset();
        return true;
    }

    /// @brief Force-clear an active shootdown after timeout so future shootdowns proceed.
    /// @return True when an active shootdown was cleared, or false when already idle.
    bool abort() noexcept
    {
        if (!__atomic_load_n(&active, __ATOMIC_ACQUIRE))
            return false;
        reset();
        return true;
    }

private:
    /// @brief Clear all shootdown fields while releasing `active` first.
    void reset() noexcept
    {
        __atomic_store_n(&active, false, __ATOMIC_RELEASE);
        __atomic_store_n(&pendingMask, 0U, __ATOMIC_RELEASE);
        initiatorCpu = 0U;
        cr3          = 0ULL;
        vaStart      = 0ULL;
        pageCount    = 0ULL;
    }
};

} // namespace victorios::smp
