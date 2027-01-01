#pragma once

#include "gpu/nvidia/gk107gl/Gk107glTypes.hpp"
#include "victorios/hal/FramebufferConsole.hpp"
#include "victorios/hal/LocalApic.hpp"

#include <stdint.h>

namespace gpu::nvidia::gk107gl {

/// @brief `PDISP` head 0 update lock register offset (`BAR0`).
/// @satisfies VICTORIOS-DRV-GK107GL-004-01
inline constexpr uint32_t kRegPdispHead0Lock = 0x610200U;

/// @brief `PDISP` head 0 primary surface address low register offset (`BAR0`).
/// @satisfies VICTORIOS-DRV-GK107GL-004-01
inline constexpr uint32_t kRegPdispHead0SurfLow = 0x610400U;

/// @brief `PDISP` head 0 primary surface address high register offset (`BAR0`).
/// @satisfies VICTORIOS-DRV-GK107GL-004-01
inline constexpr uint32_t kRegPdispHead0SurfHigh = 0x610404U;

/// @brief `PDISP` head 0 primary surface pitch register offset (`BAR0`).
/// @satisfies VICTORIOS-DRV-GK107GL-004-01
inline constexpr uint32_t kRegPdispHead0Pitch = 0x610408U;

/// @brief `PDISP` head 0 primary surface dimensions register offset (`BAR0`).
/// @satisfies VICTORIOS-DRV-GK107GL-004-01
inline constexpr uint32_t kRegPdispHead0Size = 0x61040CU;

/// @brief `PDISP` head 0 primary surface pixel format register offset (`BAR0`).
/// @satisfies VICTORIOS-DRV-GK107GL-004-01
inline constexpr uint32_t kRegPdispHead0Format = 0x610410U;

/// @brief Validated `PDISP` head 0 primary scanout configuration.
/// @satisfies VICTORIOS-DRV-GK107GL-004-01
struct DisplayModeConfig {
    /// @brief Visible horizontal width in pixels.
    uint32_t width { 0U };
    /// @brief Visible vertical height in pixels.
    uint32_t height { 0U };
    /// @brief Scan line pitch in 32-bit pixels (must be 64-pixel aligned).
    uint32_t pitchPixels { 0U };
    /// @brief Surface byte offset inside `BAR1` `VRAM`.
    uint64_t vramSurfaceOffset { 0ULL };
    /// @brief Linear framebuffer channel byte ordering.
    victorios::hal::PixelOrder order { victorios::hal::PixelOrder::Bgrx32 };
};

/// @brief Validate `PDISP` head 0 primary surface geometry, alignment, and `VRAM` bounds.
/// @param mode Candidate display mode configuration.
/// @param vramApertureBytes Total mapped `VRAM` aperture size (`BAR1`).
/// @param reservedEnd Optional leading `VRAM` byte boundary reserved for rings/channels.
/// @return True when geometry fits inside both `VRAM` and `kMaxFbPixels`.
/// @satisfies VICTORIOS-DRV-GK107GL-004-02
inline bool validateDisplayMode(
    const DisplayModeConfig& mode, uint64_t vramApertureBytes, uint64_t reservedEnd = 0ULL) noexcept
{
    if ((mode.width == 0U) || (mode.height == 0U) || (mode.width > 16384U) || (mode.height > 16384U)
        || (mode.pitchPixels < mode.width)) {
        return false;
    }
    if ((mode.pitchPixels & 63U) != 0U)
        return false;
    if (mode.vramSurfaceOffset < reservedEnd)
        return false;
    const uint64_t pixels = static_cast<uint64_t>(mode.pitchPixels) * static_cast<uint64_t>(mode.height);
    if ((pixels == 0ULL) || (pixels > victorios::hal::kMaxFbPixels))
        return false;
    const uint64_t bytes = pixels * 4ULL;
    if ((mode.vramSurfaceOffset >= vramApertureBytes) || (bytes > (vramApertureBytes - mode.vramSurfaceOffset)))
        return false;
    return true;
}

/// @brief Programme `PDISP` head 0 primary scanout registers while holding update lock.
/// @tparam Mmio 32-bit `MMIO` transport satisfying `MmioDevice`.
/// @param mmioBase Mapped virtual base address of `BAR0`.
/// @param mode Validated display mode configuration.
/// @param vramApertureBytes Total mapped `VRAM` aperture size (`BAR1`).
/// @return True when validation passes and registers are updated.
/// @satisfies VICTORIOS-DRV-GK107GL-004-02
template <victorios::hal::MmioDevice Mmio>
bool programPdispHead0Surface(uintptr_t mmioBase, const DisplayModeConfig& mode, uint64_t vramApertureBytes) noexcept
{
    if ((mmioBase == 0U) || !validateDisplayMode(mode, vramApertureBytes))
        return false;
    Mmio::write32(mmioBase, kRegPdispHead0Lock, 1U);
    Mmio::write32(mmioBase, kRegPdispHead0Format, 0x000000CFU);
    Mmio::write32(mmioBase, kRegPdispHead0SurfLow, static_cast<uint32_t>(mode.vramSurfaceOffset & 0xFFFFFFFFULL));
    Mmio::write32(mmioBase, kRegPdispHead0SurfHigh, static_cast<uint32_t>(mode.vramSurfaceOffset >> 32U));
    Mmio::write32(mmioBase, kRegPdispHead0Pitch, mode.pitchPixels);
    Mmio::write32(mmioBase, kRegPdispHead0Size, (mode.height << 16U) | mode.width);
    Mmio::write32(mmioBase, kRegPdispHead0Lock, 0U);
    return true;
}

/// @brief Export a validated `PDISP` surface to a VictoriOS `/dev/fb0` descriptor.
/// @param mappedVramBase Virtual base pointer of mapped `BAR1` `VRAM`.
/// @param mode Validated display mode configuration.
/// @param vramApertureBytes Total mapped `VRAM` aperture size (`BAR1`).
/// @param outSurface Receives the populated `FramebufferSurface`.
/// @return True when validation succeeds and `outSurface` is populated.
/// @satisfies VICTORIOS-DRV-GK107GL-004-02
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

} // namespace gpu::nvidia::gk107gl
