#pragma once

#include "victorios/types/Freestanding.hpp"

#include <stddef.h>
#include <stdint.h>

/// @brief Boot handoff structures that the Unified Extensible Firmware Interface (UEFI) loader passes to the
/// microkernel.
namespace victorios::boot {

/// @brief Magic signature that identifies a valid BootInfo block ("VICTORIOS1" in American Standard Code for
/// Information Interchange (ASCII)).
inline constexpr uint64_t kBootInfoMagic = 0x504F5349584F5331ULL;

/// @brief Application Binary Interface (ABI) version of the BootInfo structure.
/// @satisfies VICTORIOS-VTY-001-01
inline constexpr uint32_t kBootInfoVersion = 6U;

/// @brief Maximum count of pre-boot or persisted bad 4 kB frames carried inside `BootInfo`.
/// @satisfies VICTORIOS-EDAC-004-01
inline constexpr uint32_t kMaxBootBadFrames = 64U;

/// @brief Summary of `UEFI` pre-boot `RAM` screening and persisted bad-RAM frames handed off to the kernel.
/// @satisfies VICTORIOS-EDAC-004-01
struct BootBadRamSummary {
    /// @brief Count of free 4 kB frames pattern-screened before kernel allocation.
    uint32_t preScreenedFrames { 0U };
    /// @brief Count of frames failing pre-boot `RAM` screening.
    uint32_t preBadFrames { 0U };
    /// @brief Count of bad frames imported from persisted `\EFI\VICTORIOS\badram.conf`.
    uint32_t persistedBadFrames { 0U };
    /// @brief Count of valid unique entries stored in `badFrames`.
    uint32_t badFrameCount { 0U };
    /// @brief Higher-half pointer to `badFrameCount` page-aligned non-zero physical addresses.
    const uint64_t* badFrames { nullptr };

    /// @brief Validate bounded count, pointer presence, and 4 kB alignment of `badFrames`.
    /// @return True when empty or every listed physical frame address is non-zero and page-aligned.
    constexpr bool isValid() const noexcept
    {
        if (badFrameCount > kMaxBootBadFrames)
            return false;
        if (badFrameCount == 0U)
            return true;
        if (badFrames == nullptr)
            return false;
        for (uint32_t i = 0U; i < badFrameCount; ++i) {
            if ((badFrames[i] == 0ULL) || ((badFrames[i] & 0xFFFULL) != 0ULL))
                return false;
        }
        return true;
    }
};

/// @brief Maximum accepted linear framebuffer size in bytes (64 MB).
/// @satisfies VICTORIOS-VTY-001-01
inline constexpr uint64_t kMaxFramebufferBytes = 64ULL * 1024ULL * 1024ULL;

/// @brief Linear 32-bit pixel channel ordering reported by firmware `GOP`.
/// @satisfies VICTORIOS-VTY-001-01
enum class FramebufferPixelFormat : uint32_t {
    /// @brief No linear framebuffer present (headless serial mode).
    None = 0U,
    /// @brief Red-green-blue-reserved 32-bit little-endian pixel format (`RGBX32`).
    Rgbx32 = 1U,
    /// @brief Blue-green-red-reserved 32-bit little-endian pixel format (`BGRX32`).
    Bgrx32 = 2U
};

/// @brief Validated linear framebuffer geometry handed off by `UEFI` `GOP`.
/// @satisfies VICTORIOS-VTY-001-01
struct FramebufferInfo {
    /// @brief Page-aligned physical base address of the linear framebuffer, or zero when absent.
    uint64_t physicalBase { 0ULL };
    /// @brief Total mapped byte span of the linear framebuffer.
    uint64_t sizeBytes { 0ULL };
    /// @brief Horizontal resolution in visible pixels.
    uint32_t width { 0U };
    /// @brief Vertical resolution in visible pixels.
    uint32_t height { 0U };
    /// @brief Stride of one scan line in 32-bit pixels.
    uint32_t pixelsPerScanLine { 0U };
    /// @brief Channel layout for 32-bit pixels.
    FramebufferPixelFormat pixelFormat { FramebufferPixelFormat::None };

    /// @brief Return true when firmware supplied a linear framebuffer base address.
    /// @return True when `physicalBase` is non-zero.
    constexpr bool isPresent() const noexcept
    {
        return physicalBase != 0ULL;
    }

    /// @brief Validate zeroed headless state or bounded 32-bit linear framebuffer geometry.
    /// @return True when absent and fully zeroed, or present within alignment, stride, and 64 MB limits.
    constexpr bool isValid() const noexcept
    {
        if (physicalBase == 0ULL) {
            return (sizeBytes == 0ULL) && (width == 0U) && (height == 0U) && (pixelsPerScanLine == 0U)
                && (pixelFormat == FramebufferPixelFormat::None);
        }
        return isValidPresent();
    }

