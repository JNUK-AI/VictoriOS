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

/// @brief Global stack-protector canary initialised from `AT_RANDOM` at startup.
extern "C" uint64_t __stack_chk_guard;

namespace {

namespace elf = victorios::elf;
namespace mm  = victorios::mm;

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
elf::TlsStaticLayout g_staticTlsLayout {};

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

/// @brief Read one little-endian 32-bit word from memory. @param bytes Input. @param offset Input. @return Result.
/// @satisfies VICTORIOS-ELF-001-11
uint32_t readU32(const uint8_t* bytes, size_t offset) noexcept
{
    uint32_t value = 0U;
    for (size_t i = 0U; i < 4U; ++i)
        value |= static_cast<uint32_t>(bytes[offset + i]) << (i * 8U);
    return value;
}

} // namespace

namespace victorios::libc::loader {

/// @brief Find retained load metadata by link map table index. @satisfies VICTORIOS-ELF-001-11
LoadedObjectInfo* findObject(uint32_t tableIndex) noexcept
{
    for (size_t i = 0U; i < g_objectCount; ++i) {
        if (g_objects[i].tableIndex == tableIndex)
            return &g_objects[i];
    }
    return nullptr;
}

namespace elf = victorios::elf;
namespace mm  = victorios::mm;

/// @brief Check whether initial static thread-local storage layout is active. @return Result. @satisfies
/// VICTORIOS-ELF-001-11
bool initialTlsDoneFlag() noexcept
{
    return g_initialTlsDone;
}

/// @brief Check whether auxiliary vector enforces secure library loading. @return Result. @satisfies
/// VICTORIOS-ELF-001-11
bool isSecureMode() noexcept
{
    return g_isSecure;
}
/// @brief Access the link map registry of all loaded objects. @return Result. @satisfies VICTORIOS-ELF-001-11
elf::LinkMapTable& linkMapTable() noexcept
{
    return g_table;
}
/// @brief Access the global symbol scope of all loaded objects. @return Result. @satisfies VICTORIOS-ELF-001-11
elf::GlobalScope& globalScope() noexcept
{
    return g_scope;
}
/// @brief Access the symbol lookup views indexed by link map slot. @return Result. @satisfies VICTORIOS-ELF-001-11
elf::ObjectSymbolView* objectViews() noexcept
{
    return g_views;
}
/// @brief Access the retained load metadata array. @return Result. @satisfies VICTORIOS-ELF-001-11
LoadedObjectInfo* loadedObjects() noexcept
{
    return g_objects;
}
/// @brief Access the retained load metadata count. @return Result. @satisfies VICTORIOS-ELF-001-11
size_t& loadedObjectCount() noexcept
{
    return g_objectCount;
}
/// @brief Access the dynamic thread vector module identifier cursor. @return Result. @satisfies VICTORIOS-ELF-001-11
uint64_t& tlsModuleCursor() noexcept
{
    return g_tlsModuleCursor;
}
/// @brief Access the dynamic thread vector generation counter. @return Result. @satisfies VICTORIOS-ELF-001-19
uint64_t& tlsGenerationCounter() noexcept
{
    return g_tlsGeneration;
}
/// @brief Access the relocation failure flag. @return Result. @satisfies VICTORIOS-ELF-001-19
bool& resolveFailedFlag() noexcept
{
    return g_resolveFailed;
}

/// @brief Copy a null-terminated string into a bounded destination. @satisfies VICTORIOS-ELF-001-19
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

/// @brief Join a directory prefix and object name into a bounded destination. @satisfies VICTORIOS-ELF-001-19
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

/// @brief Check whether a path already contains a slash. @satisfies VICTORIOS-ELF-001-19
bool hasSlash(const char* path) noexcept
{
    for (const char* p = path; *p != '\0'; ++p) {
        if (*p == '/')
            return true;
    }
    return false;
}

/// @brief Check whether `path` begins with `prefix`. @param path Input. @param prefix Input. @return Result. @satisfies
/// VICTORIOS-ELF-001-19
bool startsWith(const char* path, const char* prefix) noexcept
{
    size_t i = 0U;
    for (; prefix[i] != '\0'; ++i) {
        if (path[i] != prefix[i])
            return false;
    }
    return true;
}

/// @brief Check whether `path` is an allowed absolute library path under `AT_SECURE`. @satisfies VICTORIOS-ELF-001-19
bool isTrustedSecureLibraryPath(const char* path) noexcept
{
    if (!startsWith(path, "/lib/") && !startsWith(path, "/usr/lib/"))
        return false;
    for (size_t i = 0U; path[i] != '\0'; ++i) {
        if (path[i] == '.' && path[i + 1U] == '.' && (i == 0U || path[i - 1U] == '/')
            && (path[i + 2U] == '/' || path[i + 2U] == '\0')) {
            return false;
        }
    }
    return true;
}

/// @brief Parse the dynamic section of one loaded object from its loaded memory. @satisfies VICTORIOS-ELF-001-19
bool readDynamicInfo(uint64_t bias, uint64_t dynamicVaddr, uint64_t dynamicSize, elf::DynamicInfo& out) noexcept
{
    if (dynamicVaddr == 0ULL || dynamicSize < sizeof(elf::Elf64DynamicEntry))
        return false;
    const auto* bytes = __builtin_bit_cast(const uint8_t*, static_cast<uintptr_t>(bias + dynamicVaddr));
    const victorios::types::Span<const uint8_t> span(bytes, static_cast<size_t>(dynamicSize));
    return elf::DynamicSectionParser::parse(span, out) == elf::DynamicError::Ok;
}

/// @brief Test whether one `PT_LOAD` program header covers `[vaddr, end)`. @satisfies VICTORIOS-ELF-001-19
bool segmentCoversRange(const elf::Elf64ProgramHeader& ph, uint64_t vaddr, uint64_t end, bool requireWritable) noexcept
{
    if (ph.type != elf::kProgramTypeLoad || ph.memsz == 0ULL || ph.vaddr > UINT64_MAX - ph.memsz)
        return false;
    if (requireWritable && (ph.flags & elf::kSegmentFlagWrite) == 0U)
        return false;
    return vaddr >= ph.vaddr && end <= ph.vaddr + ph.memsz;
}

/// @brief Verify `[vaddr, vaddr + len)` lies inside one `PT_LOAD` segment of `info`. @satisfies VICTORIOS-ELF-001-19
bool isRangeInLoadedSegments(
    const victorios::libc::loader::LoadedObjectInfo* info, uint64_t vaddr, uint64_t len, bool requireWritable) noexcept
{
    if (info == nullptr || info->phdrRuntime == 0ULL || info->phnum == 0U || vaddr > UINT64_MAX - len)
        return false;
    const uint64_t end = vaddr + len;
    const auto* phdrs  = __builtin_bit_cast(const elf::Elf64ProgramHeader*, static_cast<uintptr_t>(info->phdrRuntime));
    for (uint16_t i = 0U; i < info->phnum; ++i) {
        if (segmentCoversRange(phdrs[i], vaddr, end, requireWritable))
            return true;
    }
    return false;
}

/// @brief Validate init/fini array and string table bounds for `fillSymbolView`. @param info Input. @param dyn Input.
/// @return Result. @satisfies VICTORIOS-ELF-001-20
bool validateDynamicTableBounds(
    const victorios::libc::loader::LoadedObjectInfo* info, const elf::DynamicInfo& dyn) noexcept
{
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
        return dyn.strSize != 0ULL && dyn.strSize <= kStrTabSpanMax
            && isRangeInLoadedSegments(info, dyn.strTab, dyn.strSize, false);
    }
    return dyn.neededCount == 0U;
}

