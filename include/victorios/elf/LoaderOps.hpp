#pragma once

#include "victorios/elf/Elf64.hpp"
#include "victorios/elf/LinkMap.hpp"
#include "victorios/elf/SymbolHash.hpp"
#include "victorios/types/Freestanding.hpp"

#include <stddef.h>
#include <stdint.h>

/// @brief Dependency ordering and cross-object symbol resolution for the runtime linker.
namespace victorios::elf {

/// @brief Error codes that LoaderOps operations return.
enum class LoaderError : uint8_t {
    /// @brief Operation finished without errors.
    Ok = 0U,
    /// @brief Dependency graph contains a cycle.
    DependencyCycle = 1U,
    /// @brief Symbol name is absent from every loaded object.
    SymbolNotFound = 2U,
    /// @brief Output array is smaller than the loaded object count.
    OutputTooSmall = 3U,
    /// @brief Dependency index is out of range or references an unused entry.
    InvalidDependency = 4U
};

/// @brief Per-object symbol lookup data supplied by the loader.
struct ObjectSymbolView {
    /// @brief Raw bytes of the object hash section, SysV or GNU layout.
    victorios::types::Span<const uint8_t> hashBytes { };
    /// @brief String table bytes that hold symbol names.
    victorios::types::Span<const uint8_t> strTab { };
    /// @brief Symbol table bytes of consecutive Elf64Symbol records.
    victorios::types::Span<const uint8_t> symTab { };
    /// @brief Load bias added to the matched symbol value.
    uint64_t loadBias { 0ULL };
    /// @brief Non-zero when hashBytes uses the GNU layout.
    bool gnuHash { false };
};

/// @brief Freestanding dependency ordering and symbol resolution operations.
class LoaderOps {
public:
    /// @brief Compute init order with dependencies before dependents.
    /// @param table Link map table with resolved dependency indices.
    /// @param outOrder Output array that receives table indices in init order.
    /// @param capacity Number of entries in outOrder.
    /// @param outCount Receives the number of indices written.
    /// @return LoaderError::Ok on success, or the failure reason.
    /// @note Fini arrays run in the reverse of the computed init order.
    static constexpr LoaderError computeInitOrder(const LinkMapTable& table, uint32_t* outOrder, size_t capacity,
        size_t& outCount) noexcept
    {
        outCount = 0U;
        uint8_t state[kLinkMapCapacity] = { };
        uint32_t stack[kLinkMapCapacity];
        size_t stackSize = 0U;
        size_t usedCount = 0U;
        for (uint32_t i = 0U; i < kLinkMapCapacity; ++i) {
            if (table.entries[i].used)
                ++usedCount;
        }
        if (capacity < usedCount)
            return LoaderError::OutputTooSmall;

        for (uint32_t root = 0U; root < kLinkMapCapacity; ++root) {
            if (!table.entries[root].used || state[root] != 0U)
                continue;
            state[root] = 1U;
            stack[stackSize++] = root;
            while (stackSize > 0U) {
                const uint32_t top = stack[stackSize - 1U];
                uint32_t next = kLinkMapCapacity;
                for (uint32_t j = 0U; j < table.entries[top].neededCount; ++j) {
                    const uint32_t dependency = table.entries[top].neededIndices[j];
                    if (dependency >= kLinkMapCapacity || !table.entries[dependency].used)
                        return LoaderError::InvalidDependency;
                    if (state[dependency] == 1U)
                        return LoaderError::DependencyCycle;
                    if (state[dependency] == 0U) {
                        next = dependency;
                        break;
                    }
                }
                if (next == kLinkMapCapacity) {
                    state[top] = 2U;
                    outOrder[outCount++] = top;
                    --stackSize;
                } else {
                    state[next] = 1U;
                    stack[stackSize++] = next;
                }
            }
        }
        return LoaderError::Ok;
    }

    /// @brief Reverse an index order array in place for fini processing.
    /// @param order Index array to reverse.
    /// @param count Number of entries in order.
    static constexpr void reverseOrder(uint32_t* order, size_t count) noexcept
    {
        for (size_t i = 0U; i < count / 2U; ++i) {
            const uint32_t tmp = order[i];
            order[i] = order[count - 1U - i];
            order[count - 1U - i] = tmp;
        }
    }

    /// @brief Look up a symbol across loaded objects in scope order.
    /// @param views Per-object symbol views in lookup order.
    /// @param count Number of views to search.
    /// @param name Exact symbol name to resolve.
    /// @param outAddress Receives load bias plus symbol value on a match.
    /// @return LoaderError::Ok on a match, or SymbolNotFound when absent everywhere.
    /// @note Undefined symbols (SHN_UNDEF) are skipped during the search.
    static constexpr LoaderError resolveSymbol(const ObjectSymbolView* views, size_t count,
        victorios::types::StringView name, uint64_t& outAddress) noexcept
    {
        for (size_t i = 0U; i < count; ++i) {
            const ObjectSymbolView& view = views[i];
            if (view.hashBytes.empty() || view.symTab.empty())
                continue;
            uint32_t index = 0U;
            const HashError err = view.gnuHash
                ? SymbolHash::gnuLookup(view.hashBytes, view.strTab, view.symTab, name, index)
                : SymbolHash::sysVLookup(view.hashBytes, view.strTab, view.symTab, name, index);
            if (err != HashError::Ok)
                continue;
            if (static_cast<uint64_t>(index) * sizeof(Elf64Symbol) + sizeof(Elf64Symbol) > view.symTab.size())
                continue;
            const Elf64Symbol sym = readElfStruct<Elf64Symbol>(view.symTab, index * sizeof(Elf64Symbol));
            if (sym.sectionIndex == 0U)
                continue;
            outAddress = view.loadBias + sym.value;
            return LoaderError::Ok;
        }
        return LoaderError::SymbolNotFound;
    }

    /// @brief Look up a symbol in one object and its dependencies breadth-first.
    /// @param views Per-object symbol views indexed by link map table slot.
    /// @param table Link map table with resolved dependency indices.
    /// @param rootIndex Table index of the handle object to search first.
    /// @param name Exact symbol name to resolve.
    /// @param outAddress Receives load bias plus symbol value on a match.
    /// @return LoaderError::Ok on a match, or the failure reason.
    /// @note Each object enters the search queue at most once.
    static constexpr LoaderError resolveSymbolScoped(const ObjectSymbolView* views, const LinkMapTable& table,
        uint32_t rootIndex, victorios::types::StringView name, uint64_t& outAddress) noexcept
    {
        if (rootIndex >= kLinkMapCapacity || !table.entries[rootIndex].used)
            return LoaderError::InvalidDependency;
        uint32_t queue[kLinkMapCapacity] = { };
        uint8_t seen[kLinkMapCapacity] = { };
        size_t head = 0U;
        size_t tail = 0U;
        queue[tail++] = rootIndex;
        seen[rootIndex] = 1U;
        while (head < tail) {
            const uint32_t current = queue[head++];
            if (resolveSymbol(views + current, 1U, name, outAddress) == LoaderError::Ok)
                return LoaderError::Ok;
            for (uint32_t j = 0U; j < table.entries[current].neededCount; ++j) {
                const uint32_t dependency = table.entries[current].neededIndices[j];
                if (dependency >= kLinkMapCapacity || !table.entries[dependency].used)
                    return LoaderError::InvalidDependency;
                if (seen[dependency] == 0U) {
                    seen[dependency] = 1U;
                    queue[tail++] = dependency;
                }
            }
        }
        return LoaderError::SymbolNotFound;
    }
};

} // namespace victorios::elf
