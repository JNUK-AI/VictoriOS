#include "LoaderCore.hpp"

#include "../ipc/IpcClient.hpp"
#include "victorios/elf/AuxVector.hpp"
#include "victorios/elf/DynamicSection.hpp"
#include "victorios/elf/Elf64.hpp"
#include "victorios/elf/LinkMap.hpp"
#include "victorios/elf/LoaderOps.hpp"
#include "victorios/elf/RelocateOps.hpp"
#include "victorios/elf/SymbolHash.hpp"
#include "victorios/elf/TlsOps.hpp"
#include "victorios/libc/Runtime.hpp"
#include "victorios/mm/Layout.hpp"
#include "victorios/sys/DispatchGuards.hpp"
#include "victorios/types/Freestanding.hpp"

#include <fcntl.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

/// @brief Global stack-protector canary initialized from `AT_RANDOM` at startup.
extern "C" uint64_t __stack_chk_guard;

namespace {

namespace elf = victorios::elf;
namespace mm = victorios::mm;

/// @brief Upper bound of the string table span trusted for one loaded object.
constexpr size_t kStrTabSpanMax = 1024U * 1024U;

/// @brief Link map registry of all loaded objects.
elf::LinkMapTable g_table;

/// @brief Global symbol scope of all loaded objects.
elf::GlobalScope g_scope;

/// @brief Symbol lookup views indexed by link map table slot.
elf::ObjectSymbolView g_views[elf::kLinkMapCapacity];

/// @brief Monotonic cursor for dynamic thread vector module identifiers.
uint64_t g_tlsModuleCursor = 1ULL;

/// @brief Monotonic `DTV` generation counter across dynamic `TLS` loads.
uint64_t g_tlsGeneration = 1ULL;

/// @brief Computed Variant 2 layout for initial static `TLS` modules.
elf::TlsStaticLayout g_staticTlsLayout { };

/// @brief Non-zero after initial static `TLS` layout and main `TCB` are active.
bool g_initialTlsDone = false;

/// @brief Spinlock guarding `TLS` module metadata reads in `__tls_get_addr`.
int g_tlsLock = 0;

/// @brief Retained load metadata for every loaded object.
victorios::libc::loader::LoadedObjectInfo g_objects[elf::kLinkMapCapacity];

/// @brief Count of retained load metadata records.
size_t g_objectCount = 0U;

/// @brief Main executable entry address from the auxiliary vector.
uint64_t g_entryPoint = 0ULL;

/// @brief Non-zero when symbol resolution failed during relocation.
bool g_resolveFailed = false;

/// @brief Non-zero when auxiliary vector `AT_SECURE` enforces secure library loading.
bool g_isSecure = false;

/// @brief Align a virtual address down to a 4 KiB page boundary.
/// @param value Input virtual address.
/// @return Page-aligned address less than or equal to value.
constexpr uint64_t pageDown(uint64_t value) noexcept
{
    return value & ~0xFFFULL;
}

/// @brief Align a virtual address up to a 4 KiB page boundary.
/// @param value Input virtual address.
/// @return Page-aligned address greater than or equal to value.
constexpr uint64_t pageUp(uint64_t value) noexcept
{
    return (value + 0xFFFULL) & ~0xFFFULL;
}

/// @brief Read one little-endian 32-bit word from memory.
/// @param bytes Source byte buffer.
/// @param offset Byte offset of the word.
/// @return Deserialized 32-bit value.
uint32_t readU32(const uint8_t* bytes, size_t offset) noexcept
{
    uint32_t value = 0U;
    for (size_t i = 0U; i < 4U; ++i)
        value |= static_cast<uint32_t>(bytes[offset + i]) << (i * 8U);
    return value;
}

/// @brief Find retained load metadata by link map table index.
/// @param tableIndex Link map table index to find.
/// @return Pointer to the metadata record, or nullptr when absent.
victorios::libc::loader::LoadedObjectInfo* findObject(uint32_t tableIndex) noexcept
{
    for (size_t i = 0U; i < g_objectCount; ++i) {
        if (g_objects[i].tableIndex == tableIndex)
            return &g_objects[i];
    }
    return nullptr;
}

/// @brief Copy a null-terminated string into a bounded destination.
/// @param src Source null-terminated string.
/// @param out Destination buffer.
/// @param cap Destination capacity in bytes.
/// @return True when the full string fit, or false on overflow.
bool copyString(const char* src, char* out, size_t cap) noexcept
{
    size_t i = 0U;
    for (; src[i] != '\0'; ++i) {
        if (i + 1U >= cap)
            return false;
        out[i] = src[i];
    }
    out[i] = '\0';
    return true;
}

/// @brief Join a directory prefix and object name into a bounded destination.
/// @param dir Directory prefix including the trailing slash.
/// @param name Object name to append.
/// @param out Destination buffer.
/// @param cap Destination capacity in bytes.
/// @return True when the joined path fit, or false on overflow.
bool joinPath(const char* dir, const char* name, char* out, size_t cap) noexcept
{
    size_t i = 0U;
    for (const char* p = dir; *p != '\0'; ++p) {
        if (i + 1U >= cap)
            return false;
        out[i++] = *p;
    }
    for (size_t j = 0U; name[j] != '\0'; ++j) {
        if (i + 1U >= cap)
            return false;
        out[i++] = name[j];
    }
    out[i] = '\0';
    return true;
}

/// @brief Check whether a path already contains a slash.
/// @param path Path string to inspect.
/// @return True when path contains at least one slash.
bool hasSlash(const char* path) noexcept
{
    for (const char* p = path; *p != '\0'; ++p) {
        if (*p == '/')
            return true;
    }
    return false;
}

/// @brief Check whether `path` begins with `prefix`.
/// @param path Candidate path string.
/// @param prefix Required prefix string.
/// @return True when `path` begins with every byte in `prefix`.
bool startsWith(const char* path, const char* prefix) noexcept
{
    size_t i = 0U;
    for (; prefix[i] != '\0'; ++i) {
        if (path[i] != prefix[i])
            return false;
    }
    return true;
}

/// @brief Check whether `path` is an allowed absolute library path under `AT_SECURE`.
/// @param path Library path containing a slash.
/// @return True when `path` resides in `/lib/` or `/usr/lib/` without `..` segments.
bool isTrustedSecureLibraryPath(const char* path) noexcept
{
    if (!startsWith(path, "/lib/") && !startsWith(path, "/usr/lib/"))
        return false;
    for (size_t i = 0U; path[i] != '\0'; ++i) {
        if (path[i] == '.' && path[i + 1U] == '.'
            && (i == 0U || path[i - 1U] == '/')
            && (path[i + 2U] == '/' || path[i + 2U] == '\0')) {
            return false;
        }
    }
    return true;
}

/// @brief Parse the dynamic section of one loaded object from its loaded memory.
/// @param bias Object load bias.
/// @param dynamicVaddr Link-time virtual address of PT_DYNAMIC.
/// @param dynamicSize Byte size of the PT_DYNAMIC segment.
/// @param out Output DynamicInfo populated on success.
/// @return True when parsing succeeded.
bool readDynamicInfo(uint64_t bias, uint64_t dynamicVaddr, uint64_t dynamicSize, elf::DynamicInfo& out) noexcept
{
    if (dynamicVaddr == 0ULL || dynamicSize < sizeof(elf::Elf64DynamicEntry))
        return false;
    const auto* bytes = reinterpret_cast<const uint8_t*>(bias + dynamicVaddr);
    const victorios::types::Span<const uint8_t> span(bytes, static_cast<size_t>(dynamicSize));
    return elf::DynamicSectionParser::parse(span, out) == elf::DynamicError::Ok;
}

/// @brief Verify `[vaddr, vaddr + len)` lies inside one `PT_LOAD` segment of `info`.
/// @param info Loaded object metadata providing runtime program headers.
/// @param vaddr Link-time virtual start address.
/// @param len Byte length to check.
/// @param requireWritable True to require `PF_W` on the containing segment.
/// @return True when one `PT_LOAD` segment covers the entire range without overflow.
bool isRangeInLoadedSegments(const victorios::libc::loader::LoadedObjectInfo* info,
    uint64_t vaddr, uint64_t len, bool requireWritable) noexcept
{
    if (info == nullptr || info->phdrRuntime == 0ULL || info->phnum == 0U)
        return false;
    if (vaddr > UINT64_MAX - len)
        return false;
    const uint64_t end = vaddr + len;
    const auto* phdrs = reinterpret_cast<const elf::Elf64ProgramHeader*>(
        static_cast<uintptr_t>(info->phdrRuntime));
    for (uint16_t i = 0U; i < info->phnum; ++i) {
        const auto& ph = phdrs[i];
        if (ph.type != elf::kProgramTypeLoad || ph.memsz == 0ULL)
            continue;
        if (ph.vaddr > UINT64_MAX - ph.memsz)
            continue;
        if (requireWritable && (ph.flags & elf::kSegmentFlagWrite) == 0U)
            continue;
        const uint64_t segEnd = ph.vaddr + ph.memsz;
        if (vaddr >= ph.vaddr && end <= segEnd)
            return true;
    }
    return false;
}

/// @brief Fill one object symbol view after verifying dynamic table bounds inside `PT_LOAD`.
/// @param info Loaded object metadata providing runtime program headers.
/// @param bias Object load bias.
/// @param dyn Parsed dynamic section of the object.
/// @param out Output symbol view, empty when hash sections are absent.
/// @return True when every referenced dynamic table lies inside `PT_LOAD`.
bool fillSymbolView(const victorios::libc::loader::LoadedObjectInfo* info, uint64_t bias,
    const elf::DynamicInfo& dyn, elf::ObjectSymbolView& out) noexcept
{
    out = elf::ObjectSymbolView { };
    out.loadBias = bias;
    if (info == nullptr)
        return false;
    if (dyn.initArray != 0ULL && dyn.initArraySize != 0ULL) {
        if ((dyn.initArraySize % sizeof(void*)) != 0ULL
            || !isRangeInLoadedSegments(info, dyn.initArray, dyn.initArraySize, false))
            return false;
    }
    if (dyn.finiArray != 0ULL && dyn.finiArraySize != 0ULL) {
        if ((dyn.finiArraySize % sizeof(void*)) != 0ULL
            || !isRangeInLoadedSegments(info, dyn.finiArray, dyn.finiArraySize, false))
            return false;
    }
    if (dyn.strTab != 0ULL) {
        if (dyn.strSize == 0ULL || dyn.strSize > kStrTabSpanMax
            || !isRangeInLoadedSegments(info, dyn.strTab, dyn.strSize, false))
            return false;
    } else if (dyn.neededCount > 0U) {
        return false;
    }
    if (dyn.hashTab == 0ULL || dyn.strTab == 0ULL || dyn.symTab == 0ULL)
        return true;
    if (!isRangeInLoadedSegments(info, dyn.hashTab, 8ULL, false))
        return false;
    const auto* hashPtr = reinterpret_cast<const uint8_t*>(bias + dyn.hashTab);
    const uint32_t bucketCount = readU32(hashPtr, 0U);
    const uint32_t chainCount = readU32(hashPtr, 4U);
    if (bucketCount == 0U || chainCount == 0U)
        return true;
    const uint64_t hashTotal = 8ULL + static_cast<uint64_t>(bucketCount) * 4ULL
        + static_cast<uint64_t>(chainCount) * 4ULL;
    const uint64_t symTotal = static_cast<uint64_t>(chainCount) * sizeof(elf::Elf64Symbol);
    if (!isRangeInLoadedSegments(info, dyn.hashTab, hashTotal, false)
        || !isRangeInLoadedSegments(info, dyn.symTab, symTotal, false))
        return false;
    out.hashBytes = victorios::types::Span<const uint8_t>(hashPtr, static_cast<size_t>(hashTotal));
    out.strTab = victorios::types::Span<const uint8_t>(
        reinterpret_cast<const uint8_t*>(bias + dyn.strTab), static_cast<size_t>(dyn.strSize));
    out.symTab = victorios::types::Span<const uint8_t>(
        reinterpret_cast<const uint8_t*>(bias + dyn.symTab), static_cast<size_t>(symTotal));
    out.loadBias = bias;
    out.gnuHash = false;
    return true;
}

/// @brief Resolve `name` across loaded objects and return its address, owner table index, and raw symbol value.
/// @param name Exact symbol name to resolve.
/// @param outAddress Receives the resolved runtime address on success.
/// @param outTableIndex Receives the defining object table index on success.
/// @param outSymValue Receives the raw symbol value relative to load bias.
/// @return True when the symbol was found.
bool resolveSymbolWithOwner(const char* name, uint64_t& outAddress, uint32_t& outTableIndex,
    uint64_t& outSymValue) noexcept
{
    const victorios::types::StringView symName(name);
    for (size_t i = 0U; i < g_scope.count; ++i) {
        const uint32_t idx = g_scope.indices[i];
        uint64_t addr = 0ULL;
        if (elf::LoaderOps::resolveSymbol(&g_views[idx], 1U, symName, addr) == elf::LoaderError::Ok) {
            outTableIndex = idx;
            outAddress = addr;
            outSymValue = addr - g_views[idx].loadBias;
            return true;
        }
    }
    for (uint32_t idx = 0U; idx < elf::kLinkMapCapacity; ++idx) {
        if (!g_table.entries[idx].used)
            continue;
        uint64_t addr = 0ULL;
        if (elf::LoaderOps::resolveSymbol(&g_views[idx], 1U, symName, addr) == elf::LoaderError::Ok) {
            outTableIndex = idx;
            outAddress = addr;
            outSymValue = addr - g_views[idx].loadBias;
            return true;
        }
    }
    return false;
}

/// @brief Find loaded object metadata by its `DTV` module identifier.
/// @param moduleId Assigned `DTV` module identifier.
/// @param outLoadBias Receives the object load bias on success.
/// @return Pointer to the loaded object metadata, or `nullptr`.
const victorios::libc::loader::LoadedObjectInfo* findObjectByTlsModule(uint64_t moduleId,
    uint64_t& outLoadBias) noexcept
{
    for (size_t i = 0U; i < g_objectCount; ++i) {
        const uint32_t idx = g_objects[i].tableIndex;
        if (g_table.entries[idx].used && g_table.entries[idx].tlsModuleId == moduleId) {
            outLoadBias = g_table.entries[idx].loadBias;
            return &g_objects[i];
        }
    }
    return nullptr;
}

/// @brief Verify a string table offset points to a null-terminated string inside `strSize`.
/// @param strTab Runtime string table base pointer.
/// @param strSize Byte size of the string table.
/// @param offset Byte offset of the candidate string.
/// @return True when a null byte appears at or after `offset` before `strSize`.
bool isNullTerminatedCString(const uint8_t* strTab, size_t strSize, uint32_t offset) noexcept
{
    if (strTab == nullptr || offset >= strSize)
        return false;
    for (size_t i = offset; i < strSize; ++i) {
        if (strTab[i] == 0U)
            return true;
    }
    return false;
}

/// @brief Relocate one raw Elf64Rela array of a loaded object.
/// @param base Object load bias used as the relocation base.
/// @param tabVaddr Link-time virtual address of the relocation array.
/// @param size Byte size of the relocation array.
/// @param ownerTableIndex Link map table index of the object being relocated.
/// @param entry Link map entry supplying string and symbol table addresses.
/// @return True when every relocation applied and resolved.
bool relocateArray(uint64_t base, uint64_t tabVaddr, uint64_t size, uint32_t ownerTableIndex,
    const elf::LinkMapEntry& entry) noexcept
{
    const auto* ownerInfo = findObject(ownerTableIndex);
    if (ownerInfo == nullptr || !isRangeInLoadedSegments(ownerInfo, tabVaddr, size, false))
        return false;
    if (size > mm::kUserCanonicalLimit || base > mm::kUserCanonicalLimit - tabVaddr)
        return false;
    const auto* relaBytes = reinterpret_cast<const uint8_t*>(base + tabVaddr);
    const victorios::types::Span<const uint8_t> relas(relaBytes, static_cast<size_t>(size));
    if (relas.size() % sizeof(elf::Elf64Rela) != 0U)
        return false;
    const uint64_t strTabRuntime = base + entry.dyn.strTab;
    const uint64_t symTabRuntime = base + entry.dyn.symTab;
    const size_t strSize = (entry.dyn.strTab != 0ULL && entry.dyn.strSize <= kStrTabSpanMax)
        ? static_cast<size_t>(entry.dyn.strSize)
        : 0U;
    const size_t symCount = g_views[ownerTableIndex].symTab.size() / sizeof(elf::Elf64Symbol);
    const auto* syms = reinterpret_cast<const elf::Elf64Symbol*>(symTabRuntime);
    auto* objectBytes = reinterpret_cast<uint8_t*>(base);
    const victorios::types::Span<uint8_t> objectSpan(objectBytes, mm::kUserCanonicalLimit - base);
    g_resolveFailed = false;

    const size_t count = relas.size() / sizeof(elf::Elf64Rela);
    for (size_t i = 0U; i < count; ++i) {
        const elf::Elf64Rela rela = elf::readElfStruct<elf::Elf64Rela>(relas, i * sizeof(elf::Elf64Rela));
        const uint32_t type = static_cast<uint32_t>(rela.info & 0xFFFFFFFFU);
        const uint32_t symIndex = static_cast<uint32_t>(rela.info >> 32);
        if (type != elf::kRelocNone
            && !isRangeInLoadedSegments(ownerInfo, rela.offset, 8ULL, true)) {
            return false;
        }
        const auto target = objectSpan.subspan(static_cast<size_t>(rela.offset), 8U);

        if (elf::RelocateOps::isTlsRelocation(type)) {
            uint32_t defIdx = ownerTableIndex;
            uint64_t symTlsOffset = 0ULL;
            if (symIndex != 0U) {
                if (symCount == 0U || symIndex >= symCount)
                    return false;
                const auto& sym = syms[symIndex];
                if (sym.sectionIndex != 0U && (sym.info >> 4U) == 0U) {
                    defIdx = ownerTableIndex;
                    symTlsOffset = sym.value;
                } else {
                    if (!isNullTerminatedCString(
                            reinterpret_cast<const uint8_t*>(strTabRuntime), strSize,
                            sym.nameOffset)) {
                        return false;
                    }
                    const char* name = reinterpret_cast<const char*>(strTabRuntime + sym.nameOffset);
                    uint64_t addr = 0ULL;
                    if (!resolveSymbolWithOwner(name, addr, defIdx, symTlsOffset)) {
                        if ((sym.info >> 4U) != 2U) {
                            g_resolveFailed = true;
                            return false;
                        }
                        defIdx = ownerTableIndex;
                        symTlsOffset = 0ULL;
                    }
                }
            }
            const uint64_t modId = g_table.entries[defIdx].tlsModuleId;
            const auto* defInfo = findObject(defIdx);
            const int64_t tpOffset = (defInfo != nullptr && defInfo->tlsIsStatic)
                ? -static_cast<int64_t>(defInfo->tlsStaticOffset)
                : 0LL;
            if (elf::RelocateOps::applyTlsOne(type, rela.addend, modId, symTlsOffset, tpOffset, target)
                != elf::RelocError::Ok)
                return false;
            continue;
        }

        uint64_t symbolValue = 0ULL;
        if (type != elf::kRelocNone && type != elf::kRelocRelative) {
            if (symCount == 0U || symIndex >= symCount)
                return false;
            if (!isNullTerminatedCString(reinterpret_cast<const uint8_t*>(strTabRuntime), strSize,
                    syms[symIndex].nameOffset)) {
                return false;
            }
            const char* name = reinterpret_cast<const char*>(strTabRuntime + syms[symIndex].nameOffset);
            if (elf::LoaderOps::resolveSymbol(g_views, elf::kLinkMapCapacity, victorios::types::StringView(name),
                    symbolValue)
                != elf::LoaderError::Ok) {
                if ((syms[symIndex].info >> 4U) != 2U) {
                    g_resolveFailed = true;
                    return false;
                }
                symbolValue = 0ULL;
            }
        }
        if (elf::RelocateOps::applyOne(type, rela.addend, symbolValue, base, base + rela.offset, target)
            != elf::RelocError::Ok)
            return false;
    }
    return !g_resolveFailed;
}

/// @brief Load every DT_NEEDED object of one loaded object recursively.
/// @param tableIndex Link map table index of the dependent object.
/// @return True when every dependency loaded.
bool loadNeededFor(uint32_t tableIndex) noexcept
{
    const auto* info = findObject(tableIndex);
    if (info == nullptr)
        return false;
    const auto& entry = g_table.entries[tableIndex];
    const uint64_t base = entry.loadBias;
    const auto* dynEntries = reinterpret_cast<const elf::Elf64DynamicEntry*>(base + info->dynamicVaddr);
    const auto* strTabBytes = reinterpret_cast<const uint8_t*>(base + entry.dyn.strTab);
    const size_t strSize = (entry.dyn.strTab != 0ULL && entry.dyn.strSize <= kStrTabSpanMax)
        ? static_cast<size_t>(entry.dyn.strSize)
        : 0U;
    const size_t maxEntries = static_cast<size_t>(info->dynamicSize) / sizeof(elf::Elf64DynamicEntry);
    victorios::types::StringView neededNames[elf::kLinkMapNeededMax] = { };
    size_t neededTotal = 0U;
    size_t found = 0U;
    for (size_t i = 0U; i < maxEntries; ++i) {
        const auto& dynEntry = dynEntries[i];
        if (dynEntry.tag == elf::kDynNull)
            break;
        if (dynEntry.tag != elf::kDynNeeded)
            continue;
        if (dynEntry.value > UINT32_MAX
            || !isNullTerminatedCString(strTabBytes, strSize, static_cast<uint32_t>(dynEntry.value))) {
            return false;
        }
        const char* name = reinterpret_cast<const char*>(strTabBytes + dynEntry.value);
        if (g_table.find(victorios::types::StringView(name)) < 0
            && victorios::libc::loader::loadObject(name, g_scope.contains(tableIndex)) < 0)
            return false;
        if (neededTotal < elf::kLinkMapNeededMax)
            neededNames[neededTotal++] = victorios::types::StringView(name);
        ++found;
        if (found >= entry.dyn.neededCount)
            break;
    }
    const victorios::types::Span<const victorios::types::StringView> neededSpan(neededNames, neededTotal);
    return g_table.linkDependencies(tableIndex, neededSpan) == elf::LinkMapError::Ok;
}

/// @brief Maximum program header count copied before one object unmaps.
constexpr uint16_t kUnloadPhdrCopyMax = 64U;

/// @brief Unmap one unreferenced object and clear its loader records.
/// @param tableIndex Link map table index of the object to unload.
/// @return True when the object was unloaded.
bool unloadObject(uint32_t tableIndex) noexcept
{
    auto* info = findObject(tableIndex);
    if (info == nullptr || info->isMain || info->phnum > kUnloadPhdrCopyMax)
        return false;
    elf::Elf64ProgramHeader phdrCopy[kUnloadPhdrCopyMax] = { };
    const auto* phdrs = reinterpret_cast<const elf::Elf64ProgramHeader*>(info->phdrRuntime);
    for (uint16_t j = 0U; j < info->phnum; ++j)
        phdrCopy[j] = phdrs[j];
    const uint64_t base = g_table.entries[tableIndex].loadBias;
    const uint64_t finiArray = g_table.entries[tableIndex].dyn.finiArray;
    const uint64_t finiArraySize = g_table.entries[tableIndex].dyn.finiArraySize;
    if (g_table.remove(tableIndex) != elf::LinkMapError::Ok)
        return false;

    using InitFn = void (*)(void);
    if (finiArray != 0ULL && finiArraySize != 0ULL) {
        const auto* fns = reinterpret_cast<InitFn*>(base + finiArray);
        const size_t fnCount = static_cast<size_t>(finiArraySize) / sizeof(InitFn);
        for (size_t j = fnCount; j > 0U;) {
            --j;
            if (fns[j] != nullptr)
                fns[j]();
        }
    }

    for (uint16_t j = 0U; j < info->phnum; ++j) {
        const auto& ph = phdrCopy[j];
        if (ph.type != elf::kProgramTypeLoad || ph.memsz == 0ULL)
            continue;
        const uint64_t pageStart = pageDown(ph.vaddr) + base;
        const uint64_t pageEnd = pageUp(ph.vaddr + ph.memsz) + base;
        (void)munmap(reinterpret_cast<void*>(pageStart), static_cast<size_t>(pageEnd - pageStart));
    }
    g_views[tableIndex] = elf::ObjectSymbolView { };
    (void)g_scope.remove(tableIndex);

    for (size_t i = 0U; i < g_objectCount; ++i) {
        if (g_objects[i].tableIndex != tableIndex)
            continue;
        for (size_t k = i; k + 1U < g_objectCount; ++k)
            g_objects[k] = g_objects[k + 1U];
        --g_objectCount;
        break;
    }
    return true;
}

} // namespace