    /// @brief Validate geometry invariants when `physicalBase` is non-zero.
    /// @return True when alignment, format, dimensions, stride, and size ceiling hold.
    constexpr bool isValidPresent() const noexcept
    {
        const bool validFmt
            = (pixelFormat == FramebufferPixelFormat::Rgbx32) || (pixelFormat == FramebufferPixelFormat::Bgrx32);
        const bool geomOk = ((physicalBase & 0xFFFULL) == 0ULL) && validFmt && (width >= 8U) && (height >= 16U)
            && (pixelsPerScanLine >= width);
        if (!geomOk || (sizeBytes == 0ULL) || (sizeBytes > kMaxFramebufferBytes)) {
            return false;
        }
        const uint64_t rowBytes = static_cast<uint64_t>(pixelsPerScanLine) * 4ULL;
        const uint64_t minBytes = rowBytes * static_cast<uint64_t>(height);
        return (minBytes <= sizeBytes) && (physicalBase <= (UINT64_MAX - sizeBytes));
    }
};

/// @brief Byte count of bootloader entropy passed to seed the kernel `CSPRNG`.
inline constexpr size_t kBootEntropyBytes = 32U;

/// @brief Maximum count of normalised physical memory map entries for the kernel.
inline constexpr uint32_t kMaxMemoryRegions = 256U;

/// @brief Maximum count of preloaded userspace boot modules passed through BootInfo.
inline constexpr uint32_t kMaxBootModules = 16U;

/// @brief Fixed character buffer capacity for each BootModule name including null terminator.
inline constexpr size_t kMaxModuleNameLength = 32U;

/// @brief Classification of a physical memory range from the bootloader.
/// @satisfies VICTORIOS-SMP-001-02
enum class MemoryKind : uint32_t {
    /// @brief Conventional Random Access Memory (RAM) free for general physical page allocation.
    Usable = 0U,
    /// @brief Firmware, Memory-Mapped Input/Output (MMIO), or permanently reserved physical memory.
    Reserved = 1U,
    /// @brief Advanced Configuration and Power Interface (ACPI) tables that the kernel can reclaim after parsing.
    AcpiReclaimable = 2U,
    /// @brief Bootloader temporary buffers that the kernel can reclaim after early initialisation.
    BootloaderReclaimable = 3U,
    /// @brief Physical pages that hold the loaded Executable and Linkable Format (ELF) kernel and BootInfo.
    KernelAndModules = 4U
};

/// @brief Normalised physical memory region descriptor.
/// @satisfies VICTORIOS-SMP-001-02
struct MemoryRegion {
    /// @brief Starting physical byte address of the region.
    uint64_t baseAddress { 0ULL };
    /// @brief Size of the physical memory region in bytes.
    uint64_t lengthBytes { 0ULL };
    /// @brief Usage classification for this region.
    MemoryKind kind { MemoryKind::Reserved };
    /// @brief Reserved padding field for 8-byte ABI alignment; value must equal zero.
    uint32_t reserved { 0U };
};

/// @brief Descriptor for an ELF64 userspace binary preloaded by the UEFI bootloader.
/// @satisfies VICTORIOS-SMP-001-02
struct BootModule {
    /// @brief Starting physical byte address of the preloaded module image.
    uint64_t physicalBase { 0ULL };
    /// @brief Virtual Higher-Half Direct Map (HHDM) address of the module image.
    uint64_t virtualAddress { 0ULL };
    /// @brief Exact byte size of the loaded module file.
    uint64_t sizeBytes { 0ULL };
    /// @brief Null-terminated ASCII module filename.
    char name[kMaxModuleNameLength] {};
};

/// @brief Bootloader-to-microkernel handoff structure in register RDI.
/// @satisfies VICTORIOS-SMP-001-02
struct BootInfo {
    /// @brief Magic value that must equal kBootInfoMagic.
    uint64_t magic { 0ULL };
    /// @brief Version value that must equal kBootInfoVersion.
    uint32_t version { 0U };
    /// @brief Count of valid entries in the regions array.
    uint32_t regionCount { 0U };
    /// @brief Lowest physical byte address of the loaded kernel image.
    uint64_t kernelPhysicalBase { 0ULL };
    /// @brief Lowest virtual byte address of the loaded kernel image.
    uint64_t kernelVirtualBase { 0ULL };
    /// @brief Total page-aligned byte span of the loaded kernel image.
    uint64_t kernelSizeBytes { 0ULL };
    /// @brief Virtual base offset of the Higher-Half Direct Map (HHDM).
    uint64_t hhdmOffset { 0ULL };
    /// @brief Physical base address of the root Page Map Level 4 (PML4) table.
    uint64_t pml4PhysicalBase { 0ULL };
    /// @brief Physical address of the ACPI 2.0 Root System Description Pointer (RSDP), or zero when absent.
    uint64_t acpiRsdpPhysical { 0ULL };
    /// @brief Precomputed sum of usable conventional memory in bytes.
    uint64_t totalUsableBytes { 0ULL };
    /// @brief Pointer to the array of normalised memory region descriptors.
    const MemoryRegion* regions { nullptr };
    /// @brief Count of valid entries in the preloaded modules array.
    uint32_t moduleCount { 0U };
    /// @brief Reserved padding field for 8-byte ABI alignment; value must equal zero.
    uint32_t reserved0 { 0U };
    /// @brief Pointer to the array of preloaded userspace BootModule entries.
    const BootModule* modules { nullptr };
    /// @brief Boot-time entropy gathered by the UEFI loader to seed the kernel `CSPRNG`.
    uint8_t bootEntropy[kBootEntropyBytes] {};
    /// @brief Optional validated linear framebuffer geometry from `UEFI` `GOP`.
    FramebufferInfo framebuffer {};
    /// @brief Pre-boot `RAM` screening summary and persisted bad-frame list from `BOOTX64.EFI`.
    BootBadRamSummary badRam {};

