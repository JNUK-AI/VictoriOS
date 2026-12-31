#pragma once

#include "gpu/nvidia/gk107gl/Gk107glTypes.hpp"
#include "victorios/hal/LocalApic.hpp"
#include "victorios/types/Freestanding.hpp"

#include <stddef.h>
#include <stdint.h>

namespace gpu::nvidia::gk107gl {

/// @brief Kepler `NV_MMU_PTE` Present bit.
/// @satisfies VICTORIOS-DRV-GK107GL-002-02
inline constexpr uint64_t kPtePresent = 1ULL << 0U;

/// @brief Kepler `NV_MMU_PTE` Supervisor-only bit.
/// @satisfies VICTORIOS-DRV-GK107GL-002-02
inline constexpr uint64_t kPteSupervisor = 1ULL << 1U;

/// @brief Kepler `NV_MMU_PTE` Read-only bit.
/// @satisfies VICTORIOS-DRV-GK107GL-002-02
inline constexpr uint64_t kPteReadOnly = 1ULL << 2U;

/// @brief Kepler `NV_MMU_PTE` coherent system memory target encoding.
/// @satisfies VICTORIOS-DRV-GK107GL-002-02
inline constexpr uint64_t kPteTargetSysmem = 2ULL << 32U;

/// @brief Kepler `NV_MMU_PTE` non-coherent system memory target encoding.
/// @satisfies VICTORIOS-DRV-GK107GL-002-02
inline constexpr uint64_t kPteTargetNonCoh = 3ULL << 32U;

/// @brief Kepler `NV_MMU_PTE` volatile caching bit.
/// @satisfies VICTORIOS-DRV-GK107GL-002-02
inline constexpr uint64_t kPteVolatile = 1ULL << 34U;

/// @brief Right-shift from a 40-bit physical address to the Kepler `PTE` field position.
/// @satisfies VICTORIOS-DRV-GK107GL-002-02
inline constexpr uint32_t kPtePhysShift = 8U;

/// @brief Bit mask covering Kepler `PTE` physical frame bits `[31:4]`.
/// @satisfies VICTORIOS-DRV-GK107GL-002-02
inline constexpr uint64_t kPtePhysFieldMask = 0x00000000FFFFFFF0ULL;

/// @brief Kepler 40-bit `GPU` virtual and physical address ceiling mask.
/// @satisfies VICTORIOS-DRV-GK107GL-002-02
inline constexpr uint64_t kKeplerGpuVaMask = 0x000000FFFFFFFFFFULL;

/// @brief `PRAMIN` sliding window byte offset inside `BAR0`.
/// @satisfies VICTORIOS-DRV-GK107GL-002-04
inline constexpr uint32_t kPraminWindowOffset = 0x00700000U;

/// @brief `PRAMIN` sliding window byte size (`1 MB`).
/// @satisfies VICTORIOS-DRV-GK107GL-002-04
inline constexpr uint32_t kPraminWindowBytes = 0x00100000U;

/// @brief `NV_PBUS_BAR0_WINDOW` target selector for `VRAM`.
/// @satisfies VICTORIOS-DRV-GK107GL-002-04
inline constexpr uint32_t kPraminTargetVram = 0x00000000U;

/// @brief `NV_PBUS_BAR0_WINDOW` target selector for system memory.
/// @satisfies VICTORIOS-DRV-GK107GL-002-04
inline constexpr uint32_t kPraminTargetSysmem = 0x02000000U;

/// @brief Check whether a `BAR0` `MMIO` byte offset is 4-byte aligned and in range.
/// @param byteOffset Register offset relative to `BAR0`.
/// @return True when `[byteOffset, byteOffset + 4)` lies inside `kBar0MmioBytes`.
/// @satisfies VICTORIOS-DRV-GK107GL-002-03
bool isValidMmioOffset(uint32_t byteOffset) noexcept;

/// @brief Encode one `4 kB`-aligned Kepler `NV_MMU_PTE` entry for a 40-bit physical address.
/// @param physAddr Page-aligned 40-bit physical base address.
/// @param flags Allowed Kepler `PTE` permission and memory-target flags.
/// @param outPte Receives the encoded 64-bit `PTE`.
/// @return True when `physAddr` and `flags` satisfy hardware constraints.
/// @satisfies VICTORIOS-DRV-GK107GL-002-03
bool encodeKeplerPte(uint64_t physAddr, uint64_t flags, uint64_t& outPte) noexcept;

/// @brief Extract the 40-bit page-aligned physical address stored inside a Kepler `PTE`.
/// @param pte Encoded 64-bit Kepler `PTE`.
/// @return Decoded 40-bit physical base address.
/// @satisfies VICTORIOS-DRV-GK107GL-002-03
uint64_t decodeKeplerPtePhys(uint64_t pte) noexcept;

/// @brief Disjoint carve-out allocator partitioning `BAR1` `VRAM` safely.
/// @satisfies VICTORIOS-DRV-GK107GL-002-03
class VramCarveOutAllocator final {
public:
    /// @brief Construct an unconfigured allocator covering zero bytes.
    constexpr VramCarveOutAllocator() noexcept = default;

