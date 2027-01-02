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

#include <errno.h>
#include <fcntl.h>
#include <link.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

namespace victorios::libc::loader {

namespace elf = victorios::elf;
namespace mm  = victorios::mm;

/// @brief Verify a string table offset points to a null-terminated string inside `strSize`. @param strTab Input. @param
/// strSize Input. @param offset Input. @return Result.
/// @satisfies VICTORIOS-CXXABI-003-07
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

/// @brief Context describing the symbol and string tables of an object being relocated.
/// @satisfies VICTORIOS-CXXABI-003-07
struct RelocContext {
    /// @brief Object load bias.
    uint64_t base;
    /// @brief Link map table index of the object.
    uint32_t ownerTableIndex;
    /// @brief Runtime string table address.
    uint64_t strTabRuntime;
    /// @brief Bounded string table byte size.
    size_t strSize;
    /// @brief Runtime symbol table pointer.
    const elf::Elf64Symbol* syms;
    /// @brief Number of symbols in `syms`.
    size_t symCount;
};

/// @brief Resolve symbol index for a TLS relocation entry. @param ctx Input. @param symIndex Input. @param defIdx
/// Input. @param symTlsOffset Input. @return Result.
/// @satisfies VICTORIOS-CXXABI-003-07
bool resolveTlsRelocSymbol(
    const RelocContext& ctx, uint32_t symIndex, uint32_t& defIdx, uint64_t& symTlsOffset) noexcept
{
    if (symIndex == 0U)
        return true;
    if (ctx.symCount == 0U || symIndex >= ctx.symCount)
        return false;
    const auto& sym = ctx.syms[symIndex];
    if (sym.sectionIndex != 0U && (sym.info >> 4U) == 0U) {
        defIdx       = ctx.ownerTableIndex;
        symTlsOffset = sym.value;
        return true;
    }
    const auto* strBytes = __builtin_bit_cast(const uint8_t*, static_cast<uintptr_t>(ctx.strTabRuntime));
    if (!isNullTerminatedCString(strBytes, ctx.strSize, sym.nameOffset))
        return false;
    const char* name = __builtin_bit_cast(const char*, static_cast<uintptr_t>(ctx.strTabRuntime + sym.nameOffset));
    uint64_t addr    = 0ULL;
    if (resolveSymbolWithOwner(name, addr, defIdx, symTlsOffset))
        return true;
    if ((sym.info >> 4U) != 2U) {
        resolveFailedFlag() = true;
        return false;
    }
    defIdx       = ctx.ownerTableIndex;
    symTlsOffset = 0ULL;
    return true;
}

/// @brief Apply one TLS relocation entry onto `target`. @param ctx Input. @param rela Input. @param target Input.
/// @return Result.
/// @satisfies VICTORIOS-CXXABI-003-07
bool applyOneTlsReloc(
    const RelocContext& ctx, const elf::Elf64Rela& rela, victorios::types::Span<uint8_t> target) noexcept
{
    const uint32_t type     = static_cast<uint32_t>(rela.info & 0xFFFFFFFFU);
    const uint32_t symIndex = static_cast<uint32_t>(rela.info >> 32);
    uint32_t defIdx         = ctx.ownerTableIndex;
    uint64_t symTlsOffset   = 0ULL;
    if (!resolveTlsRelocSymbol(ctx, symIndex, defIdx, symTlsOffset))
        return false;
    const uint64_t modId = linkMapTable().entries[defIdx].tlsModuleId;
    const auto* defInfo  = findObject(defIdx);
    if ((type == elf::kRelocTpOff64) && ((defInfo == nullptr) || !defInfo->tlsIsStatic))
        return false;
    const int64_t tpOffset
        = (defInfo != nullptr && defInfo->tlsIsStatic) ? -static_cast<int64_t>(defInfo->tlsStaticOffset) : 0LL;
    const elf::TlsRelocRequest tlsReq { type, rela.addend, modId, symTlsOffset, tpOffset };
    return elf::RelocateOps::applyTlsOne(tlsReq, target) == elf::RelocError::Ok;
}

/// @brief Apply one non-TLS relocation entry onto `target`. @param ctx Input. @param rela Input. @param target Input.
/// @return Result.
/// @satisfies VICTORIOS-CXXABI-003-07
bool applyOneRegularReloc(
    const RelocContext& ctx, const elf::Elf64Rela& rela, victorios::types::Span<uint8_t> target) noexcept
{
    const uint32_t type     = static_cast<uint32_t>(rela.info & 0xFFFFFFFFU);
    const uint32_t symIndex = static_cast<uint32_t>(rela.info >> 32);
    uint64_t symbolValue    = 0ULL;
    if (type != elf::kRelocNone && type != elf::kRelocRelative) {
        if (ctx.symCount == 0U || symIndex >= ctx.symCount)
            return false;
        const auto* strBytes = __builtin_bit_cast(const uint8_t*, static_cast<uintptr_t>(ctx.strTabRuntime));
        if (!isNullTerminatedCString(strBytes, ctx.strSize, ctx.syms[symIndex].nameOffset))
            return false;
        const char* name = __builtin_bit_cast(
            const char*, static_cast<uintptr_t>(ctx.strTabRuntime + ctx.syms[symIndex].nameOffset));
        if (elf::LoaderOps::resolveSymbol(
                objectViews(), elf::kLinkMapCapacity, victorios::types::StringView(name), symbolValue)
            != elf::LoaderError::Ok) {
            if ((ctx.syms[symIndex].info >> 4U) != 2U) {
                resolveFailedFlag() = true;
                return false;
            }
            symbolValue = 0ULL;
        }
    }
    const elf::RelocRequest relocReq { type, rela.addend, symbolValue, ctx.base, ctx.base + rela.offset };
    return elf::RelocateOps::applyOne(relocReq, target) == elf::RelocError::Ok;
}

/// @brief Validate and apply a single `Elf64Rela` entry to `objectSpan`. @param ownerInfo Input. @param ctx Input.
/// @param objectSpan Input. @param rela Input. @return Result.
/// @satisfies VICTORIOS-CXXABI-003-07
bool applyOneRelaEntry(const victorios::libc::loader::LoadedObjectInfo* ownerInfo, const RelocContext& ctx,
    const victorios::types::Span<uint8_t>& objectSpan, const elf::Elf64Rela& rela) noexcept
{
    const uint32_t type = static_cast<uint32_t>(rela.info & 0xFFFFFFFFU);
    if (type != elf::kRelocNone && !isRangeInLoadedSegments(ownerInfo, rela.offset, 8ULL, true))
        return false;
    const auto target = objectSpan.subspan(static_cast<size_t>(rela.offset), 8U);
    return elf::RelocateOps::isTlsRelocation(type) ? applyOneTlsReloc(ctx, rela, target)
                                                   : applyOneRegularReloc(ctx, rela, target);
}

/// @brief Relocate one raw Elf64Rela array of a loaded object. @param base Input. @param tabVaddr Input. @param size
/// Input. @param ownerTableIndex Input. @param entry Input. @return Result.
/// @satisfies VICTORIOS-CXXABI-003-07
bool relocateArray(
    uint64_t base, uint64_t tabVaddr, uint64_t size, uint32_t ownerTableIndex, const elf::LinkMapEntry& entry) noexcept
{
    const auto* ownerInfo = findObject(ownerTableIndex);
    if (ownerInfo == nullptr || !isRangeInLoadedSegments(ownerInfo, tabVaddr, size, false))
        return false;
    if (size > mm::kUserCanonicalLimit || base > mm::kUserCanonicalLimit - tabVaddr)
        return false;
    const auto* relaBytes = __builtin_bit_cast(const uint8_t*, static_cast<uintptr_t>(base + tabVaddr));
    const victorios::types::Span<const uint8_t> relas(relaBytes, static_cast<size_t>(size));
    if (relas.size() % sizeof(elf::Elf64Rela) != 0U)
        return false;
    const size_t strSize = (entry.dyn.strTab != 0ULL && entry.dyn.strSize <= kStrTabSpanMax)
        ? static_cast<size_t>(entry.dyn.strSize)
        : 0U;
    const RelocContext ctx {
        base,
        ownerTableIndex,
        base + entry.dyn.strTab,
        strSize,
        __builtin_bit_cast(const elf::Elf64Symbol*, static_cast<uintptr_t>(base + entry.dyn.symTab)),
        objectViews()[ownerTableIndex].symTab.size() / sizeof(elf::Elf64Symbol),
    };
    const victorios::types::Span<uint8_t> objectSpan(
        __builtin_bit_cast(uint8_t*, static_cast<uintptr_t>(base)), mm::kUserCanonicalLimit - base);
    resolveFailedFlag() = false;

    const size_t count = relas.size() / sizeof(elf::Elf64Rela);
    for (size_t i = 0U; i < count; ++i) {
        const elf::Elf64Rela rela = elf::readElfStruct<elf::Elf64Rela>(relas, i * sizeof(elf::Elf64Rela));
        if (!applyOneRelaEntry(ownerInfo, ctx, objectSpan, rela))
            return false;
    }
    return !resolveFailedFlag();
}

/// @brief Validate and load one `DT_NEEDED` dependency entry. @param tableIndex Input. @param strTabBytes Input. @param
/// strSize Input. @param nameOffset Input. @param outName Input. @return Result.
/// @satisfies VICTORIOS-CXXABI-003-07
bool loadOneNeededEntry(
    uint32_t tableIndex, const uint8_t* strTabBytes, size_t strSize, uint64_t nameOffset, const char*& outName) noexcept
{
    if (nameOffset > UINT32_MAX || !isNullTerminatedCString(strTabBytes, strSize, static_cast<uint32_t>(nameOffset)))
        return false;
    outName = __builtin_bit_cast(const char*, strTabBytes + nameOffset);
    if (linkMapTable().find(victorios::types::StringView(outName)) >= 0)
        return true;
    return victorios::libc::loader::loadObject(outName, globalScope().contains(tableIndex)) >= 0;
}

/// @brief Load every DT_NEEDED object of one loaded object recursively. @param tableIndex Input. @return Result.
/// @satisfies VICTORIOS-CXXABI-003-07
bool loadNeededFor(uint32_t tableIndex) noexcept
{
    const auto* info = findObject(tableIndex);
    if (info == nullptr)
        return false;
    const auto& entry   = linkMapTable().entries[tableIndex];
    const uint64_t base = entry.loadBias;
    const auto* dynEntries
        = __builtin_bit_cast(const elf::Elf64DynamicEntry*, static_cast<uintptr_t>(base + info->dynamicVaddr));
    const auto* strTabBytes = __builtin_bit_cast(const uint8_t*, static_cast<uintptr_t>(base + entry.dyn.strTab));
    const size_t strSize    = (entry.dyn.strTab != 0ULL && entry.dyn.strSize <= kStrTabSpanMax)
        ? static_cast<size_t>(entry.dyn.strSize)
        : 0U;
    const size_t maxEntries = static_cast<size_t>(info->dynamicSize) / sizeof(elf::Elf64DynamicEntry);
    victorios::types::StringView neededNames[elf::kLinkMapNeededMax] = {};
    size_t neededTotal                                               = 0U;
    for (size_t i = 0U; i < maxEntries && neededTotal < entry.dyn.neededCount; ++i) {
        const auto& dynEntry = dynEntries[i];
        if (dynEntry.tag == elf::kDynNull)
            break;
        if (dynEntry.tag != elf::kDynNeeded)
            continue;
        const char* name = nullptr;
        if (!loadOneNeededEntry(tableIndex, strTabBytes, strSize, dynEntry.value, name))
            return false;
        if (neededTotal < elf::kLinkMapNeededMax)
            neededNames[neededTotal++] = victorios::types::StringView(name);
    }
    const victorios::types::Span<const victorios::types::StringView> neededSpan(neededNames, neededTotal);
    return linkMapTable().linkDependencies(tableIndex, neededSpan) == elf::LinkMapError::Ok;
}

/// @brief Maximum program header count copied before one object unmaps.
constexpr uint16_t kUnloadPhdrCopyMax = 64U;

/// @brief Execute `.fini_array` destructors in reverse order for an unloading object. @param base Input. @param
/// finiArray Input. @param finiArraySize Input.
/// @satisfies VICTORIOS-CXXABI-003-07
void runFiniArray(uint64_t base, uint64_t finiArray, uint64_t finiArraySize) noexcept
{
    using InitFn = void (*)(void);
    if (finiArray == 0ULL || finiArraySize == 0ULL)
        return;
    const auto* fns      = __builtin_bit_cast(InitFn*, static_cast<uintptr_t>(base + finiArray));
    const size_t fnCount = static_cast<size_t>(finiArraySize) / sizeof(InitFn);
    for (size_t j = fnCount; j > 0U;) {
        --j;
        if (fns[j] != nullptr)
            fns[j]();
    }
}

/// @brief Unmap one unreferenced object and clear its loader records. @param tableIndex Input. @return Result.
/// @satisfies VICTORIOS-ELF-001-16
bool unloadObject(uint32_t tableIndex) noexcept
{
    auto* info = findObject(tableIndex);
    if (info == nullptr || info->isMain || info->phnum > kUnloadPhdrCopyMax)
        return false;
    elf::Elf64ProgramHeader phdrCopy[kUnloadPhdrCopyMax] = {};
    const auto* phdrs = __builtin_bit_cast(const elf::Elf64ProgramHeader*, static_cast<uintptr_t>(info->phdrRuntime));
    for (uint16_t j = 0U; j < info->phnum; ++j)
        phdrCopy[j] = phdrs[j];
    const uint64_t base          = linkMapTable().entries[tableIndex].loadBias;
    const uint64_t finiArray     = linkMapTable().entries[tableIndex].dyn.finiArray;
    const uint64_t finiArraySize = linkMapTable().entries[tableIndex].dyn.finiArraySize;
    if (linkMapTable().remove(tableIndex) != elf::LinkMapError::Ok)
        return false;
    for (uint16_t j = 0U; j < info->phnum; ++j) {
        const auto& ph = phdrCopy[j];
        if ((ph.type != elf::kProgramTypeLoad) || (ph.memsz == 0ULL)) {
            continue;
        }
        victorios::libc::detail::drainCurrentThreadRangeAtExit(
            pageDown(ph.vaddr) + base, pageUp(ph.vaddr + ph.memsz) + base);
    }
    runFiniArray(base, finiArray, finiArraySize);
    for (uint16_t j = 0U; j < info->phnum; ++j) {
        const auto& ph = phdrCopy[j];
        if (ph.type != elf::kProgramTypeLoad || ph.memsz == 0ULL)
            continue;
        const uint64_t pageStart = pageDown(ph.vaddr) + base;
        const uint64_t pageEnd   = pageUp(ph.vaddr + ph.memsz) + base;
        (void)munmap(
            __builtin_bit_cast(void*, static_cast<uintptr_t>(pageStart)), static_cast<size_t>(pageEnd - pageStart));
    }
    objectViews()[tableIndex] = elf::ObjectSymbolView {};
    (void)globalScope().remove(tableIndex);
    for (size_t i = 0U; i < loadedObjectCount(); ++i) {
        if (loadedObjects()[i].tableIndex != tableIndex)
            continue;
        for (size_t k = i; k + 1U < loadedObjectCount(); ++k)
            loadedObjects()[k] = loadedObjects()[k + 1U];
        --loadedObjectCount();
        break;
    }
    ++objectSubsCounter();
    return true;
}

/// @brief Open a shared object whose path contains a slash without directory search.
/// @param path Exact path requested. @param outResolved Output path buffer. @param outCap Buffer size.
/// @return Open fd, or `-1`. @satisfies VICTORIOS-ELF-001-16
int openSlashSharedObject(const char* path, char* outResolved, size_t outCap) noexcept
{
    if ((isSecureMode() && !isTrustedSecureLibraryPath(path)) || !copyString(path, outResolved, outCap))
        return -1;
    return open(outResolved, O_RDONLY);
}

/// @brief Open a shared object via `/lib/`, `/usr/lib/`, and non-`AT_SECURE` `/usr/local/lib/`.
/// @satisfies VICTORIOS-ELF-001-16
int openSharedObjectFile(const char* path, char* outResolved, size_t outCap) noexcept
{
    if (hasSlash(path))
        return openSlashSharedObject(path, outResolved, outCap);
    if (!joinPath("/lib/", path, outResolved, outCap))
        return -1;
    int fd = open(outResolved, O_RDONLY);
    if (fd < 0 && errno == ENOENT && joinPath("/usr/lib/", path, outResolved, outCap))
        fd = open(outResolved, O_RDONLY);
    if (fd < 0 && errno == ENOENT && !isSecureMode() && joinPath("/usr/local/lib/", path, outResolved, outCap))
        fd = open(outResolved, O_RDONLY);
    return fd;
}

/// @brief Read an entire opened shared object file into a heap buffer. @param fd Input. @param outSize Input. @return
/// Result.
/// @satisfies VICTORIOS-ELF-001-16
uint8_t* readSharedObjectBytes(int fd, size_t& outSize) noexcept
{
    struct stat st {};
    if (fstat(fd, &st) != 0 || st.st_size <= 0) {
        close(fd);
        return nullptr;
    }
    const size_t size = static_cast<size_t>(st.st_size);
    // misra-cpp23-exempt: MISRA-M23-004 (std-byteswap-unreachable) - POSIX C library implementation
    auto* buffer = static_cast<uint8_t*>(malloc(size));
    if (buffer == nullptr) {
        close(fd);
        return nullptr;
    }
    size_t done = 0U;
    while (done < size) {
        const ssize_t got = read(fd, buffer + done, size - done);
        if (got <= 0) {
            // misra-cpp23-exempt: MISRA-M23-004 (std-byteswap-unreachable) - POSIX C library implementation
            free(buffer);
            close(fd);
            return nullptr;
        }
        done += static_cast<size_t>(got);
    }
    close(fd);
    outSize = size;
    return buffer;
}

/// @brief Reserve virtual address space and map every `PT_LOAD` segment of a shared object. @param buffer Input. @param
/// phdrs Input. @param phnum Input. @param scan Input. @param outBias Input. @return Result.
/// @satisfies VICTORIOS-ELF-001-16
bool mapSharedObjectSegments(const uint8_t* buffer, const elf::Elf64ProgramHeader* phdrs, uint16_t phnum,
    const ScannedPhdrs& scan, uint64_t& outBias) noexcept
{
    const uint64_t mapBase = pageDown(scan.minVaddr);
    const uint64_t mapSpan = pageUp(scan.maxVaddr) - mapBase;
    void* reservation
        = mmap(nullptr, static_cast<size_t>(mapSpan), PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (reservation == MAP_FAILED)
        return false;
    const uint64_t reservationAddr = __builtin_bit_cast(uint64_t, reservation);
    if (reservationAddr < mapBase || munmap(reservation, static_cast<size_t>(mapSpan)) != 0) {
        if (reservationAddr < mapBase)
            (void)munmap(reservation, static_cast<size_t>(mapSpan));
        return false;
    }
    outBias = reservationAddr - mapBase;
    for (uint16_t i = 0U; i < phnum; ++i) {
        if (phdrs[i].type != elf::kProgramTypeLoad || phdrs[i].memsz == 0ULL)
            continue;
        const uint64_t ps = pageDown(phdrs[i].vaddr);
        const uint64_t pe = pageUp(phdrs[i].vaddr + phdrs[i].memsz);
        if (mmap(__builtin_bit_cast(void*, static_cast<uintptr_t>(outBias + ps)), static_cast<size_t>(pe - ps),
                PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED, -1, 0)
            == MAP_FAILED) {
            for (uint16_t j = 0U; j < i; ++j)
                if (phdrs[j].type == elf::kProgramTypeLoad && phdrs[j].memsz != 0ULL)
                    (void)munmap(__builtin_bit_cast(void*, static_cast<uintptr_t>(outBias + pageDown(phdrs[j].vaddr))),
                        static_cast<size_t>(pageUp(phdrs[j].vaddr + phdrs[j].memsz) - pageDown(phdrs[j].vaddr)));
            return false;
        }
        memcpy(__builtin_bit_cast(void*, static_cast<uintptr_t>(outBias + phdrs[i].vaddr)), buffer + phdrs[i].offset,
            static_cast<size_t>(phdrs[i].filesz));
    }
    return true;
}

/// @brief Check whether any `PT_LOAD` header covers `PT_DYNAMIC`. @param phdrs Input. @param phnum Input. @param scan
/// Input. @return Result.
/// @satisfies VICTORIOS-ELF-001-16
bool hasDynamicCoverage(const elf::Elf64ProgramHeader* phdrs, uint16_t phnum, const ScannedPhdrs& scan) noexcept
{
    if (scan.dynamicVaddr == 0ULL || scan.minVaddr == UINT64_MAX || scan.maxVaddr <= scan.minVaddr
        || (scan.maxVaddr - scan.minVaddr) > mm::kUserCanonicalLimit
        || scan.dynamicVaddr > UINT64_MAX - scan.dynamicSize)
        return false;
    for (uint16_t i = 0U; i < phnum; ++i) {
        if (segmentCoversRange(phdrs[i], scan.dynamicVaddr, scan.dynamicVaddr + scan.dynamicSize, false))
            return true;
    }
    return false;
}

/// @brief Validate an ELF shared object image in memory and scan its program headers. @param buffer Input. @param size
/// Input. @param phInfo Input. @param scan Input. @return Result.
/// @satisfies VICTORIOS-ELF-001-16
bool validateSharedObjectImage(
    const uint8_t* buffer, size_t size, elf::ProgramHeaderInfo& phInfo, ScannedPhdrs& scan) noexcept
{
    const victorios::types::Span<const uint8_t> image(buffer, size);
    uint16_t objectType = 0U;
    if (elf::Elf64Parser::validate(image) != elf::ParseError::Ok
        || elf::Elf64Parser::readObjectType(image, objectType) != elf::ParseError::Ok
        || objectType != elf::kObjectTypeDyn)
        return false;
    if (elf::Elf64Parser::extractProgramHeaderInfo(image, phInfo) != elf::ParseError::Ok || phInfo.phdrVaddr == 0ULL)
        return false;
    const auto* header = static_cast<const elf::Elf64Header*>(static_cast<const void*>(buffer));
    const auto* phdrs  = static_cast<const elf::Elf64ProgramHeader*>(static_cast<const void*>(buffer + header->phoff));
    return scanObjectPhdrs(phdrs, header->phnum, true, scan) && hasDynamicCoverage(phdrs, header->phnum, scan);
}

/// @brief Register a newly mapped shared object into `linkMapTable()`, `objectViews()`, `globalScope()`, and @param
/// path Input. @param bias Input. @param objInfo Input. @param addToGlobalScope Input. @return Result.
/// `loadedObjects()`.
/// @satisfies VICTORIOS-ELF-001-16
int32_t registerSharedObject(const char* path, uint64_t bias, LoadedObjectInfo& objInfo, bool addToGlobalScope) noexcept
{
    elf::DynamicInfo dyn {};
    if (!readDynamicInfo(bias, objInfo.dynamicVaddr, objInfo.dynamicSize, dyn))
        return -1;
    uint32_t index       = 0U;
    const uint64_t tlsId = elf::TlsOps::nextModuleId(tlsModuleCursor()++);
    if (linkMapTable().add(victorios::types::StringView(path), bias, dyn, tlsId, index) != elf::LinkMapError::Ok)
        return -1;
    objInfo.tableIndex = index;
    if (!fillSymbolView(&objInfo, bias, dyn, objectViews()[index])) {
        (void)linkMapTable().remove(index);
        return -1;
    }
    if (addToGlobalScope)
        (void)globalScope().add(index);
    loadedObjects()[loadedObjectCount()] = objInfo;
    if (initialTlsDoneFlag() && loadedObjects()[loadedObjectCount()].tls.present) {
        loadedObjects()[loadedObjectCount()].tlsIsStatic   = false;
        loadedObjects()[loadedObjectCount()].tlsGeneration = ++tlsGenerationCounter();
    }
    ++loadedObjectCount();
    ++objectAddsCounter();
    return static_cast<int32_t>(index);
}

/// @brief Validate, map, and parse `PT_TLS` for a buffered shared object image. @param buffer Input. @param size Input.
/// @param outBias Input. @param outObjInfo Input. @return Result.
/// @satisfies VICTORIOS-ELF-001-16
bool mapAndParseSharedObject(
    const uint8_t* buffer, size_t size, uint64_t& outBias, LoadedObjectInfo& outObjInfo) noexcept
{
    elf::ProgramHeaderInfo phInfo {};
    ScannedPhdrs scan {};
    const auto* header = static_cast<const elf::Elf64Header*>(static_cast<const void*>(buffer));
    const auto* phdrs  = static_cast<const elf::Elf64ProgramHeader*>(static_cast<const void*>(buffer + header->phoff));
    if (!validateSharedObjectImage(buffer, size, phInfo, scan)
        || !mapSharedObjectSegments(buffer, phdrs, header->phnum, scan, outBias))
        return false;
    outObjInfo.phdrRuntime  = outBias + phInfo.phdrVaddr;
    outObjInfo.dynamicVaddr = scan.dynamicVaddr;
    outObjInfo.dynamicSize  = scan.dynamicSize;
    outObjInfo.phnum        = header->phnum;
    const victorios::types::Span<const elf::Elf64ProgramHeader> objectPhdrs(phdrs, header->phnum);
    if (elf::TlsOps::parseTlsSegmentPhdrs(objectPhdrs, outObjInfo.tls) != elf::TlsError::Ok)
        return false;
    return !outObjInfo.tls.present || outObjInfo.tls.filesz == 0ULL
        || isRangeInLoadedSegments(&outObjInfo, outObjInfo.tls.vaddr, outObjInfo.tls.filesz, false);
}

/// @brief Load one shared object and its dependencies recursively.
/// @satisfies VICTORIOS-ELF-001-16
int32_t loadObject(const char* path, bool addToGlobalScope) noexcept
{
    if (path == nullptr || loadedObjectCount() >= elf::kLinkMapCapacity)
        return -1;
    if (const int32_t existing = linkMapTable().find(victorios::types::StringView(path)); existing >= 0) {
        if (addToGlobalScope && !globalScope().contains(static_cast<uint32_t>(existing)))
            (void)globalScope().add(static_cast<uint32_t>(existing));
        return existing;
    }
    char resolvedPath[256] {};
    const int fd = openSharedObjectFile(path, resolvedPath, sizeof(resolvedPath));
    if (fd < 0)
        return -1;
    if (const int32_t byPath = findLoadedByResolvedPath(resolvedPath, addToGlobalScope); byPath >= 0) {
        close(fd);
        return byPath;
    }
    size_t size     = 0U;
    uint8_t* buffer = readSharedObjectBytes(fd, size);
    if (buffer == nullptr)
        return -1;
    uint64_t bias = 0ULL;
    LoadedObjectInfo objInfo {};
    (void)copyString(resolvedPath, objInfo.resolvedPath, sizeof(objInfo.resolvedPath));
    const bool mapped
        = verifyDlopenImagePolicy(resolvedPath, buffer, size) && mapAndParseSharedObject(buffer, size, bias, objInfo);
    // misra-cpp23-exempt: MISRA-M23-004 (std-byteswap-unreachable) - POSIX C library implementation
    free(buffer);
    if (!mapped)
        return -1;

    const int32_t index = registerSharedObject(path, bias, objInfo, addToGlobalScope);
    if (index < 0 || !loadNeededFor(static_cast<uint32_t>(index)))
        return -1;
    return index;
}

/// @brief Relocate every loaded object in dependency init order.
/// @satisfies VICTORIOS-CXXABI-003-08
bool relocateAll() noexcept
{
    uint32_t order[elf::kLinkMapCapacity] = {};
    size_t count                          = 0U;
    if (elf::LoaderOps::computeInitOrder(linkMapTable(), order, elf::kLinkMapCapacity, count) != elf::LoaderError::Ok)
        return false;
    for (size_t i = 0U; i < count; ++i) {
        const auto& entry   = linkMapTable().entries[order[i]];
        const uint64_t base = entry.loadBias;
        auto* info          = findObject(order[i]);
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
    return !resolveFailedFlag();
}

/// @brief Unmap and remove objects registered after `prevLoadedCount` without running destructors.
/// @param prevLoadedCount Saved `loadedObjectCount()` captured before a failed `openObject`.
/// @satisfies VICTORIOS-CXXABI-003-08
static void rollbackLoadedObjects(size_t prevLoadedCount) noexcept
{
    while (loadedObjectCount() > prevLoadedCount) {
        const LoadedObjectInfo info = loadedObjects()[--loadedObjectCount()];
        const uint32_t tableIndex   = info.tableIndex;
        const uint64_t base         = linkMapTable().entries[tableIndex].loadBias;
        if ((info.phdrRuntime != 0ULL) && (info.phnum <= kUnloadPhdrCopyMax)) {
            const auto* phdrs
                = __builtin_bit_cast(const elf::Elf64ProgramHeader*, static_cast<uintptr_t>(info.phdrRuntime));
            elf::Elf64ProgramHeader copy[kUnloadPhdrCopyMax] = {};
            for (uint16_t j = 0U; j < info.phnum; ++j)
                copy[j] = phdrs[j];
            for (uint16_t j = 0U; j < info.phnum; ++j) {
                if ((copy[j].type == elf::kProgramTypeLoad) && (copy[j].memsz != 0ULL))
                    (void)munmap(__builtin_bit_cast(void*, static_cast<uintptr_t>(pageDown(copy[j].vaddr) + base)),
                        static_cast<size_t>(pageUp(copy[j].vaddr + copy[j].memsz) - pageDown(copy[j].vaddr)));
            }
        }
        (void)globalScope().remove(tableIndex);
        objectViews()[tableIndex] = elf::ObjectSymbolView {};
        (void)linkMapTable().remove(tableIndex);
    }
    resolveFailedFlag() = false;
}

/// @brief Open one object handle for the `dlfcn` API.
/// @satisfies VICTORIOS-CXXABI-003-08
int32_t openObject(const char* path, bool promoteGlobal) noexcept
{
    if (!isActive())
        return -1;
    if (path == nullptr) {
        const uint32_t mainIndex = loadedObjects()[0].tableIndex;
        if (linkMapTable().retain(mainIndex) != elf::LinkMapError::Ok)
            return -1;
        return static_cast<int32_t>(mainIndex);
    }
    const int32_t existing = linkMapTable().find(victorios::types::StringView(path));
    if (existing >= 0) {
        if (linkMapTable().retain(static_cast<uint32_t>(existing)) != elf::LinkMapError::Ok)
            return -1;
        if (promoteGlobal && !globalScope().contains(static_cast<uint32_t>(existing)))
            (void)globalScope().add(static_cast<uint32_t>(existing));
        return existing;
    }
    const size_t prevLoadedCount = loadedObjectCount();
    const int32_t index          = loadObject(path, promoteGlobal);
    if (index >= 0 && loadedObjectCount() == prevLoadedCount)
        return linkMapTable().retain(static_cast<uint32_t>(index)) == elf::LinkMapError::Ok ? index : -1;
    if (index < 0 || !relocateAll() || !protectSegments()) {
        rollbackLoadedObjects(prevLoadedCount);
        return -1;
    }
    return runInitArrays() ? index : -1;
}

/// @brief Look up one symbol for a handle or across all loaded objects.
/// @satisfies VICTORIOS-CXXABI-003-08
victorios::elf::LoaderError lookupSymbol(int32_t tableIndex, const char* name, uint64_t& outAddress) noexcept
{
    if (!isActive() || name == nullptr)
        return elf::LoaderError::SymbolNotFound;
    const victorios::types::StringView symName(name);
    const auto* info = tableIndex >= 0 ? findObject(static_cast<uint32_t>(tableIndex)) : nullptr;
    if (tableIndex < 0 || (info != nullptr && info->isMain)) {
        for (size_t i = 0U; i < globalScope().count; ++i) {
            const uint32_t idx = globalScope().indices[i];
            if (elf::LoaderOps::resolveSymbol(&objectViews()[idx], 1U, symName, outAddress) == elf::LoaderError::Ok)
                return elf::LoaderError::Ok;
        }
        return elf::LoaderError::SymbolNotFound;
    }
    return elf::LoaderOps::resolveSymbolScoped(
        objectViews(), linkMapTable(), static_cast<uint32_t>(tableIndex), symName, outAddress);
}

/// @brief Release one object handle and unload the object when unreferenced.
/// @satisfies VICTORIOS-CXXABI-003-08
bool closeObject(int32_t tableIndex) noexcept
{
    if (!isActive() || tableIndex < 0 || static_cast<uint32_t>(tableIndex) >= elf::kLinkMapCapacity)
        return false;
    const uint32_t index = static_cast<uint32_t>(tableIndex);
    const auto* info     = findObject(index);
    if (info == nullptr)
        return false;
    if (info->isMain)
        return true;
    bool unload = false;
    if (linkMapTable().release(index, unload) != elf::LinkMapError::Ok)
        return false;
    if (!unload)
        return true;
    return unloadObject(index);
}

/// @brief Protect `PT_LOAD` segments of one object with final W^X permissions. @param phdrs Input. @param phnum Input.
/// @param base Input. @return Result.
/// @satisfies VICTORIOS-CXXABI-003-08
bool protectObjectLoadSegments(const elf::Elf64ProgramHeader* phdrs, uint16_t phnum, uint64_t base) noexcept
{
    for (uint16_t j = 0U; j < phnum; ++j) {
        const auto& ph = phdrs[j];
        if (ph.type != elf::kProgramTypeLoad || ph.memsz == 0ULL)
            continue;
        const uint64_t pageStart = pageDown(ph.vaddr) + base;
        const uint64_t pageEnd   = pageUp(ph.vaddr + ph.memsz) + base;
        int prot                 = PROT_READ;
        if ((ph.flags & elf::kSegmentFlagWrite) != 0U)
            prot |= PROT_WRITE;
        if ((ph.flags & elf::kSegmentFlagExec) != 0U)
            prot |= PROT_EXEC;
        if (mprotect(__builtin_bit_cast(void*, static_cast<uintptr_t>(pageStart)),
                static_cast<size_t>(pageEnd - pageStart), prot)
            != 0)
            return false;
    }
    return true;
}

/// @brief Protect any `PT_GNU_RELRO` region of `info` read-only. @param info Input. @param phdrs Input. @param base
/// Input. @return Result.
/// @satisfies VICTORIOS-CXXABI-003-08
bool protectObjectRelro(
    const victorios::libc::loader::LoadedObjectInfo& info, const elf::Elf64ProgramHeader* phdrs, uint64_t base) noexcept
{
    for (uint16_t j = 0U; j < info.phnum; ++j) {
        const auto& ph = phdrs[j];
        if (ph.type != elf::kProgramTypeGnuRelro || ph.memsz == 0ULL)
            continue;
        bool exactLoadMatch = false;
        for (uint16_t k = 0U; k < info.phnum; ++k) {
            if (phdrs[k].type == elf::kProgramTypeLoad && phdrs[k].vaddr == ph.vaddr && phdrs[k].memsz == ph.memsz) {
                exactLoadMatch = true;
                break;
            }
        }
        uint64_t relroStart = 0ULL;
        uint64_t relroEnd   = 0ULL;
        if (!victorios::sys::computeRelroProtectionBounds(ph.vaddr, ph.memsz, exactLoadMatch, relroStart, relroEnd))
            return false;
        if (relroStart >= relroEnd)
            continue;
        const uint64_t relroLen = relroEnd - relroStart;
        if (!isRangeInLoadedSegments(&info, relroStart, relroLen, false))
            return false;
        if (victorios::libc::detail::syscallTransport().syscall3(
                static_cast<uint64_t>(victorios::abi::SyscallNumber::VmProtect), relroStart + base, relroLen,
                static_cast<uint64_t>(PROT_READ) | victorios::sys::kVmProtSealRelro)
            != 0LL)
            return false;
    }
    return true;
}

/// @brief Resolve the calling-thread `TLS` data block pointer for `obj`, or `nullptr`.
/// @satisfies VICTORIOS-CXXABI-003-08
void* resolveCallerTlsBlock(const LoadedObjectInfo& obj) noexcept
{
    if (!obj.tls.present) {
        return nullptr;
    }
    victorios::libc::ThreadControlBlock* tcb = nullptr;
    asm volatile("mov %%fs:0, %0" : "=r"(tcb));
    if (tcb == nullptr) {
        return nullptr;
    }
    if (obj.tlsIsStatic && (obj.tlsStaticOffset != 0ULL)) {
        return static_cast<uint8_t*>(static_cast<void*>(tcb)) - obj.tlsStaticOffset;
    }
    if (obj.tableIndex >= elf::kLinkMapCapacity) {
        return nullptr;
    }
    const uint64_t modId = linkMapTable().entries[obj.tableIndex].tlsModuleId;
    if ((tcb->dtv == nullptr) || (modId >= tcb->dtvCapacity)) {
        return nullptr;
    }
    const auto* dtv = static_cast<const elf::DtvEntry*>(tcb->dtv);
    if ((dtv[modId].pointer == 0ULL) || (dtv[modId].generation != obj.tlsGeneration)) {
        return nullptr;
    }
    return __builtin_bit_cast(void*, static_cast<uintptr_t>(dtv[modId].pointer));
}

} // namespace victorios::libc::loader

/// @brief Strong hook visiting every active loaded object for `dl_iterate_phdr`.
/// @satisfies VICTORIOS-CXXABI-003-08
extern "C" int __victorios_loader_iterate_dynamic_phdrs(
    int (*callback)(void* info, size_t size, void* data), void* data, int* outResult) noexcept
{
    using namespace victorios::libc::loader;
    if (!isActive() || (callback == nullptr) || (outResult == nullptr)) {
        return 0;
    }
    *outResult         = 0;
    const size_t count = loadedObjectCount();
    const auto* objs   = loadedObjects();
    const auto& table  = linkMapTable();
    for (size_t i = 0U; i < count; ++i) {
        const LoadedObjectInfo& obj = objs[i];
        if ((obj.tableIndex >= victorios::elf::kLinkMapCapacity) || !table.entries[obj.tableIndex].used) {
            continue;
        }
        const auto& mapEntry = table.entries[obj.tableIndex];
        struct dl_phdr_info info {};
        info.dlpi_addr      = mapEntry.loadBias;
        info.dlpi_name      = obj.isMain ? "" : mapEntry.soname;
        info.dlpi_phdr      = __builtin_bit_cast(const Elf64_Phdr*, static_cast<uintptr_t>(obj.phdrRuntime));
        info.dlpi_phnum     = obj.phnum;
        info.dlpi_adds      = objectAddsCounter();
        info.dlpi_subs      = objectSubsCounter();
        info.dlpi_tls_modid = obj.tls.present ? static_cast<size_t>(mapEntry.tlsModuleId) : 0U;
        info.dlpi_tls_data  = resolveCallerTlsBlock(obj);
        const int rc        = callback(&info, sizeof(info), data);
        if (rc != 0) {
            *outResult = rc;
            return 1;
        }
    }
    return 1;
}
