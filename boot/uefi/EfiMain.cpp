#include "UefiTypes.hpp"
#include "victorios/boot/BootInfo.hpp"
#include "victorios/elf/Elf64.hpp"
#include "victorios/mm/PageTable.hpp"
#include "victorios/types/Freestanding.hpp"
#include "victorios/types/Ownership.hpp"

#include <stddef.h>
#include <stdint.h>

/// @cond boot_builtins
/// @brief Freestanding memcpy implementation for the Unified Extensible Firmware Interface (UEFI) Portable Executable / Common Object File Format (PE/COFF) bootloader.
/// @param dst Destination memory buffer.
/// @param src Source memory buffer.
/// @param count Number of bytes to copy.
/// @return Pointer to dst.
extern "C" void* memcpy(void* dst, const void* src, size_t count)
{
    auto* d = static_cast<uint8_t*>(dst);
    const auto* s = static_cast<const uint8_t*>(src);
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
    auto* d = static_cast<uint8_t*>(dst);
    const uint8_t byte = static_cast<uint8_t>(value);
    for (size_t i = 0U; i < count; ++i)
        d[i] = byte;
    return dst;
}
/// @endcond

/// @brief UEFI bootloader implementation helpers and Executable and Linkable Format (ELF) handoff logic.
namespace victorios::uefi::loader {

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

/// @brief Identity and Higher-Half Direct Map (HHDM) minimum span mapped by the loader (4 GiB).
inline constexpr uint64_t kInitialMapBytes = 0x100000000ULL;

/// @brief Maximum physical span mapped by early 2 MiB `HHDM` and identity tables (64 GiB).
inline constexpr uint64_t kMaxHhdmMapBytes = 64ULL * 1024ULL * 1024ULL * 1024ULL;

/// @brief Maximum 32-bit physical address keeping `CR3` reachable by `ApTrampoline.S`.
inline constexpr uint64_t kMaxLowPhysicalAddress = 0xFFFFFFFFULL;

/// @brief Maximum count of loadable ELF segments tracked across ExitBootServices.
inline constexpr size_t kMaxLoadSegments = 16U;

/// @brief Model-Specific Register (MSR) index for IA32_EFER.
inline constexpr uint32_t kMsrEfer = 0xC0000080U;

/// @brief No-Execute Enable (NXE) bit inside IA32_EFER (bit 11).
inline constexpr uint64_t kEferNxeBit = 1ULL << 11U;

/// @brief Function pointer type of kernel _start with the System V AMD64 Application Binary Interface (ABI).
using KernelEntryFn = void(__attribute__((sysv_abi)) *)(const victorios::boot::BootInfo*);

/// @brief Descriptor saving PT_LOAD virtual bounds and flags before freeing the ELF buffer.
struct LoadSegmentDesc {
    /// @brief Segment virtual start address from Elf64ProgramHeader::vaddr.
    uint64_t vaddr { 0ULL };
    /// @brief Segment memory span in bytes from Elf64ProgramHeader::memsz.
    uint64_t memsz { 0ULL };
    /// @brief Segment permission flags from Elf64ProgramHeader::flags.
    uint32_t flags { 0U };
};

/// @brief Bump-allocating page-table frame backend backed by a preallocated UEFI frame pool.
struct BootPageBackend {
    /// @brief Base physical address of the preallocated page-table frame pool.
    uint64_t poolBase { 0ULL };
    /// @brief Total number of 4 KiB frames in the pool.
    uint64_t totalFrames { 0ULL };
    /// @brief Index of the next free frame in the pool.
    uint64_t nextFrame { 0ULL };

    /// @brief Allocate and zero one 4 KiB physical frame from the preallocated pool.
    /// @return Physical byte address of the zeroed frame, or zero when exhausted.
    uint64_t allocateZeroedFrame() noexcept
    {
        if (nextFrame >= totalFrames)
            return 0ULL;
        const uint64_t phys = poolBase + nextFrame * victorios::mm::kPageSize4K;
        ++nextFrame;
        memset(reinterpret_cast<void*>(phys), 0, victorios::mm::kPageSize4K);
        return phys;
    }

    /// @brief Ignore frame release during monotonic early UEFI page table construction.
    /// @param phys Unused physical frame address.
    /// @return True when phys is non-zero.
    bool freeFrame(uint64_t phys) noexcept
    {
        return phys != 0ULL;
    }

