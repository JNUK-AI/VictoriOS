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

/// @brief UEFI bootloader implementation helpers and Executable and Linkable Format (ELF) handoff logic.
namespace uefi::detail {

/// @brief Path on the Extensible Firmware Interface (EFI) System Partition (ESP) for the microkernel ELF image.
inline constexpr const char16_t* kKernelPath = u"\\EFI\\VICTORIOS\\kernel.elf";

/// @brief Path on the Extensible Firmware Interface (EFI) System Partition (ESP) for the init server ELF image.
inline constexpr const char16_t* kInitModulePath = u"\\EFI\\VICTORIOS\\init.elf";

/// @brief Path on the ESP volume for the Ring-3 client test ELF image.
inline constexpr const char16_t* kClientModulePath = u"\\EFI\\VICTORIOS\\client.elf";

/// @brief Path on the ESP volume for the Ring-3 device driver server ELF image.
inline constexpr const char16_t* kDrvModulePath = u"\\EFI\\VICTORIOS\\drv.elf";

/// @brief Path on the ESP volume for the Ring-3 `AHCI` block storage server ELF image.
inline constexpr const char16_t* kBlkModulePath = u"\\EFI\\VICTORIOS\\blk.elf";

/// @brief Path on the ESP volume for the Ring-3 Virtual File System (VFS) server ELF image.
inline constexpr const char16_t* kVfsModulePath = u"\\EFI\\VICTORIOS\\vfs.elf";

/// @brief Path on the ESP volume for the Ring-3 network stack server ELF image.
inline constexpr const char16_t* kNetModulePath = u"\\EFI\\VICTORIOS\\net.elf";

/// @brief Path on the ESP volume for the Ring-3 POSIX personality server ELF image.
inline constexpr const char16_t* kPosixModulePath = u"\\EFI\\VICTORIOS\\posix.elf";

/// @brief Path on the ESP volume for the Ring-3 Milestone 5 (M5) end-to-end verification client.
inline constexpr const char16_t* kM5ClientModulePath = u"\\EFI\\VICTORIOS\\m5client.elf";

/// @brief Path on the ESP volume for the Uniform Standard Tape Archive (USTAR) ramdisk.
inline constexpr const char16_t* kRamdiskModulePath = u"\\EFI\\VICTORIOS\\ramdisk.tar";

/// @brief Extra byte slack for the UEFI memory map buffer.
inline constexpr uint64_t kMemoryMapSlackBytes = 4096ULL;

/// @brief Maximum attempts for the GetMemoryMap and ExitBootServices handoff loop.
inline constexpr uint32_t kMaxExitRetries = 8U;

/// @brief Preallocated physical frame count for early 4-level page tables.
inline constexpr uint64_t kPageTablePoolFrames = 256ULL;

/// @brief Identity and Higher-Half Direct Map (HHDM) minimum span mapped by the loader (4 GB).
inline constexpr uint64_t kInitialMapBytes = 0x100000000ULL;

/// @brief Maximum physical span mapped by early 2 MB `HHDM` and identity tables (64 GB).
inline constexpr uint64_t kMaxHhdmMapBytes = 64ULL * 1024ULL * 1024ULL * 1024ULL;

/// @brief Maximum 32-bit physical address keeping `CR3` reachable by `ApTrampoline.S`.
inline constexpr uint64_t kMaxLowPhysicalAddress = 0xFFFFFFFFULL;

/// @brief Maximum count of loadable ELF segments tracked across ExitBootServices.
inline constexpr size_t kMaxLoadSegments = 16U;

/// @brief Count of preloaded Ring-3 boot modules on the ESP volume.
inline constexpr size_t kBootModuleSpecCount = 9U;

/// @brief Model-Specific Register (MSR) index for IA32_EFER.
inline constexpr uint32_t kMsrEfer = 0xC0000080U;

/// @brief No-Execute Enable (NXE) bit inside IA32_EFER (bit 11).
inline constexpr uint64_t kEferNxeBit = 1ULL << 11U;

/// @brief Function pointer type of kernel _start with the System V AMD64 Application Binary Interface (ABI).
using KernelEntryFn = void(__attribute__((sysv_abi)) *)(const victorios::boot::BootInfo*);

/// @brief Convert a 64-bit byte address to a typed pointer value.
/// @tparam T Target pointer type.
/// @param address Raw 64-bit address value.
/// @return Pointer of type `T` for `address`.
template <typename T> inline T addressToPointer(uint64_t address) noexcept
{
    return __builtin_bit_cast(T, address);
}

/// @brief Convert a pointer value to a 64-bit unsigned address.
/// @param pointer Pointer to convert.
/// @return Raw 64-bit address of `pointer`.
inline uint64_t pointerToAddress(const void* pointer) noexcept
{
    return __builtin_bit_cast(uint64_t, pointer);
}

/// @brief Descriptor saving PT_LOAD virtual bounds and flags before freeing the ELF buffer.
struct LoadSegmentDesc {
    /// @brief Segment virtual start address from Elf64ProgramHeader::vaddr.
    uint64_t vaddr { 0ULL };
    /// @brief Segment memory span in bytes from Elf64ProgramHeader::memsz.
    uint64_t memsz { 0ULL };
    /// @brief Segment permission flags from Elf64ProgramHeader::flags.
    uint32_t flags { 0U };
};

/// @brief Contiguous physical byte range described by base address and length.
struct PhysicalRange {
    /// @brief Starting physical byte address of the range.
    uint64_t base { 0ULL };
    /// @brief Length of the range in bytes.
    uint64_t length { 0ULL };
};

/// @brief Static mapping from an ESP module path to its boot module name.
struct ModuleSpec {
    /// @brief UTF-16 file path on the boot ESP volume.
    const char16_t* path;
    /// @brief Short ASCII module name stored in BootModule.
    const char* name;
};

/// @brief Preconfigured Ring-3 boot modules loaded from the ESP volume.
inline constexpr ModuleSpec kBootModuleSpecs[kBootModuleSpecCount] = {
    { kInitModulePath, "init.elf" },
    { kClientModulePath, "client.elf" },
    { kDrvModulePath, "drv.elf" },
    { kBlkModulePath, "blk.elf" },
    { kVfsModulePath, "vfs.elf" },
    { kNetModulePath, "net.elf" },
    { kPosixModulePath, "posix.elf" },
    { kM5ClientModulePath, "m5client.elf" },
    { kRamdiskModulePath, "ramdisk.tar" },
};

/// @brief Parameters required to build early 4-level kernel page tables.
struct PageTableBuildConfig {
    /// @brief Physical base address of the preallocated page-table frame pool.
    uint64_t poolBase { 0ULL };
    /// @brief Physical base address of the loaded kernel image.
    uint64_t kernelPhysBase { 0ULL };
    /// @brief Virtual base address of the loaded kernel image.
    uint64_t virtualStart { 0ULL };
    /// @brief Array of loadable kernel segment descriptors.
    const LoadSegmentDesc* segments { nullptr };
    /// @brief Count of valid entries in `segments`.
    size_t segmentCount { 0U };
    /// @brief Physical byte span mapped into identity and HHDM regions.
    uint64_t hhdmMapBytes { 0ULL };
};

/// @brief View over the raw UEFI memory map buffer and descriptor stride.
struct UefiMemoryMapView {
    /// @brief Pointer to the raw byte buffer from GetMemoryMap.
    const uint8_t* buffer { nullptr };
    /// @brief Valid byte size of `buffer`.
    uint64_t size { 0ULL };
    /// @brief Byte stride between consecutive EfiMemoryDescriptor records.
    uint64_t descriptorSize { 0ULL };
};

/// @brief Mutable accumulator collecting normalised memory regions and usable byte totals.
struct RegionAccumulator {
    /// @brief Destination array of normalised memory regions.
    victorios::boot::MemoryRegion* regions { nullptr };
    /// @brief Count of populated entries in `regions`.
    uint32_t count { 0U };
    /// @brief Cumulative sum of `MemoryKind::Usable` bytes.
    uint64_t usableBytes { 0ULL };

