#pragma once

#include "gpu/amd/ellesmere/EllesmereTypes.hpp"
#include "victorios/hal/FramebufferConsole.hpp"
#include "victorios/hal/LocalApic.hpp"

#include <stdint.h>

namespace gpu::amd::ellesmere {

/// @brief `DCE` 11.2 primary graphics enable register byte offset (`BAR5`).
/// @satisfies VICTORIOS-DRV-ELLESMERE-004-01
inline constexpr uint32_t kRegDceGrphEnable = 0x6800U;

/// @brief `DCE` 11.2 primary surface control register byte offset (`BAR5`).
/// @satisfies VICTORIOS-DRV-ELLESMERE-004-01
inline constexpr uint32_t kRegDceFormat = 0x6804U;

/// @brief `DCE` 11.2 primary surface channel swap control register offset (`BAR5`).
/// @satisfies VICTORIOS-DRV-ELLESMERE-004-01
inline constexpr uint32_t kRegDceSwapCntl = 0x680CU;

/// @brief `DCE` 11.2 primary surface address low register byte offset (`BAR5`).
/// @satisfies VICTORIOS-DRV-ELLESMERE-004-01
inline constexpr uint32_t kRegDceSurfLow = 0x6810U;

/// @brief `DCE` 11.2 primary surface pitch register byte offset (`BAR5`).
/// @satisfies VICTORIOS-DRV-ELLESMERE-004-01
inline constexpr uint32_t kRegDcePitch = 0x6818U;

/// @brief `DCE` 11.2 primary surface address high register byte offset (`BAR5`).
/// @satisfies VICTORIOS-DRV-ELLESMERE-004-01
inline constexpr uint32_t kRegDceSurfHigh = 0x681CU;

/// @brief `DCE` 11.2 primary surface horizontal end register byte offset (`BAR5`).
/// @satisfies VICTORIOS-DRV-ELLESMERE-004-01
inline constexpr uint32_t kRegDceXEnd = 0x6834U;

/// @brief `DCE` 11.2 primary surface vertical end register byte offset (`BAR5`).
/// @satisfies VICTORIOS-DRV-ELLESMERE-004-01
inline constexpr uint32_t kRegDceYEnd = 0x6838U;

/// @brief `DCE` 11.2 primary surface update lock and pending register (`BAR5`).
/// @satisfies VICTORIOS-DRV-ELLESMERE-004-01
inline constexpr uint32_t kRegDceGrphUpdate = 0x6844U;

/// @brief `GMC` 8.1 `MC_VM_FB_LOCATION` register byte offset (`BAR5`).
/// @satisfies VICTORIOS-DRV-ELLESMERE-004-03
inline constexpr uint32_t kRegMcVmFbLocation = 0x2024U;

/// @brief `DCE` 11.2 primary surface horizontal offset register byte offset (`BAR5`).
/// @satisfies VICTORIOS-DRV-ELLESMERE-004-03
inline constexpr uint32_t kRegDceSurfaceOffsetX = 0x6824U;

/// @brief `DCE` 11.2 primary surface vertical offset register byte offset (`BAR5`).
/// @satisfies VICTORIOS-DRV-ELLESMERE-004-03
inline constexpr uint32_t kRegDceSurfaceOffsetY = 0x6828U;

/// @brief `DCE` 11.2 primary surface horizontal start register byte offset (`BAR5`).
/// @satisfies VICTORIOS-DRV-ELLESMERE-004-03
inline constexpr uint32_t kRegDceXStart = 0x682CU;

/// @brief `DCE` 11.2 primary surface vertical start register byte offset (`BAR5`).
/// @satisfies VICTORIOS-DRV-ELLESMERE-004-03
inline constexpr uint32_t kRegDceYStart = 0x6830U;

/// @brief `DCE` 11.2 `CRTC0` control register byte offset (`BAR5`).
/// @satisfies VICTORIOS-DRV-ELLESMERE-004-03
inline constexpr uint32_t kRegCrtcControl = 0x6E70U;

/// @brief `DCE` 11.2 `CRTC0` status register byte offset (`BAR5`).
/// @satisfies VICTORIOS-DRV-ELLESMERE-004-03
inline constexpr uint32_t kRegCrtcStatus = 0x6E8CU;

/// @brief `DCE` 11.2 `CRTC0` master update lock register byte offset (`BAR5`).
/// @satisfies VICTORIOS-DRV-ELLESMERE-004-03
inline constexpr uint32_t kRegDceMasterLock = 0x6EF4U;

/// @brief `DCE` 11.2 `HPD` 1 interrupt status register byte offset (`BAR5`).
/// @satisfies VICTORIOS-DRV-ELLESMERE-004-03
inline constexpr uint32_t kRegDcHpdIntStatus = 0x7918U;

/// @brief Maximum number of `CRTC` display pipes on Polaris `DCE` 11.2.
/// @satisfies VICTORIOS-DRV-ELLESMERE-004-03
inline constexpr uint8_t kDceMaxPipes = 6U;

/// @brief Validated `DCE` 11.2 primary scanout configuration.
/// @satisfies VICTORIOS-DRV-ELLESMERE-004-01
struct DisplayModeConfig {
    /// @brief Visible horizontal width in pixels.
    uint32_t width { 0U };
    /// @brief Visible vertical height in pixels.
    uint32_t height { 0U };
    /// @brief Scan line pitch in 32-bit pixels (must be 64-pixel aligned).
    uint32_t pitchPixels { 0U };
    /// @brief Surface byte offset inside `BAR0` `VRAM` (must be 256-byte aligned).
    uint64_t vramSurfaceOffset { 0ULL };
    /// @brief Linear framebuffer channel byte ordering.
    victorios::hal::PixelOrder order { victorios::hal::PixelOrder::Bgrx32 };
    /// @brief Target `DCE` 11.2 display pipe index `[0..5]`.
    uint8_t pipe { 0U };
};

/// @brief Read-only hardware scanout state captured from one `DCE` 11.2 display pipe.
/// @satisfies VICTORIOS-DRV-ELLESMERE-004-04
struct Dce11ScanoutState {
    /// @brief Inspected `DCE` 11.2 display pipe index `[0..5]`.
    uint8_t pipe { 0U };
    /// @brief True when `CRTC_MASTER_EN` is set for this pipe.
    bool crtcEnabled { false };
    /// @brief True when `GRPH_ENABLE` is set for this pipe.
    bool grphEnabled { false };
    /// @brief True when vertical blanking is active.
    bool vblankActive { false };
    /// @brief True when `HPD` 1 sense reports a connected sink.
    bool hpdSense { false };
    /// @brief Base memory-controller address decoded from `MC_VM_FB_LOCATION`.
    uint64_t mcFbBase { 0ULL };
    /// @brief Active 40-bit primary surface memory-controller address.
    uint64_t surfaceMcAddr { 0ULL };
    /// @brief Offset of the active primary surface inside `BAR0` `VRAM`.
    uint64_t vramSurfaceOffset { 0ULL };
    /// @brief Active horizontal span derived from `GRPH_X_END - GRPH_X_START`.
    uint32_t width { 0U };
    /// @brief Active vertical span derived from `GRPH_Y_END - GRPH_Y_START`.
    uint32_t height { 0U };
    /// @brief Scan line pitch in 32-bit pixels.
    uint32_t pitchPixels { 0U };
    /// @brief Raw value read from `GRPH_CONTROL`.
    uint32_t grphControl { 0U };
};

/// @brief Return the `BAR5` byte offset delta for a Polaris `DCE` 11.2 pipe index.
/// @param pipe Zero-based display pipe index `[0..5]`.
/// @return Byte offset added to pipe-0 registers, or `0xFFFFFFFFU` when invalid.
/// @satisfies VICTORIOS-DRV-ELLESMERE-004-04
constexpr uint32_t dce11PipeByteOffset(uint8_t pipe) noexcept
{
    constexpr uint32_t kOffsets[kDceMaxPipes] { 0x0000U, 0x0800U, 0x1000U, 0x9800U, 0xA000U, 0xA800U };
    return (pipe < kDceMaxPipes) ? kOffsets[pipe] : 0xFFFFFFFFU;
}

/// @brief Read the `GPU` memory-controller framebuffer base from `MC_VM_FB_LOCATION`.
/// @tparam Mmio 32-bit `MMIO` transport satisfying `MmioDevice`.
/// @param mmioBase Mapped virtual base address of `BAR5`.
/// @return Shifted 40-bit `VRAM` base address in memory-controller space.
/// @satisfies VICTORIOS-DRV-ELLESMERE-004-04
template <victorios::hal::MmioDevice Mmio> uint64_t readMcFbBase(uintptr_t mmioBase) noexcept
{
    const uint32_t reg = Mmio::read32(mmioBase, kRegMcVmFbLocation);
    return static_cast<uint64_t>(reg & 0xFFFFU) << 24U;
}

/// @brief Validate `DCE` 11.2 primary surface geometry, alignment, pipe, and `VRAM` bounds.
/// @param mode Candidate display mode configuration.
/// @param vramApertureBytes Total mapped `VRAM` aperture size.
/// @param reservedEnd Optional leading `VRAM` byte boundary reserved for rings/fences.
/// @return True when geometry fits inside hardware limits, `VRAM`, and `kMaxFbPixels`.
/// @satisfies VICTORIOS-DRV-ELLESMERE-004-02
inline bool validateDisplayMode(
    const DisplayModeConfig& mode, uint64_t vramApertureBytes, uint64_t reservedEnd = 0ULL) noexcept
{
    if ((mode.pipe >= kDceMaxPipes) || (mode.width == 0U) || (mode.height == 0U) || (mode.pitchPixels < mode.width))
        return false;
    const uint32_t maxDim = mode.width | mode.height | mode.pitchPixels;
    const uint32_t misaln = (mode.pitchPixels & 63U) | static_cast<uint32_t>(mode.vramSurfaceOffset & 0xFFULL);
    if ((maxDim > 0x3FFFU) || (misaln != 0U))
        return false;
    if (mode.vramSurfaceOffset < reservedEnd)
        return false;
    const uint64_t pixels = static_cast<uint64_t>(mode.pitchPixels) * static_cast<uint64_t>(mode.height);
    if (pixels > victorios::hal::kMaxFbPixels)
        return false;
    const uint64_t bytes = pixels * 4ULL;
    return (mode.vramSurfaceOffset < vramApertureBytes) && (bytes <= (vramApertureBytes - mode.vramSurfaceOffset));
}

/// @brief Programme `DCE` 11.2 primary scanout registers while holding update locks.
/// @tparam Mmio 32-bit `MMIO` transport satisfying `MmioDevice`.
/// @param mmioBase Mapped virtual base address of `BAR5`.
/// @param mode Validated display mode configuration.
/// @param vramApertureBytes Total mapped `VRAM` aperture size.
/// @return True when validation passes and registers are updated.
/// @satisfies VICTORIOS-DRV-ELLESMERE-004-02
template <victorios::hal::MmioDevice Mmio>
bool programDce11PrimarySurface(uintptr_t mmioBase, const DisplayModeConfig& mode, uint64_t vramApertureBytes) noexcept
{
    if ((mmioBase == 0U) || !validateDisplayMode(mode, vramApertureBytes))
        return false;
    const uint32_t pipeOff = dce11PipeByteOffset(mode.pipe);
    const uint64_t mcBase  = readMcFbBase<Mmio>(mmioBase);
    if (mode.vramSurfaceOffset > (UINT64_MAX - mcBase))
        return false;
    const uint64_t gpuMcAddr = mcBase + mode.vramSurfaceOffset;
    if ((gpuMcAddr >> 40U) != 0ULL)
        return false;
    Mmio::write32(mmioBase, kRegDceMasterLock + pipeOff, 1U);
    Mmio::write32(mmioBase, kRegDceGrphUpdate + pipeOff, 1U << 16U);
    Mmio::write32(mmioBase, kRegDceFormat + pipeOff, 0x00000002U);
    Mmio::write32(
        mmioBase, kRegDceSwapCntl + pipeOff, (mode.order == victorios::hal::PixelOrder::Rgbx32) ? 0x00000008U : 0U);
    Mmio::write32(mmioBase, kRegDceSurfHigh + pipeOff, static_cast<uint32_t>((gpuMcAddr >> 32U) & 0xFFU));
    Mmio::write32(mmioBase, kRegDceSurfLow + pipeOff, static_cast<uint32_t>(gpuMcAddr & 0xFFFFFF00ULL));
    Mmio::write32(mmioBase, kRegDcePitch + pipeOff, mode.pitchPixels);
    Mmio::write32(mmioBase, kRegDceSurfaceOffsetX + pipeOff, 0U);
    Mmio::write32(mmioBase, kRegDceSurfaceOffsetY + pipeOff, 0U);
    Mmio::write32(mmioBase, kRegDceXStart + pipeOff, 0U);
    Mmio::write32(mmioBase, kRegDceYStart + pipeOff, 0U);
    Mmio::write32(mmioBase, kRegDceXEnd + pipeOff, mode.width);
    Mmio::write32(mmioBase, kRegDceYEnd + pipeOff, mode.height);
    Mmio::write32(mmioBase, kRegDceGrphEnable + pipeOff, 1U);
    Mmio::write32(mmioBase, kRegDceGrphUpdate + pipeOff, 0U);
    Mmio::write32(mmioBase, kRegDceMasterLock + pipeOff, 0U);
    return true;
}

/// @brief Read scanout state from one `DCE` 11.2 display pipe without modifying hardware.
/// @tparam Mmio 32-bit `MMIO` transport satisfying `MmioDevice`.
/// @param mmioBase Mapped virtual base address of `BAR5`.
/// @param pipe Zero-based display pipe index `[0..5]`.
/// @param vramApertureBytes Total mapped `VRAM` aperture size.
/// @param outState Receives the decoded pipe snapshot.
/// @return True when arguments are valid and registers are read.
/// @satisfies VICTORIOS-DRV-ELLESMERE-004-04
template <victorios::hal::MmioDevice Mmio>
bool readDce11PipeState(
    uintptr_t mmioBase, uint8_t pipe, uint64_t vramApertureBytes, Dce11ScanoutState& outState) noexcept
{
    outState = Dce11ScanoutState {};
    if ((mmioBase == 0U) || (pipe >= kDceMaxPipes))
        return false;
    const uint32_t pipeOff = dce11PipeByteOffset(pipe);
    const uint64_t mcBase  = readMcFbBase<Mmio>(mmioBase);
    const uint32_t surfHi  = Mmio::read32(mmioBase, kRegDceSurfHigh + pipeOff) & 0xFFU;
    const uint32_t surfLo  = Mmio::read32(mmioBase, kRegDceSurfLow + pipeOff) & 0xFFFFFF00U;
    const uint64_t mcAddr  = (static_cast<uint64_t>(surfHi) << 32U) | static_cast<uint64_t>(surfLo);
    const uint32_t xStart  = Mmio::read32(mmioBase, kRegDceXStart + pipeOff) & 0x3FFFU;
    const uint32_t yStart  = Mmio::read32(mmioBase, kRegDceYStart + pipeOff) & 0x3FFFU;
    const uint32_t xEnd    = Mmio::read32(mmioBase, kRegDceXEnd + pipeOff) & 0x3FFFU;
    const uint32_t yEnd    = Mmio::read32(mmioBase, kRegDceYEnd + pipeOff) & 0x3FFFU;

    outState.pipe          = pipe;
    outState.crtcEnabled   = (Mmio::read32(mmioBase, kRegCrtcControl + pipeOff) & 1U) != 0U;
    outState.grphEnabled   = (Mmio::read32(mmioBase, kRegDceGrphEnable + pipeOff) & 1U) != 0U;
    outState.vblankActive  = (Mmio::read32(mmioBase, kRegCrtcStatus + pipeOff) & 1U) != 0U;
    outState.hpdSense      = (Mmio::read32(mmioBase, kRegDcHpdIntStatus) & (1U << 16U)) != 0U;
    outState.mcFbBase      = mcBase;
    outState.surfaceMcAddr = mcAddr;
    if ((mcAddr >= mcBase) && ((mcAddr - mcBase) < vramApertureBytes))
        outState.vramSurfaceOffset = mcAddr - mcBase;
    outState.width       = (xEnd > xStart) ? (xEnd - xStart) : 0U;
    outState.height      = (yEnd > yStart) ? (yEnd - yStart) : 0U;
    outState.pitchPixels = Mmio::read32(mmioBase, kRegDcePitch + pipeOff) & 0x3FFFU;
    outState.grphControl = Mmio::read32(mmioBase, kRegDceFormat + pipeOff);
    return true;
}

/// @brief Scan pipes `0..5` read-only and return the first active `DCE` 11.2 display pipe.
/// @tparam Mmio 32-bit `MMIO` transport satisfying `MmioDevice`.
/// @param mmioBase Mapped virtual base address of `BAR5`.
/// @param vramApertureBytes Total mapped `VRAM` aperture size.
/// @param outState Receives the active pipe snapshot when found.
/// @return True when an enabled `CRTC` pipe is discovered.
/// @satisfies VICTORIOS-DRV-ELLESMERE-004-04
template <victorios::hal::MmioDevice Mmio>
bool probeActiveDce11Pipe(uintptr_t mmioBase, uint64_t vramApertureBytes, Dce11ScanoutState& outState) noexcept
{
    outState = Dce11ScanoutState {};
    if (mmioBase == 0U)
        return false;
    bool haveCrtcOnly = false;
    Dce11ScanoutState fallback {};
    for (uint8_t pipe = 0U; pipe < kDceMaxPipes; ++pipe) {
        Dce11ScanoutState cand {};
        if (!readDce11PipeState<Mmio>(mmioBase, pipe, vramApertureBytes, cand))
            continue;
        if (cand.crtcEnabled && cand.grphEnabled) {
            outState = cand;
            return true;
        }
        if (cand.crtcEnabled && !haveCrtcOnly) {
            fallback     = cand;
            haveCrtcOnly = true;
        }
    }
    if (haveCrtcOnly)
        outState = fallback;
    return haveCrtcOnly;
}

/// @brief Flip the primary surface address on one `DCE` 11.2 pipe with bounded completion polling.
/// @tparam Mmio 32-bit `MMIO` transport satisfying `MmioDevice`.
/// @tparam PollLimit Maximum bounded iterations waiting for pending update clear.
/// @param mmioBase Mapped virtual base address of `BAR5`.
/// @param pipe Zero-based display pipe index `[0..5]`.
/// @param vramSurfaceOffset 256-byte aligned surface offset inside `BAR0` `VRAM`.
/// @param vramApertureBytes Total mapped `VRAM` aperture size.
/// @return True when the flip latched within `PollLimit` iterations.
/// @satisfies VICTORIOS-DRV-ELLESMERE-004-04
template <victorios::hal::MmioDevice Mmio, uint32_t PollLimit = kDefaultPollLimit>
bool flipDce11PrimarySurface(
    uintptr_t mmioBase, uint8_t pipe, uint64_t vramSurfaceOffset, uint64_t vramApertureBytes) noexcept
{
    if ((mmioBase == 0U) || (pipe >= kDceMaxPipes) || ((vramSurfaceOffset & 0xFFULL) != 0ULL)
        || (vramSurfaceOffset >= vramApertureBytes)) {
        return false;
    }
    const uint32_t pipeOff = dce11PipeByteOffset(pipe);
    const uint64_t mcBase  = readMcFbBase<Mmio>(mmioBase);
    if (vramSurfaceOffset > (UINT64_MAX - mcBase))
        return false;
    const uint64_t gpuMcAddr = mcBase + vramSurfaceOffset;
    if ((gpuMcAddr >> 40U) != 0ULL)
        return false;
    Mmio::write32(mmioBase, kRegDceGrphUpdate + pipeOff, 1U << 16U);
    Mmio::write32(mmioBase, kRegDceSurfHigh + pipeOff, static_cast<uint32_t>((gpuMcAddr >> 32U) & 0xFFU));
    Mmio::write32(mmioBase, kRegDceSurfLow + pipeOff, static_cast<uint32_t>(gpuMcAddr & 0xFFFFFF00ULL));
    Mmio::write32(mmioBase, kRegDceGrphUpdate + pipeOff, 0U);
    for (uint32_t i = 0U; i < PollLimit; ++i) {
        if ((Mmio::read32(mmioBase, kRegDceGrphUpdate + pipeOff) & 1U) == 0U)
            return true;
    }
    return false;
}

/// @brief Export a validated `DCE` 11.2 surface to a VictoriOS `/dev/fb0` descriptor.
/// @param mappedVramBase Virtual base pointer of mapped `BAR0` `VRAM`.
/// @param mode Validated display mode configuration.
/// @param vramApertureBytes Total mapped `VRAM` aperture size.
/// @param outSurface Receives the populated `FramebufferSurface`.
/// @return True when validation succeeds and `outSurface` is populated.
/// @satisfies VICTORIOS-DRV-ELLESMERE-004-02
// misra-cpp23-exempt: MISRA-M23-020 (constexpr-cpp23) - exports mutable framebuffer pixel pointer
inline bool exportFramebufferSurface(uint8_t* mappedVramBase, const DisplayModeConfig& mode, uint64_t vramApertureBytes,
    victorios::hal::FramebufferSurface& outSurface) noexcept
{
    outSurface = victorios::hal::FramebufferSurface {};
    if ((mappedVramBase == nullptr) || !validateDisplayMode(mode, vramApertureBytes))
        return false;
    outSurface.pixels      = static_cast<uint32_t*>(static_cast<void*>(mappedVramBase + mode.vramSurfaceOffset));
    outSurface.width       = mode.width;
    outSurface.height      = mode.height;
    outSurface.pitchPixels = mode.pitchPixels;
    outSurface.order       = mode.order;
    return true;
}

} // namespace gpu::amd::ellesmere
