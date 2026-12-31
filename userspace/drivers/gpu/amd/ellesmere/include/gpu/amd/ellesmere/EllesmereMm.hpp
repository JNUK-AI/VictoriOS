#pragma once

#include "gpu/amd/ellesmere/EllesmereTypes.hpp"
#include "victorios/hal/LocalApic.hpp"

#include <stddef.h>
#include <stdint.h>

namespace gpu::amd::ellesmere {

/// @brief `GPUVM` page-table entry Valid bit.
/// @satisfies VICTORIOS-DRV-ELLESMERE-002-02
inline constexpr uint64_t kPteValid = 1ULL << 0U;

/// @brief `GPUVM` page-table entry System memory bit (`GART`).
/// @satisfies VICTORIOS-DRV-ELLESMERE-002-02
inline constexpr uint64_t kPteSystem = 1ULL << 1U;

/// @brief `GPUVM` page-table entry Snooped cache-coherent bit.
/// @satisfies VICTORIOS-DRV-ELLESMERE-002-02
inline constexpr uint64_t kPteSnooped = 1ULL << 2U;

/// @brief `GPUVM` page-table entry Executable bit.
/// @satisfies VICTORIOS-DRV-ELLESMERE-002-02
inline constexpr uint64_t kPteExecutable = 1ULL << 4U;

/// @brief `GPUVM` page-table entry Readable bit.
/// @satisfies VICTORIOS-DRV-ELLESMERE-002-02
inline constexpr uint64_t kPteReadable = 1ULL << 5U;

/// @brief `GPUVM` page-table entry Writable bit.
/// @satisfies VICTORIOS-DRV-ELLESMERE-002-02
inline constexpr uint64_t kPteWritable = 1ULL << 6U;

/// @brief Physical address mask preserved inside a `GPUVM` `PTE`.
/// @satisfies VICTORIOS-DRV-ELLESMERE-002-02
inline constexpr uint64_t kPtePhysMask = 0x0000FFFFFFFFF000ULL;

/// @brief Check whether a `BAR5` `MMIO` byte offset is 4-byte aligned and in range.
/// @param byteOffset Register offset relative to `BAR5`.
/// @return True when `[byteOffset, byteOffset + 4)` lies inside `kBar5MmioBytes`.
/// @satisfies VICTORIOS-DRV-ELLESMERE-002-03
bool isValidMmioOffset(uint32_t byteOffset) noexcept;

/// @brief Encode one `4 kB`-aligned `GPUVM` / `GART` page-table entry.
/// @param physAddr Page-aligned physical base address.
/// @param flags Valid `GPUVM` permission and memory-space flags.
/// @param outPte Receives the encoded 64-bit `PTE`.
/// @return True when `physAddr` is page-aligned and fits inside the 48-bit mask.
/// @satisfies VICTORIOS-DRV-ELLESMERE-002-03
bool encodeGpuVmPte(uint64_t physAddr, uint64_t flags, uint64_t& outPte) noexcept;

/// @brief Disjoint carve-out allocator partitioning `BAR0` `VRAM` safely.
/// @satisfies VICTORIOS-DRV-ELLESMERE-002-03
class VramCarveOutAllocator final {
public:
    /// @brief Construct an unconfigured allocator covering zero bytes.
    constexpr VramCarveOutAllocator() noexcept = default;

    /// @brief Partition `totalVramBytes` into `GOP`, ring, and general allocation regions.
    /// @param totalVramBytes Total mapped `VRAM` aperture bytes.
    /// @param gopReserveBytes Leading bytes reserved for the active `GOP` scanout.
    /// @param ringReserveBytes Bytes reserved immediately after `GOP` for rings and fences.
    /// @return True when reservations fit without overflow.
    /// @satisfies VICTORIOS-DRV-ELLESMERE-002-03
    bool configure(uint64_t totalVramBytes, uint64_t gopReserveBytes, uint64_t ringReserveBytes) noexcept;

    /// @brief Allocate a `4 kB`-aligned slice from the general `VRAM` region.
    /// @param byteCount Requested byte length (rounded up to `4 kB`).
    /// @param outOffset Receives the allocated byte offset inside `BAR0`.
    /// @return True when space is available without overlapping reserved regions.
    /// @satisfies VICTORIOS-DRV-ELLESMERE-002-03
    bool allocate(uint64_t byteCount, uint64_t& outOffset) noexcept;

    /// @brief Return the start offset of the general allocation region.
    /// @return Base byte offset after `GOP` and ring carve-outs.
    /// @satisfies VICTORIOS-DRV-ELLESMERE-002-03
    uint64_t generalBase() const noexcept;

    /// @brief Return the current bump cursor inside the general `VRAM` region.
    /// @return Next unallocated byte offset.
    /// @satisfies VICTORIOS-DRV-ELLESMERE-002-03
    uint64_t cursor() const noexcept;

private:
    /// @brief Total `VRAM` aperture size in bytes.
    uint64_t m_totalBytes { 0ULL };
    /// @brief Start of the ring/fence carve-out.
    uint64_t m_ringBase { 0ULL };
    /// @brief Start of the general allocation region.
    uint64_t m_generalBase { 0ULL };
    /// @brief Current bump cursor inside the general region.
    uint64_t m_cursor { 0ULL };
};

/// @brief Read one dword through the `SMC` indirect register window safely.
/// @tparam Mmio 32-bit `MMIO` transport satisfying `MmioDevice`.
/// @param mmioBase Mapped virtual base address of `BAR5`.
/// @param smcAddr 4-byte aligned `SMC` register address.
/// @param outValue Receives the read 32-bit register word.
/// @return True when `mmioBase` is non-zero and `smcAddr` is aligned.
/// @satisfies VICTORIOS-DRV-ELLESMERE-002-04
template <victorios::hal::MmioDevice Mmio>
bool readSmcIndirect(uintptr_t mmioBase, uint32_t smcAddr, uint32_t& outValue) noexcept
{
    outValue = 0U;
    if ((mmioBase == 0U) || ((smcAddr & 0x3U) != 0U))
        return false;
    Mmio::write32(mmioBase, kRegSmcIndIndex0, smcAddr);
    outValue = Mmio::read32(mmioBase, kRegSmcIndData0);
    return true;
}

/// @brief Write one dword through the `SMC` indirect register window safely.
/// @tparam Mmio 32-bit `MMIO` transport satisfying `MmioDevice`.
/// @param mmioBase Mapped virtual base address of `BAR5`.
/// @param smcAddr 4-byte aligned `SMC` register address.
/// @param value 32-bit value to emit.
/// @return True when `mmioBase` is non-zero and `smcAddr` is aligned.
/// @satisfies VICTORIOS-DRV-ELLESMERE-002-04
template <victorios::hal::MmioDevice Mmio>
bool writeSmcIndirect(uintptr_t mmioBase, uint32_t smcAddr, uint32_t value) noexcept
{
    if ((mmioBase == 0U) || ((smcAddr & 0x3U) != 0U))
        return false;
    Mmio::write32(mmioBase, kRegSmcIndIndex0, smcAddr);
    Mmio::write32(mmioBase, kRegSmcIndData0, value);
    return true;
}

} // namespace gpu::amd::ellesmere