    /// @brief Identity-translate a physical frame address while UEFI identity mapping is active.
    /// @param phys Physical frame address.
    /// @return Direct pointer to phys.
    void* physToVirt(uint64_t phys) noexcept
    {
        return reinterpret_cast<void*>(phys);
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
    if (lhs.data1 != rhs.data1 || lhs.data2 != rhs.data2 || lhs.data3 != rhs.data3)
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
    if (systemTable == nullptr || systemTable->configurationTable == nullptr)
        return 0ULL;
    for (uint64_t i = 0U; i < systemTable->numberOfTableEntries; ++i) {
        const auto& entry = systemTable->configurationTable[i];
        if (guidsEqual(entry.vendorGuid, kAcpi20TableGuid))
            return reinterpret_cast<uint64_t>(entry.vendorTable);
    }
    return 0ULL;
}

/// @brief Enable the No-Execute Enable (NXE) bit in IA32_EFER so NX page bits work cleanly.
inline void enableNxeBit() noexcept
{
#if defined(__x86_64__)
    uint32_t low = 0U;
    uint32_t high = 0U;
    asm volatile("rdmsr" : "=a"(low), "=d"(high) : "c"(kMsrEfer));
    uint64_t value = (static_cast<uint64_t>(high) << 32U) | low;
    value |= kEferNxeBit;
    low = static_cast<uint32_t>(value);
    high = static_cast<uint32_t>(value >> 32U);
    asm volatile("wrmsr" : : "a"(low), "d"(high), "c"(kMsrEfer));
#endif
}

/// @brief Convert a UEFI memory type value to a normalized victorios::boot::MemoryKind.
/// @param efiType Raw 32-bit UEFI memory type identifier.
/// @return Normalized MemoryKind value.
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

/// @brief Print a null-terminated 16-bit Unicode Transformation Format (UTF-16) message to an available UEFI text console.
/// @param systemTable Pointer to the UEFI system table.
/// @param message UTF-16 string literal to print.
inline void printLine(EfiSystemTable* systemTable, const char16_t* message) noexcept
{
    if (systemTable != nullptr && systemTable->conOut != nullptr)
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
        buf[2 + i] = kHex[(value >> ((15 - i) * 4)) & 0xFU];
    buf[18] = u'\0';
    printLine(systemTable, buf);
}

/// @brief Copy a fixed ASCII literal into a bounded character buffer with null termination.
/// @param dst Destination character buffer.
/// @param cap Byte capacity of dst.
/// @param src Null-terminated ASCII source string.
inline void copyAsciiName(char* dst, size_t cap, const char* src) noexcept
{
    if (dst == nullptr || cap == 0U || src == nullptr)
        return;
    size_t i = 0U;
    while (i + 1U < cap && src[i] != '\0') {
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
    /// @brief Count of 4 KiB pages managed by the resource handle.
    uint64_t pages { 0ULL };

    /// @brief Release `phys` pages when both `bootServices` and `pages` are valid.
    /// @param phys Base physical address returned by AllocatePages.
    void operator()(EfiPhysicalAddress phys) const noexcept
    {
        if (bootServices != nullptr && phys != 0ULL && pages != 0ULL)
            bootServices->freePages(phys, pages);
    }
};

/// @brief Open and read an arbitrary ESP file into page-aligned LoaderData physical memory.
/// @param imageHandle Handle of the running UEFI bootloader image.
/// @param bootServices Guaranteed non-null pointer to UEFI Boot Services.
/// @param filePath Null-terminated UTF-16 path on the boot ESP volume.
/// @param outPhys Output physical base address of the allocated file pages.
/// @param outSize Output exact byte size of the loaded file.
/// @return Status kEfiSuccess on success, or the failing UEFI status code.
inline EfiStatus loadEspFile(EfiHandle imageHandle,
    victorios::types::NotNull<EfiBootServices*> bootServices,
    const char16_t* filePath, EfiPhysicalAddress* outPhys, uint64_t* outSize) noexcept
{
    EfiLoadedImageProtocol* loadedImage = nullptr;
    EfiStatus status = bootServices->handleProtocol(
        imageHandle, &kLoadedImageProtocolGuid, reinterpret_cast<void**>(&loadedImage));
    if (isError(status) || loadedImage == nullptr)
        return status;

    EfiSimpleFileSystemProtocol* fileSystem = nullptr;
    status = bootServices->handleProtocol(loadedImage->deviceHandle,
        &kSimpleFileSystemProtocolGuid, reinterpret_cast<void**>(&fileSystem));
    if (isError(status) || fileSystem == nullptr)
        return status;

    EfiFileProtocol* rootRaw = nullptr;
    status = fileSystem->openVolume(fileSystem, &rootRaw);
    if (isError(status) || rootRaw == nullptr)
        return status;
    victorios::types::UniquePtr<EfiFileProtocol, EfiFileDeleter> root(rootRaw);

    EfiFileProtocol* fileRaw = nullptr;
    status = root->open(root.get(), &fileRaw, filePath, kEfiFileModeRead, 0ULL);
    if (isError(status) || fileRaw == nullptr)
        return status;
    victorios::types::UniquePtr<EfiFileProtocol, EfiFileDeleter> file(fileRaw);

    status = file->setPosition(file.get(), kEfiFileEndPosition);
    if (isError(status))
        return status;

    uint64_t fileSize = 0ULL;
    status = file->getPosition(file.get(), &fileSize);
    if (isError(status) || fileSize == 0ULL)
        return isError(status) ? status : kEfiErrorMask;

    status = file->setPosition(file.get(), 0ULL);
    if (isError(status))
        return status;

    const uint64_t pages = (fileSize + victorios::elf::kPageSize - 1ULL) / victorios::elf::kPageSize;
    EfiPhysicalAddress bufferPhys = kMaxLowPhysicalAddress;
    status = bootServices->allocatePages(
        EfiAllocateType::AllocateMaxAddress, EfiMemoryType::LoaderData, pages, &bufferPhys);
    if (isError(status) || bufferPhys == 0ULL) {
        bufferPhys = 0ULL;
        status = bootServices->allocatePages(
            EfiAllocateType::AllocateAnyPages, EfiMemoryType::LoaderData, pages, &bufferPhys);
    }
    if (isError(status) || bufferPhys == 0ULL)
        return status;

    victorios::types::OwnedResource<EfiPhysicalAddress, EfiPagesDeleter, 0ULL> bufferOwner(
        bufferPhys, EfiPagesDeleter { bootServices.get(), pages });

    auto* buffer = reinterpret_cast<void*>(bufferPhys);
    memset(buffer, 0, static_cast<size_t>(pages * victorios::elf::kPageSize));
    uint64_t bytesRead = fileSize;
    status = file->read(file.get(), &bytesRead, buffer);
    if (isError(status) || bytesRead != fileSize)
        return isError(status) ? status : kEfiErrorMask;

    *outPhys = bufferOwner.release();
    *outSize = fileSize;
    return kEfiSuccess;
}

/// @brief Compute highest physical byte address to identity/HHDM map, rounded to 2 MiB.
/// @param mapBuffer Raw byte buffer from `GetMemoryMap`.
/// @param mapSize Valid byte size of `mapBuffer`.
/// @param descriptorSize Byte stride between `EfiMemoryDescriptor` entries.
/// @return Mapped byte span clamped to `[kInitialMapBytes, kMaxHhdmMapBytes]`.
inline uint64_t computeHighestMappedPhysical(const uint8_t* mapBuffer, uint64_t mapSize,
    uint64_t descriptorSize) noexcept
{
    uint64_t highest = kInitialMapBytes;
    if (mapBuffer == nullptr || descriptorSize < sizeof(EfiMemoryDescriptor))
        return highest;
    for (uint64_t offset = 0ULL; offset + sizeof(EfiMemoryDescriptor) <= mapSize;
        offset += descriptorSize) {
        const auto* desc = reinterpret_cast<const EfiMemoryDescriptor*>(mapBuffer + offset);
        const uint64_t length = desc->numberOfPages * victorios::elf::kPageSize;
        if (length == 0ULL || desc->physicalStart > UINT64_MAX - length)
            continue;
        const uint64_t end = desc->physicalStart + length;
        if (end > highest)
            highest = end;
    }
    if (highest > kMaxHhdmMapBytes)
        return kMaxHhdmMapBytes;
    const uint64_t aligned = (highest + victorios::mm::kPageSize2M - 1ULL)
        & ~(victorios::mm::kPageSize2M - 1ULL);
    return aligned <= kMaxHhdmMapBytes ? aligned : kMaxHhdmMapBytes;
}

/// @brief Build 4-level page tables with identity map, HHDM, and W^X higher-half kernel pages.
/// @param poolBase Physical address of the preallocated page-table frame pool.
/// @param kernelPhysBase Physical base address of the loaded kernel image.
/// @param virtualStart Virtual base address of the loaded kernel image.
/// @param segments Array of loadable kernel segment descriptors.
/// @param segmentCount Count of valid entries in segments.
/// @param hhdmMapBytes Physical byte span mapped into identity and `HHDM` regions.
/// @return Physical address of the root Page Map Level 4 (PML4) table, or zero on failure.
inline uint64_t buildKernelPageTables(uint64_t poolBase, uint64_t kernelPhysBase,
    uint64_t virtualStart, const LoadSegmentDesc* segments, size_t segmentCount,
    uint64_t hhdmMapBytes) noexcept
{
    BootPageBackend backend {
        .poolBase = poolBase,
        .totalFrames = kPageTablePoolFrames,
        .nextFrame = 0U,
    };
    const uint64_t pml4Phys = backend.allocateZeroedFrame();
    if (pml4Phys == 0ULL)
        return 0ULL;

    victorios::mm::PageTableMapper<BootPageBackend> mapper(backend);

    // Map full physical RAM in identity (for CR3 switch trampoline) and HHDM.
    const uint64_t mapSpan = hhdmMapBytes > kInitialMapBytes ? hhdmMapBytes : kInitialMapBytes;
    for (uint64_t offset = 0ULL; offset < mapSpan; offset += victorios::mm::kPageSize2M) {
        if (!mapper.mapPage2M(pml4Phys, offset, offset, victorios::mm::kFlagWritable))
            return 0ULL;
        if (!mapper.mapPage2M(pml4Phys, victorios::mm::kHhdmBase + offset, offset,
                victorios::mm::kFlagWritable | victorios::mm::kFlagNoExecute))
            return 0ULL;
    }

    for (size_t i = 0U; i < segmentCount; ++i) {
        const auto& seg = segments[i];
        if (seg.memsz == 0ULL)
            continue;
        const uint64_t pageStart = seg.vaddr & ~(victorios::mm::kPageSize4K - 1ULL);
        const uint64_t pageEnd = (seg.vaddr + seg.memsz + victorios::mm::kPageSize4K - 1ULL)
            & ~(victorios::mm::kPageSize4K - 1ULL);

        const bool isWritable = (seg.flags & victorios::elf::kSegmentFlagWrite) != 0U;
        uint64_t flags = victorios::mm::kFlagPresent;
        if (isWritable)
            flags |= victorios::mm::kFlagWritable;
        if ((seg.flags & victorios::elf::kSegmentFlagExec) == 0U)
            flags |= victorios::mm::kFlagNoExecute;

        for (uint64_t virt = pageStart; virt < pageEnd; virt += victorios::mm::kPageSize4K) {
            const uint64_t phys = kernelPhysBase + (virt - virtualStart);
            if (!mapper.mapPage4K(pml4Phys, virt, phys, flags))
                return 0ULL;
            if (!isWritable) {
                const uint64_t hhdmVirt = victorios::mm::kHhdmBase + phys;
                (void)mapper.splitPage2M(pml4Phys, hhdmVirt);
                if (!mapper.mapPage4K(pml4Phys, hhdmVirt, phys, victorios::mm::kFlagNoExecute))
                    return 0ULL;
            }
        }
    }

    return pml4Phys;
}

/// @brief Read one 64-bit random word from `RDSEED` or `RDRAND` when supported by `CPUID`.
/// @param out Output random 64-bit word.
/// @return True when hardware produced a fresh random word.
inline bool tryHardwareRng64(uint64_t& out) noexcept
{
    uint32_t maxLeaf = 0U;
    uint32_t dummyB = 0U;
    uint32_t dummyC = 0U;
    uint32_t dummyD = 0U;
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
                uint8_t ok = 0U;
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
                uint8_t ok = 0U;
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
inline void collectBootEntropy(EfiBootServices* bs,
    uint8_t outEntropy[victorios::boot::kBootEntropyBytes]) noexcept
{
    for (size_t i = 0U; i < victorios::boot::kBootEntropyBytes; ++i)
        outEntropy[i] = 0U;

    if (bs != nullptr && bs->hdr.headerSize >= 328U && bs->locateProtocol != nullptr) {
        void* rngRaw = nullptr;
        if (bs->locateProtocol(&kRngProtocolGuid, nullptr, &rngRaw) == kEfiSuccess
            && rngRaw != nullptr) {
            auto* rng = static_cast<EfiRngProtocol*>(rngRaw);
            if (rng->getRng != nullptr)
                (void)rng->getRng(rng, nullptr, victorios::boot::kBootEntropyBytes, outEntropy);
        }
    }

    for (size_t w = 0U; w < victorios::boot::kBootEntropyBytes / 8U; ++w) {
        uint64_t hwWord = 0ULL;
        if (tryHardwareRng64(hwWord)) {
            for (size_t b = 0U; b < 8U; ++b)
                outEntropy[w * 8U + b] ^= static_cast<uint8_t>((hwWord >> (b * 8U)) & 0xFFU);
        }
        uint32_t lo = 0U;
        uint32_t hi = 0U;
        asm volatile("rdtsc" : "=a"(lo), "=d"(hi));
        const uint64_t tsc = (static_cast<uint64_t>(hi) << 32U) | static_cast<uint64_t>(lo);
        for (size_t b = 0U; b < 8U; ++b)
            outEntropy[w * 8U + b] ^= static_cast<uint8_t>((tsc >> (b * 8U)) & 0xFFU);
    }
}

/// @brief Append a memory region and carve out any overlapping immutable `KernelAndModules` sub-range.
/// @param regions Output region array.
/// @param count In/out count of populated entries.
/// @param usableBytes In/out sum of `MemoryKind::Usable` bytes.
/// @param base Region start physical address.
/// @param length Region byte length.
/// @param kind Normalized region classification.
/// @param immBase Immutable physical sub-range start address.
/// @param immLength Immutable physical sub-range byte length.
inline void appendRegionWithCarveout(victorios::boot::MemoryRegion* regions, uint32_t& count,
    uint64_t& usableBytes, uint64_t base, uint64_t length, victorios::boot::MemoryKind kind,
    uint64_t immBase, uint64_t immLength) noexcept
{
    if (length == 0ULL || count >= victorios::boot::kMaxMemoryRegions)
        return;
    const uint64_t end = base + length;
    const uint64_t immEnd = immBase + immLength;
    if (immLength == 0ULL || end <= immBase || base >= immEnd
        || kind == victorios::boot::MemoryKind::KernelAndModules) {
        regions[count++] = victorios::boot::MemoryRegion {
            .baseAddress = base,
            .lengthBytes = length,
            .kind = kind,
            .reserved = 0U,
        };
        if (kind == victorios::boot::MemoryKind::Usable)
            usableBytes += length;
        return;
    }

    const uint64_t ovStart = base > immBase ? base : immBase;
    const uint64_t ovEnd = end < immEnd ? end : immEnd;
    if (base < ovStart && count < victorios::boot::kMaxMemoryRegions) {
        const uint64_t preLen = ovStart - base;
        regions[count++] = victorios::boot::MemoryRegion {
            .baseAddress = base,
            .lengthBytes = preLen,
            .kind = kind,
            .reserved = 0U,
        };
        if (kind == victorios::boot::MemoryKind::Usable)
            usableBytes += preLen;
    }
    if (ovStart < ovEnd && count < victorios::boot::kMaxMemoryRegions) {
        regions[count++] = victorios::boot::MemoryRegion {
            .baseAddress = ovStart,
            .lengthBytes = ovEnd - ovStart,
            .kind = victorios::boot::MemoryKind::KernelAndModules,
            .reserved = 0U,
        };
    }
    if (ovEnd < end && count < victorios::boot::kMaxMemoryRegions) {
        const uint64_t postLen = end - ovEnd;
        regions[count++] = victorios::boot::MemoryRegion {
            .baseAddress = ovEnd,
            .lengthBytes = postLen,
            .kind = kind,
            .reserved = 0U,
        };
        if (kind == victorios::boot::MemoryKind::Usable)
            usableBytes += postLen;
    }
}

/// @brief Fill normalized MemoryRegion records and BootInfo totals from the UEFI memory map.
/// @param bootInfo BootInfo instance to populate.
/// @param regions Physical array of kMaxMemoryRegions entries.
/// @param mapBuffer Raw byte buffer from GetMemoryMap.
/// @param mapSize Total size of valid descriptor bytes in mapBuffer.
/// @param descriptorSize Stride in bytes between consecutive EfiMemoryDescriptor records.
/// @param kernelPhysStart Physical start address of the loaded kernel image.
/// @param kernelVirtStart Virtual start address of the loaded kernel image.
/// @param kernelSize Page-aligned size of the loaded kernel image in bytes.
/// @param ptPoolBase Physical base address of the early page-table pool.
/// @param ptPoolBytes Byte size of the early page-table pool.
/// @param pml4Phys Physical base address of the root PML4 table.
/// @param acpiRsdpPhys Physical address of the ACPI 2.0 RSDP table.
/// @param modules Physical array of preloaded BootModule entries.
/// @param moduleCount Number of valid entries inside modules.
/// @param bootEntropy 32-byte boot entropy buffer copied into `BootInfo`.
inline void populateBootInfo(victorios::boot::BootInfo* bootInfo, victorios::boot::MemoryRegion* regions,
    const uint8_t* mapBuffer, uint64_t mapSize, uint64_t descriptorSize,
    uint64_t kernelPhysStart, uint64_t kernelVirtStart, uint64_t kernelSize,
    uint64_t ptPoolBase, uint64_t ptPoolBytes, uint64_t pml4Phys, uint64_t acpiRsdpPhys,
    const victorios::boot::BootModule* modules, uint32_t moduleCount,
    const uint8_t bootEntropy[victorios::boot::kBootEntropyBytes]) noexcept
{
    uint32_t count = 0U;
    uint64_t usableBytes = 0ULL;

    for (uint64_t offset = 0ULL;
        offset + sizeof(EfiMemoryDescriptor) <= mapSize && count < victorios::boot::kMaxMemoryRegions;
        offset += descriptorSize) {
        const auto* desc = reinterpret_cast<const EfiMemoryDescriptor*>(mapBuffer + offset);
        const uint64_t length = desc->numberOfPages * victorios::elf::kPageSize;
        const auto kind = classifyMemory(desc->type);
        victorios::boot::MemoryRegion splitBuf[4] { };
        uint32_t splitCount = 0U;
        uint64_t splitUsable = 0ULL;
        appendRegionWithCarveout(splitBuf, splitCount, splitUsable, desc->physicalStart, length,
            kind, kernelPhysStart, kernelSize);
        for (uint32_t s = 0U; s < splitCount && count < victorios::boot::kMaxMemoryRegions; ++s) {
            appendRegionWithCarveout(regions, count, usableBytes, splitBuf[s].baseAddress,
                splitBuf[s].lengthBytes, splitBuf[s].kind, ptPoolBase, ptPoolBytes);
        }
    }

    bootInfo->magic = victorios::boot::kBootInfoMagic;
    bootInfo->version = victorios::boot::kBootInfoVersion;
    bootInfo->regionCount = count;
    bootInfo->kernelPhysicalBase = kernelPhysStart;
    bootInfo->kernelVirtualBase = kernelVirtStart;
    bootInfo->kernelSizeBytes = kernelSize;
    bootInfo->hhdmOffset = victorios::mm::kHhdmBase;
    bootInfo->pml4PhysicalBase = pml4Phys;
    bootInfo->acpiRsdpPhysical = acpiRsdpPhys;
    bootInfo->totalUsableBytes = usableBytes;
    bootInfo->regions = reinterpret_cast<const victorios::boot::MemoryRegion*>(
        reinterpret_cast<uint64_t>(regions) + victorios::mm::kHhdmBase);
    bootInfo->moduleCount = moduleCount;
    bootInfo->reserved0 = 0U;
    bootInfo->modules = moduleCount > 0U
        ? reinterpret_cast<const victorios::boot::BootModule*>(
              reinterpret_cast<uint64_t>(modules) + victorios::mm::kHhdmBase)
        : nullptr;
    for (size_t i = 0U; i < victorios::boot::kBootEntropyBytes; ++i)
        bootInfo->bootEntropy[i] = bootEntropy[i];
}

} // namespace victorios::uefi::loader

/// @brief Load the microkernel ELF image, build higher-half page tables, exit Boot Services, and start the kernel.
/// @param imageHandle Handle of this BOOTX64.EFI application image.
/// @param systemTable Pointer to the firmware UEFI System Table.
/// @return Error status code on kernel load failure; does not return on success.
extern "C" victorios::uefi::EfiStatus EFI_ABI efiMain(victorios::uefi::EfiHandle imageHandle,
    victorios::uefi::EfiSystemTable* systemTable)
{
    using namespace victorios::uefi;
    using namespace victorios::uefi::loader;

    if (systemTable == nullptr || systemTable->bootServices == nullptr)
        return kEfiErrorMask;

    EfiBootServices* bs = systemTable->bootServices;
    printLine(systemTable, u"[VICTORIOS-UEFI] Loading \\EFI\\VICTORIOS\\kernel.elf...\r\n");

    const uint64_t acpiRsdpPhys = findAcpi20Rsdp(systemTable);

    EfiPhysicalAddress elfPhys = 0ULL;
    uint64_t elfSize = 0ULL;
    EfiStatus status = loadEspFile(imageHandle,
        victorios::types::NotNull<EfiBootServices*>(*bs), kKernelPath, &elfPhys, &elfSize);
    if (isError(status)) {
        printLine(systemTable, u"[VICTORIOS-UEFI] ERROR: Failed to read kernel.elf\r\n");
        return status;
    }

    const uint64_t elfPages = (elfSize + victorios::elf::kPageSize - 1ULL) / victorios::elf::kPageSize;
    victorios::types::OwnedResource<EfiPhysicalAddress, EfiPagesDeleter, 0ULL> elfOwner(
        elfPhys, EfiPagesDeleter { bs, elfPages });
    const auto* elfBuffer = reinterpret_cast<const uint8_t*>(elfOwner.get());
    const victorios::types::Span<const uint8_t> elfSpan(elfBuffer, static_cast<size_t>(elfSize));
    victorios::elf::LoadSpan span { };
    if (victorios::elf::Elf64Parser::computeLoadSpan(elfSpan, span) != victorios::elf::ParseError::Ok) {
        printLine(systemTable, u"[VICTORIOS-UEFI] ERROR: Invalid ELF64 kernel image\r\n");
        return kEfiErrorMask;
    }

    const uint64_t kernelBytes = span.virtualEnd - span.virtualStart;
    const uint64_t kernelPages = kernelBytes / victorios::elf::kPageSize;
    EfiPhysicalAddress kernelPhysBase = kMaxLowPhysicalAddress;
    status = bs->allocatePages(
        EfiAllocateType::AllocateMaxAddress, EfiMemoryType::LoaderData, kernelPages, &kernelPhysBase);
    if (isError(status)) {
        printLine(systemTable, u"[VICTORIOS-UEFI] ERROR: AllocateMaxAddress failed for kernel status=");
        printHex(systemTable, status);
        printLine(systemTable, u"\r\n");
        return status;
    }

    memset(reinterpret_cast<void*>(kernelPhysBase), 0, static_cast<size_t>(kernelBytes));

    LoadSegmentDesc segments[kMaxLoadSegments] { };
    size_t segmentCount = 0U;
    victorios::elf::Elf64Parser::forEachLoadSegment(
        elfSpan, [&](const victorios::elf::Elf64ProgramHeader& ph, victorios::types::Span<const uint8_t> payload) {
            if (!payload.empty() && ph.vaddr >= span.virtualStart && ph.vaddr <= span.virtualEnd
                && payload.size() <= span.virtualEnd - ph.vaddr) {
                const uint64_t destPhys = kernelPhysBase + (ph.vaddr - span.virtualStart);
                memcpy(reinterpret_cast<void*>(destPhys), payload.data(), payload.size());
            }
            if (segmentCount < kMaxLoadSegments) {
                segments[segmentCount++] = LoadSegmentDesc {
                    .vaddr = ph.vaddr,
                    .memsz = ph.memsz,
                    .flags = ph.flags,
                };
            }
        });

    elfOwner.reset();

    void* modulesRaw = nullptr;
    status = bs->allocatePool(EfiMemoryType::LoaderData,
        sizeof(victorios::boot::BootModule) * victorios::boot::kMaxBootModules, &modulesRaw);
    if (isError(status) || modulesRaw == nullptr)
        return status;
    auto* bootModules = static_cast<victorios::boot::BootModule*>(modulesRaw);
    memset(bootModules, 0, sizeof(victorios::boot::BootModule) * victorios::boot::kMaxBootModules);

    struct ModuleSpec {
        const char16_t* path;
        const char* name;
    };
    const ModuleSpec specs[9] = {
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
    uint32_t moduleCount = 0U;
    for (size_t i = 0U; i < 9U; ++i) {
        EfiPhysicalAddress modPhys = 0ULL;
        uint64_t modSize = 0ULL;
        status = loadEspFile(imageHandle,
            victorios::types::NotNull<EfiBootServices*>(*bs), specs[i].path, &modPhys, &modSize);
        if (isError(status)) {
            printLine(systemTable, u"[VICTORIOS-UEFI] ERROR: Failed to read boot module\r\n");
            return status;
        }
        bootModules[moduleCount].physicalBase = modPhys;
        bootModules[moduleCount].virtualAddress = modPhys + victorios::mm::kHhdmBase;
        bootModules[moduleCount].sizeBytes = modSize;
        copyAsciiName(bootModules[moduleCount].name, victorios::boot::kMaxModuleNameLength, specs[i].name);
        ++moduleCount;
    }

    EfiPhysicalAddress ptPoolBase = kMaxLowPhysicalAddress;
    status = bs->allocatePages(
        EfiAllocateType::AllocateMaxAddress, EfiMemoryType::LoaderData, kPageTablePoolFrames, &ptPoolBase);
    if (isError(status))
        return status;

    void* bootInfoRaw = nullptr;
    status = bs->allocatePool(EfiMemoryType::LoaderData, sizeof(victorios::boot::BootInfo), &bootInfoRaw);
    if (isError(status) || bootInfoRaw == nullptr)
        return status;

    void* regionsRaw = nullptr;
    status = bs->allocatePool(EfiMemoryType::LoaderData,
        sizeof(victorios::boot::MemoryRegion) * victorios::boot::kMaxMemoryRegions, &regionsRaw);
    if (isError(status) || regionsRaw == nullptr)
        return status;

    uint64_t mapBufferCapacity = 0ULL;
    uint64_t mapKey = 0ULL;
    uint64_t descriptorSize = 0ULL;
    uint32_t descriptorVersion = 0U;
    status = bs->getMemoryMap(&mapBufferCapacity, nullptr, &mapKey, &descriptorSize, &descriptorVersion);
    if (status != kEfiBufferTooSmall)
        return isError(status) ? status : kEfiErrorMask;

    mapBufferCapacity += kMemoryMapSlackBytes;
    void* mapBuffer = nullptr;
    status = bs->allocatePool(EfiMemoryType::LoaderData, mapBufferCapacity, &mapBuffer);
    if (isError(status) || mapBuffer == nullptr)
        return status;

    uint8_t bootEntropy[victorios::boot::kBootEntropyBytes] { };
    collectBootEntropy(bs, bootEntropy);

    printLine(systemTable, u"[VICTORIOS-UEFI] Entering higher-half microkernel...\r\n");

    uint64_t mapSize = 0ULL;
    bool exited = false;
    for (uint32_t attempt = 0U; attempt < kMaxExitRetries; ++attempt) {
        mapSize = mapBufferCapacity;
        status = bs->getMemoryMap(&mapSize, static_cast<EfiMemoryDescriptor*>(mapBuffer),
            &mapKey, &descriptorSize, &descriptorVersion);
        if (isError(status))
            continue;

        status = bs->exitBootServices(imageHandle, mapKey);
        if (status == kEfiSuccess) {
            exited = true;
            break;
        }
    }

    if (!exited)
        return kEfiErrorMask;

    for (size_t b = 0U; b < 8U; ++b)
        bootEntropy[b] ^= static_cast<uint8_t>((mapKey >> (b * 8U)) & 0xFFU);

    enableNxeBit();
    const uint64_t hhdmMapBytes = computeHighestMappedPhysical(
        static_cast<const uint8_t*>(mapBuffer), mapSize, descriptorSize);
    const uint64_t pml4Phys = buildKernelPageTables(
        ptPoolBase, kernelPhysBase, span.virtualStart, segments, segmentCount, hhdmMapBytes);
    if (pml4Phys == 0ULL) {
        for (;;) {
            asm volatile("cli; hlt");
        }
    }

    auto* bootInfo = static_cast<victorios::boot::BootInfo*>(bootInfoRaw);
    auto* regions = static_cast<victorios::boot::MemoryRegion*>(regionsRaw);
    const uint64_t ptPoolBytes = kPageTablePoolFrames * victorios::elf::kPageSize;
    populateBootInfo(bootInfo, regions, static_cast<const uint8_t*>(mapBuffer),
        mapSize, descriptorSize, kernelPhysBase, span.virtualStart, kernelBytes,
        ptPoolBase, ptPoolBytes, pml4Phys, acpiRsdpPhys, bootModules, moduleCount, bootEntropy);
    volatile uint8_t* wipePtr = bootEntropy;
    for (size_t i = 0U; i < sizeof(bootEntropy); ++i)
        wipePtr[i] = 0U;

    const auto* bootInfoVirt = reinterpret_cast<const victorios::boot::BootInfo*>(
        reinterpret_cast<uint64_t>(bootInfo) + victorios::mm::kHhdmBase);

    asm volatile("mov %0, %%cr3" : : "r"(pml4Phys) : "memory");

    const auto kernelEntry = reinterpret_cast<KernelEntryFn>(span.entryAddress);
    kernelEntry(bootInfoVirt);

    for (;;) {
        asm volatile("cli; hlt");
    }
}