/// @brief Fill one object symbol view after verifying dynamic table bounds inside `PT_LOAD`. @satisfies
/// VICTORIOS-ELF-001-20
bool fillSymbolView(const victorios::libc::loader::LoadedObjectInfo* info, uint64_t bias, const elf::DynamicInfo& dyn,
    elf::ObjectSymbolView& out) noexcept
{
    out          = elf::ObjectSymbolView {};
    out.loadBias = bias;
    if (info == nullptr || !validateDynamicTableBounds(info, dyn))
        return false;
    if (dyn.hashTab == 0ULL || dyn.strTab == 0ULL || dyn.symTab == 0ULL)
        return true;
    if (!isRangeInLoadedSegments(info, dyn.hashTab, 8ULL, false))
        return false;
    const auto* hashPtr        = __builtin_bit_cast(const uint8_t*, static_cast<uintptr_t>(bias + dyn.hashTab));
    const uint32_t bucketCount = readU32(hashPtr, 0U);
    const uint32_t chainCount  = readU32(hashPtr, 4U);
    if (bucketCount == 0U || chainCount == 0U)
        return true;
    const uint64_t hashTotal
        = 8ULL + static_cast<uint64_t>(bucketCount) * 4ULL + static_cast<uint64_t>(chainCount) * 4ULL;
    const uint64_t symTotal = static_cast<uint64_t>(chainCount) * sizeof(elf::Elf64Symbol);
    if (!isRangeInLoadedSegments(info, dyn.hashTab, hashTotal, false)
        || !isRangeInLoadedSegments(info, dyn.symTab, symTotal, false))
        return false;
    out.hashBytes = victorios::types::Span<const uint8_t>(hashPtr, static_cast<size_t>(hashTotal));
    out.strTab    = victorios::types::Span<const uint8_t>(
        __builtin_bit_cast(const uint8_t*, static_cast<uintptr_t>(bias + dyn.strTab)),
        static_cast<size_t>(dyn.strSize));
    out.symTab = victorios::types::Span<const uint8_t>(
        __builtin_bit_cast(const uint8_t*, static_cast<uintptr_t>(bias + dyn.symTab)), static_cast<size_t>(symTotal));
    out.gnuHash = false;
    return true;
}

