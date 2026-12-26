#pragma once

#include <stddef.h>
#include <stdint.h>

/// @brief Bounded per-thread `Last-In First-Out` (`LIFO`) destructor registry for `thread_local` objects.
namespace victorios::libc {

/// @brief Maximum per-thread destructor callbacks stored without heap allocation.
/// @satisfies VICTORIOS-CXXABI-002-01
inline constexpr size_t kThreadAtExitCapacity = 64U;

/// @brief Single registered per-thread destructor callback record.
/// @satisfies VICTORIOS-CXXABI-002-01
struct ThreadAtExitEntry {
    /// @brief Destructor function pointer invoked at thread or shared-object exit.
    void (*dtor)(void*) { nullptr };
    /// @brief Object instance pointer passed to `dtor`.
    void* obj { nullptr };
    /// @brief Shared-object token or address associated with the destructor.
    void* dsoToken { nullptr };
};

/// @brief Fixed-capacity `LIFO` registry for per-thread C++ destructors.
/// @satisfies VICTORIOS-CXXABI-002-01
/// @tparam Capacity Maximum number of pending destructor entries.
template <size_t Capacity = kThreadAtExitCapacity> class ThreadAtExitRegistryImpl final {
public:
    /// @brief Register one destructor callback in `LIFO` order.
    /// @param dtor Non-null destructor function pointer.
    /// @param obj Object pointer passed to `dtor`.
    /// @param dsoToken Shared-object token identifying the owning binary.
    /// @return True when stored, or false when null or full.
    // misra-cpp23-exempt: MISRA-M23-020 (constexpr-cpp23) - stores non-const callback and opaque handle pointers
    bool registerDtor(void (*dtor)(void*), void* obj, void* dsoToken) noexcept
    {
        if ((dtor == nullptr) || (m_count >= Capacity)) {
            return false;
        }
        m_entries[m_count] = ThreadAtExitEntry { dtor, obj, dsoToken };
        ++m_count;
        return true;
    }

    /// @brief Execute and clear all registered callbacks in reverse registration order.
    void runAll() noexcept
    {
        size_t steps          = 0U;
        const size_t maxSteps = Capacity * 2U;
        while ((m_count > 0U) && (steps < maxSteps)) {
            --m_count;
            const ThreadAtExitEntry entry = m_entries[m_count];
            m_entries[m_count]            = ThreadAtExitEntry {};
            ++steps;
            if (entry.dtor != nullptr) {
                entry.dtor(entry.obj);
            }
        }
    }

    /// @brief Execute callbacks whose `dsoToken` or function address falls inside `[rangeStart, rangeEnd)`.
    /// @param rangeStart Inclusive lower virtual address of the unloading segment.
    /// @param rangeEnd Exclusive upper virtual address of the unloading segment.
    /// @return Count of callbacks executed.
    size_t runMatchingRange(uint64_t rangeStart, uint64_t rangeEnd) noexcept
    {
        if (rangeStart >= rangeEnd) {
            return 0U;
        }
        size_t executed       = 0U;
        size_t steps          = 0U;
        const size_t maxSteps = Capacity * 2U;
        while (steps < maxSteps) {
            const size_t idx = findLastMatchingIndex(rangeStart, rangeEnd);
            if (idx >= m_count) {
                break;
            }
            const ThreadAtExitEntry entry = removeEntryAt(idx);
            ++steps;
            if (entry.dtor != nullptr) {
                entry.dtor(entry.obj);
                ++executed;
            }
        }
        return executed;
    }

    /// @brief Return the count of pending destructor entries.
    /// @return Active registered entry count.
    constexpr size_t count() const noexcept
    {
        return m_count;
    }

    /// @brief Clear all pending entries without invoking callbacks.
    constexpr void reset() noexcept
    {
        for (size_t i = 0U; i < Capacity; ++i) {
            m_entries[i] = ThreadAtExitEntry {};
        }
        m_count = 0U;
    }

private:
    /// @brief Return true when `entry` belongs to `[rangeStart, rangeEnd)`.
    /// @param entry Destructor record to test.
    /// @param rangeStart Inclusive segment start address.
    /// @param rangeEnd Exclusive segment end address.
    /// @return True when either `dsoToken` or `dtor` lies inside the range.
    static bool entryMatchesRange(const ThreadAtExitEntry& entry, uint64_t rangeStart, uint64_t rangeEnd) noexcept
    {
        const uint64_t dsoAddr  = __builtin_bit_cast(uint64_t, entry.dsoToken);
        const uint64_t dtorAddr = __builtin_bit_cast(uint64_t, entry.dtor);
        const bool dsoInRange   = (dsoAddr >= rangeStart) && (dsoAddr < rangeEnd);
        const bool dtorInRange  = (dtorAddr >= rangeStart) && (dtorAddr < rangeEnd);
        return dsoInRange || dtorInRange;
    }

    /// @brief Return the highest entry index matching `[rangeStart, rangeEnd)`, or `m_count`.
    /// @param rangeStart Inclusive segment start address.
    /// @param rangeEnd Exclusive segment end address.
    /// @return Matching slot index in `[0, m_count)`, or `m_count` when absent.
    size_t findLastMatchingIndex(uint64_t rangeStart, uint64_t rangeEnd) const noexcept
    {
        for (size_t rev = m_count; rev > 0U; --rev) {
            const size_t idx = rev - 1U;
            if (entryMatchesRange(m_entries[idx], rangeStart, rangeEnd)) {
                return idx;
            }
        }
        return m_count;
    }

    /// @brief Remove and return the entry at `idx` while keeping `LIFO` order.
    /// @param idx Valid entry index below `m_count`.
    /// @return Removed destructor entry.
    ThreadAtExitEntry removeEntryAt(size_t idx) noexcept
    {
        const ThreadAtExitEntry entry = m_entries[idx];
        for (size_t j = idx; (j + 1U) < m_count; ++j) {
            m_entries[j] = m_entries[j + 1U];
        }
        --m_count;
        m_entries[m_count] = ThreadAtExitEntry {};
        return entry;
    }

    /// @brief Fixed array of registered destructor entries.
    ThreadAtExitEntry m_entries[Capacity] {};
    /// @brief Active entry count in `m_entries`.
    size_t m_count { 0U };
};

/// @brief Default 64-slot per-thread destructor registry embedded in `ThreadControlBlock`.
/// @satisfies VICTORIOS-CXXABI-002-01
using ThreadAtExitRegistry = ThreadAtExitRegistryImpl<kThreadAtExitCapacity>;

} // namespace victorios::libc