namespace victorios::libc::loader {

/// @brief Initialize loader state and register the main executable object.
__attribute__((no_stack_protector)) bool initialize(uintptr_t* entryStack) noexcept
{
    victorios::libc::detail::earlyInit(entryStack);
    const auto& info = victorios::libc::detail::startupInfo();
    uint64_t atPhdr = 0ULL;
    uint64_t atEntry = 0ULL;
    uint64_t atPhnum = 0ULL;
    if (!info.findAuxv(elf::kAtPhdr, atPhdr) || !info.findAuxv(elf::kAtEntry, atEntry)
        || !info.findAuxv(elf::kAtPhnum, atPhnum) || atPhnum == 0ULL || atPhnum > 128ULL)
        return false;
    uint64_t atSecure = 0ULL;
    g_isSecure = info.findAuxv(elf::kAtSecure, atSecure) && atSecure != 0ULL;
    const uint64_t phdrBytes = atPhnum * sizeof(elf::Elf64ProgramHeader);
    if (atPhdr < elf::kPageSize || atPhdr > mm::kUserCanonicalLimit - phdrBytes
        || (atPhdr % alignof(elf::Elf64ProgramHeader)) != 0ULL)
        return false;
    g_entryPoint = atEntry;

    const auto* phdrs = reinterpret_cast<const elf::Elf64ProgramHeader*>(atPhdr);
    uint64_t linkPhdr = 0ULL;
    uint64_t dynamicVaddr = 0ULL;
    uint64_t dynamicSize = 0ULL;
    uint64_t minVaddr = UINT64_MAX;
    uint64_t maxVaddr = 0ULL;
    for (size_t i = 0U; i < atPhnum; ++i) {
        const auto& ph = phdrs[i];
        if (ph.type == elf::kProgramTypePhdr)
            linkPhdr = ph.vaddr;
        if (ph.type == elf::kProgramTypeDynamic) {
            dynamicVaddr = ph.vaddr;
            dynamicSize = ph.memsz;
        }
        if (ph.type == elf::kProgramTypeLoad) {
            if (ph.vaddr > UINT64_MAX - ph.memsz || ph.vaddr + ph.memsz > UINT64_MAX - 0xFFFULL)
                return false;
            const uint64_t start = pageDown(ph.vaddr);
            const uint64_t end = pageUp(ph.vaddr + ph.memsz);
            if (start < minVaddr)
                minVaddr = start;
            if (end > maxVaddr)
                maxVaddr = end;
        }
    }
    if (linkPhdr == 0ULL || linkPhdr > atPhdr || dynamicVaddr == 0ULL || minVaddr == UINT64_MAX)
        return false;
    const uint64_t mainBias = atPhdr - linkPhdr;

    victorios::libc::loader::LoadedObjectInfo mainInfo { };
    mainInfo.phdrRuntime = atPhdr;
    mainInfo.dynamicVaddr = dynamicVaddr;
    mainInfo.dynamicSize = dynamicSize;
    mainInfo.phnum = static_cast<uint16_t>(atPhnum);
    mainInfo.isMain = true;
    if (!isRangeInLoadedSegments(&mainInfo, linkPhdr, phdrBytes, false)
        || !isRangeInLoadedSegments(&mainInfo, dynamicVaddr, dynamicSize, false))
        return false;

    const victorios::types::Span<const elf::Elf64ProgramHeader> mainPhdrs(
        reinterpret_cast<const elf::Elf64ProgramHeader*>(atPhdr), static_cast<size_t>(atPhnum));
    if (elf::TlsOps::parseTlsSegmentPhdrs(mainPhdrs, mainInfo.tls) != elf::TlsError::Ok)
        return false;
    if (mainInfo.tls.present && mainInfo.tls.filesz > 0ULL
        && !isRangeInLoadedSegments(&mainInfo, mainInfo.tls.vaddr, mainInfo.tls.filesz, false))
        return false;

    elf::DynamicInfo dyn { };
    if (!readDynamicInfo(mainBias, dynamicVaddr, dynamicSize, dyn))
        return false;

    const char* mainName = info.argc > 0 && info.argv != nullptr ? info.argv[0] : "main";
    uint32_t mainIndex = 0U;
    if (g_table.add(victorios::types::StringView(mainName), mainBias, dyn, elf::TlsOps::kMainModuleId, mainIndex)
        != elf::LinkMapError::Ok)
        return false;
    mainInfo.tableIndex = mainIndex;
    if (!fillSymbolView(&mainInfo, mainBias, dyn, g_views[mainIndex])) {
        (void)g_table.remove(mainIndex);
        return false;
    }
    g_objects[0] = mainInfo;
    g_scope.add(mainIndex);
    g_objectCount = 1U;
    return true;
}

/// @brief Load one shared object and its dependencies recursively.
int32_t loadObject(const char* path, bool addToGlobalScope) noexcept
{
    if (path == nullptr || g_objectCount >= elf::kLinkMapCapacity)
        return -1;
    const int32_t existing = g_table.find(victorios::types::StringView(path));
    if (existing >= 0) {
        if (addToGlobalScope && !g_scope.contains(static_cast<uint32_t>(existing)))
            (void)g_scope.add(static_cast<uint32_t>(existing));
        return existing;
    }

    char fullPath[256] { };
    int fd = -1;
    if (hasSlash(path)) {
        if (g_isSecure) {
            if (!isTrustedSecureLibraryPath(path) || !copyString(path, fullPath, sizeof(fullPath)))
                return -1;
            fd = open(fullPath, O_RDONLY);
        } else {
            if (copyString(path, fullPath, sizeof(fullPath)))
                fd = open(fullPath, O_RDONLY);
            if (fd < 0) {
                const char* baseName = path;
                for (const char* p = path; *p != '\0'; ++p) {
                    if (*p == '/')
                        baseName = p + 1;
                }
                if (joinPath("/lib/", baseName, fullPath, sizeof(fullPath)))
                    fd = open(fullPath, O_RDONLY);
                if (fd < 0 && joinPath("/x/", baseName, fullPath, sizeof(fullPath)))
                    fd = open(fullPath, O_RDONLY);
            }
        }
    } else {
        if (!joinPath("/lib/", path, fullPath, sizeof(fullPath)))
            return -1;
        fd = open(fullPath, O_RDONLY);
        if (fd < 0 && joinPath("/usr/lib/", path, fullPath, sizeof(fullPath)))
            fd = open(fullPath, O_RDONLY);
        if (fd < 0 && !g_isSecure && joinPath("/x/", path, fullPath, sizeof(fullPath)))
            fd = open(fullPath, O_RDONLY);
    }
    if (fd < 0)
        return -1;

    struct stat st { };
    if (fstat(fd, &st) != 0 || st.st_size <= 0) {
        close(fd);
        return -1;
    }
    const size_t size = static_cast<size_t>(st.st_size);
    auto* buffer = static_cast<uint8_t*>(malloc(size));
    if (buffer == nullptr) {
        close(fd);
        return -1;
    }
    size_t done = 0U;
    while (done < size) {
        const ssize_t got = read(fd, buffer + done, size - done);
        if (got <= 0) {
            free(buffer);
            close(fd);
            return -1;
        }
        done += static_cast<size_t>(got);
    }
    close(fd);

    const victorios::types::Span<const uint8_t> image(buffer, size);
    uint16_t objectType = 0U;
    if (elf::Elf64Parser::validate(image) != elf::ParseError::Ok
        || elf::Elf64Parser::readObjectType(image, objectType) != elf::ParseError::Ok
        || objectType != elf::kObjectTypeDyn) {
        free(buffer);
        return -1;
    }

    elf::ProgramHeaderInfo phInfo { };
    if (elf::Elf64Parser::extractProgramHeaderInfo(image, phInfo) != elf::ParseError::Ok || phInfo.phdrVaddr == 0ULL) {
        free(buffer);
        return -1;
    }
    const auto* header = reinterpret_cast<const elf::Elf64Header*>(buffer);
    const auto* phdrs = reinterpret_cast<const elf::Elf64ProgramHeader*>(buffer + header->phoff);
    uint64_t dynamicVaddr = 0ULL;
    uint64_t dynamicSize = 0ULL;
    uint64_t minVaddr = UINT64_MAX;
    uint64_t maxVaddr = 0ULL;
    for (uint16_t i = 0U; i < header->phnum; ++i) {
        const auto& ph = phdrs[i];
        if (ph.type == elf::kProgramTypeLoad) {
            if ((ph.flags & elf::kSegmentFlagWrite) != 0U && (ph.flags & elf::kSegmentFlagExec) != 0U) {
                free(buffer);
                return -1;
            }
            if (ph.vaddr > UINT64_MAX - ph.memsz || ph.vaddr + ph.memsz > UINT64_MAX - 0xFFFULL) {
                free(buffer);
                return -1;
            }
            const uint64_t start = pageDown(ph.vaddr);
            const uint64_t end = pageUp(ph.vaddr + ph.memsz);
            if (start < minVaddr)
                minVaddr = start;
            if (end > maxVaddr)
                maxVaddr = end;
        }
        if (ph.type == elf::kProgramTypeDynamic) {
            dynamicVaddr = ph.vaddr;
            dynamicSize = ph.memsz;
        }
    }
    if (dynamicVaddr == 0ULL || minVaddr == UINT64_MAX || maxVaddr <= minVaddr
        || (maxVaddr - minVaddr) > mm::kUserCanonicalLimit
        || dynamicVaddr > UINT64_MAX - dynamicSize) {
        free(buffer);
        return -1;
    }
    bool dynCovered = false;
    for (uint16_t i = 0U; i < header->phnum; ++i) {
        const auto& ph = phdrs[i];
        if (ph.type == elf::kProgramTypeLoad && ph.memsz > 0ULL && dynamicVaddr >= ph.vaddr
            && dynamicVaddr + dynamicSize <= ph.vaddr + ph.memsz) {
            dynCovered = true;
            break;
        }
    }
    if (!dynCovered) {
        free(buffer);
        return -1;
    }

    // Reserve the object span through the kernel mmap cursor so the fixed
    // segment mappings cannot collide with the loader's own heap allocations.
    const uint64_t mapBase = pageDown(minVaddr);
    const uint64_t mapSpan = pageUp(maxVaddr) - mapBase;
    void* reservation = mmap(nullptr, static_cast<size_t>(mapSpan), PROT_READ | PROT_WRITE,
        MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (reservation == MAP_FAILED) {
        free(buffer);
        return -1;
    }
    const uint64_t reservationAddr = reinterpret_cast<uint64_t>(reservation);
    if (reservationAddr < mapBase) {
        (void)munmap(reservation, static_cast<size_t>(mapSpan));
        free(buffer);
        return -1;
    }
    const uint64_t bias = reservationAddr - mapBase;
    if (munmap(reservation, static_cast<size_t>(mapSpan)) != 0) {
        free(buffer);
        return -1;
    }
    for (uint16_t i = 0U; i < header->phnum; ++i) {
        const auto& ph = phdrs[i];
        if (ph.type != elf::kProgramTypeLoad || ph.memsz == 0ULL)
            continue;
        const uint64_t pageStart = pageDown(ph.vaddr);
        const uint64_t pageEnd = pageUp(ph.vaddr + ph.memsz);
        void* mapped = mmap(reinterpret_cast<void*>(bias + pageStart), static_cast<size_t>(pageEnd - pageStart),
            PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED, -1, 0);
        if (mapped == MAP_FAILED) {
            free(buffer);
            return -1;
        }
        memcpy(reinterpret_cast<void*>(bias + ph.vaddr), buffer + ph.offset, static_cast<size_t>(ph.filesz));
    }

    victorios::libc::loader::LoadedObjectInfo objInfo { };
    objInfo.phdrRuntime = bias + phInfo.phdrVaddr;
    objInfo.dynamicVaddr = dynamicVaddr;
    objInfo.dynamicSize = dynamicSize;
    objInfo.phnum = header->phnum;
    objInfo.isMain = false;
    const victorios::types::Span<const elf::Elf64ProgramHeader> objectPhdrs(phdrs, header->phnum);
    if (elf::TlsOps::parseTlsSegmentPhdrs(objectPhdrs, objInfo.tls) != elf::TlsError::Ok
        || (objInfo.tls.present && objInfo.tls.filesz > 0ULL
            && !isRangeInLoadedSegments(&objInfo, objInfo.tls.vaddr, objInfo.tls.filesz, false))) {
        free(buffer);
        return -1;
    }

    elf::DynamicInfo dyn { };
    if (!readDynamicInfo(bias, dynamicVaddr, dynamicSize, dyn)) {
        free(buffer);
        return -1;
    }
    uint32_t index = 0U;
    const uint64_t tlsId = elf::TlsOps::nextModuleId(g_tlsModuleCursor++);
    if (g_table.add(victorios::types::StringView(path), bias, dyn, tlsId, index) != elf::LinkMapError::Ok) {
        free(buffer);
        return -1;
    }
    objInfo.tableIndex = index;
    if (!fillSymbolView(&objInfo, bias, dyn, g_views[index])) {
        (void)g_table.remove(index);
        free(buffer);
        return -1;
    }
    if (addToGlobalScope)
        (void)g_scope.add(index);

    g_objects[g_objectCount] = objInfo;
    if (g_initialTlsDone && g_objects[g_objectCount].tls.present) {
        g_objects[g_objectCount].tlsIsStatic = false;
        g_objects[g_objectCount].tlsGeneration = ++g_tlsGeneration;
    }
    ++g_objectCount;
    free(buffer);

    if (!loadNeededFor(index))
        return -1;
    return static_cast<int32_t>(index);
}

/// @brief Load all remaining DT_NEEDED objects of loaded objects.
bool loadDependencies() noexcept
{
    if (g_objectCount == 0U)
        return false;
    return loadNeededFor(g_objects[0].tableIndex);
}

/// @brief Relocate every loaded object in dependency init order.
bool relocateAll() noexcept
{
    uint32_t order[elf::kLinkMapCapacity] = { };
    size_t count = 0U;
    if (elf::LoaderOps::computeInitOrder(g_table, order, elf::kLinkMapCapacity, count) != elf::LoaderError::Ok)
        return false;
    for (size_t i = 0U; i < count; ++i) {
        const auto& entry = g_table.entries[order[i]];
        const uint64_t base = entry.loadBias;
        auto* info = findObject(order[i]);
        if (info != nullptr && info->relocationsDone)
            continue;
        if (entry.dyn.relaTab != 0ULL && entry.dyn.relaSize != 0ULL
            && !relocateArray(base, entry.dyn.relaTab, entry.dyn.relaSize, order[i], entry))
            return false;
        if (entry.dyn.pltRelTab != 0ULL && entry.dyn.pltRelSize != 0ULL
            && !relocateArray(base, entry.dyn.pltRelTab, entry.dyn.pltRelSize, order[i], entry))
            return false;
        if (info != nullptr)
            info->relocationsDone = true;
    }
    return !g_resolveFailed;
}

/// @brief Restrict segment permissions to final Write-XOR-Execute (W^X) flags.
bool protectSegments() noexcept
{
    for (size_t i = 0U; i < g_objectCount; ++i) {
        auto& info = g_objects[i];
        if (info.segmentsProtected)
            continue;
        const auto& entry = g_table.entries[info.tableIndex];
        const uint64_t base = entry.loadBias;
        const auto* phdrs = reinterpret_cast<const elf::Elf64ProgramHeader*>(info.phdrRuntime);
        for (uint16_t j = 0U; j < info.phnum; ++j) {
            const auto& ph = phdrs[j];
            if (ph.type != elf::kProgramTypeLoad || ph.memsz == 0ULL)
                continue;
            const uint64_t pageStart = pageDown(ph.vaddr) + base;
            const uint64_t pageEnd = pageUp(ph.vaddr + ph.memsz) + base;
            int prot = PROT_READ;
            if ((ph.flags & elf::kSegmentFlagWrite) != 0U)
                prot |= PROT_WRITE;
            if ((ph.flags & elf::kSegmentFlagExec) != 0U)
                prot |= PROT_EXEC;
            if (mprotect(reinterpret_cast<void*>(pageStart), static_cast<size_t>(pageEnd - pageStart), prot) != 0)
                return false;
        }
        // Apply read-only protection to PT_GNU_RELRO after relocations finish.
        for (uint16_t j = 0U; j < info.phnum; ++j) {
            const auto& ph = phdrs[j];
            if (ph.type != elf::kProgramTypeGnuRelro || ph.memsz == 0ULL)
                continue;
            bool exactLoadMatch = false;
            for (uint16_t k = 0U; k < info.phnum; ++k) {
                const auto& lph = phdrs[k];
                if (lph.type == elf::kProgramTypeLoad && lph.vaddr == ph.vaddr
                    && lph.memsz == ph.memsz) {
                    exactLoadMatch = true;
                    break;
                }
            }
            uint64_t relroVaddrStart = 0ULL;
            uint64_t relroVaddrEnd = 0ULL;
            if (!victorios::sys::computeRelroProtectionBounds(
                    ph.vaddr, ph.memsz, exactLoadMatch, relroVaddrStart, relroVaddrEnd))
                return false;
            if (relroVaddrStart >= relroVaddrEnd)
                continue;
            const uint64_t relroLen = relroVaddrEnd - relroVaddrStart;
            if (!isRangeInLoadedSegments(&info, relroVaddrStart, relroLen, false))
                return false;
            if (victorios::libc::detail::syscallTransport().syscall3(
                    static_cast<uint64_t>(victorios::abi::SyscallNumber::VmProtect),
                    relroVaddrStart + base, relroLen,
                    static_cast<uint64_t>(PROT_READ) | victorios::sys::kVmProtSealRelro)
                != 0LL)
                return false;
        }
        info.segmentsProtected = true;
    }
    return true;
}

/// @brief Run dependency init arrays in computed init order.
bool runInitArrays() noexcept
{
    uint32_t order[elf::kLinkMapCapacity] = { };
    size_t count = 0U;
    if (elf::LoaderOps::computeInitOrder(g_table, order, elf::kLinkMapCapacity, count) != elf::LoaderError::Ok)
        return false;
    using InitFn = void (*)(void);
    for (size_t i = 0U; i < count; ++i) {
        const auto* info = findObject(order[i]);
        if (info == nullptr || info->isMain || info->initArraysDone)
            continue;
        const auto& entry = g_table.entries[order[i]];
        if (entry.dyn.initArray != 0ULL && entry.dyn.initArraySize != 0ULL) {
            const auto* fns = reinterpret_cast<InitFn*>(entry.loadBias + entry.dyn.initArray);
            const size_t fnCount = static_cast<size_t>(entry.dyn.initArraySize) / sizeof(InitFn);
            for (size_t j = 0U; j < fnCount; ++j) {
                if (fns[j] != nullptr)
                    fns[j]();
            }
        }
        auto* done = findObject(order[i]);
        if (done != nullptr)
            done->initArraysDone = true;
    }
    return true;
}

/// @brief Check whether the runtime linker state is active.
bool isActive() noexcept
{
    return g_objectCount != 0U;
}

/// @brief Copy the active loader state into a snapshot for handoff.
/// @param out Snapshot receiving the current loader state.
void exportState(LoaderSnapshot& out) noexcept
{
    out.table = g_table;
    out.scope = g_scope;
    for (size_t i = 0U; i < elf::kLinkMapCapacity; ++i) {
        out.views[i] = g_views[i];
        out.objects[i] = g_objects[i];
    }
    out.objectCount = g_objectCount;
    out.tlsModuleCursor = g_tlsModuleCursor;
    out.tlsGeneration = g_tlsGeneration;
    out.staticTlsLayout = g_staticTlsLayout;
    out.entryPoint = g_entryPoint;
    out.stackGuard = __stack_chk_guard;
    out.resolveFailed = g_resolveFailed;
    out.isSecure = g_isSecure;
}

/// @brief Replace the active loader state from a received snapshot.
/// @param in Snapshot with the loader state owned by the runtime linker.
void importState(const LoaderSnapshot& in) noexcept
{
    g_table = in.table;
    g_scope = in.scope;
    for (size_t i = 0U; i < elf::kLinkMapCapacity; ++i) {
        g_views[i] = in.views[i];
        g_objects[i] = in.objects[i];
    }
    g_objectCount = in.objectCount;
    g_tlsModuleCursor = in.tlsModuleCursor;
    g_tlsGeneration = in.tlsGeneration;
    g_staticTlsLayout = in.staticTlsLayout;
    g_initialTlsDone = true;
    g_entryPoint = in.entryPoint;
    g_resolveFailed = in.resolveFailed;
    g_isSecure = in.isSecure;
}

/// @brief Open one object handle for the `dlfcn` API.
/// @param path Object path or soname to load, or `nullptr` for the main object.
/// @param promoteGlobal Non-zero to expose the object in the global symbol scope.
/// @return Link map table index of the handle, or negative one on failure.
int32_t openObject(const char* path, bool promoteGlobal) noexcept
{
    if (!isActive())
        return -1;
    if (path == nullptr) {
        const uint32_t mainIndex = g_objects[0].tableIndex;
        if (g_table.retain(mainIndex) != elf::LinkMapError::Ok)
            return -1;
        return static_cast<int32_t>(mainIndex);
    }
    const int32_t existing = g_table.find(victorios::types::StringView(path));
    if (existing >= 0) {
        if (g_table.retain(static_cast<uint32_t>(existing)) != elf::LinkMapError::Ok)
            return -1;
        if (promoteGlobal && !g_scope.contains(static_cast<uint32_t>(existing)))
            (void)g_scope.add(static_cast<uint32_t>(existing));
        return existing;
    }
    const int32_t index = loadObject(path, promoteGlobal);
    if (index < 0)
        return -1;
    if (!relocateAll() || !protectSegments() || !runInitArrays())
        return -1;
    return index;
}

/// @brief Look up one symbol for a handle or across all loaded objects.
/// @param tableIndex Handle table index, or negative one for a global search.
/// @param name Exact symbol name to resolve.
/// @param outAddress Receives the resolved symbol address on a match.
/// @return LoaderError::Ok on a match, or the failure reason.
victorios::elf::LoaderError lookupSymbol(int32_t tableIndex, const char* name, uint64_t& outAddress) noexcept
{
    if (!isActive() || name == nullptr)
        return elf::LoaderError::SymbolNotFound;
    const victorios::types::StringView symName(name);
    const auto* info = tableIndex >= 0 ? findObject(static_cast<uint32_t>(tableIndex)) : nullptr;
    if (tableIndex < 0 || (info != nullptr && info->isMain)) {
        for (size_t i = 0U; i < g_scope.count; ++i) {
            const uint32_t idx = g_scope.indices[i];
            if (elf::LoaderOps::resolveSymbol(&g_views[idx], 1U, symName, outAddress) == elf::LoaderError::Ok)
                return elf::LoaderError::Ok;
        }
        return elf::LoaderError::SymbolNotFound;
    }
    return elf::LoaderOps::resolveSymbolScoped(g_views, g_table, static_cast<uint32_t>(tableIndex), symName,
        outAddress);
}

/// @brief Release one object handle and unload the object when unreferenced.
/// @param tableIndex Handle table index to release.
/// @return True when the release succeeded.
bool closeObject(int32_t tableIndex) noexcept
{
    if (!isActive() || tableIndex < 0 || static_cast<uint32_t>(tableIndex) >= elf::kLinkMapCapacity)
        return false;
    const uint32_t index = static_cast<uint32_t>(tableIndex);
    const auto* info = findObject(index);
    if (info == nullptr)
        return false;
    if (info->isMain)
        return true;
    bool unload = false;
    if (g_table.release(index, unload) != elf::LinkMapError::Ok)
        return false;
    if (!unload)
        return true;
    return unloadObject(index);
}

/// @brief Read the thread-local storage segment info of one loaded object.
/// @param tableIndex Link map table index of the object.
/// @param out Receives the parsed segment info on success.
/// @return True when the object exists and parsing succeeded.
bool tlsModuleInfo(int32_t tableIndex, victorios::elf::TlsSegmentInfo& out) noexcept
{
    if (!isActive() || tableIndex < 0 || static_cast<uint32_t>(tableIndex) >= elf::kLinkMapCapacity)
        return false;
    const auto* info = findObject(static_cast<uint32_t>(tableIndex));
    if (info == nullptr)
        return false;
    out = info->tls;
    return true;
}

/// @brief Transfer control to the main entry point with the original stack.
/// @note Does not return on success.
void transferToEntry() noexcept
{
    loaderTransfer(g_entryPoint, victorios::libc::detail::initialStack());
    __builtin_unreachable();
}

} // namespace victorios::libc::loader

namespace {

/// @brief Report a fatal loader error on standard error and exit with status 127.
[[noreturn]] void loaderFail() noexcept
{
    static const char message[] = "ld-victorios: dynamic load failed\n";
    (void)write(2, message, sizeof(message) - 1U);
    exit(127);
}

} // namespace

/// @brief Compute initial Variant 2 static `TLS` layout and switch main `TCB` onto it.
/// @return True when layout computation and `TCB` allocation succeeded.
bool setupInitialTls() noexcept
{
    if (g_objectCount == 0U || g_objectCount > elf::kLinkMapCapacity)
        return false;
    elf::TlsSegmentInfo mods[elf::kLinkMapCapacity] { };
    uint64_t biases[elf::kLinkMapCapacity] { };
    for (size_t i = 0U; i < g_objectCount; ++i) {
        mods[i] = g_objects[i].tls;
        biases[i] = g_table.entries[g_objects[i].tableIndex].loadBias;
    }
    if (elf::TlsOps::computeStaticLayout(victorios::types::Span<const elf::TlsSegmentInfo>(mods, g_objectCount),
            g_staticTlsLayout)
        != elf::TlsError::Ok)
        return false;
    for (size_t i = 0U; i < g_objectCount; ++i) {
        g_objects[i].tlsStaticOffset = g_staticTlsLayout.moduleOffsets[i];
        g_objects[i].tlsIsStatic = g_objects[i].tls.present;
        g_objects[i].tlsGeneration = 1ULL;
    }
    auto* newTcb = victorios::libc::detail::allocateTlsTcbBlock(mods, g_staticTlsLayout.moduleOffsets, biases,
        g_objectCount, g_staticTlsLayout.totalSize, g_staticTlsLayout.maxAlign);
    if (newTcb == nullptr)
        return false;
    const auto& oldTcb = victorios::libc::detail::mainTcb();
    newTcb->tid = oldTcb.tid;
    newTcb->tidReady = oldTcb.tidReady;
    newTcb->stackGuard = oldTcb.stackGuard;
    (void)victorios::libc::detail::ipcClient().setFsBase(newTcb);
    g_initialTlsDone = true;
    return true;
}

/// @brief Process entry invoked by the loader `_start` assembly stub.
extern "C" __attribute__((no_stack_protector)) void loaderStart(uintptr_t* entryStack) noexcept
{
    if (!victorios::libc::loader::initialize(entryStack))
        loaderFail();
    if (!victorios::libc::loader::loadDependencies())
        loaderFail();
    if (!setupInitialTls())
        loaderFail();
    if (!victorios::libc::loader::relocateAll())
        loaderFail();
    if (!victorios::libc::loader::protectSegments())
        loaderFail();
    // Hand the active loader state to `libc.so` so later `dlfcn` calls share it.
    uint64_t adoptAddress = 0ULL;
    if (elf::LoaderOps::resolveSymbol(g_views, elf::kLinkMapCapacity,
            victorios::types::StringView("__victorios_libc_loader_adopt"), adoptAddress)
        == elf::LoaderError::Ok) {
        victorios::libc::loader::LoaderSnapshot snapshot { };
        victorios::libc::loader::exportState(snapshot);
        using AdoptFn = void (*)(const victorios::libc::loader::LoaderSnapshot*);
        reinterpret_cast<AdoptFn>(adoptAddress)(&snapshot);
    }
    if (!victorios::libc::loader::runInitArrays())
        loaderFail();
    victorios::libc::loader::transferToEntry();
}

/// @brief Allocate a `ThreadControlBlock` with the active dynamic process static `TLS` layout.
extern "C" victorios::libc::ThreadControlBlock* __victorios_loader_allocate_tcb(void)
{
    if (!victorios::libc::loader::isActive() || !g_initialTlsDone)
        return nullptr;
    while (__atomic_exchange_n(&g_tlsLock, 1, __ATOMIC_ACQUIRE) != 0) {
    }
    elf::TlsSegmentInfo mods[elf::kLinkMapCapacity] { };
    uint64_t offsets[elf::kLinkMapCapacity] { };
    uint64_t biases[elf::kLinkMapCapacity] { };
    size_t count = 0U;
    for (size_t i = 0U; i < g_objectCount; ++i) {
        if (!g_objects[i].tlsIsStatic)
            continue;
        mods[count] = g_objects[i].tls;
        offsets[count] = g_objects[i].tlsStaticOffset;
        biases[count] = g_table.entries[g_objects[i].tableIndex].loadBias;
        ++count;
    }
    const uint64_t totalSize = g_staticTlsLayout.totalSize;
    const uint64_t maxAlign = g_staticTlsLayout.maxAlign;
    __atomic_store_n(&g_tlsLock, 0, __ATOMIC_RELEASE);

    return victorios::libc::detail::allocateTlsTcbBlock(mods, offsets, biases, count, totalSize, maxAlign);
}

/// @brief Resolve a general-dynamic `TLS` variable address for the calling thread.
/// @param rawTi Pointer to `{ moduleId, offset }` `tls_index` pair.
/// @return Address of the thread-local variable, or `nullptr` on failure.
extern "C" void* __tls_get_addr(void* rawTi)
{
    struct TlsIndex {
        uint64_t moduleId;
        uint64_t offset;
    };
    const auto* ti = static_cast<const TlsIndex*>(rawTi);
    if (ti == nullptr)
        return nullptr;

    victorios::libc::ThreadControlBlock* tcb = nullptr;
    asm volatile("mov %%fs:0, %0" : "=r"(tcb));
    if (tcb == nullptr)
        return nullptr;

    while (__atomic_exchange_n(&g_tlsLock, 1, __ATOMIC_ACQUIRE) != 0) {
    }
    uint64_t loadBias = 0ULL;
    const auto* info = findObjectByTlsModule(ti->moduleId, loadBias);
    const bool found = info != nullptr;
    const bool isStatic = found ? info->tlsIsStatic : false;
    const uint64_t staticOffset = found ? info->tlsStaticOffset : 0ULL;
    const elf::TlsSegmentInfo tlsSeg = found ? info->tls : elf::TlsSegmentInfo { };
    const uint64_t gen = found ? info->tlsGeneration : 0ULL;
    __atomic_store_n(&g_tlsLock, 0, __ATOMIC_RELEASE);

    if (!found)
        return nullptr;
    if (isStatic)
        return reinterpret_cast<uint8_t*>(tcb) - staticOffset + ti->offset;

    if (ti->moduleId >= tcb->dtvCapacity) {
        const size_t newCap = static_cast<size_t>(ti->moduleId) + 8U;
        auto* newDtv = static_cast<elf::DtvEntry*>(calloc(newCap, sizeof(elf::DtvEntry)));
        if (newDtv == nullptr)
            return nullptr;
        auto* oldDtv = static_cast<elf::DtvEntry*>(tcb->dtv);
        if (oldDtv != nullptr) {
            for (size_t i = 0U; i < tcb->dtvCapacity; ++i)
                newDtv[i] = oldDtv[i];
            free(oldDtv);
        }
        tcb->dtv = newDtv;
        tcb->dtvCapacity = newCap;
    }

    auto* dtv = static_cast<elf::DtvEntry*>(tcb->dtv);
    auto& slot = dtv[ti->moduleId];
    if (slot.pointer == 0ULL || slot.generation != gen) {
        if (slot.pointer != 0ULL) {
            free(reinterpret_cast<void*>(slot.pointer));
            slot.pointer = 0ULL;
        }
        size_t align = tlsSeg.align > 1ULL ? static_cast<size_t>(tlsSeg.align) : 16U;
        if (align < sizeof(void*))
            align = sizeof(void*);
        const size_t memsz = tlsSeg.memsz > 0ULL ? static_cast<size_t>(tlsSeg.memsz) : 1U;
        auto* blk = static_cast<uint8_t*>(aligned_alloc(align, memsz));
        if (blk == nullptr)
            return nullptr;
        const auto* src = reinterpret_cast<const uint8_t*>(loadBias + tlsSeg.vaddr);
        for (size_t b = 0U; b < tlsSeg.filesz; ++b)
            blk[b] = src[b];
        for (size_t b = tlsSeg.filesz; b < memsz; ++b)
            blk[b] = 0U;
        slot.pointer = reinterpret_cast<uint64_t>(blk);
        slot.generation = gen;
    }
    return reinterpret_cast<uint8_t*>(slot.pointer) + ti->offset;
}
