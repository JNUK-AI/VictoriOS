#include "UefiTypes.hpp"
#include "victorios/boot/BootInfo.hpp"
#include "victorios/elf/Elf64.hpp"
#include "victorios/mm/PageTable.hpp"
#include "victorios/types/Freestanding.hpp"
#include "victorios/types/Ownership.hpp"

#include <stddef.h>
#include <stdint.h>

/// @cond boot_builtins
/// @brief Freestanding memcpy implementation for the Unified Extensible Firmware Interface (UEFI) Portable Executable /
/// Common Object File Format (PE/COFF) bootloader.
/// @param dst Destination memory buffer.
/// @param src Source memory buffer.
/// @param count Number of bytes to copy.
/// @return Pointer to dst.
extern "C" void* memcpy(void* dst, const void* src, size_t count)
{
    uint8_t* const d       = static_cast<uint8_t*>(dst);
    const uint8_t* const s = static_cast<const uint8_t*>(src);
    for (size_t i = 0U; i < count; ++i)
        d[i] = s[i];
    return dst;
}

/// @brief Freestanding memset implementation for the UEFI PE/COFF bootloader.
/// @param dst Destination memory buffer.
/// @param value Byte value (low 8 bits) written across dst.
/// @param count Number of bytes to fill.
/// @return Pointer to dst.
extern "C" void* memset(void* dst, int value, size_t count)
{
    uint8_t* const d   = static_cast<uint8_t*>(dst);
    const uint8_t byte = static_cast<uint8_t>(value);
    for (size_t i = 0U; i < count; ++i)
        d[i] = byte;
    return dst;
}
/// @endcond

/// @brief UEFI bootloader console, file I/O, and kernel transfer helpers.
namespace uefi::detail {

/// @brief Check whether a UEFI status value shows an error.
/// @param status Status code from a UEFI service.
/// @return True when the error bit is set.
/// @satisfies VICTORIOS-VTY-001-02
constexpr bool isError(EfiStatus status) noexcept
{
    return (status & kEfiErrorMask) != 0ULL;
}

/// @brief Compare two UEFI Globally Unique Identifiers (GUIDs) for equality.
/// @param lhs First GUID.
/// @param rhs Second GUID.
/// @return True when all 16 bytes match.
/// @satisfies VICTORIOS-VTY-001-02
constexpr bool guidsEqual(const EfiGuid& lhs, const EfiGuid& rhs) noexcept
{
    if ((lhs.data1 != rhs.data1) || (lhs.data2 != rhs.data2) || (lhs.data3 != rhs.data3))
        return false;
    for (size_t i = 0U; i < 8U; ++i) {
        if (lhs.data4[i] != rhs.data4[i])
            return false;
    }
    return true;
}

/// @brief Locate the Advanced Configuration and Power Interface (ACPI) 2.0 Root System Description Pointer (RSDP).
/// @param systemTable Pointer to the UEFI system table.
/// @return Physical address of the ACPI 2.0 RSDP, or zero when absent.
/// @satisfies VICTORIOS-VTY-001-02
inline uint64_t findAcpi20Rsdp(const EfiSystemTable* systemTable) noexcept
{
    if ((systemTable == nullptr) || (systemTable->configurationTable == nullptr))
        return 0ULL;
    for (uint64_t i = 0U; i < systemTable->numberOfTableEntries; ++i) {
        const EfiConfigurationTable& entry = systemTable->configurationTable[i];
        if (guidsEqual(entry.vendorGuid, kAcpi20TableGuid))
            return pointerToAddress(entry.vendorTable);
    }
    return 0ULL;
}

/// @brief Enable the No-Execute Enable (NXE) bit in IA32_EFER so NX page bits work cleanly.
/// @satisfies VICTORIOS-VTY-001-02
inline void enableNxeBit() noexcept
{
#if defined(__x86_64__)
    uint32_t low  = 0U;
    uint32_t high = 0U;
    asm volatile("rdmsr" : "=a"(low), "=d"(high) : "c"(kMsrEfer));
    uint64_t value = (static_cast<uint64_t>(high) << 32U) | low;
    value |= kEferNxeBit;
    low  = static_cast<uint32_t>(value);
    high = static_cast<uint32_t>(value >> 32U);
    asm volatile("wrmsr" : : "a"(low), "d"(high), "c"(kMsrEfer));
#endif
}

/// @brief Print a null-terminated 16-bit Unicode Transformation Format (UTF-16) message to an available UEFI text
/// console.
/// @param systemTable Pointer to the UEFI system table.
/// @param message UTF-16 string literal to print.
/// @satisfies VICTORIOS-VTY-001-02
inline void printLine(EfiSystemTable* systemTable, const char16_t* message) noexcept
{
    if ((systemTable != nullptr) && (systemTable->conOut != nullptr))
        systemTable->conOut->outputString(systemTable->conOut, message);
}

/// @brief Print a 64-bit unsigned value in hexadecimal to the UEFI text console.
/// @param systemTable Pointer to the UEFI system table.
/// @param value Unsigned integer to format and print.
/// @satisfies VICTORIOS-VTY-001-02
inline void printHex(EfiSystemTable* systemTable, uint64_t value) noexcept
{
    static constexpr char16_t kHex[] = u"0123456789ABCDEF";
    char16_t buf[19];
    buf[0] = u'0';
    buf[1] = u'x';
    for (int i = 0; i < 16; ++i)
        buf[2 + i] = kHex[(value >> static_cast<unsigned int>(((15 - i) * 4))) & 0xFU];
    buf[18] = u'\0';
    printLine(systemTable, buf);
}

/// @brief Copy a fixed ASCII literal into a bounded character buffer with null termination.
/// @param dst Destination character buffer.
/// @param cap Byte capacity of dst.
/// @param src Null-terminated ASCII source string.
/// @satisfies VICTORIOS-VTY-001-02
inline void copyAsciiName(char* dst, size_t cap, const char* src) noexcept
{
    if ((dst == nullptr) || (cap == 0U) || (src == nullptr))
        return;
    size_t i = 0U;
    while ((i + 1U < cap) && (src[i] != '\0')) {
        dst[i] = src[i];
        ++i;
    }
    dst[i] = '\0';
}

/// @brief Deleter functor closing an open UEFI file protocol handle on scope exit.
/// @satisfies VICTORIOS-VTY-001-02
struct EfiFileDeleter {
    /// @brief Close `file` when non-null.
    /// @param file Open UEFI file handle, or `nullptr`.
    void operator()(EfiFileProtocol* file) const noexcept
    {
        if (file != nullptr)
            file->close(file);
    }
};

/// @brief Deleter functor releasing allocated UEFI physical pages on cleanup.
/// @satisfies VICTORIOS-VTY-001-02
struct EfiPagesDeleter {
    /// @brief Boot services table pointer used to free allocated pages.
    EfiBootServices* bootServices { nullptr };
    /// @brief Count of 4 kB pages managed by the resource handle.
    uint64_t pages { 0ULL };