    /// @brief Validate BootInfo header fields, memory region invariants, and module metadata.
    /// @return True when magic, version, hhdmOffset, regions, module, framebuffer, and bad-RAM fields pass validation.
    constexpr bool isValid() const noexcept
    {
        if (magic != kBootInfoMagic)
            return false;
        if (version != kBootInfoVersion)
            return false;
        if (hhdmOffset == 0ULL)
            return false;
        if ((regionCount == 0U) || (regionCount > kMaxMemoryRegions))
            return false;
        if (regions == nullptr)
            return false;
        if (moduleCount > kMaxBootModules)
            return false;
        if ((moduleCount > 0U) && (modules == nullptr))
            return false;
        if (!framebuffer.isValid())
            return false;
        if (!badRam.isValid())
            return false;
        return true;
    }

    /// @brief Return true when BootInfo is valid and carries a usable linear framebuffer.
    /// @return True when `isValid()` and `framebuffer.isPresent()` both hold.
    constexpr bool hasFramebuffer() const noexcept
    {
        return isValid() && framebuffer.isPresent();
    }

    /// @brief Find a preloaded boot module matching name.
    /// @param name Exact ASCII filename to search in modules.
    /// @return Pointer to matching BootModule, or nullptr when absent or invalid.
    constexpr const BootModule* findModule(victorios::types::StringView name) const noexcept
    {
        if (!isValid() || name.empty())
            return nullptr;

        for (uint32_t i = 0U; i < moduleCount; ++i) {
            const BootModule& mod = modules[i];
            size_t len            = 0U;
            while ((len < kMaxModuleNameLength) && (mod.name[len] != '\0'))
                ++len;
            if (len != name.size())
                continue;
            bool match = true;
            for (size_t c = 0U; c < len; ++c) {
                if (mod.name[c] != name[c]) {
                    match = false;
                    break;
                }
            }
            if (match)
                return &mod;
        }
        return nullptr;
    }

    /// @brief Compute total usable RAM in bytes from the region table.
    /// @return Sum of lengthBytes for MemoryKind::Usable entries, or zero on invalid BootInfo.
    constexpr uint64_t computeUsableBytes() const noexcept
    {
        if (!isValid())
            return 0ULL;

        uint64_t total = 0ULL;
        for (uint32_t i = 0U; i < regionCount; ++i) {
            if (regions[i].kind == MemoryKind::Usable)
                total += regions[i].lengthBytes;
        }
        return total;
    }
};

static_assert(sizeof(MemoryRegion) == 24U, "MemoryRegion ABI size mismatch");
static_assert(sizeof(BootModule) == 56U, "BootModule ABI size mismatch");
static_assert(sizeof(FramebufferInfo) == 32U, "FramebufferInfo ABI size mismatch");
static_assert(sizeof(BootBadRamSummary) == 24U, "BootBadRamSummary ABI size mismatch");
static_assert(sizeof(BootInfo) == 184U, "BootInfo ABI size mismatch");

} // namespace victorios::boot
