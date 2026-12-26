#pragma once

#include "victorios/elf/DynamicSection.hpp"
#include "victorios/types/Freestanding.hpp"

#include <stddef.h>
#include <stdint.h>

/// @brief Fixed-capacity link map registry for the ELF64 runtime linker.
namespace victorios::elf {

/// @brief Maximum number of loaded objects in one link map table.
inline constexpr size_t kLinkMapCapacity = 16U;
/// @brief Maximum soname length in bytes, excluding the null terminator.
inline constexpr size_t kLinkMapSonameMax = 63U;
/// @brief Maximum dependency count stored per link map entry.
inline constexpr size_t kLinkMapNeededMax = 8U;

/// @brief Error codes that link map table operations return.
/// @satisfies VICTORIOS-ELF-001-04
enum class LinkMapError : uint8_t {
    /// @brief Operation finished without errors.
    Ok = 0U,
    /// @brief Table has no free entry for a new object.
    TableFull = 1U,
    /// @brief Soname exceeds the fixed entry buffer.
    SonameTooLong = 2U,
    /// @brief An object with the same soname is already loaded.
    DuplicateSoname = 3U,
    /// @brief Entry index is out of range or the entry is unused.
    NotFound = 4U,
    /// @brief Dependency list exceeds the per-entry capacity.
    TooManyDependencies = 5U,
    /// @brief Needed soname is not present in the table.
    DependencyMissing = 6U,
    /// @brief Object lists itself as a dependency.
    SelfDependency = 7U,
    /// @brief Release call reaches a zero reference count.
    RefCountUnderflow = 8U,
    /// @brief Removal is blocked by handles or dependent objects.
    StillReferenced = 9U,
    /// @brief Global scope has no free slot.
    ScopeFull = 10U
};

/// @brief Compare two string views for exact equality.
/// @param a First string view.
/// @param b Second string view.
/// @return True when both views hold identical bytes.
/// @satisfies VICTORIOS-ELF-001-04
constexpr bool stringViewEquals(victorios::types::StringView a, victorios::types::StringView b) noexcept
{
    if (a.size() != b.size())
        return false;
    for (size_t i = 0U; i < a.size(); ++i) {
        if (a[i] != b[i])
            return false;
    }
    return true;
}

/// @brief One loaded object record with load bias, dependencies, and reference count.
/// @satisfies VICTORIOS-ELF-001-04
struct LinkMapEntry {
    /// @brief Non-zero when the entry slot holds a loaded object.
    bool used { false };
    /// @brief Null-terminated object name for dependency matching.
    char soname[kLinkMapSonameMax + 1U] {};
    /// @brief Load bias chosen for this object.
    uint64_t loadBias { 0ULL };
    /// @brief Parsed dynamic section of the object.
    DynamicInfo dyn {};
    /// @brief Thread vector module identifier assigned to the object.
    uint64_t tlsModuleId { 0ULL };
    /// @brief Outstanding handle count from dlopen callers.
    uint32_t refCount { 0U };
    /// @brief Count of resolved dependency entries.
    uint32_t neededCount { 0U };
    /// @brief Table indices of resolved dependencies.
    uint32_t neededIndices[kLinkMapNeededMax] {};
};

/// @brief Fixed-capacity registry of loaded objects for the runtime linker.
/// @satisfies VICTORIOS-ELF-001-04
struct LinkMapTable {
    /// @brief Entry slots, one per loaded object slot.
    LinkMapEntry entries[kLinkMapCapacity] {};

    /// @brief Add a newly loaded object and return its table index.
    /// @param soname Object name used for dependency matching.
    /// @param loadBias Load bias chosen for the object.
    /// @param dyn Parsed dynamic section of the object.
    /// @param tlsModuleId Thread vector module identifier of the object.
    /// @param outIndex Receives the table index on success.
    /// @return LinkMapError::Ok on success, or the failure reason.
    LinkMapError add(victorios::types::StringView soname, uint64_t loadBias, const DynamicInfo& dyn,
        uint64_t tlsModuleId, uint32_t& outIndex) noexcept
    {
        if (soname.size() > kLinkMapSonameMax)
            return LinkMapError::SonameTooLong;
        if (find(soname) >= 0)
            return LinkMapError::DuplicateSoname;

        uint32_t slot = static_cast<unsigned int>(kLinkMapCapacity);
        for (uint32_t i = 0U; i < kLinkMapCapacity; ++i) {
            if (!entries[i].used) {
                slot = i;
                break;
            }
        }
        if (slot == kLinkMapCapacity)
            return LinkMapError::TableFull;

        LinkMapEntry& entry = entries[slot];
        entry               = LinkMapEntry {};
        entry.used          = true;
        for (size_t i = 0U; i < soname.size(); ++i)
            entry.soname[i] = soname[i];
        entry.soname[soname.size()] = '\0';
        entry.loadBias              = loadBias;
        entry.dyn                   = dyn;
        entry.tlsModuleId           = tlsModuleId;
        entry.refCount              = 1U;
        outIndex                    = slot;
        return LinkMapError::Ok;
    }

    /// @brief Find the table index of a loaded object by soname.
    /// @param soname Object name to find.
    /// @return Table index, or negative one when no object matches.
    int32_t find(victorios::types::StringView soname) const noexcept
    {
        for (uint32_t i = 0U; i < kLinkMapCapacity; ++i) {
            if (!entries[i].used)
                continue;
            if (stringViewEquals(victorios::types::StringView(entries[i].soname), soname))
                return static_cast<int32_t>(i);
        }
        return -1;
    }