    /// @brief Partition `totalVramBytes` into `GOP`, channel, and general regions.
    /// @param totalVramBytes Total mapped `VRAM` aperture bytes (`BAR1`).
    /// @param gopReserveBytes Leading bytes reserved for the active `GOP` scanout.
    /// @param channelReserveBytes Bytes reserved after `GOP` for channels and fences.
    /// @return True when reservations fit without overflow.
    /// @satisfies VICTORIOS-DRV-GK107GL-002-03
    bool configure(uint64_t totalVramBytes, uint64_t gopReserveBytes, uint64_t channelReserveBytes) noexcept;

    /// @brief Allocate a `4 kB`-aligned slice from the general `VRAM` region.
    /// @param byteCount Requested byte length (rounded up to `4 kB`).
    /// @param outOffset Receives the allocated byte offset inside `BAR1`.
    /// @return True when space is available without overlapping reserved regions.
    /// @satisfies VICTORIOS-DRV-GK107GL-002-03
    bool allocate(uint64_t byteCount, uint64_t& outOffset) noexcept;

    /// @brief Return the start offset of the general allocation region.
    /// @return Base byte offset after `GOP` and channel carve-outs.
    /// @satisfies VICTORIOS-DRV-GK107GL-002-03
    [[nodiscard]] uint64_t generalBase() const noexcept;