/// @brief Resolve `name` across loaded objects and return its address, owner table index, and raw symbol value.
/// @satisfies VICTORIOS-ELF-001-20
bool resolveSymbolWithOwner(
    const char* name, uint64_t& outAddress, uint32_t& outTableIndex, uint64_t& outSymValue) noexcept
{
    const victorios::types::StringView symName(name);
    for (size_t i = 0U; i < g_scope.count; ++i) {
        const uint32_t idx = g_scope.indices[i];
        uint64_t addr      = 0ULL;
        if (elf::LoaderOps::resolveSymbol(&g_views[idx], 1U, symName, addr) == elf::LoaderError::Ok) {
            outTableIndex = idx;
            outAddress    = addr;
            outSymValue   = addr - g_views[idx].loadBias;
            return true;
        }
    }
    for (uint32_t idx = 0U; idx < elf::kLinkMapCapacity; ++idx) {
        if (!g_table.entries[idx].used)
            continue;
        uint64_t addr = 0ULL;
        if (elf::LoaderOps::resolveSymbol(&g_views[idx], 1U, symName, addr) == elf::LoaderError::Ok) {
            outTableIndex = idx;
            outAddress    = addr;
            outSymValue   = addr - g_views[idx].loadBias;
            return true;
        }
    }
    return false;
}

/// @brief Find loaded object metadata by its `DTV` module identifier. @param moduleId Input. @param outLoadBias Input.
/// @return Result. @satisfies VICTORIOS-ELF-001-20
const victorios::libc::loader::LoadedObjectInfo* findObjectByTlsModule(
    uint64_t moduleId, uint64_t& outLoadBias) noexcept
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

