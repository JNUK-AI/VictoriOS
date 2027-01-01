#include "UefiTypes.hpp"
#include "victorios/boot/BootInfo.hpp"

#include <stdint.h>

/// @brief UEFI bootloader implementation namespace.
namespace uefi {
/// @brief UEFI Graphics Output Protocol (`GOP`) linear framebuffer discovery and fallback mode selection.
namespace detail {

/// @brief Translate a firmware `GOP` pixel format to `FramebufferPixelFormat`.
/// @param fmt Raw `UEFI` `GOP` pixel format enum.
/// @return Matching `RGBX32`/`BGRX32` format, or `None` when unsupported.
/// @satisfies VICTORIOS-VTY-001-03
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
/// @satisfies VICTORIOS-VTY-001-03
inline bool isPreferredGopMode(const EfiGraphicsOutputModeInformation* info, uint64_t infoSize) noexcept
{
    if ((info == nullptr) || (infoSize < sizeof(EfiGraphicsOutputModeInformation)))
        return false;
    const bool isLinear32 = (translateGopFormat(info->pixelFormat) != victorios::boot::FramebufferPixelFormat::None);
    return isLinear32 && (info->horizontalResolution == 1024U) && (info->verticalResolution == 768U);
}

/// @brief Return true when a `GOP` mode fits within the 64 MB linear 32-bit framebuffer ceiling.
/// @param info Queried mode descriptor pointer.
/// @param infoSize Byte size returned by `queryMode`.
/// @return True when the mode is a valid fallback candidate.
/// @satisfies VICTORIOS-VTY-001-03
inline bool isValidFallbackGopMode(const EfiGraphicsOutputModeInformation* info, uint64_t infoSize) noexcept
{
    if ((info == nullptr) || (infoSize < sizeof(EfiGraphicsOutputModeInformation))
        || (translateGopFormat(info->pixelFormat) == victorios::boot::FramebufferPixelFormat::None)) {
        return false;
    }
    if ((info->horizontalResolution < 640U) || (info->verticalResolution < 480U)
        || (info->pixelsPerScanLine < info->horizontalResolution)) {
        return false;
    }
    const uint64_t pixels = static_cast<uint64_t>(info->pixelsPerScanLine) * info->verticalResolution;
    return (pixels > 0ULL) && (pixels <= (victorios::boot::kMaxFramebufferBytes / 4ULL));
}

/// @brief Update the tracked fallback `GOP` mode candidate preferring up to 1080p.
/// @param info Queried mode descriptor pointer.
/// @param infoSize Byte size returned by `queryMode`.
/// @param idx Firmware mode index for `info`.
/// @param bestIdx In/out best fallback mode index.
/// @param bestArea In/out area of the selected fallback mode.
/// @satisfies VICTORIOS-VTY-001-03
inline void updateFallbackGopCandidate(const EfiGraphicsOutputModeInformation* info, uint64_t infoSize, uint32_t idx,
    uint32_t& bestIdx, uint64_t& bestArea) noexcept
{
    if (!isValidFallbackGopMode(info, infoSize))
        return;
    const uint64_t area      = static_cast<uint64_t>(info->horizontalResolution) * info->verticalResolution;
    const bool is1080pOrLess = (info->horizontalResolution <= 1920U) && (info->verticalResolution <= 1080U);
    if (bestIdx == UINT32_MAX) {
        bestIdx  = idx;
        bestArea = is1080pOrLess ? area : (area | (1ULL << 63U));
        return;
    }
    const bool bestWasHigh = (bestArea & (1ULL << 63U)) != 0ULL;
    const uint64_t rawBest = bestArea & ~(1ULL << 63U);
    if (is1080pOrLess && (bestWasHigh || (area > rawBest))) {
        bestIdx  = idx;
        bestArea = area;
    } else if (!is1080pOrLess && bestWasHigh && (area < rawBest)) {
        bestIdx  = idx;
        bestArea = area | (1ULL << 63U);
    } else {
        // Retain current best fallback candidate.
    }
}

/// @brief Prefer a `1024x768` linear 32-bit `GOP` mode, or best bounded fallback.
/// @param gop Active `EFI_GRAPHICS_OUTPUT_PROTOCOL` pointer.
/// @satisfies VICTORIOS-VTY-001-03
inline void selectPreferredGopMode(EfiGraphicsOutputProtocol* gop) noexcept
{
    if ((gop == nullptr) || (gop->mode == nullptr) || (gop->queryMode == nullptr) || (gop->setMode == nullptr))
        return;
    const uint32_t maxModes = gop->mode->maxMode < 256U ? gop->mode->maxMode : 256U;
    uint32_t bestIdx        = UINT32_MAX;
    uint64_t bestArea       = 0ULL;
    for (uint32_t idx = 0U; idx < maxModes; ++idx) {
        uint64_t infoSize                      = 0ULL;
        EfiGraphicsOutputModeInformation* info = nullptr;
        if ((gop->queryMode(gop, idx, &infoSize, &info) & kEfiErrorMask) != 0ULL)
            continue;
        if (isPreferredGopMode(info, infoSize)) {
            bestIdx = idx;
            break;
        }
        updateFallbackGopCandidate(info, infoSize, idx, bestIdx, bestArea);
    }
    if ((bestIdx != UINT32_MAX) && (gop->mode->mode != bestIdx))
        (void)gop->setMode(gop, bestIdx);
}

/// @brief Clamp an oversized firmware `GOP` aperture down to the page-aligned active size.
/// @param info Active mode descriptor pointer.
/// @param fbSize Raw `frameBufferSize` reported by firmware.
/// @return Clamped byte span when active geometry fits the 64 MB ceiling.
/// @satisfies VICTORIOS-VTY-001-03
inline uint64_t clampGopFramebufferSize(const EfiGraphicsOutputModeInformation* info, uint64_t fbSize) noexcept
{
    const uint64_t pixels = static_cast<uint64_t>(info->pixelsPerScanLine) * info->verticalResolution;
    if ((fbSize <= victorios::boot::kMaxFramebufferBytes) || (pixels == 0ULL)
        || (pixels > (victorios::boot::kMaxFramebufferBytes / 4ULL))) {
        return fbSize;
    }
    const uint64_t aligned = ((pixels * 4ULL) + 4095ULL) & ~4095ULL;
    return ((aligned <= victorios::boot::kMaxFramebufferBytes) && (fbSize >= aligned)) ? aligned : fbSize;
}

/// @brief Discover and validate the active `UEFI` `GOP` linear framebuffer before exiting Boot Services.
/// @param bs Active `UEFI` Boot Services table.
/// @param outFb Output descriptor receiving validated framebuffer geometry, or zeroed on fallback.
/// @satisfies VICTORIOS-VTY-001-03
void discoverGopFramebuffer(EfiBootServices* bs, victorios::boot::FramebufferInfo& outFb) noexcept
{
    outFb = victorios::boot::FramebufferInfo {};
    if ((bs == nullptr) || (bs->hdr.headerSize < 328U) || (bs->locateProtocol == nullptr))
        return;
    void* gopRaw = nullptr;
    if (((bs->locateProtocol(&kGraphicsOutputProtocolGuid, nullptr, &gopRaw) & kEfiErrorMask) != 0ULL)
        || (gopRaw == nullptr)) {
        return;
    }
    EfiGraphicsOutputProtocol* const gop = static_cast<EfiGraphicsOutputProtocol*>(gopRaw);
    selectPreferredGopMode(gop);
    if ((gop->mode == nullptr) || (gop->mode->info == nullptr)
        || (gop->mode->sizeOfInfo < sizeof(EfiGraphicsOutputModeInformation))) {
        return;
    }
    const EfiGraphicsOutputModeInformation* const info = gop->mode->info;
    const victorios::boot::FramebufferInfo cand {
        .physicalBase      = gop->mode->frameBufferBase,
        .sizeBytes         = clampGopFramebufferSize(info, gop->mode->frameBufferSize),
        .width             = info->horizontalResolution,
        .height            = info->verticalResolution,
        .pixelsPerScanLine = info->pixelsPerScanLine,
        .pixelFormat       = translateGopFormat(info->pixelFormat),
    };
    if (cand.isValid() && cand.isPresent())
        outFb = cand;
}

} // namespace detail
} // namespace uefi
