#pragma once

#include "victorios/elf/LoaderOps.hpp"
#include "victorios/elf/TlsOps.hpp"

#include <stddef.h>
#include <stdint.h>

/// @brief Internal runtime linker state and operations for the freestanding loader.
namespace victorios::libc::loader {

/// @brief Per-object load metadata retained by the runtime linker.
struct LoadedObjectInfo {
    /// @brief Link map table index of the object.
    uint32_t tableIndex { 0U };
    /// @brief Runtime address of the object program header table.
    uint64_t phdrRuntime { 0ULL };
    /// @brief Link-time virtual address of the PT_DYNAMIC segment.
    uint64_t dynamicVaddr { 0ULL };
    /// @brief Byte size of the PT_DYNAMIC segment.
    uint64_t dynamicSize { 0ULL };
    /// @brief Count of program header entries in the object.
    uint16_t phnum { 0U };
    /// @brief Non-zero when this object is the main executable.
    bool isMain { false };
    /// @brief Non-zero when relocations already ran for this object.
    bool relocationsDone { false };
    /// @brief Non-zero when segment permissions already reached their final state.
    bool segmentsProtected { false };
    /// @brief Non-zero when init arrays already ran for this object.
    bool initArraysDone { false };
    /// @brief Parsed thread-local storage segment of the object.
    victorios::elf::TlsSegmentInfo tls { };
    /// @brief Positive byte offset below `TP` when the object uses static `TLS`.
    uint64_t tlsStaticOffset { 0ULL };
    /// @brief Non-zero when the object belongs to the initial static `TLS` block.
    bool tlsIsStatic { false };
    /// @brief `DTV` generation number assigned when the object loaded.
    uint64_t tlsGeneration { 0ULL };
};

/// @brief Snapshot of all runtime linker state for handoff to `libc.so`.
struct LoaderSnapshot {
    /// @brief Link map registry of all loaded objects.
    victorios::elf::LinkMapTable table { };
    /// @brief Global symbol scope of all loaded objects.
    victorios::elf::GlobalScope scope { };
    /// @brief Symbol lookup views indexed by link map table slot.
    victorios::elf::ObjectSymbolView views[victorios::elf::kLinkMapCapacity] { };
    /// @brief Retained load metadata for every loaded object.
    LoadedObjectInfo objects[victorios::elf::kLinkMapCapacity] { };
    /// @brief Count of retained load metadata records.
    size_t objectCount { 0U };
    /// @brief Monotonic cursor for dynamic thread vector module identifiers.
    uint64_t tlsModuleCursor { 1ULL };
    /// @brief Monotonic `DTV` generation counter across dynamic `TLS` loads.
    uint64_t tlsGeneration { 1ULL };
    /// @brief Computed Variant 2 layout for initial static `TLS` modules.
    victorios::elf::TlsStaticLayout staticTlsLayout { };
    /// @brief Main executable entry address from the auxiliary vector.
    uint64_t entryPoint { 0ULL };
    /// @brief Process stack-protector canary derived from `AT_RANDOM`.
    uint64_t stackGuard { 0ULL };
    /// @brief Non-zero when symbol resolution failed during relocation.
    bool resolveFailed { false };
    /// @brief Non-zero when auxiliary vector `AT_SECURE` enforces secure library loading.
    bool isSecure { false };
};

/// @brief Copy the active loader state into a snapshot for handoff.
/// @param out Snapshot receiving the current loader state.
void exportState(LoaderSnapshot& out) noexcept;

/// @brief Replace the active loader state from a received snapshot.
/// @param in Snapshot with the loader state owned by the runtime linker.
void importState(const LoaderSnapshot& in) noexcept;

/// @brief Initialise loader state and register the main executable object.
/// @param entryStack Raw initial stack pointer at process entry.
/// @return True when initialisation succeeded.
bool initialize(uintptr_t* entryStack) noexcept;

/// @brief Check whether the runtime linker state is active.
/// @return True when a dynamic process registered its main object.
bool isActive() noexcept;

/// @brief Open one object handle for the `dlfcn` API.
/// @param path Object path or soname to load, or `nullptr` for the main object.
/// @param promoteGlobal Non-zero to expose the object in the global symbol scope.
/// @return Link map table index of the handle, or negative one on failure.
int32_t openObject(const char* path, bool promoteGlobal = true) noexcept;

/// @brief Look up one symbol for a handle or across all loaded objects.
/// @param tableIndex Handle table index, or negative one for a global search.
/// @param name Exact symbol name to resolve.
/// @param outAddress Receives the resolved symbol address on a match.
/// @return LoaderError::Ok on a match, or the failure reason.
victorios::elf::LoaderError lookupSymbol(int32_t tableIndex, const char* name, uint64_t& outAddress) noexcept;

/// @brief Release one object handle and unload the object when unreferenced.
/// @param tableIndex Handle table index to release.
/// @return True when the release succeeded.
bool closeObject(int32_t tableIndex) noexcept;

/// @brief Read the thread-local storage segment info of one loaded object.
/// @param tableIndex Link map table index of the object.
/// @param out Receives the parsed segment info on success.
/// @return True when the object exists and parsing succeeded.
bool tlsModuleInfo(int32_t tableIndex, victorios::elf::TlsSegmentInfo& out) noexcept;

/// @brief Load one shared object and its dependencies recursively.
/// @param path Object path or soname to load.
/// @param addToGlobalScope Non-zero to register the object in `GlobalScope`.
/// @return Link map table index, or negative one on failure.
int32_t loadObject(const char* path, bool addToGlobalScope = true) noexcept;

/// @brief Load all remaining DT_NEEDED objects of loaded objects.
/// @return True when every dependency loaded.
bool loadDependencies() noexcept;

/// @brief Relocate every loaded object in dependency init order.
/// @return True when all relocations succeeded.
bool relocateAll() noexcept;

/// @brief Restrict segment permissions to final Write-XOR-Execute (W^X) flags.
/// @return True when all segments were protected.
bool protectSegments() noexcept;

/// @brief Run dependency init arrays in computed init order.
/// @return True when initialisation completed.
bool runInitArrays() noexcept;

/// @brief Transfer control to the main entry point with the original stack.
/// @note Does not return on success.
[[noreturn]] void transferToEntry() noexcept;

} // namespace victorios::libc::loader

/// @brief Jump to an entry address with a replacement stack pointer.
/// @param entry Target instruction address.
/// @param stack Replacement stack pointer.
extern "C" [[noreturn]] void loaderTransfer(uint64_t entry, uintptr_t* stack) noexcept;

/// @brief Process entry invoked by the loader `_start` assembly stub.
/// @param entryStack Raw initial stack pointer at process entry.
extern "C" void loaderStart(uintptr_t* entryStack) noexcept;