    /// @brief Acquire one handle reference on a loaded object.
    /// @param index Table index of the object.
    /// @return LinkMapError::Ok on success, or the failure reason.
    LinkMapError retain(uint32_t index) noexcept
    {
        if ((index >= kLinkMapCapacity) || !entries[index].used)
            return LinkMapError::NotFound;
        ++entries[index].refCount;
        return LinkMapError::Ok;
    }

    /// @brief Release one handle reference on a loaded object.
    /// @param index Table index of the object.
    /// @param outUnload Receives true when the reference count reaches zero.
    /// @return LinkMapError::Ok on success, or the failure reason.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates state via member call, reference, or local pointer
    LinkMapError release(uint32_t index, bool& outUnload) noexcept
    {
        outUnload = false;
        if ((index >= kLinkMapCapacity) || !entries[index].used)
            return LinkMapError::NotFound;
        LinkMapEntry& entry = entries[index];
        if (entry.refCount == 0U)
            return LinkMapError::RefCountUnderflow;
        --entry.refCount;
        outUnload = entry.refCount == 0U;
        return LinkMapError::Ok;
    }

    /// @brief Remove an unreferenced object that no dependent object needs.
    /// @param index Table index of the object.
    /// @return LinkMapError::Ok on success, or the failure reason.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates state via member call, reference, or local pointer
    LinkMapError remove(uint32_t index) noexcept
    {
        if ((index >= kLinkMapCapacity) || !entries[index].used)
            return LinkMapError::NotFound;
        if (entries[index].refCount != 0U)
            return LinkMapError::StillReferenced;

        for (uint32_t i = 0U; i < kLinkMapCapacity; ++i) {
            if ((i == index) || !entries[i].used)
                continue;
            for (uint32_t j = 0U; j < entries[i].neededCount; ++j) {
                if (entries[i].neededIndices[j] == index)
                    return LinkMapError::StillReferenced;
            }
        }
        entries[index] = LinkMapEntry {};
        return LinkMapError::Ok;
    }

    /// @brief Resolve the needed sonames of one object to table indices.
    /// @param index Table index of the dependent object.
    /// @param needed Needed sonames in dependency order.
    /// @return LinkMapError::Ok on success, or the first failure reason.
    LinkMapError linkDependencies(
        uint32_t index, victorios::types::Span<const victorios::types::StringView> needed) noexcept
    {
        if ((index >= kLinkMapCapacity) || !entries[index].used)
            return LinkMapError::NotFound;
        if (needed.size() > kLinkMapNeededMax)
            return LinkMapError::TooManyDependencies;

        for (size_t i = 0U; i < needed.size(); ++i) {
            const int32_t dependency = find(needed[i]);
            if (dependency < 0)
                return LinkMapError::DependencyMissing;
            if (static_cast<uint32_t>(dependency) == index)
                return LinkMapError::SelfDependency;
        }
        for (size_t i = 0U; i < needed.size(); ++i)
            entries[index].neededIndices[i] = static_cast<uint32_t>(find(needed[i]));
        entries[index].neededCount = static_cast<uint32_t>(needed.size());
        return LinkMapError::Ok;
    }

    /// @brief Reset every entry slot to the unused state.
    // misra-cpp23-exempt: MISRA-M23-019 (constexpr-cpp23) - mutates state via member call, reference, or local pointer
    void clear() noexcept
    {
        for (uint32_t i = 0U; i < kLinkMapCapacity; ++i)
            entries[i] = LinkMapEntry {};
    }
};

/// @brief Ordered list of table indices visible to global symbol lookup.
/// @satisfies VICTORIOS-ELF-001-04
struct GlobalScope {
    /// @brief Table indices in scope, in lookup order.
    uint32_t indices[kLinkMapCapacity] {};
    /// @brief Count of active scope entries.
    size_t count { 0U };

    /// @brief Add one table index to the global scope.
    /// @param index Table index to add.
    /// @return LinkMapError::Ok on success, or ScopeFull when the scope is full.
    LinkMapError add(uint32_t index) noexcept
    {
        if (contains(index))
            return LinkMapError::Ok;
        if (count >= kLinkMapCapacity)
            return LinkMapError::ScopeFull;
        indices[count] = index;
        ++count;
        return LinkMapError::Ok;
    }

    /// @brief Check whether one table index is in the global scope.
    /// @param index Table index to check.
    /// @return True when the index is present.
    bool contains(uint32_t index) const noexcept
    {
        for (size_t i = 0U; i < count; ++i) {
            if (indices[i] == index)
                return true;
        }
        return false;
    }

    /// @brief Remove one table index from the scope while preserving order.
    /// @param index Table index to remove.
    /// @return True when the index was present and got removed.
    bool remove(uint32_t index) noexcept
    {
        for (size_t i = 0U; i < count; ++i) {
            if (indices[i] != index)
                continue;
            for (size_t j = i; j + 1U < count; ++j)
                indices[j] = indices[j + 1U];
            --count;
            return true;
        }
        return false;
    }

    /// @brief Reset the scope to zero entries.
    void clear() noexcept
    {
        count = 0U;
    }
};

} // namespace victorios::elf