    /// @brief Append one memory region when capacity permits and update usable totals.
    /// @param range Physical base address and byte length of the region.
    /// @param kind Normalised memory classification.
    void append(PhysicalRange range, victorios::boot::MemoryKind kind) noexcept
    {
        if ((range.length == 0ULL) || (count >= victorios::boot::kMaxMemoryRegions))
            return;
        regions[count++] = victorios::boot::MemoryRegion {
            .baseAddress = range.base,
            .lengthBytes = range.length,
            .kind        = kind,
            .reserved    = 0U,
        };
        if (kind == victorios::boot::MemoryKind::Usable)
            usableBytes += range.length;
    }
};

/// @brief Physical layout and metadata needed to populate BootInfo.
struct BootHandoffParams {
    /// @brief Destination BootInfo structure.
    victorios::boot::BootInfo* bootInfo { nullptr };
    /// @brief Physical array of kMaxMemoryRegions entries.
    victorios::boot::MemoryRegion* regions { nullptr };
    /// @brief Raw UEFI memory map view.
    UefiMemoryMapView memoryMap { };
    /// @brief Physical range of the loaded kernel image.
    PhysicalRange kernelPhys { };
    /// @brief Virtual base address of the loaded kernel image.
    uint64_t kernelVirtStart { 0ULL };
    /// @brief Physical range of the early page-table frame pool.
    PhysicalRange ptPool { };
    /// @brief Physical base address of the root Page Map Level 4 (PML4) table.
    uint64_t pml4Phys { 0ULL };
    /// @brief Physical address of the Advanced Configuration and Power Interface (ACPI) 2.0 Root System Description
    /// Pointer (RSDP) table.
    uint64_t acpiRsdpPhys { 0ULL };
    /// @brief Physical array of preloaded BootModule entries.
    const victorios::boot::BootModule* modules { nullptr };
    /// @brief Count of valid entries in `modules`.
    uint32_t moduleCount { 0U };
    /// @brief Pointer to the 32-byte boot entropy buffer.
    const uint8_t* bootEntropy { nullptr };
};

/// @brief Loaded kernel image bounds, entry point, and segment descriptors.
struct LoadedKernelImage {
    /// @brief Physical base address of the loaded kernel pages.
    EfiPhysicalAddress physBase { 0ULL };
    /// @brief Virtual base address of the loaded kernel image.
    uint64_t virtualStart { 0ULL };
    /// @brief Page-aligned byte size of the loaded kernel image.
    uint64_t sizeBytes { 0ULL };
    /// @brief Virtual entry point address of the kernel.
    uint64_t entryAddress { 0ULL };
    /// @brief Loadable ELF segment descriptors.
    LoadSegmentDesc segments[kMaxLoadSegments] { };
    /// @brief Count of valid entries in `segments`.
    size_t segmentCount { 0U };
};

/// @brief Preallocated UEFI memory buffers retained across ExitBootServices.
struct BootHandoffBuffers {
    /// @brief Physical base address of the early page-table frame pool.
    EfiPhysicalAddress ptPoolBase { 0ULL };
    /// @brief Allocated BootInfo structure pointer.
    victorios::boot::BootInfo* bootInfo { nullptr };
    /// @brief Allocated MemoryRegion array pointer.
    victorios::boot::MemoryRegion* regions { nullptr };
    /// @brief Allocated GetMemoryMap scratch buffer pointer.
    void* mapBuffer { nullptr };
    /// @brief Byte capacity of `mapBuffer`.
    uint64_t mapCapacity { 0ULL };
};

/// @brief Final handoff state passed into the no-return kernel transfer step.
struct KernelTransferContext {
    /// @brief Loaded kernel image descriptor.
    LoadedKernelImage kernel { };
    /// @brief Preallocated handoff buffers.
    BootHandoffBuffers buffers { };
    /// @brief Final UEFI memory map captured before ExitBootServices.
    UefiMemoryMapView memoryMap { };
    /// @brief Physical address of the ACPI 2.0 RSDP table.
    uint64_t acpiRsdpPhys { 0ULL };
    /// @brief Preloaded boot modules array.
    const victorios::boot::BootModule* modules { nullptr };
    /// @brief Count of valid boot modules.
    uint32_t moduleCount { 0U };
    /// @brief Boot entropy bytes mixed with the UEFI map key.
    uint8_t bootEntropy[victorios::boot::kBootEntropyBytes] { };
};

/// @brief Bump-allocating page-table frame backend backed by a preallocated UEFI frame pool.
struct BootPageBackend {
    /// @brief Base physical address of the preallocated page-table frame pool.
    uint64_t poolBase { 0ULL };
    /// @brief Total number of 4 kB frames in the pool.
    uint64_t totalFrames { 0ULL };
    /// @brief Index of the next free frame in the pool.
    uint64_t nextFrame { 0ULL };

