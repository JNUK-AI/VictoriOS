#pragma once

#include "gpu/nvidia/gk107gl/Gk107glChannels.hpp"
#include "victorios/hal/LocalApic.hpp"

#include <stddef.h>
#include <stdint.h>

namespace gpu::nvidia::gk107gl {

/// @brief Maximum hardware `PFIFO` channel slots supported on `GK107`.
/// @satisfies VICTORIOS-DRV-GK107GL-003-07
inline constexpr uint32_t kMaxPfifoChannels = 128U;

/// @brief Maximum hardware `PFIFO` engine runlist slots supported on `GK107`.
/// @satisfies VICTORIOS-DRV-GK107GL-003-07
inline constexpr uint8_t kMaxPfifoEngines = 8U;

/// @brief Byte size of one Kepler `RAMIN` channel instance block (`4 kB`).
/// @satisfies VICTORIOS-DRV-GK107GL-003-07
inline constexpr uint64_t kRaminSizeBytes = 0x1000ULL;

/// @brief `RAMIN` offset storing the low dword of the page-directory base pointer.
/// @satisfies VICTORIOS-DRV-GK107GL-003-07
inline constexpr uint32_t kRaminPdbAddrLo = 0x0200U;

/// @brief `RAMIN` offset storing the low dword of the page-directory limit.
/// @satisfies VICTORIOS-DRV-GK107GL-003-07
inline constexpr uint32_t kRaminPdbLimitLo = 0x0208U;

/// @brief `RAMFC` offset storing the low dword of the `USERD` base address.
/// @satisfies VICTORIOS-DRV-GK107GL-003-07
inline constexpr uint32_t kRamfcUserdLo = 0x0008U;

/// @brief `RAMFC` offset storing the low dword of the `GPFIFO` base address.
/// @satisfies VICTORIOS-DRV-GK107GL-003-07
inline constexpr uint32_t kRamfcGpBaseLo = 0x0048U;

/// @brief Eight-byte Kepler `PFIFO` runlist entry descriptor.
/// @satisfies VICTORIOS-DRV-GK107GL-003-07
struct KeplerRunlistEntry {
    /// @brief Channel identifier in bits `[11:0]` and timeslice in bits `[31:16]`.
    uint32_t word0 { 0U };
    /// @brief Reserved upper descriptor word.
    uint32_t word1 { 0U };
};

static_assert(sizeof(KeplerRunlistEntry) == 8U, "KeplerRunlistEntry must be 8 bytes");

/// @brief Disjoint `VRAM` and `GPU` address layout required to bind one `PFIFO` channel.
/// @satisfies VICTORIOS-DRV-GK107GL-003-07
struct KeplerChannelSetupSpec {
    /// @brief Zero-based `PFIFO` channel slot (`< kMaxPfifoChannels`).
    uint32_t channelId { 0U };
    /// @brief Zero-based `PFIFO` engine identifier (`< kMaxPfifoEngines`).
    uint8_t engineId { 0U };
    /// @brief Memory aperture backing `USERD` and `RAMIN`.
    KeplerMemTarget userdTarget { KeplerMemTarget::SysmemCoherent };
    /// @brief `4 kB`-aligned `VRAM` address of the `RAMIN` instance block.
    uint64_t raminVramPhys { 0ULL };
    /// @brief `4 kB`-aligned `VRAM` address of the `PDE` page-directory table.
    uint64_t pdbVramPhys { 0ULL };
    /// @brief `4 kB`-aligned `VRAM` address of small page table `0`.
    uint64_t ptVramPhys { 0ULL };
    /// @brief `512 B`-aligned 40-bit physical address of the channel `USERD` page.
    uint64_t userdPhys { 0ULL };
    /// @brief `128 B`-aligned 40-bit `GPU` virtual address of the `GPFIFO` ring.
    uint64_t gpfifoGpuVa { 0ULL };
    /// @brief `4 kB`-aligned `VRAM` address of the `PFIFO` runlist buffer.
    uint64_t runlistVramPhys { 0ULL };
};

/// @brief Encode one eight-byte Kepler `PFIFO` runlist entry.
/// @param channelId Zero-based channel slot (`< kMaxPfifoChannels`).
/// @param timeslice Sixteen-bit scheduling timeslice value.
/// @param outEntry Receives the encoded `KeplerRunlistEntry`.
/// @return True when `channelId` fits hardware bounds.
/// @satisfies VICTORIOS-DRV-GK107GL-003-08
inline bool encodeRunlistEntry(uint32_t channelId, uint16_t timeslice, KeplerRunlistEntry& outEntry) noexcept
{
    outEntry.word0 = 0U;
    outEntry.word1 = 0U;
    if (channelId >= kMaxPfifoChannels)
        return false;
    outEntry.word0 = (channelId & 0xFFFU) | (static_cast<uint32_t>(timeslice) << 16U);
    return true;
}

/// @brief Encode the `NV_PFIFO_CHAN_CTRL` bind word targeting a `RAMIN` instance block.
/// @param raminPhys `4 kB`-aligned 40-bit `RAMIN` physical base address.
/// @param target Memory aperture backing `RAMIN` (must not be `None`).
/// @param outWord0 Receives the encoded channel-control bind dword.
/// @return True when alignment, range, and target satisfy Kepler hardware rules.
/// @satisfies VICTORIOS-DRV-GK107GL-003-08
inline bool encodeChanCtrlWord0(uint64_t raminPhys, KeplerMemTarget target, uint32_t& outWord0) noexcept
{
    outWord0 = 0U;
    if ((target == KeplerMemTarget::None) || (raminPhys == 0ULL) || ((raminPhys & 0xFFFULL) != 0ULL)
        || ((raminPhys & ~kKeplerGpuVaMask) != 0ULL)) {
        return false;
    }
    const uint32_t targetBits = (target == KeplerMemTarget::Vram) ? 0U : static_cast<uint32_t>(target);
    outWord0                  = (1U << 31U) | (targetBits << 28U) | static_cast<uint32_t>(raminPhys >> 12U);
    return true;
}

/// @brief Check whether a 40-bit address is non-zero and satisfies `alignMask`.
/// @param addr Candidate physical or virtual address.
/// @param alignMask Power-of-two minus one alignment mask.
/// @return True when valid and aligned within 40 bits.
/// @satisfies VICTORIOS-DRV-GK107GL-003-08
inline bool isValidAligned40Bit(uint64_t addr, uint64_t alignMask) noexcept
{
    return (addr != 0ULL) && ((addr & alignMask) == 0ULL) && ((addr & ~kKeplerGpuVaMask) == 0ULL);
}

/// @brief Validate alignment, bounds, and pairwise disjointness of all `PFIFO` channel tables.
/// @param spec Candidate `KeplerChannelSetupSpec` descriptor.
/// @return True when every address, ID, and disjointness check passes.
/// @satisfies VICTORIOS-DRV-GK107GL-003-08
inline bool validateChannelSetupSpec(const KeplerChannelSetupSpec& spec) noexcept
{
    if ((spec.channelId >= kMaxPfifoChannels) || (spec.engineId >= kMaxPfifoEngines)
        || (spec.userdTarget == KeplerMemTarget::None)) {
        return false;
    }
    const uint64_t vramAddrs[4U] { spec.raminVramPhys, spec.pdbVramPhys, spec.ptVramPhys, spec.runlistVramPhys };
    for (size_t i = 0U; i < 4U; ++i) {
        if (!isValidAligned40Bit(vramAddrs[i], 0xFFFULL))
            return false;
        for (size_t j = i + 1U; j < 4U; ++j) {
            if (!rangesDisjoint(vramAddrs[i], kRaminSizeBytes, vramAddrs[j], kRaminSizeBytes))
                return false;
        }
    }
    return isValidAligned40Bit(spec.userdPhys, 0x1FFULL) && isValidAligned40Bit(spec.gpfifoGpuVa, 0x7FULL);
}

/// @brief Populate `RAMFC` and `PDB` fields inside a channel `RAMIN` block via `PRAMIN`.
/// @tparam Mmio 32-bit `MMIO` transport satisfying `MmioDevice`.
/// @param mmioBase Mapped virtual base address of `BAR0`.
/// @param spec Validated channel setup descriptor.
/// @return True when every `PRAMIN` dword write succeeded.
/// @satisfies VICTORIOS-DRV-GK107GL-003-08
template <victorios::hal::MmioDevice Mmio>
bool writeChannelRamin(uintptr_t mmioBase, const KeplerChannelSetupSpec& spec) noexcept
{
    const uint64_t base = spec.raminVramPhys;
    const uint32_t hiGp = static_cast<uint32_t>((spec.gpfifoGpuVa >> 32U) & 0xFFULL) | (4U << 16U);
    struct RaminWrite {
        uint32_t off;
        uint32_t val;
    };
    const RaminWrite writes[12U] {
        { kRamfcUserdLo, static_cast<uint32_t>(spec.userdPhys & 0xFFFFFFFFULL) },
        { kRamfcUserdLo + 4U, static_cast<uint32_t>((spec.userdPhys >> 32U) & 0xFFULL) },
        { 0x0040U, 0U }, // GP_GET
        { 0x0044U, 0U }, // GP_PUT
        { kRamfcGpBaseLo, static_cast<uint32_t>(spec.gpfifoGpuVa & 0xFFFFFFFFULL) },
        { kRamfcGpBaseLo + 4U, hiGp },
        { 0x008CU, 1U }, // HCE_CTRL
        { 0x009CU, 0x10U }, // TIMESLICE
        { kRaminPdbAddrLo, static_cast<uint32_t>(spec.pdbVramPhys & 0xFFFFFFFFULL) },
        { kRaminPdbAddrLo + 4U, static_cast<uint32_t>((spec.pdbVramPhys >> 32U) & 0xFFULL) },
        { kRaminPdbLimitLo, 0xFFFFFFFFU },
        { kRaminPdbLimitLo + 4U, 0x000000FFU },
    };
    for (size_t i = 0U; i < 12U; ++i) {
        if (!writePraminWindow<Mmio>(mmioBase, base + static_cast<uint64_t>(writes[i].off), writes[i].val))
            return false;
    }
    return true;
}

/// @brief Submit a `PFIFO` runlist buffer and wait for the pending bit to clear.
/// @tparam Mmio 32-bit `MMIO` transport satisfying `MmioDevice`.
/// @tparam PollLimit Maximum bounded iterations polling runlist commit completion.
/// @param mmioBase Mapped virtual base address of `BAR0`.
/// @param runlistVramPhys `4 kB`-aligned 40-bit `VRAM` address of the runlist buffer.
/// @param engineId Zero-based `PFIFO` engine identifier (`< kMaxPfifoEngines`).
/// @param entryCount Number of 8-byte runlist entries (`1..0xFFFF`).
/// @return `Gk107glStatus::Ok`, `InvalidArgument`, or `Timeout`.
/// @satisfies VICTORIOS-DRV-GK107GL-003-08
template <victorios::hal::MmioDevice Mmio, uint32_t PollLimit = kDefaultPollLimit>
Gk107glStatus submitPfifoRunlist(
    uintptr_t mmioBase, uint64_t runlistVramPhys, uint8_t engineId, uint32_t entryCount) noexcept
{
    if ((mmioBase == 0U) || (engineId >= kMaxPfifoEngines) || (entryCount == 0U) || (entryCount > 0xFFFFU))
        return Gk107glStatus::InvalidArgument;
    if ((runlistVramPhys == 0ULL) || ((runlistVramPhys & 0xFFFULL) != 0ULL)
        || ((runlistVramPhys & ~kKeplerGpuVaMask) != 0ULL)) {
        return Gk107glStatus::InvalidArgument;
    }
    Mmio::write32(mmioBase, kRegPfifoRunlistBase, static_cast<uint32_t>(runlistVramPhys >> 12U));
    Mmio::write32(mmioBase, kRegPfifoRunlist, (entryCount & 0xFFFFU) | (static_cast<uint32_t>(engineId) << 20U));
    const uint32_t engReg = kRegPfifoEngRunlistBase + (static_cast<uint32_t>(engineId) * 8U);
    for (uint32_t i = 0U; i < PollLimit; ++i) {
        if ((Mmio::read32(mmioBase, engReg) & kPfifoEngRunlistPendingBit) == 0U)
            return Gk107glStatus::Ok;
    }
    return Gk107glStatus::Timeout;
}

/// @brief Populate `PDE`, `RAMIN`/`RAMFC`, and runlist tables, bind `PFIFO`, and commit.
/// @tparam Mmio 32-bit `MMIO` transport satisfying `MmioDevice`.
/// @tparam PollLimit Maximum bounded polling iterations for `TLB` and runlist commits.
/// @param mmioBase Mapped virtual base address of `BAR0`.
/// @param spec Validated disjoint channel and table layout descriptor.
/// @return `Gk107glStatus::Ok`, `InvalidArgument`, or `Timeout`.
/// @satisfies VICTORIOS-DRV-GK107GL-003-08
template <victorios::hal::MmioDevice Mmio, uint32_t PollLimit = kDefaultPollLimit>
Gk107glStatus setupKeplerChannelAndRunlist(uintptr_t mmioBase, const KeplerChannelSetupSpec& spec) noexcept
{
    if ((mmioBase == 0U) || !validateChannelSetupSpec(spec))
        return Gk107glStatus::InvalidArgument;
    KeplerPde pde {};
    uint64_t pt0 = 0ULL;
    KeplerRunlistEntry rlEntry {};
    uint32_t chanWord0 = 0U;
    if (!encodeKeplerPde(spec.ptVramPhys, KeplerMemTarget::Vram, 0U, pde)
        || !encodeKeplerPte(spec.userdPhys & ~0xFFFULL, kPtePresent | kPteTargetSysmem, pt0)
        || !encodeRunlistEntry(spec.channelId, 0x0010U, rlEntry)
        || !encodeChanCtrlWord0(spec.raminVramPhys, KeplerMemTarget::Vram, chanWord0)) {
        return Gk107glStatus::InvalidArgument;
    }
    const uint32_t pdeWords[2U] { pde.word0, pde.word1 };
    const uint32_t pteWords[2U] { static_cast<uint32_t>(pt0 & 0xFFFFFFFFULL), static_cast<uint32_t>(pt0 >> 32U) };
    const uint32_t rlWords[2U] { rlEntry.word0, rlEntry.word1 };
    if (!writePraminDwords<Mmio>(mmioBase, spec.ptVramPhys, victorios::types::Span<const uint32_t>(pteWords, 2U))
        || !writePraminDwords<Mmio>(mmioBase, spec.pdbVramPhys, victorios::types::Span<const uint32_t>(pdeWords, 2U))
        || !writeChannelRamin<Mmio>(mmioBase, spec)
        || !writePraminDwords<Mmio>(
            mmioBase, spec.runlistVramPhys, victorios::types::Span<const uint32_t>(rlWords, 2U))) {
        return Gk107glStatus::InvalidArgument;
    }
    if (!invalidateMmuTlb<Mmio, PollLimit>(mmioBase, spec.pdbVramPhys))
        return Gk107glStatus::Timeout;
    const uint32_t chanReg = kRegPfifoChanCtrlBase + (spec.channelId * 8U);
    Mmio::write32(mmioBase, chanReg, chanWord0);
    Mmio::write32(mmioBase, chanReg + 4U, 0x00100400U);
    return submitPfifoRunlist<Mmio, PollLimit>(mmioBase, spec.runlistVramPhys, spec.engineId, 1U);
}

} // namespace gpu::nvidia::gk107gl