/// @brief Scan program headers to extract `PT_PHDR`, `PT_DYNAMIC`, and `PT_LOAD` bounds. @satisfies
/// VICTORIOS-ELF-001-20
bool scanObjectPhdrs(const elf::Elf64ProgramHeader* phdrs, size_t phnum, bool enforceWx, ScannedPhdrs& out) noexcept
{
    for (size_t i = 0U; i < phnum; ++i) {
        const auto& ph = phdrs[i];
        if (ph.type == elf::kProgramTypePhdr)
            out.linkPhdr = ph.vaddr;
        if (ph.type == elf::kProgramTypeDynamic) {
            out.dynamicVaddr = ph.vaddr;
            out.dynamicSize  = ph.memsz;
        }
        if (ph.type != elf::kProgramTypeLoad)
            continue;
        if (enforceWx && (ph.flags & elf::kSegmentFlagWrite) != 0U && (ph.flags & elf::kSegmentFlagExec) != 0U)
            return false;
        if (ph.vaddr > UINT64_MAX - ph.memsz || ph.vaddr + ph.memsz > UINT64_MAX - 0xFFFULL)
            return false;
        const uint64_t start = pageDown(ph.vaddr);
        const uint64_t end   = pageUp(ph.vaddr + ph.memsz);
        if (start < out.minVaddr)
            out.minVaddr = start;
        if (end > out.maxVaddr)
            out.maxVaddr = end;
    }
    return true;
}

/// @brief Grow a thread's `DTV` table to cover `moduleId`. @param tcb Input. @param moduleId Input. @return Result.
/// @satisfies VICTORIOS-ELF-001-20
bool ensureDtvCapacity(victorios::libc::ThreadControlBlock* tcb, uint64_t moduleId) noexcept
{
    if (moduleId < tcb->dtvCapacity)
        return true;
    const size_t newCap = static_cast<size_t>(moduleId) + 8U;
    // misra-cpp23-exempt: MISRA-M23-004 (std-byteswap-unreachable) - POSIX C library implementation
    auto* newDtv = static_cast<elf::DtvEntry*>(calloc(newCap, sizeof(elf::DtvEntry)));
    if (newDtv == nullptr)
        return false;
    auto* oldDtv = static_cast<elf::DtvEntry*>(tcb->dtv);
    if (oldDtv != nullptr) {
        for (size_t i = 0U; i < tcb->dtvCapacity; ++i)
            newDtv[i] = oldDtv[i];
        // misra-cpp23-exempt: MISRA-M23-004 (std-byteswap-unreachable) - POSIX C library implementation
        free(oldDtv);
    }
    tcb->dtv         = newDtv;
    tcb->dtvCapacity = newCap;
    return true;
}

/// @brief Allocate and initialise a dynamic `TLS` block for one `DTV` slot. @param slot Input. @param tlsSeg Input.
/// @param loadBias Input. @param gen Input. @return Result. @satisfies VICTORIOS-ELF-001-20
bool allocateDtvSlotBlock(
    elf::DtvEntry& slot, const elf::TlsSegmentInfo& tlsSeg, uint64_t loadBias, uint64_t gen) noexcept
{
    if (slot.pointer != 0ULL) {
        // misra-cpp23-exempt: MISRA-M23-004 (std-byteswap-unreachable) - POSIX C library implementation
        free(__builtin_bit_cast(void*, static_cast<uintptr_t>(slot.pointer)));
        slot.pointer = 0ULL;
    }
    size_t align = tlsSeg.align > 1ULL ? static_cast<size_t>(tlsSeg.align) : 16U;
    if (align < sizeof(void*))
        align = sizeof(void*);
    const size_t memsz = tlsSeg.memsz > 0ULL ? static_cast<size_t>(tlsSeg.memsz) : 1U;
    auto* blk          = static_cast<uint8_t*>(aligned_alloc(align, memsz));
    if (blk == nullptr)
        return false;
    const auto* src = __builtin_bit_cast(const uint8_t*, static_cast<uintptr_t>(loadBias + tlsSeg.vaddr));
    for (size_t b = 0U; b < tlsSeg.filesz; ++b)
        blk[b] = src[b];
    for (size_t b = tlsSeg.filesz; b < memsz; ++b)
        blk[b] = 0U;
    slot.pointer    = __builtin_bit_cast(uint64_t, blk);
    slot.generation = gen;
    return true;
}