    /// @brief Allocate and zero one 4 kB physical frame from the preallocated pool.
    /// @return Physical byte address of the zeroed frame, or zero when exhausted.
    uint64_t allocateZeroedFrame() noexcept
    {
        if (nextFrame >= totalFrames)
            return 0ULL;
        const uint64_t phys = poolBase + nextFrame * victorios::mm::kPageSize4K;
        ++nextFrame;
        memset(addressToPointer<void*>(phys), 0, victorios::mm::kPageSize4K);
        return phys;
    }

    /// @brief Ignore frame release during monotonic early UEFI page table construction.
    /// @param phys Unused physical frame address.
    /// @return True when phys is non-zero.
    bool freeFrame(uint64_t phys) const noexcept
    {
        return phys != 0ULL;
    }

    /// @brief Identity-translate a physical frame address while UEFI identity mapping is active.
    /// @param phys Physical frame address.
    /// @return Direct pointer to phys.
    void* physToVirt(uint64_t phys) const noexcept
    {
        return addressToPointer<void*>(phys);
    }
};

static_assert(victorios::mm::PageFrameBackend<BootPageBackend>);

/// @brief Check whether a UEFI status value shows an error.
/// @param status Status code from a UEFI service.
/// @return True when the error bit is set.
constexpr bool isError(EfiStatus status) noexcept
{
    return (status & kEfiErrorMask) != 0ULL;
}

/// @brief Compare two UEFI Globally Unique Identifiers (GUIDs) for equality.
/// @param lhs First GUID.
/// @param rhs Second GUID.
/// @return True when all 16 bytes match.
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

/// @brief Convert a UEFI memory type value to a normalised victorios::boot::MemoryKind.
/// @param efiType Raw 32-bit UEFI memory type identifier.
/// @return Normalised MemoryKind value.
constexpr victorios::boot::MemoryKind classifyMemory(uint32_t efiType) noexcept
{
    switch (static_cast<EfiMemoryType>(efiType)) {
    case EfiMemoryType::ConventionalMemory:
    case EfiMemoryType::BootServicesCode:
    case EfiMemoryType::BootServicesData:
        return victorios::boot::MemoryKind::Usable;
    case EfiMemoryType::AcpiReclaimMemory:
        return victorios::boot::MemoryKind::AcpiReclaimable;
    case EfiMemoryType::LoaderCode:
    case EfiMemoryType::LoaderData:
        return victorios::boot::MemoryKind::BootloaderReclaimable;
    default:
        return victorios::boot::MemoryKind::Reserved;
    }
}

/// @brief Print a null-terminated 16-bit Unicode Transformation Format (UTF-16) message to an available UEFI text
/// console.
/// @param systemTable Pointer to the UEFI system table.
/// @param message UTF-16 string literal to print.
inline void printLine(EfiSystemTable* systemTable, const char16_t* message) noexcept
{
    if ((systemTable != nullptr) && (systemTable->conOut != nullptr))
        systemTable->conOut->outputString(systemTable->conOut, message);
}

/// @brief Print a 64-bit unsigned value in hexadecimal to the UEFI text console.
/// @param systemTable Pointer to the UEFI system table.
/// @param value Unsigned integer to format and print.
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

/// @brief Open a read-only file handle on the boot ESP volume.
/// @param imageHandle Handle of the running UEFI bootloader image.
/// @param bootServices Guaranteed non-null pointer to UEFI Boot Services.
/// @param filePath Null-terminated UTF-16 path on the boot ESP volume.
/// @param outFile Output pointer receiving the opened UEFI file handle.
/// @return Status kEfiSuccess on success, or the failing UEFI status code.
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
    if (isError(status))
        return status;

