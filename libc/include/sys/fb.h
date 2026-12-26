#ifndef VICTORIOS_SYS_FB_H
#define VICTORIOS_SYS_FB_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/// @brief Pixel format indicating no active linear framebuffer.
/// @satisfies VICTORIOS-CORE-003-03
#define FB_FMT_NONE 0U

/// @brief Pixel format representing 32-bit `RGBX` (`R` in lowest byte).
/// @satisfies VICTORIOS-CORE-003-03
#define FB_FMT_RGBX32 1U

/// @brief Pixel format representing 32-bit `BGRX` (`B` in lowest byte).
/// @satisfies VICTORIOS-CORE-003-03
#define FB_FMT_BGRX32 2U

/// @brief Framebuffer ownership mode assigning display output to `VT100` text rendering.
/// @satisfies VICTORIOS-CORE-003-03
#define FB_MODE_TEXT 0U

/// @brief Framebuffer ownership mode assigning exclusive scanout to a graphics client.
/// @satisfies VICTORIOS-CORE-003-03
#define FB_MODE_GRAPHICS 1U

/// @brief Control code querying `struct fb_info` geometry from `/dev/fb0`.
/// @satisfies VICTORIOS-CORE-003-03
#define FBIOGET_INFO 0x80204601UL

/// @brief Control code switching `/dev/fb0` between `FB_MODE_TEXT` and `FB_MODE_GRAPHICS`.
/// @satisfies VICTORIOS-CORE-003-03
#define FBIOSET_MODE 0x40044602UL

/// @brief Linear framebuffer geometry and pixel format returned by `FBIOGET_INFO`.
/// @satisfies VICTORIOS-CORE-003-03
struct fb_info {
    /// @brief Visible horizontal resolution in pixels.
    uint32_t width;
    /// @brief Visible vertical resolution in pixels.
    uint32_t height;
    /// @brief Distance between adjacent scanlines in bytes.
    uint32_t pitch;
    /// @brief Colour depth in bits per pixel (`32` for linear `UEFI` `GOP` modes).
    uint32_t bpp;
    /// @brief Pixel channel ordering (`FB_FMT_NONE`, `FB_FMT_RGBX32`, or `FB_FMT_BGRX32`).
    uint32_t pixel_format;
    /// @brief Reserved alignment padding kept zero.
    uint32_t reserved;
    /// @brief Total framebuffer aperture size in bytes (`<= 32 MB`).
    uint64_t size_bytes;
};

#ifdef __cplusplus
}
#endif

#endif