    /// @brief Release `phys` pages when both `bootServices` and `pages` are valid.
    /// @param phys Base physical address returned by AllocatePages.
    void operator()(EfiPhysicalAddress phys) const noexcept
    {
        if ((bootServices != nullptr) && (phys != 0ULL) && (pages != 0ULL))
            bootServices->freePages(phys, pages);
    }
};

/// @brief Open a read-only file handle on the boot EFI System Partition (ESP) volume.
/// @param imageHandle Handle of the running UEFI bootloader image.
/// @param bootServices Guaranteed non-null pointer to UEFI Boot Services.
/// @param filePath Null-terminated UTF-16 path on the boot ESP volume.
/// @param outFile Output pointer receiving the opened UEFI file handle.
/// @return Status kEfiSuccess on success, or the failing UEFI status code.
/// @satisfies VICTORIOS-BOOT-002-01
inline EfiStatus openEspFile(EfiHandle imageHandle, victorios::types::NotNull<EfiBootServices*> bootServices,
    const char16_t* filePath, EfiFileProtocol** outFile) noexcept
{
    void* loadedImageRaw = nullptr;
    EfiStatus status     = bootServices->handleProtocol(imageHandle, &kLoadedImageProtocolGuid, &loadedImageRaw);
    if (isError(status) || (loadedImageRaw == nullptr))
        return status;
    EfiLoadedImageProtocol* const loadedImage = static_cast<EfiLoadedImageProtocol*>(loadedImageRaw);

    void* fileSystemRaw = nullptr;
    status = bootServices->handleProtocol(loadedImage->deviceHandle, &kSimpleFileSystemProtocolGuid, &fileSystemRaw);
    if (isError(status) || (fileSystemRaw == nullptr))
        return status;
    EfiSimpleFileSystemProtocol* const fileSystem = static_cast<EfiSimpleFileSystemProtocol*>(fileSystemRaw);

    EfiFileProtocol* rootRaw = nullptr;
    status                   = fileSystem->openVolume(fileSystem, &rootRaw);
    if (isError(status) || (rootRaw == nullptr))
        return status;
    victorios::types::UniquePtr<EfiFileProtocol, EfiFileDeleter> root(rootRaw);

    EfiFileProtocol* fileRaw = nullptr;
    status                   = root->open(root.get(), &fileRaw, filePath, kEfiFileModeRead, 0ULL);
    if (isError(status) || (fileRaw == nullptr))
        return status;
    *outFile = fileRaw;
    return kEfiSuccess;
}

/// @brief Query the exact byte size of an open UEFI file and rewind to offset zero.
/// @param file Open UEFI file protocol handle.
/// @param outSize Output exact byte size of the file.
/// @return Status kEfiSuccess on success, or the failing UEFI status code.
/// @satisfies VICTORIOS-BOOT-002-01
inline EfiStatus queryEspFileSize(EfiFileProtocol* file, uint64_t* outSize) noexcept
{
    EfiStatus status = file->setPosition(file, kEfiFileEndPosition);
    if (isError(status))
        return status;

    uint64_t fileSize = 0ULL;
    status            = file->getPosition(file, &fileSize);
    if (isError(status) || (fileSize == 0ULL))
        return isError(status) ? status : kEfiErrorMask;

    status = file->setPosition(file, 0ULL);
    if (isError(status))
        return status;

    *outSize = fileSize;
    return kEfiSuccess;
}

/// @brief Allocate LoaderData pages preferring low 32-bit physical memory with any-address fallback.
/// @param bootServices Guaranteed non-null pointer to UEFI Boot Services.
/// @param pages Count of 4 kB pages to allocate.
/// @param outPhys Output physical base address of the allocated pages.
/// @return Status kEfiSuccess on success, or the failing UEFI status code.
/// @satisfies VICTORIOS-BOOT-002-01
inline EfiStatus allocateLoaderPages(
    victorios::types::NotNull<EfiBootServices*> bootServices, uint64_t pages, EfiPhysicalAddress* outPhys) noexcept
{
    EfiPhysicalAddress bufferPhys = kMaxLowPhysicalAddress;
    EfiStatus status              = bootServices->allocatePages(
        EfiAllocateType::AllocateMaxAddress, EfiMemoryType::LoaderData, pages, &bufferPhys);
    if (isError(status) || (bufferPhys == 0ULL)) {
        bufferPhys = 0ULL;
        status     = bootServices->allocatePages(
            EfiAllocateType::AllocateAnyPages, EfiMemoryType::LoaderData, pages, &bufferPhys);
    }
    if (isError(status) || (bufferPhys == 0ULL))
        return status;
    *outPhys = bufferPhys;
    return kEfiSuccess;
}

/// @brief Open and read an arbitrary ESP file into page-aligned LoaderData physical memory.
/// @param imageHandle Handle of the running UEFI bootloader image.
/// @param bootServices Guaranteed non-null pointer to UEFI Boot Services.
/// @param filePath Null-terminated UTF-16 path on the boot ESP volume.
/// @param outPhys Output physical base address of the allocated file pages.
/// @param outSize Output exact byte size of the loaded file.
/// @return Status kEfiSuccess on success, or the failing UEFI status code.
/// @satisfies VICTORIOS-BOOT-002-01
inline EfiStatus loadEspFile(EfiHandle imageHandle, victorios::types::NotNull<EfiBootServices*> bootServices,
    const char16_t* filePath, EfiPhysicalAddress* outPhys, uint64_t* outSize) noexcept
{
    EfiFileProtocol* fileRaw = nullptr;
    EfiStatus status         = openEspFile(imageHandle, bootServices, filePath, &fileRaw);
    if (isError(status))
        return status;
    victorios::types::UniquePtr<EfiFileProtocol, EfiFileDeleter> file(fileRaw);

    uint64_t fileSize = 0ULL;
    status            = queryEspFileSize(file.get(), &fileSize);
    if (isError(status)) {
        return status;
    }
    if (fileSize > (UINT64_MAX - (victorios::elf::kPageSize - 1ULL))) {
        return kEfiErrorMask;
    }
    const uint64_t pages = (fileSize + victorios::elf::kPageSize - 1ULL) / victorios::elf::kPageSize;
    if ((pages == 0ULL) || (pages > (SIZE_MAX / victorios::elf::kPageSize))) {
        return kEfiErrorMask;
    }
    EfiPhysicalAddress bufferPhys = 0ULL;
    status                        = allocateLoaderPages(bootServices, pages, &bufferPhys);
    if (isError(status))
        return status;

    victorios::types::OwnedResource<EfiPhysicalAddress, EfiPagesDeleter, 0ULL> bufferOwner(
        bufferPhys, EfiPagesDeleter { bootServices.get(), pages });

    void* const buffer = addressToPointer<void*>(bufferPhys);
    memset(buffer, 0, static_cast<size_t>(pages * victorios::elf::kPageSize));
    uint64_t bytesRead = fileSize;
    status             = file->read(file.get(), &bytesRead, buffer);
    if (isError(status) || (bytesRead != fileSize))
        return isError(status) ? status : kEfiErrorMask;

    *outPhys = bufferOwner.release();
    *outSize = fileSize;
    return kEfiSuccess;
}

/// @brief Copy loadable ELF64 kernel segments into physical memory and record segment descriptors.
/// @param elfSpan Byte span covering the loaded ELF64 kernel file.
/// @param span Computed virtual load span of the kernel image.
/// @param outKernel Kernel image descriptor receiving segment metadata.
/// @return True when every `PT_LOAD` segment fits in bounds and within `kMaxLoadSegments`.
/// @satisfies VICTORIOS-BOOT-002-01
inline bool copyKernelSegments(const victorios::types::Span<const uint8_t>& elfSpan,
    const victorios::elf::LoadSpan& span, LoadedKernelImage& outKernel) noexcept
{
    bool ok = true;
    victorios::elf::Elf64Parser::forEachLoadSegment(
        elfSpan, [&](const victorios::elf::Elf64ProgramHeader& ph, victorios::types::Span<const uint8_t> payload) {
            if (!ok) {
                return;
            }
            if (!payload.empty()) {
                if ((ph.vaddr < span.virtualStart) || (ph.vaddr > span.virtualEnd)
                    || (payload.size() > (span.virtualEnd - ph.vaddr))) {
                    ok = false;
                    return;
                }
                const uint64_t destPhys = outKernel.physBase + (ph.vaddr - span.virtualStart);
                memcpy(addressToPointer<void*>(destPhys), payload.data(), payload.size());
            }
            if (outKernel.segmentCount >= kMaxLoadSegments) {
                ok = false;
                return;
            }
            outKernel.segments[outKernel.segmentCount++] = LoadSegmentDesc {
                .vaddr = ph.vaddr,
                .memsz = ph.memsz,
                .flags = ph.flags,
            };
        });
    return ok;
}

/// @brief Allocate and zero low physical pages for the microkernel ELF64 load span.
/// @param systemTable Pointer to the firmware UEFI System Table.
/// @param kernelBytes Page-aligned byte size of the kernel load span.
/// @param outPhysBase Output physical base address of the allocated kernel pages.
/// @return Status kEfiSuccess on success, or the failing UEFI status code.
/// @satisfies VICTORIOS-BOOT-002-01
inline EfiStatus allocateKernelPages(
    EfiSystemTable* systemTable, uint64_t kernelBytes, EfiPhysicalAddress* outPhysBase) noexcept
{
    const uint64_t kernelPages        = kernelBytes / victorios::elf::kPageSize;
    EfiPhysicalAddress kernelPhysBase = kMaxLowPhysicalAddress;
    const EfiStatus status            = systemTable->bootServices->allocatePages(
        EfiAllocateType::AllocateMaxAddress, EfiMemoryType::LoaderData, kernelPages, &kernelPhysBase);
    if (isError(status)) {
        printLine(systemTable, u"[VICTORIOS-UEFI] ERROR: AllocateMaxAddress failed for kernel status=");
        printHex(systemTable, status);
        printLine(systemTable, u"\r\n");
        return status;
    }
    memset(addressToPointer<void*>(kernelPhysBase), 0, static_cast<size_t>(kernelBytes));
    *outPhysBase = kernelPhysBase;
    return kEfiSuccess;
}

/// @brief Load and parse the microkernel ELF64 image into low physical memory.
/// @param imageHandle Handle of this BOOTX64.EFI application image.
/// @param systemTable Pointer to the firmware UEFI System Table.
/// @param outKernel Output structure receiving kernel bounds and segment descriptors.
/// @return Status kEfiSuccess on success, or the failing UEFI status code.
/// @satisfies VICTORIOS-BOOT-002-01
inline EfiStatus loadKernelImage(
    EfiHandle imageHandle, EfiSystemTable* systemTable, LoadedKernelImage& outKernel) noexcept
{
    EfiBootServices* const bs  = systemTable->bootServices;
    EfiPhysicalAddress elfPhys = 0ULL;
    uint64_t elfSize           = 0ULL;
    EfiStatus status
        = loadEspFile(imageHandle, victorios::types::NotNull<EfiBootServices*>(*bs), kKernelPath, &elfPhys, &elfSize);
    if (isError(status)) {
        printLine(systemTable, u"[VICTORIOS-UEFI] ERROR: Failed to read kernel.elf\r\n");
        return status;
    }

    const uint64_t elfPages = (elfSize + victorios::elf::kPageSize - 1ULL) / victorios::elf::kPageSize;
    victorios::types::OwnedResource<EfiPhysicalAddress, EfiPagesDeleter, 0ULL> elfOwner(
        elfPhys, EfiPagesDeleter { bs, elfPages });
    const victorios::types::Span<const uint8_t> elfSpan(
        addressToPointer<const uint8_t*>(elfOwner.get()), static_cast<size_t>(elfSize));
    victorios::elf::LoadSpan span {};
    if (victorios::elf::Elf64Parser::computeLoadSpan(elfSpan, span) != victorios::elf::ParseError::Ok) {
        printLine(systemTable, u"[VICTORIOS-UEFI] ERROR: Invalid ELF64 kernel image\r\n");
        return kEfiErrorMask;
    }

    const uint64_t kernelBytes        = span.virtualEnd - span.virtualStart;
    EfiPhysicalAddress kernelPhysBase = 0ULL;
    status                            = allocateKernelPages(systemTable, kernelBytes, &kernelPhysBase);
    if (isError(status))
        return status;

    outKernel = LoadedKernelImage {
        .physBase     = kernelPhysBase,
        .virtualStart = span.virtualStart,
        .sizeBytes    = kernelBytes,
        .entryAddress = span.entryAddress,
        .segments     = {},
        .segmentCount = 0U,
    };
    if (!copyKernelSegments(elfSpan, span, outKernel)) {
        printLine(systemTable, u"[VICTORIOS-UEFI] ERROR: Kernel ELF segment overflow\r\n");
        return kEfiErrorMask;
    }
    return kEfiSuccess;
}

/// @brief Optionally load `ironduke.elf` from the ESP volume when present.
/// @param imageHandle Handle of this BOOTX64.EFI application image.
/// @param bs Active UEFI Boot Services table.
/// @param bootModules Preallocated BootModule array.
/// @param moduleCount Active count of entries in `bootModules`.
/// @satisfies VICTORIOS-IRONDUKE-004-03
inline void loadOptionalIronDukeModule(EfiHandle imageHandle, EfiBootServices* bs,
    victorios::boot::BootModule* bootModules, uint32_t& moduleCount) noexcept
{
    if (moduleCount >= victorios::boot::kMaxBootModules)
        return;
    EfiPhysicalAddress modPhys = 0ULL;
    uint64_t modSize           = 0ULL;
    const EfiStatus status     = loadEspFile(
        imageHandle, victorios::types::NotNull<EfiBootServices*>(*bs), kIronDukeModulePath, &modPhys, &modSize);
    if (isError(status))
        return;
    bootModules[moduleCount].physicalBase   = modPhys;
    bootModules[moduleCount].virtualAddress = modPhys + victorios::mm::kHhdmBase;
    bootModules[moduleCount].sizeBytes      = modSize;
    copyAsciiName(bootModules[moduleCount].name, victorios::boot::kMaxModuleNameLength, "ironduke.elf");
    ++moduleCount;
}

/// @brief Load all preconfigured Ring-3 boot modules from the ESP volume.
/// @param imageHandle Handle of this BOOTX64.EFI application image.
/// @param systemTable Pointer to the firmware UEFI System Table.
/// @param outModules Output pointer receiving the allocated BootModule array.
/// @param outCount Output count of loaded modules.
/// @return Status kEfiSuccess on success, or the failing UEFI status code.
/// @satisfies VICTORIOS-BOOT-002-01
inline EfiStatus loadBootModules(EfiHandle imageHandle, EfiSystemTable* systemTable,
    victorios::boot::BootModule** outModules, uint32_t* outCount) noexcept
{
    EfiBootServices* const bs = systemTable->bootServices;
    void* modulesRaw          = nullptr;
    EfiStatus status          = bs->allocatePool(
        EfiMemoryType::LoaderData, sizeof(victorios::boot::BootModule) * victorios::boot::kMaxBootModules, &modulesRaw);
    if (isError(status) || (modulesRaw == nullptr))
        return status;

    victorios::boot::BootModule* const bootModules = static_cast<victorios::boot::BootModule*>(modulesRaw);
    memset(bootModules, 0, sizeof(victorios::boot::BootModule) * victorios::boot::kMaxBootModules);

    uint32_t moduleCount = 0U;
    for (size_t i = 0U; i < kBootModuleSpecCount; ++i) {
        EfiPhysicalAddress modPhys = 0ULL;
        uint64_t modSize           = 0ULL;

        status = loadEspFile(imageHandle, victorios::types::NotNull<EfiBootServices*>(*bs), kBootModuleSpecs[i].path,
            &modPhys, &modSize);
        if (isError(status)) {
            printLine(systemTable, u"[VICTORIOS-UEFI] ERROR: Failed to read boot module\r\n");
            return status;
        }
        bootModules[moduleCount].physicalBase   = modPhys;
        bootModules[moduleCount].virtualAddress = modPhys + victorios::mm::kHhdmBase;
        bootModules[moduleCount].sizeBytes      = modSize;
        copyAsciiName(bootModules[moduleCount].name, victorios::boot::kMaxModuleNameLength, kBootModuleSpecs[i].name);
        ++moduleCount;
    }

    loadOptionalIronDukeModule(imageHandle, bs, bootModules, moduleCount);
    status = tryLoadIronDukeBoot(imageHandle, systemTable, bootModules, moduleCount);
    if (isError(status))
        return status;

    *outModules = bootModules;
    *outCount   = moduleCount;
    return kEfiSuccess;
}

/// @brief Preallocate the page-table frame pool, BootInfo, MemoryRegion array, and memory map buffer.
/// @param bs Active UEFI Boot Services table.
/// @param outBuffers Output structure populated with allocated buffers.
/// @return Status kEfiSuccess on success, or the failing UEFI status code.
/// @satisfies VICTORIOS-BOOT-002-01
inline EfiStatus allocateHandoffBuffers(EfiBootServices* bs, BootHandoffBuffers& outBuffers) noexcept
{
    EfiPhysicalAddress ptPoolBase = kMaxLowPhysicalAddress;
    EfiStatus status              = bs->allocatePages(
        EfiAllocateType::AllocateMaxAddress, EfiMemoryType::LoaderData, kPageTablePoolFrames, &ptPoolBase);
    if (isError(status))
        return status;

    void* bootInfoRaw = nullptr;
    status            = bs->allocatePool(EfiMemoryType::LoaderData, sizeof(victorios::boot::BootInfo), &bootInfoRaw);
    if (isError(status) || (bootInfoRaw == nullptr))
        return status;

    void* regionsRaw = nullptr;
    status           = bs->allocatePool(EfiMemoryType::LoaderData,
        sizeof(victorios::boot::MemoryRegion) * victorios::boot::kMaxMemoryRegions, &regionsRaw);
    if (isError(status) || (regionsRaw == nullptr))
        return status;

    uint64_t mapBufferCapacity = 0ULL;
    uint64_t mapKey            = 0ULL;
    uint64_t descriptorSize    = 0ULL;
    uint32_t descriptorVersion = 0U;

    status = bs->getMemoryMap(&mapBufferCapacity, nullptr, &mapKey, &descriptorSize, &descriptorVersion);
    if (status != kEfiBufferTooSmall)
        return isError(status) ? status : kEfiErrorMask;

    mapBufferCapacity += kMemoryMapSlackBytes;
    void* mapBuffer = nullptr;
    status          = bs->allocatePool(EfiMemoryType::LoaderData, mapBufferCapacity, &mapBuffer);
    if (isError(status) || (mapBuffer == nullptr))
        return status;

    outBuffers = BootHandoffBuffers {
        .ptPoolBase  = ptPoolBase,
        .bootInfo    = static_cast<victorios::boot::BootInfo*>(bootInfoRaw),
        .regions     = static_cast<victorios::boot::MemoryRegion*>(regionsRaw),
        .mapBuffer   = mapBuffer,
        .mapCapacity = mapBufferCapacity,
    };
    return kEfiSuccess;
}

/// @brief Capture the final UEFI memory map and exit Boot Services with bounded retries.
/// @param imageHandle Handle of this BOOTX64.EFI application image.
/// @param bs Active UEFI Boot Services table.
/// @param buffers Preallocated handoff buffers holding the memory map buffer.
/// @param outMap Output view describing the final captured memory map.
/// @param outMapKey Output final UEFI memory map key.
/// @return Status kEfiSuccess once Boot Services exit, or kEfiErrorMask on failure.
/// @satisfies VICTORIOS-BOOT-002-01
inline EfiStatus exitBootServicesWithRetry(EfiHandle imageHandle, EfiBootServices* bs,
    const BootHandoffBuffers& buffers, UefiMemoryMapView& outMap, uint64_t& outMapKey) noexcept
{
    uint64_t mapSize           = 0ULL;
    uint64_t mapKey            = 0ULL;
    uint64_t descriptorSize    = 0ULL;
    uint32_t descriptorVersion = 0U;

    for (uint32_t attempt = 0U; attempt < kMaxExitRetries; ++attempt) {
        mapSize                   = buffers.mapCapacity;
        const EfiStatus mapStatus = bs->getMemoryMap(&mapSize, static_cast<EfiMemoryDescriptor*>(buffers.mapBuffer),
            &mapKey, &descriptorSize, &descriptorVersion);
        if (isError(mapStatus))
            continue;

        if (bs->exitBootServices(imageHandle, mapKey) == kEfiSuccess) {
            outMap = UefiMemoryMapView {
                .buffer         = static_cast<const uint8_t*>(buffers.mapBuffer),
                .size           = mapSize,
                .descriptorSize = descriptorSize,
            };
            outMapKey = mapKey;
            return kEfiSuccess;
        }
    }

    return kEfiErrorMask;
}

/// @brief Translate a firmware `GOP` pixel format to `FramebufferPixelFormat`.
/// @param fmt Raw `UEFI` `GOP` pixel format enum.
/// @return Matching `RGBX32`/`BGRX32` format, or `None` when unsupported.
/// @satisfies VICTORIOS-BOOT-002-02
inline victorios::boot::FramebufferPixelFormat translateGopFormat(EfiGraphicsPixelFormat fmt) noexcept
{
    if (fmt == EfiGraphicsPixelFormat::PixelRedGreenBlueReserved8BitPerColor)
        return victorios::boot::FramebufferPixelFormat::Rgbx32;
    if (fmt == EfiGraphicsPixelFormat::PixelBlueGreenRedReserved8BitPerColor)
        return victorios::boot::FramebufferPixelFormat::Bgrx32;
    return victorios::boot::FramebufferPixelFormat::None;
}

/// @brief Return true when a `GOP` mode descriptor matches preferred `1024x768` linear 32-bit output.
/// @param info Queried mode descriptor pointer.
/// @param infoSize Byte size returned by `queryMode`.
/// @return True when the mode is linear 32-bit `1024x768`.
/// @satisfies VICTORIOS-BOOT-002-02
inline bool isPreferredGopMode(const EfiGraphicsOutputModeInformation* info, uint64_t infoSize) noexcept
{
    if ((info == nullptr) || (infoSize < sizeof(EfiGraphicsOutputModeInformation)))
        return false;
    const bool isLinear32 = (translateGopFormat(info->pixelFormat) != victorios::boot::FramebufferPixelFormat::None);
    return isLinear32 && (info->horizontalResolution == 1024U) && (info->verticalResolution == 768U);
}

/// @brief Prefer a `1024x768` linear 32-bit `GOP` mode when firmware advertises one.
/// @param gop Active `EFI_GRAPHICS_OUTPUT_PROTOCOL` pointer.
/// @satisfies VICTORIOS-BOOT-002-02
inline void selectPreferredGopMode(EfiGraphicsOutputProtocol* gop) noexcept
{
    if ((gop == nullptr) || (gop->mode == nullptr) || (gop->queryMode == nullptr) || (gop->setMode == nullptr))
        return;
    const uint32_t maxModes = gop->mode->maxMode < 256U ? gop->mode->maxMode : 256U;
    for (uint32_t idx = 0U; idx < maxModes; ++idx) {
        uint64_t infoSize                      = 0ULL;
        EfiGraphicsOutputModeInformation* info = nullptr;
        if (isError(gop->queryMode(gop, idx, &infoSize, &info)))
            continue;
        if (isPreferredGopMode(info, infoSize)) {
            if (gop->mode->mode != idx)
                (void)gop->setMode(gop, idx);
            return;
        }
    }
}

/// @brief Discover and validate the active `UEFI` `GOP` linear framebuffer before exiting Boot Services.
/// @param bs Active `UEFI` Boot Services table.
/// @param outFb Output descriptor receiving validated framebuffer geometry, or zeroed on fallback.
/// @satisfies VICTORIOS-VTY-001-02
inline void discoverGopFramebuffer(EfiBootServices* bs, victorios::boot::FramebufferInfo& outFb) noexcept
{
    outFb = victorios::boot::FramebufferInfo {};
    if ((bs == nullptr) || (bs->hdr.headerSize < 328U) || (bs->locateProtocol == nullptr))
        return;
    void* gopRaw = nullptr;
    if (isError(bs->locateProtocol(&kGraphicsOutputProtocolGuid, nullptr, &gopRaw)) || (gopRaw == nullptr))
        return;
    EfiGraphicsOutputProtocol* const gop = static_cast<EfiGraphicsOutputProtocol*>(gopRaw);
    selectPreferredGopMode(gop);
    if ((gop->mode == nullptr) || (gop->mode->info == nullptr)
        || (gop->mode->sizeOfInfo < sizeof(EfiGraphicsOutputModeInformation))) {
        return;
    }
    const victorios::boot::FramebufferPixelFormat fmt = translateGopFormat(gop->mode->info->pixelFormat);
    const victorios::boot::FramebufferInfo cand {
        .physicalBase      = gop->mode->frameBufferBase,
        .sizeBytes         = gop->mode->frameBufferSize,
        .width             = gop->mode->info->horizontalResolution,
        .height            = gop->mode->info->verticalResolution,
        .pixelsPerScanLine = gop->mode->info->pixelsPerScanLine,
        .pixelFormat       = fmt,
    };
    if (cand.isValid() && cand.isPresent())
        outFb = cand;
}

/// @brief Build higher-half page tables, populate BootInfo, switch CR3, and jump to the kernel.
/// @param ctx Final handoff context captured after ExitBootServices.
/// @satisfies VICTORIOS-BOOT-002-02
[[noreturn]] inline void transferToKernel(KernelTransferContext& ctx) noexcept
{
    enableNxeBit();
    const uint64_t hhdmMapBytes = computeHighestMappedPhysical(ctx.memoryMap);
    const PageTableBuildConfig ptConfig {
        .poolBase       = ctx.buffers.ptPoolBase,
        .kernelPhysBase = ctx.kernel.physBase,
        .virtualStart   = ctx.kernel.virtualStart,
        .segments       = ctx.kernel.segments,
        .segmentCount   = ctx.kernel.segmentCount,
        .hhdmMapBytes   = hhdmMapBytes,
    };
    const uint64_t pml4Phys = buildKernelPageTables(ptConfig);
    if (pml4Phys == 0ULL) {
        for (;;)
            asm volatile("cli; hlt");
    }

    const BootHandoffParams handoff {
        .bootInfo        = ctx.buffers.bootInfo,
        .regions         = ctx.buffers.regions,
        .memoryMap       = ctx.memoryMap,
        .kernelPhys      = PhysicalRange { ctx.kernel.physBase, ctx.kernel.sizeBytes },
        .kernelVirtStart = ctx.kernel.virtualStart,
        .ptPool          = PhysicalRange { ctx.buffers.ptPoolBase, kPageTablePoolFrames * victorios::elf::kPageSize },
        .pml4Phys        = pml4Phys,
        .acpiRsdpPhys    = ctx.acpiRsdpPhys,
        .modules         = ctx.modules,
        .moduleCount     = ctx.moduleCount,
        .bootEntropy     = ctx.bootEntropy,
        .framebuffer     = ctx.framebuffer,
        .badRam          = ctx.badRam,
    };
    populateBootInfo(handoff);

    volatile uint8_t* const wipePtr = ctx.bootEntropy;
    for (size_t i = 0U; i < sizeof(ctx.bootEntropy); ++i)
        wipePtr[i] = 0U;

    const victorios::boot::BootInfo* const bootInfoVirt = addressToPointer<const victorios::boot::BootInfo*>(
        pointerToAddress(ctx.buffers.bootInfo) + victorios::mm::kHhdmBase);

    asm volatile("mov %0, %%cr3\n\t"
                 "jmp *%1\n\t"
        :
        : "r"(pml4Phys), "r"(ctx.kernel.entryAddress), "D"(bootInfoVirt)
        : "memory");
    __builtin_unreachable();
}

/// @brief Clear the `PCI` `BusMaster` enable bit across all 256 `PCI` buses.
/// @satisfies VICTORIOS-BOOT-003-02
void clearAllPciBusMasters() noexcept;

/// @brief Pre-exit verified boot gate implemented in `EfiVerifiedBoot.cpp`.
/// @satisfies VICTORIOS-BOOT-003-03
EfiStatus runVerifiedBootGate(EfiHandle imageHandle, EfiSystemTable* systemTable, uint64_t kernelPhys,
    uint64_t kernelBytes, victorios::types::Span<const victorios::boot::BootModule> modules) noexcept;

} // namespace uefi::detail