    const uint64_t pages          = (fileSize + victorios::elf::kPageSize - 1ULL) / victorios::elf::kPageSize;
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

/// @brief Read one EfiMemoryDescriptor record safely from a byte-aligned UEFI memory map buffer.
/// @param mapBuffer Pointer to the raw UEFI memory map buffer.
/// @param offset Byte offset of the descriptor entry.
/// @return Copied EfiMemoryDescriptor value.
inline EfiMemoryDescriptor readMemoryDescriptor(const uint8_t* mapBuffer, uint64_t offset) noexcept
{
    EfiMemoryDescriptor desc { };
    memcpy(&desc, mapBuffer + offset, sizeof(desc));
    return desc;
}

/// @brief Compute highest physical byte address to identity/HHDM map, rounded to 2 MB.
/// @param mapView Raw byte buffer view from `GetMemoryMap`.
/// @return Mapped byte span clamped to `[kInitialMapBytes, kMaxHhdmMapBytes]`.
inline uint64_t computeHighestMappedPhysical(const UefiMemoryMapView& mapView) noexcept
{
    uint64_t highest         = kInitialMapBytes;
    const uint64_t descBytes = sizeof(EfiMemoryDescriptor);
    if ((mapView.buffer == nullptr) || (mapView.descriptorSize < descBytes))
        return highest;
    for (uint64_t off = 0ULL; off + descBytes <= mapView.size; off += mapView.descriptorSize) {
        const EfiMemoryDescriptor desc = readMemoryDescriptor(mapView.buffer, off);
        const uint64_t length          = desc.numberOfPages * victorios::elf::kPageSize;
        if ((length == 0ULL) || (desc.physicalStart > UINT64_MAX - length))
            continue;
        const uint64_t end = desc.physicalStart + length;
        if (end > highest)
            highest = end;
    }
    if (highest > kMaxHhdmMapBytes)
        return kMaxHhdmMapBytes;
    const uint64_t aligned = (highest + victorios::mm::kPageSize2M - 1ULL) & ~(victorios::mm::kPageSize2M - 1ULL);
    return aligned <= kMaxHhdmMapBytes ? aligned : kMaxHhdmMapBytes;
}

/// @brief Map identity and HHDM 2 MB pages across the detected physical address span.
/// @param mapper Page table mapper using the boot frame pool.
/// @param pml4Phys Physical base address of the root PML4 table.
/// @param hhdmMapBytes Physical byte span to map.
/// @return True when every 2 MB identity and HHDM mapping succeeds.
inline bool mapIdentityAndHhdm(
    victorios::mm::PageTableMapper<BootPageBackend>& mapper, uint64_t pml4Phys, uint64_t hhdmMapBytes) noexcept
{
    const uint64_t mapSpan = hhdmMapBytes > kInitialMapBytes ? hhdmMapBytes : kInitialMapBytes;
    for (uint64_t offset = 0ULL; offset < mapSpan; offset += victorios::mm::kPageSize2M) {
        if (!mapper.mapPage2M(pml4Phys, offset, offset, victorios::mm::kFlagWritable))
            return false;
        if (!mapper.mapPage2M(pml4Phys, victorios::mm::kHhdmBase + offset, offset,
                victorios::mm::kFlagWritable | victorios::mm::kFlagNoExecute))
            return false;
    }
    return true;
}

/// @brief Map one loadable kernel ELF segment with W^X 4 kB page permissions.
/// @param mapper Page table mapper using the boot frame pool.
/// @param pml4Phys Physical base address of the root PML4 table.
/// @param config Page table build configuration.
/// @param seg Loadable segment descriptor to map.
/// @return True when all 4 kB pages of `seg` map cleanly.
inline bool mapKernelSegment(victorios::mm::PageTableMapper<BootPageBackend>& mapper, uint64_t pml4Phys,
    const PageTableBuildConfig& config, const LoadSegmentDesc& seg) noexcept
{
    if (seg.memsz == 0ULL)
        return true;

    const uint64_t pageStart = seg.vaddr & ~(victorios::mm::kPageSize4K - 1ULL);
    const uint64_t pageEnd
        = (seg.vaddr + seg.memsz + victorios::mm::kPageSize4K - 1ULL) & ~(victorios::mm::kPageSize4K - 1ULL);
    const bool isWritable = (seg.flags & victorios::elf::kSegmentFlagWrite) != 0U;
    uint64_t flags        = victorios::mm::kFlagPresent;
    if (isWritable)
        flags |= victorios::mm::kFlagWritable;
    if ((seg.flags & victorios::elf::kSegmentFlagExec) == 0U)
        flags |= victorios::mm::kFlagNoExecute;

    for (uint64_t virt = pageStart; virt < pageEnd; virt += victorios::mm::kPageSize4K) {
        const uint64_t phys = config.kernelPhysBase + (virt - config.virtualStart);
        if (!mapper.mapPage4K(pml4Phys, virt, phys, flags))
            return false;
        if (!isWritable) {
            const uint64_t hhdmVirt = victorios::mm::kHhdmBase + phys;
            (void)mapper.splitPage2M(pml4Phys, hhdmVirt);
            if (!mapper.mapPage4K(pml4Phys, hhdmVirt, phys, victorios::mm::kFlagNoExecute))
                return false;
        }
    }
    return true;
}

/// @brief Build 4-level page tables with identity map, HHDM, and W^X higher-half kernel pages.
/// @param config Page table pool, kernel addresses, segment list, and HHDM span.
/// @return Physical address of the root Page Map Level 4 (PML4) table, or zero on failure.
inline uint64_t buildKernelPageTables(const PageTableBuildConfig& config) noexcept
{
    BootPageBackend backend {
        .poolBase    = config.poolBase,
        .totalFrames = kPageTablePoolFrames,
        .nextFrame   = 0U,
    };
    const uint64_t pml4Phys = backend.allocateZeroedFrame();
    if (pml4Phys == 0ULL)
        return 0ULL;

    victorios::mm::PageTableMapper<BootPageBackend> mapper(backend);
    if (!mapIdentityAndHhdm(mapper, pml4Phys, config.hhdmMapBytes))
        return 0ULL;

    for (size_t i = 0U; i < config.segmentCount; ++i) {
        if (!mapKernelSegment(mapper, pml4Phys, config, config.segments[i]))
            return 0ULL;
    }

    return pml4Phys;
}

/// @brief Read one 64-bit random word from `RDSEED` or `RDRAND` when supported by `CPUID`.
/// @param out Output random 64-bit word.
/// @return True when hardware produced a fresh random word.
inline bool tryHardwareRng64(uint64_t& out) noexcept
{
    uint32_t maxLeaf = 0U;
    uint32_t dummyB  = 0U;
    uint32_t dummyC  = 0U;
    uint32_t dummyD  = 0U;
    asm volatile("cpuid" : "=a"(maxLeaf), "=b"(dummyB), "=c"(dummyC), "=d"(dummyD) : "a"(0U), "c"(0U));
    if (maxLeaf >= 7U) {
        uint32_t eax7 = 7U;
        uint32_t ebx7 = 0U;
        uint32_t ecx7 = 0U;
        uint32_t edx7 = 0U;
        asm volatile("cpuid" : "+a"(eax7), "=b"(ebx7), "+c"(ecx7), "=d"(edx7));
        if ((ebx7 & (1U << 18U)) != 0U) {
            for (uint32_t attempt = 0U; attempt < 8U; ++attempt) {
                uint64_t val = 0ULL;
                uint8_t ok   = 0U;
                asm volatile("rdseed %0; setc %1" : "=r"(val), "=qm"(ok));
                if (ok != 0U) {
                    out = val;
                    return true;
                }
            }
        }
    }
    if (maxLeaf >= 1U) {
        uint32_t eax1 = 1U;
        uint32_t ebx1 = 0U;
        uint32_t ecx1 = 0U;
        uint32_t edx1 = 0U;
        asm volatile("cpuid" : "+a"(eax1), "=b"(ebx1), "+c"(ecx1), "=d"(edx1));
        if ((ecx1 & (1U << 30U)) != 0U) {
            for (uint32_t attempt = 0U; attempt < 10U; ++attempt) {
                uint64_t val = 0ULL;
                uint8_t ok   = 0U;
                asm volatile("rdrand %0; setc %1" : "=r"(val), "=qm"(ok));
                if (ok != 0U) {
                    out = val;
                    return true;
                }
            }
        }
    }
    return false;
}

/// @brief Collect 32 bytes of boot entropy from `EFI_RNG_PROTOCOL`, hardware randomness, and jitter.
/// @param bs Active UEFI Boot Services table before `ExitBootServices`.
/// @param outEntropy Destination 32-byte boot entropy buffer.
inline void collectBootEntropy(EfiBootServices* bs, uint8_t outEntropy[victorios::boot::kBootEntropyBytes]) noexcept
{
    for (size_t i = 0U; i < victorios::boot::kBootEntropyBytes; ++i)
        outEntropy[i] = 0U;

    if ((bs != nullptr) && (bs->hdr.headerSize >= 328U) && (bs->locateProtocol != nullptr)) {
        void* rngRaw = nullptr;
        if ((bs->locateProtocol(&kRngProtocolGuid, nullptr, &rngRaw) == kEfiSuccess) && (rngRaw != nullptr)) {
            EfiRngProtocol* const rng = static_cast<EfiRngProtocol*>(rngRaw);
            if (rng->getRng != nullptr)
                (void)rng->getRng(rng, nullptr, victorios::boot::kBootEntropyBytes, outEntropy);
        }
    }

    for (size_t w = 0U; w < victorios::boot::kBootEntropyBytes / 8U; ++w) {
        uint64_t hwWord = 0ULL;
        if (tryHardwareRng64(hwWord)) {
            for (size_t b = 0U; b < 8U; ++b)
                outEntropy[w * 8U + b] ^= static_cast<unsigned int>(static_cast<uint8_t>((hwWord >> (b * 8U)) & 0xFFU));
        }
        uint32_t lo = 0U;
        uint32_t hi = 0U;
        asm volatile("rdtsc" : "=a"(lo), "=d"(hi));
        const uint64_t tsc = (static_cast<uint64_t>(hi) << 32U) | static_cast<uint64_t>(lo);
        for (size_t b = 0U; b < 8U; ++b)
            outEntropy[w * 8U + b] ^= static_cast<unsigned int>(static_cast<uint8_t>((tsc >> (b * 8U)) & 0xFFU));
    }
}

/// @brief Append a memory region and carve out any overlapping immutable `KernelAndModules` sub-range.
/// @param acc Region accumulator storing normalised entries and usable byte totals.
/// @param region Candidate physical memory range.
/// @param kind Normalised region classification.
/// @param immutable Immutable physical sub-range to mark as `KernelAndModules`.
inline void appendRegionWithCarveout(
    RegionAccumulator& acc, PhysicalRange region, victorios::boot::MemoryKind kind, PhysicalRange immutable) noexcept
{
    if ((region.length == 0ULL) || (acc.count >= victorios::boot::kMaxMemoryRegions))
        return;
    const uint64_t end    = region.base + region.length;
    const uint64_t immEnd = immutable.base + immutable.length;
    if ((immutable.length == 0ULL) || (end <= immutable.base) || (region.base >= immEnd)
        || (kind == victorios::boot::MemoryKind::KernelAndModules)) {
        acc.append(region, kind);
        return;
    }

    const uint64_t ovStart = region.base > immutable.base ? region.base : immutable.base;
    const uint64_t ovEnd   = end < immEnd ? end : immEnd;
    if (region.base < ovStart)
        acc.append(PhysicalRange { region.base, ovStart - region.base }, kind);
    if (ovStart < ovEnd)
        acc.append(PhysicalRange { ovStart, ovEnd - ovStart }, victorios::boot::MemoryKind::KernelAndModules);
    if (ovEnd < end)
        acc.append(PhysicalRange { ovEnd, end - ovEnd }, kind);
}

/// @brief Normalise UEFI memory map descriptors and carve out immutable kernel and page-table ranges.
/// @param params Boot handoff parameters containing the raw UEFI memory map and immutable ranges.
/// @param acc Destination region accumulator.
inline void populateMemoryRegions(const BootHandoffParams& params, RegionAccumulator& acc) noexcept
{
    for (uint64_t offset = 0ULL; (offset + sizeof(EfiMemoryDescriptor) <= params.memoryMap.size)
        && (acc.count < victorios::boot::kMaxMemoryRegions);
        offset += params.memoryMap.descriptorSize) {
        const EfiMemoryDescriptor desc = readMemoryDescriptor(params.memoryMap.buffer, offset);
        const PhysicalRange rawRange { desc.physicalStart, desc.numberOfPages * victorios::elf::kPageSize };
        const victorios::boot::MemoryKind kind = classifyMemory(desc.type);

        victorios::boot::MemoryRegion splitBuf[4] { };
        RegionAccumulator splitAcc { splitBuf, 0U, 0ULL };
        appendRegionWithCarveout(splitAcc, rawRange, kind, params.kernelPhys);
        for (uint32_t s = 0U; (s < splitAcc.count) && (acc.count < victorios::boot::kMaxMemoryRegions); ++s) {
            const PhysicalRange part { splitBuf[s].baseAddress, splitBuf[s].lengthBytes };
            appendRegionWithCarveout(acc, part, splitBuf[s].kind, params.ptPool);
        }
    }
}

/// @brief Fill normalised MemoryRegion records and BootInfo totals from the UEFI memory map.
/// @param params Boot handoff parameters containing output pointers and firmware state.
inline void populateBootInfo(const BootHandoffParams& params) noexcept
{
    RegionAccumulator acc { params.regions, 0U, 0ULL };
    populateMemoryRegions(params, acc);

    victorios::boot::BootInfo* const bootInfo = params.bootInfo;
    bootInfo->magic                           = victorios::boot::kBootInfoMagic;
    bootInfo->version                         = victorios::boot::kBootInfoVersion;
    bootInfo->regionCount                     = acc.count;
    bootInfo->kernelPhysicalBase              = params.kernelPhys.base;
    bootInfo->kernelVirtualBase               = params.kernelVirtStart;
    bootInfo->kernelSizeBytes                 = params.kernelPhys.length;
    bootInfo->hhdmOffset                      = victorios::mm::kHhdmBase;
    bootInfo->pml4PhysicalBase                = params.pml4Phys;
    bootInfo->acpiRsdpPhysical                = params.acpiRsdpPhys;
    bootInfo->totalUsableBytes                = acc.usableBytes;
    bootInfo->regions                         = addressToPointer<const victorios::boot::MemoryRegion*>(
        pointerToAddress(params.regions) + victorios::mm::kHhdmBase);
    bootInfo->moduleCount = params.moduleCount;
    bootInfo->reserved0   = 0U;
    bootInfo->modules     = params.moduleCount > 0U ? addressToPointer<const victorios::boot::BootModule*>(
                                                          pointerToAddress(params.modules) + victorios::mm::kHhdmBase)
                                                    : nullptr;
    for (size_t i = 0U; i < victorios::boot::kBootEntropyBytes; ++i)
        bootInfo->bootEntropy[i] = params.bootEntropy[i];
}

/// @brief Copy loadable ELF64 kernel segments into physical memory and record segment descriptors.
/// @param elfSpan Byte span covering the loaded ELF64 kernel file.
/// @param span Computed virtual load span of the kernel image.
/// @param outKernel Kernel image descriptor receiving segment metadata.
inline void copyKernelSegments(const victorios::types::Span<const uint8_t>& elfSpan,
    const victorios::elf::LoadSpan& span, LoadedKernelImage& outKernel) noexcept
{
    victorios::elf::Elf64Parser::forEachLoadSegment(
        elfSpan, [&](const victorios::elf::Elf64ProgramHeader& ph, victorios::types::Span<const uint8_t> payload) {
            if (!payload.empty() && (ph.vaddr >= span.virtualStart) && (ph.vaddr <= span.virtualEnd)
                && (payload.size() <= span.virtualEnd - ph.vaddr)) {
                const uint64_t destPhys = outKernel.physBase + (ph.vaddr - span.virtualStart);
                memcpy(addressToPointer<void*>(destPhys), payload.data(), payload.size());
            }
            if (outKernel.segmentCount < kMaxLoadSegments) {
                outKernel.segments[outKernel.segmentCount++] = LoadSegmentDesc {
                    .vaddr = ph.vaddr,
                    .memsz = ph.memsz,
                    .flags = ph.flags,
                };
            }
        });
}

/// @brief Allocate and zero low physical pages for the microkernel ELF64 load span.
/// @param systemTable Pointer to the firmware UEFI System Table.
/// @param kernelBytes Page-aligned byte size of the kernel load span.
/// @param outPhysBase Output physical base address of the allocated kernel pages.
/// @return Status kEfiSuccess on success, or the failing UEFI status code.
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
    victorios::elf::LoadSpan span { };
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
        .segments     = { },
        .segmentCount = 0U,
    };
    copyKernelSegments(elfSpan, span, outKernel);
    return kEfiSuccess;
}

