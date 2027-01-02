#pragma once

#include "victorios/elf/LoaderOps.hpp"
#include "victorios/elf/TlsOps.hpp"

#include <stddef.h>
#include <stdint.h>

/// @brief Internal runtime linker state and operations for the freestanding loader.
namespace victorios::libc::loader {

/// @brief Per-object load metadata retained by the runtime linker.
/// @satisfies VICTORIOS-CXXABI-003-05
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
    victorios::elf::TlsSegmentInfo tls {};
    /// @brief Positive byte offset below `TP` when the object uses static `TLS`.
    uint64_t tlsStaticOffset { 0ULL };
    /// @brief Non-zero when the object belongs to the initial static `TLS` block.
    bool tlsIsStatic { false };
    /// @brief `DTV` generation number assigned when the object loaded.
    uint64_t tlsGeneration { 0ULL };
    /// @brief Canonical opened filesystem path of the loaded object.
    char resolvedPath[256] {};
};

/// @brief Snapshot of all runtime linker state for handoff to `libc.so`.
/// @satisfies VICTORIOS-CXXABI-003-05
struct LoaderSnapshot {
    /// @brief Link map registry of all loaded objects.
    victorios::elf::LinkMapTable table {};
    /// @brief Global symbol scope of all loaded objects.
    victorios::elf::GlobalScope scope {};
    /// @brief Symbol lookup views indexed by link map table slot.
    victorios::elf::ObjectSymbolView views[victorios::elf::kLinkMapCapacity] {};
    /// @brief Retained load metadata for every loaded object.
    LoadedObjectInfo objects[victorios::elf::kLinkMapCapacity] {};
    /// @brief Count of retained load metadata records.
    size_t objectCount { 0U };
    /// @brief Monotonic cursor for dynamic thread vector module identifiers.
    uint64_t tlsModuleCursor { 1ULL };
    /// @brief Monotonic `DTV` generation counter across dynamic `TLS` loads.
    uint64_t tlsGeneration { 1ULL };
    /// @brief Computed Variant 2 layout for initial static `TLS` modules.
    victorios::elf::TlsStaticLayout staticTlsLayout {};
    /// @brief Main executable entry address from the auxiliary vector.
    uint64_t entryPoint { 0ULL };
    /// @brief Monotonic count of loaded objects added since process start.
    /// @satisfies VICTORIOS-CXXABI-003-05
    uint64_t objectAdds { 0ULL };
    /// @brief Monotonic count of loaded objects removed since process start.
    /// @satisfies VICTORIOS-CXXABI-003-05
    uint64_t objectSubs { 0ULL };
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

/// @brief Internal shared declarations between loader translation units.
/// @satisfies VICTORIOS-CXXABI-003-05
struct ScannedPhdrs {
    /// @brief Link-time address of the program header table.
    uint64_t linkPhdr { 0ULL };
    /// @brief Link-time address of the dynamic segment.
    uint64_t dynamicVaddr { 0ULL };
    /// @brief Byte size of the dynamic segment.
    uint64_t dynamicSize { 0ULL };
    /// @brief Lowest page-aligned load segment address.
    uint64_t minVaddr { UINT64_MAX };
    /// @brief Highest page-aligned load segment end address.
    uint64_t maxVaddr { 0ULL };
};

/// @brief Align a virtual address down to a 4 kB page boundary. @param value Input. @return Result.
/// @satisfies VICTORIOS-CXXABI-003-05
constexpr uint64_t pageDown(uint64_t value) noexcept
{
    return value & ~0xFFFULL;
}

/// @brief Align a virtual address up to a 4 kB page boundary. @param value Input. @return Result.
/// @satisfies VICTORIOS-CXXABI-003-05
constexpr uint64_t pageUp(uint64_t value) noexcept
{
    return (value + 0xFFFULL) & ~0xFFFULL;
}

/// @brief Upper bound of the string table span trusted for one loaded object.
inline constexpr size_t kStrTabSpanMax = 1024U * 1024U;

/// @brief Check whether initial static thread-local storage layout is active.
bool initialTlsDoneFlag() noexcept;

/// @brief Find retained metadata for a loaded object by link map slot. @param tableIndex Input. @return Result.
LoadedObjectInfo* findObject(uint32_t tableIndex) noexcept;

/// @brief Check whether a load segment covers a virtual address range. @param ph Input. @param vaddr Input. @param end
/// Input. @param requireWritable Input. @return Result.
bool segmentCoversRange(
    const victorios::elf::Elf64ProgramHeader& ph, uint64_t vaddr, uint64_t end, bool requireWritable) noexcept;

/// @brief Check whether auxiliary vector enforces secure library loading.
bool isSecureMode() noexcept;

/// @brief Access the link map registry of all loaded objects.
victorios::elf::LinkMapTable& linkMapTable() noexcept;

/// @brief Access the global symbol scope of all loaded objects.
victorios::elf::GlobalScope& globalScope() noexcept;

/// @brief Access the symbol lookup views indexed by link map slot.
victorios::elf::ObjectSymbolView* objectViews() noexcept;

/// @brief Access the retained load metadata array.
LoadedObjectInfo* loadedObjects() noexcept;

/// @brief Access the retained load metadata count.
size_t& loadedObjectCount() noexcept;

/// @brief Access the dynamic thread vector module identifier cursor.
uint64_t& tlsModuleCursor() noexcept;

/// @brief Access the dynamic thread vector generation counter.
uint64_t& tlsGenerationCounter() noexcept;

/// @brief Access the relocation failure flag.
bool& resolveFailedFlag() noexcept;

/// @brief Access the monotonic loaded-object addition counter.
/// @satisfies VICTORIOS-CXXABI-003-05
/// @return Mutable reference to the addition counter.
uint64_t& objectAddsCounter() noexcept;

/// @brief Access the monotonic loaded-object removal counter.
/// @satisfies VICTORIOS-CXXABI-003-05
/// @return Mutable reference to the removal counter.
uint64_t& objectSubsCounter() noexcept;

/// @brief Resolve the calling-thread `TLS` data block pointer for `obj`, or `nullptr`.
/// @param obj Loaded object metadata record.
/// @return Calling-thread `TLS` data block address, or `nullptr` when unallocated.
void* resolveCallerTlsBlock(const LoadedObjectInfo& obj) noexcept;

/// @brief Strong dynamic `dl_iterate_phdr` hook exported when `LoaderDlopen.cpp` is linked.
/// @param callback Visitor callback invoked per loaded object.
/// @param data Caller context pointer forwarded to `callback`.
/// @param outResult Output integer receiving the callback result when active.
/// @return `1` when dynamic loader handled traversal, or `0` when inactive.
/// @satisfies VICTORIOS-CXXABI-003-05
extern "C" int __victorios_loader_iterate_dynamic_phdrs(
    int (*callback)(void* info, size_t size, void* data), void* data, int* outResult) noexcept;

/// @brief Copy a bounded null-terminated string. @param src Input. @param out Input. @param cap Input. @return Result.
bool copyString(const char* src, char* out, size_t cap) noexcept;

/// @brief Join a directory prefix and filename into a fixed buffer. @param dir Input. @param name Input. @param out
/// Input. @param cap Input. @return Result.
bool joinPath(const char* dir, const char* name, char* out, size_t cap) noexcept;

/// @brief Check whether a path contains a slash character. @param path Input. @return Result.
bool hasSlash(const char* path) noexcept;

/// @brief Check whether a path is trusted under secure loading mode. @param path Input. @return Result.
bool isTrustedSecureLibraryPath(const char* path) noexcept;

/// @brief Scan program headers to extract segment bounds. @param phdrs Input. @param phnum Input. @param enforceWx
/// Input. @param out Input. @return Result.
bool scanObjectPhdrs(
    const victorios::elf::Elf64ProgramHeader* phdrs, size_t phnum, bool enforceWx, ScannedPhdrs& out) noexcept;

/// @brief Read and validate dynamic table entries for a loaded object. @param bias Input. @param dynamicVaddr Input.
/// @param dynamicSize Input. @param out Input. @return Result.
bool readDynamicInfo(
    uint64_t bias, uint64_t dynamicVaddr, uint64_t dynamicSize, victorios::elf::DynamicInfo& out) noexcept;

/// @brief Populate a symbol lookup view from dynamic metadata. @param info Input. @param bias Input. @param dyn Input.
/// @param out Input. @return Result.
bool fillSymbolView(const LoadedObjectInfo* info, uint64_t bias, const victorios::elf::DynamicInfo& dyn,
    victorios::elf::ObjectSymbolView& out) noexcept;

/// @brief Validate that dynamic tables lie within loaded segments. @param phdrs Input. @param phnum Input. @param
/// dynamicVaddr Input. @param dynamicSize Input. @param dyn Input. @return Result.
/// @satisfies VICTORIOS-CXXABI-003-05
bool validateDynamicTableBounds(const victorios::elf::Elf64ProgramHeader* phdrs, uint16_t phnum, uint64_t dynamicVaddr,
    uint64_t dynamicSize, const victorios::elf::DynamicInfo& dyn) noexcept;

/// @brief Resolve a symbol name and record its owning link map slot and value. @param name Input. @param outAddress
/// Input. @param outTableIndex Input. @param outSymValue Input. @return Result.
bool resolveSymbolWithOwner(
    const char* name, uint64_t& outAddress, uint32_t& outTableIndex, uint64_t& outSymValue) noexcept;

/// @brief Load one shared object dependencies recursively.
bool loadNeededFor(uint32_t tableIndex) noexcept;

/// @brief Restrict load segment permissions to final protections.
bool protectObjectLoadSegments(const victorios::elf::Elf64ProgramHeader* phdrs, uint16_t phnum, uint64_t base) noexcept;

/// @brief Check whether a relative virtual address range lies inside loaded segments. @param info Input. @param
/// vaddr Input. @param len Input. @param requireWritable Input. @return Result.
bool isRangeInLoadedSegments(const LoadedObjectInfo* info, uint64_t vaddr, uint64_t len, bool requireWritable) noexcept;

/// @brief Apply read-only-after-relocation protections for one object.
bool protectObjectRelro(
    const LoadedObjectInfo& info, const victorios::elf::Elf64ProgramHeader* phdrs, uint64_t base) noexcept;

/// @brief Unload one object record when reference count reaches zero.
bool unloadObject(uint32_t tableIndex) noexcept;

/// @brief Open a shared object via `/lib/`, `/usr/lib/`, and non-`AT_SECURE` `/usr/local/lib/`.
/// @param path Requested shared-object filename or path.
/// @param outResolved Receives the null-terminated resolved filesystem path.
/// @param outCap Byte capacity of `outResolved`.
/// @return Open read-only file descriptor, or `-1` on failure.
int openSharedObjectFile(const char* path, char* outResolved, size_t outCap) noexcept;

/// @brief Find an already-loaded object matching `resolvedPath`, optionally promoting it to global scope.
/// @param resolvedPath Canonical opened filesystem path to match.
/// @param addToGlobalScope True to add a matched object to `globalScope()`.
/// @return Existing link-map table index, or `-1` when not loaded.
int32_t findLoadedByResolvedPath(const char* resolvedPath, bool addToGlobalScope) noexcept;

/// @brief Enforce mount writability and optional `.verity` Merkle verification on a `dlopen` image.
bool verifyDlopenImagePolicy(const char* resolvedPath, const uint8_t* imageBytes, size_t imageSize) noexcept;

/// @brief Map loadable segments of a shared object buffer into memory.
bool mapSharedObjectSegments(const uint8_t* buffer, const victorios::elf::Elf64ProgramHeader* phdrs, uint16_t phnum,
    const ScannedPhdrs& scan, uint64_t& outBias) noexcept;

/// @brief Validate a shared object image before mapping it. @param buffer Input. @param size Input. @param header
/// Input. @param phdrs Input. @param scan Input. @return Result.
/// @satisfies VICTORIOS-CXXABI-003-05
bool validateSharedObjectImage(const uint8_t* buffer, size_t size, const victorios::elf::Elf64Header*& header,
    const victorios::elf::Elf64ProgramHeader*& phdrs, ScannedPhdrs& scan) noexcept;

/// @brief Map and parse a shared object from an open file descriptor. @param fd Input. @param size Input. @param
/// outBias Input. @param header Input. @param phdrs Input. @param scan Input. @return Result.
/// @satisfies VICTORIOS-ELF-001-12
bool mapAndParseSharedObject(int fd, size_t size, uint64_t& outBias, const victorios::elf::Elf64Header*& header,
    const victorios::elf::Elf64ProgramHeader*& phdrs, ScannedPhdrs& scan) noexcept;

/// @brief Register a mapped shared object inside the link map and metadata table. @param path Input. @param bias Input.
/// @param header Input. @param phdrs Input. @param scan Input. @param addToGlobalScope Input. @return Result.
/// @satisfies VICTORIOS-ELF-001-12
int32_t registerSharedObject(const char* path, uint64_t bias, const victorios::elf::Elf64Header* header,
    const victorios::elf::Elf64ProgramHeader* phdrs, const ScannedPhdrs& scan, bool addToGlobalScope) noexcept;

/// @brief Check whether any load segment covers the dynamic segment.
bool hasDynamicCoverage(
    const victorios::elf::Elf64ProgramHeader* phdrs, uint16_t phnum, const ScannedPhdrs& scan) noexcept;

} // namespace victorios::libc::loader

/// @brief Jump to an entry address with a replacement stack pointer.
/// @param entry Target instruction address.
/// @param stack Replacement stack pointer.
/// @satisfies VICTORIOS-ELF-001-12
extern "C" [[noreturn]] void loaderTransfer(uint64_t entry, uintptr_t* stack) noexcept;

/// @brief Process entry invoked by the loader `_start` assembly stub.
/// @param entryStack Raw initial stack pointer at process entry.
/// @satisfies VICTORIOS-ELF-001-12
extern "C" void loaderStart(uintptr_t* entryStack) noexcept;
