#pragma once

#include "temeraire/Colour.hpp"
#include "temeraire/Math.hpp"

#include <math.h>
#include <stddef.h>
#include <stdint.h>

namespace temeraire {

/// @brief Maximum gradient colour stops supported by one brush.
/// @satisfies TEM-004-02
inline constexpr size_t kMaxGradientStops { 8U };

/// @brief Brush fill paint kinds.
/// @satisfies TEM-004-02
enum class BrushKind : uint8_t {
    Solid = 0U, ///< Uniform premultiplied linear colour.
    LinearGradient, ///< Multi-stop gradient projected along `p0 -> p1`.
    RadialGradient, ///< Multi-stop circular gradient centred at `p0` with radius `radius`.
};

/// @brief One ordered gradient stop in premultiplied linear light.
/// @satisfies TEM-004-02
struct GradientStop final {
    /// @brief Normalised stop offset in `[0, 1]`.
    float offset { 0.0F };
    /// @brief Premultiplied linear `RGBA` colour at this stop.
    LinearRgba colour {};
};

/// @brief Brush definition describing solid or multi-stop gradient paint.
/// @satisfies TEM-004-02
struct Brush2D final {
    /// @brief Brush paint kind.
    BrushKind kind { BrushKind::Solid };
    /// @brief Solid colour used for `BrushKind::Solid`.
    LinearRgba solid { 1.0F, 1.0F, 1.0F, 1.0F };
    /// @brief Start point for linear gradient or centre for radial gradient.
    Vec2 p0 {};
    /// @brief End point for linear gradient.
    Vec2 p1 { 1.0F, 0.0F };
    /// @brief Positive radius for radial gradient.
    float radius { 1.0F };
    /// @brief Active gradient stop count in `[0, 8]`.
    size_t stopCount { 0U };
    /// @brief Ordered gradient stop array.
    GradientStop stops[kMaxGradientStops] {};
};

/// @brief Interpolate ordered gradient stops at parameter `t` in `[0, 1]`.
/// @param brush Brush containing gradient stops.
/// @param t Gradient position in `[0, 1]`.
/// @return Premultiplied linear `RGBA` sample.
/// @satisfies TEM-004-02
[[nodiscard]] inline LinearRgba sampleGradientStops(const Brush2D& brush, float t) noexcept
{
    if (brush.stopCount == 0U) {
        return brush.solid;
    }
    const float u { clampLinearUnit(t) };
    if ((brush.stopCount == 1U) || (u <= brush.stops[0].offset)) {
        return brush.stops[0].colour;
    }
    const size_t safeCount { (brush.stopCount > kMaxGradientStops) ? kMaxGradientStops : brush.stopCount };
    for (size_t i { 1U }; i < safeCount; ++i) {
        const GradientStop& prev { brush.stops[i - 1U] };
        const GradientStop& cur { brush.stops[i] };
        if (u <= cur.offset) {
            const float span { cur.offset - prev.offset };
            const float f { (span <= 1.0e-6F) ? 1.0F : clampLinearUnit((u - prev.offset) / span) };
            const float inv { 1.0F - f };
            return LinearRgba {
                (prev.colour.r * inv) + (cur.colour.r * f),
                (prev.colour.g * inv) + (cur.colour.g * f),
                (prev.colour.b * inv) + (cur.colour.b * f),
                (prev.colour.a * inv) + (cur.colour.a * f),
            };
        }
    }
    return brush.stops[safeCount - 1U].colour;
}

/// @brief Evaluate premultiplied linear brush colour at pixel coordinates `(x, y)`.
/// @param brush Brush definition.
/// @param x Device pixel centre X coordinate.
/// @param y Device pixel centre Y coordinate.
/// @return Premultiplied linear `RGBA` colour.
/// @satisfies TEM-004-02
[[nodiscard]] inline LinearRgba evaluateBrush2D(const Brush2D& brush, float x, float y) noexcept
{
    if (brush.kind == BrushKind::Solid) {
        return brush.solid;
    }
    if (brush.kind == BrushKind::LinearGradient) {
        const float dx { brush.p1.x - brush.p0.x };
        const float dy { brush.p1.y - brush.p0.y };
        const float lenSq { (dx * dx) + (dy * dy) };
        if (lenSq <= 1.0e-6F) {
            return sampleGradientStops(brush, 0.0F);
        }
        const float t { (((x - brush.p0.x) * dx) + ((y - brush.p0.y) * dy)) / lenSq };
        return sampleGradientStops(brush, t);
    }
    const float dx { x - brush.p0.x };
    const float dy { y - brush.p0.y };
    const float dist { __builtin_sqrtf((dx * dx) + (dy * dy)) };
    const float t { (brush.radius <= 1.0e-6F) ? 1.0F : (dist / brush.radius) };
    return sampleGradientStops(brush, t);
}

} // namespace temeraire