/// @brief Load all preconfigured Ring-3 boot modules from the ESP volume.
/// @param imageHandle Handle of this BOOTX64.EFI application image.
/// @param systemTable Pointer to the firmware UEFI System Table.
/// @param outModules Output pointer receiving the allocated BootModule array.
/// @param outCount Output count of loaded modules.
/// @return Status kEfiSuccess on success, or the failing UEFI status code.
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

    *outModules = bootModules;
    *outCount   = moduleCount;
    return kEfiSuccess;
}

/// @brief Preallocate the page-table frame pool, BootInfo, MemoryRegion array, and memory map buffer.
/// @param bs Active UEFI Boot Services table.
/// @param outBuffers Output structure populated with allocated buffers.
/// @return Status kEfiSuccess on success, or the failing UEFI status code.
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

/// @brief Build higher-half page tables, populate BootInfo, switch CR3, and jump to the kernel.
/// @param ctx Final handoff context captured after ExitBootServices.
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
    };
    populateBootInfo(handoff);

    volatile uint8_t* const wipePtr = ctx.bootEntropy;
    for (size_t i = 0U; i < sizeof(ctx.bootEntropy); ++i)
        wipePtr[i] = 0U;

    const victorios::boot::BootInfo* const bootInfoVirt = addressToPointer<const victorios::boot::BootInfo*>(
        pointerToAddress(ctx.buffers.bootInfo) + victorios::mm::kHhdmBase);

    asm volatile("mov %0, %%cr3" : : "r"(pml4Phys) : "memory");

    const KernelEntryFn kernelEntry = addressToPointer<KernelEntryFn>(ctx.kernel.entryAddress);
    kernelEntry(bootInfoVirt);

    for (;;)
        asm volatile("cli; hlt");
}

} // namespace uefi::detail