/// @brief Parse and validate `AT_PHDR`, `AT_ENTRY`, `AT_PHNUM`, and `AT_SECURE` from `auxv`. @param atPhdr Input.
/// @param atEntry Input. @param atPhnum Input. @return Result. @satisfies VICTORIOS-ELF-001-20
bool parseMainAuxv(uint64_t& atPhdr, uint64_t& atEntry, uint64_t& atPhnum) noexcept
{
    const auto& info = victorios::libc::detail::startupInfo();
    if (!info.findAuxv(elf::kAtPhdr, atPhdr) || !info.findAuxv(elf::kAtEntry, atEntry)
        || !info.findAuxv(elf::kAtPhnum, atPhnum) || atPhnum == 0ULL || atPhnum > 128ULL)
        return false;
    uint64_t atSecure        = 0ULL;
    g_isSecure               = info.findAuxv(elf::kAtSecure, atSecure) && atSecure != 0ULL;
    const uint64_t phdrBytes = atPhnum * sizeof(elf::Elf64ProgramHeader);
    return atPhdr >= elf::kPageSize && atPhdr <= mm::kUserCanonicalLimit - phdrBytes
        && (atPhdr % alignof(elf::Elf64ProgramHeader)) == 0ULL;
}

/// @brief Validate and register the main executable object from its program headers. @param phdrs Input. @param phnum
/// Input. @param atPhdr Input. @param scan Input. @return Result. @satisfies VICTORIOS-ELF-001-20
bool registerMainObject(
    const elf::Elf64ProgramHeader* phdrs, size_t phnum, uint64_t atPhdr, const ScannedPhdrs& scan) noexcept
{
    const uint64_t mainBias  = atPhdr - scan.linkPhdr;
    const uint64_t phdrBytes = phnum * sizeof(elf::Elf64ProgramHeader);
    victorios::libc::loader::LoadedObjectInfo mainInfo {};
    mainInfo.phdrRuntime  = atPhdr;
    mainInfo.dynamicVaddr = scan.dynamicVaddr;
    mainInfo.dynamicSize  = scan.dynamicSize;
    mainInfo.phnum        = static_cast<uint16_t>(phnum);
    mainInfo.isMain       = true;
    if (!isRangeInLoadedSegments(&mainInfo, scan.linkPhdr, phdrBytes, false)
        || !isRangeInLoadedSegments(&mainInfo, scan.dynamicVaddr, scan.dynamicSize, false))
        return false;

    const victorios::types::Span<const elf::Elf64ProgramHeader> mainPhdrs(phdrs, phnum);
    if (elf::TlsOps::parseTlsSegmentPhdrs(mainPhdrs, mainInfo.tls) != elf::TlsError::Ok)
        return false;
    if (mainInfo.tls.present && mainInfo.tls.filesz > 0ULL
        && !isRangeInLoadedSegments(&mainInfo, mainInfo.tls.vaddr, mainInfo.tls.filesz, false))
        return false;

    elf::DynamicInfo dyn {};
    if (!readDynamicInfo(mainBias, scan.dynamicVaddr, scan.dynamicSize, dyn))
        return false;

    const auto& info     = victorios::libc::detail::startupInfo();
    const char* mainName = info.argc > 0 && info.argv != nullptr ? info.argv[0] : "main";
    uint32_t mainIndex   = 0U;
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
    ++objectAddsCounter();
    return true;
}

/// @brief Initialise loader state and register the main executable object. @satisfies VICTORIOS-ELF-001-20
__attribute__((no_stack_protector)) bool initialize(uintptr_t* entryStack) noexcept
{
    victorios::libc::detail::earlyInit(entryStack);
    uint64_t atPhdr  = 0ULL;
    uint64_t atEntry = 0ULL;
    uint64_t atPhnum = 0ULL;
    if (!parseMainAuxv(atPhdr, atEntry, atPhnum))
        return false;
    g_entryPoint = atEntry;

    const auto* phdrs = __builtin_bit_cast(const elf::Elf64ProgramHeader*, static_cast<uintptr_t>(atPhdr));
    ScannedPhdrs scan {};
    if (!scanObjectPhdrs(phdrs, static_cast<size_t>(atPhnum), false, scan) || scan.linkPhdr == 0ULL
        || scan.linkPhdr > atPhdr || scan.dynamicVaddr == 0ULL || scan.minVaddr == UINT64_MAX)
        return false;
    return registerMainObject(phdrs, static_cast<size_t>(atPhnum), atPhdr, scan);
}

