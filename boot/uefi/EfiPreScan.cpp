#include "UefiTypes.hpp"
#include "victorios/boot/BootBadRam.hpp"

#ifndef VICTORIOS_EDAC_ENABLE
/// @brief Build-time switch enabling software `EDAC` pre-boot screening.
#define VICTORIOS_EDAC_ENABLE 1
#endif

#ifndef VICTORIOS_EDAC_ALLOW_BOOT_SCREEN
/// @brief Build-time switch permitting pre-boot `CLFLUSH` `RAM` pattern screening.
#define VICTORIOS_EDAC_ALLOW_BOOT_SCREEN 1
#endif

/// @brief UEFI bootloader implementation namespace.
namespace uefi {
/// @brief UEFI pre-boot `badram.conf` import, `UnusableMemory` pinning, and `CLFLUSH` `RAM` screening.
namespace detail {

/// @brief Path of the optional persisted bad-RAM list on the boot EFI System Partition (ESP).
/// @satisfies VICTORIOS-EDAC-004-03
inline constexpr char16_t kBadRamConfPath[] = u"\\EFI\\VICTORIOS\\badram.conf";

/// @brief Hardware `CLFLUSH` + `MFENCE` cache-flush policy for pre-boot `RAM` screening.
/// @satisfies VICTORIOS-EDAC-004-03
struct UefiCacheFlushPolicy {
    /// @brief Flush every 64-byte cache line covering the 4 kB page at `ptr`.
    /// @param ptr Page-aligned pointer to a 4096-byte frame.
    static void flushPage4K(const void* ptr) noexcept
    {
#if defined(__x86_64__)
        const uint8_t* const base = static_cast<const uint8_t*>(ptr);
        for (size_t off = 0U; off < victorios::mm::kPageSize4K; off += 64U)
            asm volatile("clflush (%0)" : : "r"(base + off) : "memory");
        asm volatile("mfence" : : : "memory");
#else
        (void)ptr;
#endif
    }
};

/// @brief Check whether a UEFI status value shows an error.
/// @param status Status code from a UEFI service.
/// @return True when the high error bit is set.
/// @satisfies VICTORIOS-EDAC-004-03
inline bool preScanIsError(EfiStatus status) noexcept
{
    return (status & kEfiErrorMask) != 0ULL;
}

/// @brief Print a null-terminated UTF-16 message to the UEFI text console when present.
/// @param systemTable Firmware UEFI System Table pointer.
/// @param message UTF-16 string literal to output.
/// @satisfies VICTORIOS-EDAC-004-03
inline void preScanPrint(EfiSystemTable* systemTable, const char16_t* message) noexcept
{
    if ((systemTable != nullptr) && (systemTable->conOut != nullptr))
        systemTable->conOut->outputString(systemTable->conOut, message);
}

/// @brief Read optional `\EFI\VICTORIOS\badram.conf` from the boot ESP into `outBuf`.
/// @param imageHandle Handle of this BOOTX64.EFI image.
/// @param bs Active UEFI Boot Services table.
/// @param outBuf Fixed buffer receiving file bytes.
/// @param outLen Output valid byte length read.
/// @return True when the file existed and fit inside `outBuf`.
/// @satisfies VICTORIOS-EDAC-004-03
inline bool readBadRamConfFromEsp(EfiHandle imageHandle, EfiBootServices* bs, uint8_t* outBuf, size_t& outLen) noexcept
{
    outLen               = 0U;
    void* loadedImageRaw = nullptr;
    if (preScanIsError(bs->handleProtocol(imageHandle, &kLoadedImageProtocolGuid, &loadedImageRaw))
        || (loadedImageRaw == nullptr)) {
        return false;
    }
    EfiLoadedImageProtocol* const loadedImage = static_cast<EfiLoadedImageProtocol*>(loadedImageRaw);
    void* fileSystemRaw                       = nullptr;
    if (preScanIsError(bs->handleProtocol(loadedImage->deviceHandle, &kSimpleFileSystemProtocolGuid, &fileSystemRaw))
        || (fileSystemRaw == nullptr)) {
        return false;
    }
    EfiSimpleFileSystemProtocol* const fs = static_cast<EfiSimpleFileSystemProtocol*>(fileSystemRaw);
    EfiFileProtocol* root                 = nullptr;
    if (preScanIsError(fs->openVolume(fs, &root)) || (root == nullptr))
        return false;
    EfiFileProtocol* file      = nullptr;
    const EfiStatus openStatus = root->open(root, &file, kBadRamConfPath, kEfiFileModeRead, 0ULL);
    if (preScanIsError(openStatus) || (file == nullptr)) {
        root->close(root);
        return false;
    }
    uint64_t bytesRead         = victorios::boot::kMaxBadRamConfBytes;
    const EfiStatus readStatus = file->read(file, &bytesRead, outBuf);
    file->close(file);
    root->close(root);
    if (preScanIsError(readStatus) || (bytesRead == 0ULL) || (bytesRead > victorios::boot::kMaxBadRamConfBytes))
        return false;
    outLen = static_cast<size_t>(bytesRead);
    return true;
}

/// @brief Attempt to reserve every persisted bad 4 kB frame as `UnusableMemory` before kernel allocation.
/// @param bs Active UEFI Boot Services table.
/// @param set Parsed set of persisted bad physical frame addresses.
/// @satisfies VICTORIOS-EDAC-004-03
inline void pinPersistedBadFrames(EfiBootServices* bs, const victorios::boot::BootBadRamSet& set) noexcept
{
    for (uint32_t i = 0U; i < set.count(); ++i) {
        EfiPhysicalAddress phys = set.frameAt(i);
        // Best-effort reservation: firmware may have already claimed or excluded the frame.
        (void)bs->allocatePages(EfiAllocateType::AllocateAddress, EfiMemoryType::UnusableMemory, 1ULL, &phys);
    }
}

/// @brief Screen up to `kDefaultBootPreScanFrames` free low 4 kB frames before loading `kernel.elf`.
/// @param bs Active UEFI Boot Services table.
/// @param set Bad-RAM set receiving newly discovered faulty frames.
/// @param outScreened Output count of frames tested.
/// @param outBad Output count of frames failing pattern screening.
/// @satisfies VICTORIOS-EDAC-004-03
inline void screenPreBootFrames(
    EfiBootServices* bs, victorios::boot::BootBadRamSet& set, uint32_t& outScreened, uint32_t& outBad) noexcept
{
    outScreened = 0U;
    outBad      = 0U;
#if (VICTORIOS_EDAC_ENABLE != 0) && (VICTORIOS_EDAC_ALLOW_BOOT_SCREEN != 0)
    EfiPhysicalAddress passed[victorios::boot::kDefaultBootPreScanFrames] {};
    uint32_t passedCount = 0U;
    for (uint32_t i = 0U; i < victorios::boot::kDefaultBootPreScanFrames; ++i) {
        EfiPhysicalAddress phys = kMaxLowPhysicalAddress;
        const EfiStatus st
            = bs->allocatePages(EfiAllocateType::AllocateMaxAddress, EfiMemoryType::LoaderData, 1ULL, &phys);
        if (preScanIsError(st) || (phys == 0ULL))
            break;
        ++outScreened;
        if (set.contains(phys)) {
            ++outBad;
            continue;
        }
        const bool ok = victorios::boot::BootPreScanner<UefiCacheFlushPolicy>::screenFrame4K(
            addressToPointer<void*>(phys), false);
        if (ok) {
            passed[passedCount++] = phys;
        } else {
            ++outBad;
            // Keep failing frame allocated as LoaderData/quarantined so kernel/modules never receive it.
            (void)set.addFrame(phys);
        }
    }
    for (uint32_t i = 0U; i < passedCount; ++i)
        (void)bs->freePages(passed[i], 1ULL);
#else
    (void)bs;
    (void)set;
#endif
}

/// @brief Load persisted `badram.conf`, pin unusable pages, and screen free RAM before loading `kernel.elf`.
/// @satisfies VICTORIOS-EDAC-004-03
void runUefiBadRamPreScan(
    EfiHandle imageHandle, EfiSystemTable* systemTable, victorios::boot::BootBadRamSummary& outSummary) noexcept
{
    outSummary = victorios::boot::BootBadRamSummary {};
    if ((systemTable == nullptr) || (systemTable->bootServices == nullptr))
        return;
    EfiBootServices* const bs = systemTable->bootServices;
    victorios::boot::BootBadRamSet set {};

    uint8_t confBuf[victorios::boot::kMaxBadRamConfBytes] {};
    size_t confLen = 0U;
    if (readBadRamConfFromEsp(imageHandle, bs, confBuf, confLen)) {
        const victorios::types::Span<const uint8_t> confSpan(confBuf, confLen);
        if (set.parseConfig(confSpan) && (set.count() > 0U)) {
            outSummary.persistedBadFrames = set.count();
            pinPersistedBadFrames(bs, set);
            preScanPrint(systemTable, u"[VICTORIOS-UEFI] Persisted badram.conf loaded: OK\r\n");
        }
    }

    uint32_t screened = 0U;
    uint32_t bad      = 0U;
    screenPreBootFrames(bs, set, screened, bad);
    outSummary.preScreenedFrames = screened;
    outSummary.preBadFrames      = bad;
    if (screened > 0U)
        preScanPrint(systemTable, u"[VICTORIOS-UEFI] RAM pre-scan: OK\r\n");

    if (set.count() == 0U)
        return;
    void* arrayRaw       = nullptr;
    const uint64_t bytes = static_cast<uint64_t>(set.count()) * sizeof(uint64_t);
    if (preScanIsError(bs->allocatePool(EfiMemoryType::LoaderData, bytes, &arrayRaw)) || (arrayRaw == nullptr))
        return;
    uint64_t* const dst = static_cast<uint64_t*>(arrayRaw);
    for (uint32_t i = 0U; i < set.count(); ++i)
        dst[i] = set.frameAt(i);
    outSummary.badFrameCount = set.count();
    outSummary.badFrames     = dst;
}

} // namespace detail
} // namespace uefi