/// @brief UEFI bootloader entry orchestration in the directory-aligned namespace.
namespace uefi {

/// @brief Orchestrate kernel loading, module loading, Boot Services exit, and kernel transfer.
/// @param imageHandle Handle of this BOOTX64.EFI application image.
/// @param systemTable Pointer to the firmware UEFI System Table.
/// @return Error status code on failure; does not return on success.
inline EfiStatus runBootloader(EfiHandle imageHandle, EfiSystemTable* systemTable) noexcept
{
    if ((systemTable == nullptr) || (systemTable->bootServices == nullptr))
        return kEfiErrorMask;

    EfiBootServices* const bs = systemTable->bootServices;
    detail::printLine(systemTable, u"[VICTORIOS-UEFI] Loading \\EFI\\VICTORIOS\\kernel.elf...\r\n");

    detail::KernelTransferContext ctx { };
    ctx.acpiRsdpPhys = detail::findAcpi20Rsdp(systemTable);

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

    detail::collectBootEntropy(bs, ctx.bootEntropy);
    detail::printLine(systemTable, u"[VICTORIOS-UEFI] Entering higher-half microkernel...\r\n");

    uint64_t mapKey = 0ULL;
    status          = detail::exitBootServicesWithRetry(imageHandle, bs, ctx.buffers, ctx.memoryMap, mapKey);
    if (detail::isError(status))
        return status;

    for (size_t b = 0U; b < 8U; ++b)
        ctx.bootEntropy[b] ^= static_cast<unsigned int>(static_cast<uint8_t>((mapKey >> (b * 8U)) & 0xFFU));

    detail::transferToKernel(ctx);
}

} // namespace uefi

/// @brief Load the microkernel ELF image, build higher-half page tables, exit Boot Services, and start the kernel.
/// @param imageHandle Handle of this BOOTX64.EFI application image.
/// @param systemTable Pointer to the firmware UEFI System Table.
/// @return Error status code on kernel load failure; does not return on success.
extern "C" uefi::EfiStatus EFI_ABI efiMain(uefi::EfiHandle imageHandle, uefi::EfiSystemTable* systemTable)
{
    return uefi::runBootloader(imageHandle, systemTable);
}