/// @brief Load all remaining DT_NEEDED objects of loaded objects. @satisfies VICTORIOS-ELF-001-21
bool loadDependencies() noexcept
{
    if (g_objectCount == 0U)
        return false;
    return loadNeededFor(g_objects[0].tableIndex);
}

/// @brief Restrict segment permissions to final Write-XOR-Execute (W^X) flags. @satisfies VICTORIOS-ELF-001-21
bool protectSegments() noexcept
{
    for (size_t i = 0U; i < g_objectCount; ++i) {
        auto& info = g_objects[i];
        if (info.segmentsProtected)
            continue;
        const uint64_t base = g_table.entries[info.tableIndex].loadBias;
        const auto* phdrs
            = __builtin_bit_cast(const elf::Elf64ProgramHeader*, static_cast<uintptr_t>(info.phdrRuntime));
        if (!protectObjectLoadSegments(phdrs, info.phnum, base) || !protectObjectRelro(info, phdrs, base))
            return false;
        info.segmentsProtected = true;
    }
    return true;
}

/// @brief Run dependency init arrays in computed init order. @satisfies VICTORIOS-ELF-001-21
bool runInitArrays() noexcept
{
    uint32_t order[elf::kLinkMapCapacity] = {};
    size_t count                          = 0U;
    if (elf::LoaderOps::computeInitOrder(g_table, order, elf::kLinkMapCapacity, count) != elf::LoaderError::Ok)
        return false;
    using InitFn = void (*)(void);
    for (size_t i = 0U; i < count; ++i) {
        const auto* info = findObject(order[i]);
        if (info == nullptr || info->isMain || info->initArraysDone)
            continue;
        const auto& entry = g_table.entries[order[i]];
        if (entry.dyn.initArray != 0ULL && entry.dyn.initArraySize != 0ULL) {
            const auto* fns = __builtin_bit_cast(InitFn*, static_cast<uintptr_t>(entry.loadBias + entry.dyn.initArray));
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

/// @brief Check whether the runtime linker state is active. @satisfies VICTORIOS-ELF-001-21
bool isActive() noexcept
{
    return g_objectCount != 0U;
}

/// @brief Copy the active loader state into a snapshot for handoff. @satisfies VICTORIOS-ELF-001-21
void exportState(LoaderSnapshot& out) noexcept
{
    out.table = g_table;
    out.scope = g_scope;
    for (size_t i = 0U; i < elf::kLinkMapCapacity; ++i) {
        out.views[i]   = g_views[i];
        out.objects[i] = g_objects[i];
    }
    out.objectCount     = g_objectCount;
    out.tlsModuleCursor = g_tlsModuleCursor;
    out.tlsGeneration   = g_tlsGeneration;
    out.staticTlsLayout = g_staticTlsLayout;
    out.entryPoint      = g_entryPoint;
    out.objectAdds      = objectAddsCounter();
    out.objectSubs      = objectSubsCounter();
    out.stackGuard      = __stack_chk_guard;
    out.resolveFailed   = g_resolveFailed;
    out.isSecure        = g_isSecure;
}

/// @brief Replace the active loader state from a received snapshot. @satisfies VICTORIOS-ELF-001-21
void importState(const LoaderSnapshot& in) noexcept
{
    g_table = in.table;
    g_scope = in.scope;
    for (size_t i = 0U; i < elf::kLinkMapCapacity; ++i) {
        g_views[i]   = in.views[i];
        g_objects[i] = in.objects[i];
    }
    g_objectCount       = in.objectCount;
    g_tlsModuleCursor   = in.tlsModuleCursor;
    g_tlsGeneration     = in.tlsGeneration;
    g_staticTlsLayout   = in.staticTlsLayout;
    g_initialTlsDone    = true;
    g_entryPoint        = in.entryPoint;
    objectAddsCounter() = in.objectAdds;
    objectSubsCounter() = in.objectSubs;
    g_resolveFailed     = in.resolveFailed;
    g_isSecure          = in.isSecure;
}

/// @brief Read the thread-local storage segment info of one loaded object. @satisfies VICTORIOS-ELF-001-21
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

/// @brief Transfer control to the main entry point with the original stack. @satisfies VICTORIOS-ELF-001-21
void transferToEntry() noexcept
{
    loaderTransfer(g_entryPoint, victorios::libc::detail::initialStack());
    __builtin_unreachable();
}

} // namespace victorios::libc::loader

namespace {

/// @brief Report a fatal loader error on standard error and exit with status 127. @satisfies VICTORIOS-ELF-001-21
[[noreturn]] void loaderFail() noexcept
{
    static const char message[] = "ld-victorios: dynamic load failed\n";
    (void)write(2, message, sizeof(message) - 1U);
    exit(127);
}

} // namespace

/// @brief Compute initial Variant 2 static `TLS` layout and switch main `TCB` onto it. @satisfies VICTORIOS-ELF-001-21
bool setupInitialTls() noexcept
{
    if (g_objectCount == 0U || g_objectCount > elf::kLinkMapCapacity)
        return false;
    elf::TlsSegmentInfo mods[elf::kLinkMapCapacity] {};
    uint64_t biases[elf::kLinkMapCapacity] {};
    for (size_t i = 0U; i < g_objectCount; ++i) {
        mods[i]   = g_objects[i].tls;
        biases[i] = g_table.entries[g_objects[i].tableIndex].loadBias;
    }
    if (elf::TlsOps::computeStaticLayout(
            victorios::types::Span<const elf::TlsSegmentInfo>(mods, g_objectCount), g_staticTlsLayout)
        != elf::TlsError::Ok)
        return false;
    for (size_t i = 0U; i < g_objectCount; ++i) {
        g_objects[i].tlsStaticOffset = g_staticTlsLayout.moduleOffsets[i];
        g_objects[i].tlsIsStatic     = g_objects[i].tls.present;
        g_objects[i].tlsGeneration   = 1ULL;
    }
    auto* newTcb = victorios::libc::detail::allocateTlsTcbBlock(
        victorios::libc::detail::TlsTcbSpec { mods, g_staticTlsLayout.moduleOffsets, biases, g_objectCount,
            g_staticTlsLayout.totalSize, g_staticTlsLayout.maxAlign });
    if (newTcb == nullptr)
        return false;
    const auto& oldTcb = victorios::libc::detail::mainTcb();
    newTcb->tid        = oldTcb.tid;
    newTcb->tidReady   = oldTcb.tidReady;
    newTcb->stackGuard = oldTcb.stackGuard;
    (void)victorios::libc::detail::ipcClient().setFsBase(newTcb);
    g_initialTlsDone = true;
    return true;
}

/// @brief Process entry invoked by the loader `_start` assembly stub. @satisfies VICTORIOS-ELF-001-22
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
    if (elf::LoaderOps::resolveSymbol(
            g_views, elf::kLinkMapCapacity, victorios::types::StringView("__victorios_libc_loader_adopt"), adoptAddress)
        == elf::LoaderError::Ok) {
        victorios::libc::loader::LoaderSnapshot snapshot {};
        victorios::libc::loader::exportState(snapshot);
        using AdoptFn = void (*)(const victorios::libc::loader::LoaderSnapshot*);
        __builtin_bit_cast(AdoptFn, static_cast<uintptr_t>(adoptAddress))(&snapshot);
    }
    if (!victorios::libc::loader::runInitArrays())
        loaderFail();
    victorios::libc::loader::transferToEntry();
}

/// @brief Allocate a `ThreadControlBlock` with the active dynamic process static `TLS` layout. @satisfies
/// VICTORIOS-ELF-001-22
extern "C" victorios::libc::ThreadControlBlock* __victorios_loader_allocate_tcb(void)
{
    if (!victorios::libc::loader::isActive() || !g_initialTlsDone)
        return nullptr;
    while (__atomic_exchange_n(&g_tlsLock, 1, __ATOMIC_ACQUIRE) != 0) {}
    elf::TlsSegmentInfo mods[elf::kLinkMapCapacity] {};
    uint64_t offsets[elf::kLinkMapCapacity] {};
    uint64_t biases[elf::kLinkMapCapacity] {};
    size_t count = 0U;
    for (size_t i = 0U; i < g_objectCount; ++i) {
        if (!g_objects[i].tlsIsStatic)
            continue;
        mods[count]    = g_objects[i].tls;
        offsets[count] = g_objects[i].tlsStaticOffset;
        biases[count]  = g_table.entries[g_objects[i].tableIndex].loadBias;
        ++count;
    }
    const uint64_t totalSize = g_staticTlsLayout.totalSize;
    const uint64_t maxAlign  = g_staticTlsLayout.maxAlign;
    __atomic_store_n(&g_tlsLock, 0, __ATOMIC_RELEASE);

    return victorios::libc::detail::allocateTlsTcbBlock(
        victorios::libc::detail::TlsTcbSpec { mods, offsets, biases, count, totalSize, maxAlign });
}

/// @brief Snapshot of one TLS module's metadata read under `g_tlsLock`. @satisfies VICTORIOS-ELF-001-22
struct TlsModuleSnapshot {
    /// @brief Load bias of the owning module.
    uint64_t loadBias;
    /// @brief Static TLS offset when `isStatic` is true.
    uint64_t staticOffset;
    /// @brief TLS generation counter for dynamic modules.
    uint64_t generation;
    /// @brief Parsed `PT_TLS` segment info.
    elf::TlsSegmentInfo segment;
    /// @brief True when the module lives in static TLS.
    bool isStatic;
};

/// @brief Look up a TLS module by `moduleId` under `g_tlsLock`. @satisfies VICTORIOS-ELF-001-22
static bool lookupTlsModuleLocked(uint64_t moduleId, TlsModuleSnapshot& out) noexcept
{
    while (__atomic_exchange_n(&g_tlsLock, 1, __ATOMIC_ACQUIRE) != 0) {}
    uint64_t loadBias = 0ULL;
    const auto* info  = victorios::libc::loader::findObjectByTlsModule(moduleId, loadBias);
    const bool found  = info != nullptr;
    if (found) {
        out.loadBias     = loadBias;
        out.staticOffset = info->tlsStaticOffset;
        out.generation   = info->tlsGeneration;
        out.segment      = info->tls;
        out.isStatic     = info->tlsIsStatic;
    }
    __atomic_store_n(&g_tlsLock, 0, __ATOMIC_RELEASE);
    return found;
}

/// @brief Resolve a general-dynamic `TLS` variable address for the calling thread. @satisfies VICTORIOS-ELF-001-22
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

    TlsModuleSnapshot snap {};
    if (!lookupTlsModuleLocked(ti->moduleId, snap))
        return nullptr;
    if (snap.isStatic)
        return static_cast<uint8_t*>(static_cast<void*>(tcb)) - snap.staticOffset + ti->offset;
    if (!victorios::libc::loader::ensureDtvCapacity(tcb, ti->moduleId))
        return nullptr;

    auto* dtv  = static_cast<elf::DtvEntry*>(tcb->dtv);
    auto& slot = dtv[ti->moduleId];
    if ((slot.pointer == 0ULL || slot.generation != snap.generation)
        && !victorios::libc::loader::allocateDtvSlotBlock(slot, snap.segment, snap.loadBias, snap.generation))
        return nullptr;
    return __builtin_bit_cast(uint8_t*, static_cast<uintptr_t>(slot.pointer)) + ti->offset;
}