    /// @brief Return the current bump cursor inside the general `VRAM` region.
    /// @return Next unallocated byte offset.
    /// @satisfies VICTORIOS-DRV-GK107GL-002-03
    [[nodiscard]] uint64_t cursor() const noexcept;

private:
    /// @brief Total `VRAM` aperture size in bytes.
    uint64_t m_totalBytes { 0ULL };
    /// @brief Start of the channel/instance carve-out.
    uint64_t m_channelBase { 0ULL };
    /// @brief Start of the general allocation region.
    uint64_t m_generalBase { 0ULL };
    /// @brief Current bump cursor inside the general region.
    uint64_t m_cursor { 0ULL };
};

/// @brief Read one dword from `VRAM` through the `PRAMIN` sliding window safely.
/// @tparam Mmio 32-bit `MMIO` transport satisfying `MmioDevice`.
/// @param mmioBase Mapped virtual base address of `BAR0`.
/// @param vramByteAddr 4-byte aligned `VRAM` address inside the 40-bit space.
/// @param outValue Receives the read 32-bit word.
/// @return True when parameters are aligned and inside hardware bounds.
/// @satisfies VICTORIOS-DRV-GK107GL-002-04
template <victorios::hal::MmioDevice Mmio>
bool readPraminWindow(uintptr_t mmioBase, uint64_t vramByteAddr, uint32_t& outValue) noexcept
{
    outValue = 0U;
    if ((mmioBase == 0U) || ((vramByteAddr & 0x3ULL) != 0ULL) || ((vramByteAddr & ~kKeplerGpuVaMask) != 0ULL))
        return false;
    const uint64_t winBase = vramByteAddr & ~0xFFFFULL;
    const uint32_t winOff  = static_cast<uint32_t>(vramByteAddr - winBase);
    if (winOff > (kPraminWindowBytes - 4U))
        return false;
    const uint32_t sel = kPraminTargetVram | static_cast<uint32_t>(winBase >> 16U);
    Mmio::write32(mmioBase, kRegPbusBar0Window, sel);
    outValue = Mmio::read32(mmioBase, kPraminWindowOffset + winOff);
    return true;
}

/// @brief Write one dword to `VRAM` through the `PRAMIN` sliding window safely.
/// @tparam Mmio 32-bit `MMIO` transport satisfying `MmioDevice`.
/// @param mmioBase Mapped virtual base address of `BAR0`.
/// @param vramByteAddr 4-byte aligned `VRAM` address inside the 40-bit space.
/// @param value 32-bit value to emit.
/// @return True when parameters are aligned and inside hardware bounds.
/// @satisfies VICTORIOS-DRV-GK107GL-002-04
template <victorios::hal::MmioDevice Mmio>
bool writePraminWindow(uintptr_t mmioBase, uint64_t vramByteAddr, uint32_t value) noexcept
{
    if ((mmioBase == 0U) || ((vramByteAddr & 0x3ULL) != 0ULL) || ((vramByteAddr & ~kKeplerGpuVaMask) != 0ULL))
        return false;
    const uint64_t winBase = vramByteAddr & ~0xFFFFULL;
    const uint32_t winOff  = static_cast<uint32_t>(vramByteAddr - winBase);
    if (winOff > (kPraminWindowBytes - 4U))
        return false;
    const uint32_t sel = kPraminTargetVram | static_cast<uint32_t>(winBase >> 16U);
    Mmio::write32(mmioBase, kRegPbusBar0Window, sel);
    Mmio::write32(mmioBase, kPraminWindowOffset + winOff, value);
    return true;
}

/// @brief Flush the Kepler `MMU` `TLB` for one page-directory base with bounded polling.
/// @tparam Mmio 32-bit `MMIO` transport satisfying `MmioDevice`.
/// @tparam PollLimit Maximum bounded iterations waiting for flush completion.
/// @param mmioBase Mapped virtual base address of `BAR0`.
/// @param pdbPhys `4 kB`-aligned 40-bit page-directory base address.
/// @return True when hardware cleared the invalidate trigger within `PollLimit`.
/// @satisfies VICTORIOS-DRV-GK107GL-002-04
template <victorios::hal::MmioDevice Mmio, uint32_t PollLimit = kDefaultPollLimit>
bool invalidateMmuTlb(uintptr_t mmioBase, uint64_t pdbPhys) noexcept
{
    if ((mmioBase == 0U) || ((pdbPhys & 0xFFFULL) != 0ULL) || ((pdbPhys & ~kKeplerGpuVaMask) != 0ULL))
        return false;
    Mmio::write32(mmioBase, kRegMmuInvalidatePdb, static_cast<uint32_t>((pdbPhys >> 12U) << 4U) | 0x1U);
    Mmio::write32(mmioBase, kRegMmuInvalidate, 0x80000001U);
    for (uint32_t i = 0U; i < PollLimit; ++i) {
        if ((Mmio::read32(mmioBase, kRegMmuInvalidate) & 0x80000000U) == 0U)
            return true;
    }
    return false;
}

/// @brief Kepler memory aperture target encoding shared by `PDE`, `RAMIN`, and `PFIFO`.
/// @satisfies VICTORIOS-DRV-GK107GL-002-07
enum class KeplerMemTarget : uint8_t {
    /// @brief Unmapped or invalid target aperture.
    None = 0U,
    /// @brief Dedicated `GPU` `VRAM` aperture.
    Vram = 1U,
    /// @brief Coherent host system memory aperture.
    SysmemCoherent = 2U,
    /// @brief Non-coherent host system memory aperture.
    SysmemNonCoherent = 3U,
};

/// @brief Eight-byte Kepler `NV_MMU_PDE` page-directory entry descriptor.
/// @satisfies VICTORIOS-DRV-GK107GL-002-07
struct KeplerPde {
    /// @brief Lower dword referencing large-page tables (unused for 4 kB small pages).
    uint32_t word0 { 0U };
    /// @brief Upper dword carrying small page-table address `[39:12]`, size code, and target.
    uint32_t word1 { 0U };
};

static_assert(sizeof(KeplerPde) == 8U, "KeplerPde must be 8 bytes");

/// @brief Encode one Kepler `NV_MMU_PDE` entry pointing at a 4 kB small page table.
/// @param smallPtPhys `4 kB`-aligned 40-bit physical address of the small page table.
/// @param target Memory aperture backing the small page table (must not be `None`).
/// @param sizeCode Two-bit page-table size encoding `[0..3]`.
/// @param outPde Receives the encoded 8-byte `KeplerPde`.
/// @return True when address, target, and size code satisfy Kepler hardware rules.
/// @satisfies VICTORIOS-DRV-GK107GL-002-08
bool encodeKeplerPde(uint64_t smallPtPhys, KeplerMemTarget target, uint8_t sizeCode, KeplerPde& outPde) noexcept;

/// @brief Extract the 40-bit small page-table physical address stored inside a `KeplerPde`.
/// @param pde Encoded 8-byte Kepler `PDE` descriptor.
/// @return Decoded 40-bit page-aligned physical address.
/// @satisfies VICTORIOS-DRV-GK107GL-002-08
[[nodiscard]] uint64_t decodeKeplerPdeSmallPtPhys(const KeplerPde& pde) noexcept;

/// @brief Write a contiguous span of 32-bit words to `VRAM` through `PRAMIN`.
/// @tparam Mmio 32-bit `MMIO` transport satisfying `MmioDevice`.
/// @param mmioBase Mapped virtual base address of `BAR0`.
/// @param vramBase Four-byte aligned 40-bit starting `VRAM` address.
/// @param words Non-empty span of dwords to write sequentially.
/// @return True when every dword fits inside the `PRAMIN` window and writes cleanly.
/// @satisfies VICTORIOS-DRV-GK107GL-002-07
template <victorios::hal::MmioDevice Mmio>
bool writePraminDwords(uintptr_t mmioBase, uint64_t vramBase, victorios::types::Span<const uint32_t> words) noexcept
{
    if ((mmioBase == 0U) || (words.data() == nullptr) || words.empty())
        return false;
    const uint64_t byteSpan = static_cast<uint64_t>(words.size()) * sizeof(uint32_t);
    if ((vramBase + byteSpan < vramBase) || (byteSpan > kPraminWindowBytes))
        return false;
    for (size_t i = 0U; i < words.size(); ++i) {
        if (!writePraminWindow<Mmio>(mmioBase, vramBase + (static_cast<uint64_t>(i) * sizeof(uint32_t)), words[i]))
            return false;
    }
    return true;
}

} // namespace gpu::nvidia::gk107gl