/// @brief UEFI bootloader entry orchestration in the directory-aligned namespace.
namespace uefi {

/// @brief Orchestrate kernel loading, module loading, Boot Services exit, and kernel transfer.
/// @param imageHandle Handle of this BOOTX64.EFI application image.
/// @param systemTable Pointer to the firmware UEFI System Table.
/// @return Error status code on failure; does not return on success.
/// @satisfies VICTORIOS-BOOT-002-02
inline EfiStatus runBootloader(EfiHandle imageHandle, EfiSystemTable* systemTable) noexcept
{
    if ((systemTable == nullptr) || (systemTable->bootServices == nullptr))
        return kEfiErrorMask;

    EfiBootServices* const bs = systemTable->bootServices;
    detail::printLine(systemTable, u"[VICTORIOS-UEFI] Loading \\EFI\\VICTORIOS\\kernel.elf...\r\n");

    detail::KernelTransferContext ctx {};
    ctx.acpiRsdpPhys = detail::findAcpi20Rsdp(systemTable);
    detail::runUefiBadRamPreScan(imageHandle, systemTable, ctx.badRam);

    EfiStatus status = detail::loadKernelImage(imageHandle, systemTable, ctx.kernel);
    if (detail::isError(status))
        return status;

    victorios::boot::BootModule* bootModules = nullptr;
    status = detail::loadBootModules(imageHandle, systemTable, &bootModules, &ctx.moduleCount);
    if (detail::isError(status))
        return status;
    ctx.modules = bootModules;

    status = detail::allocateHandoffBuffers(bs, ctx.buffers);
    if (detail::isError(status))
        return status;

    detail::discoverGopFramebuffer(bs, ctx.framebuffer);
    detail::collectBootEntropy(bs, ctx.bootEntropy);
    status = detail::runVerifiedBootGate(imageHandle, systemTable, ctx.kernel.physBase, ctx.kernel.sizeBytes,
        victorios::types::Span<const victorios::boot::BootModule>(ctx.modules, ctx.moduleCount));
    if (detail::isError(status))
        return status;
    detail::printLine(systemTable, u"[VICTORIOS-UEFI] Entering higher-half microkernel...\r\n");

    uint64_t mapKey = 0ULL;
    status          = detail::exitBootServicesWithRetry(imageHandle, bs, ctx.buffers, ctx.memoryMap, mapKey);
    if (detail::isError(status))
        return status;

    detail::clearAllPciBusMasters();

    for (size_t b = 0U; b < 8U; ++b)
        ctx.bootEntropy[b] ^= static_cast<unsigned int>(static_cast<uint8_t>((mapKey >> (b * 8U)) & 0xFFU));

    detail::transferToKernel(ctx);
}

} // namespace uefi

/// @brief Load the microkernel ELF image, build higher-half page tables, exit Boot Services, and start the kernel.
/// @param imageHandle Handle of this BOOTX64.EFI application image.
/// @param systemTable Pointer to the firmware UEFI System Table.
/// @return Error status code on kernel load failure; does not return on success.
/// @satisfies VICTORIOS-BOOT-002-02
extern "C" uefi::EfiStatus EFI_ABI efiMain(uefi::EfiHandle imageHandle, uefi::EfiSystemTable* systemTable)
{
    return uefi::runBootloader(imageHandle, systemTable);
}
