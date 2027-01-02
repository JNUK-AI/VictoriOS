#include "temeraire/Mesh3D.hpp"

#include <stddef.h>
#include <stdint.h>

namespace temeraire {

/// @brief Check whether a screen triangle bounding box overlaps a tile rectangle.
/// @param tri Projected triangle.
/// @param rect Tile rectangle in device pixels.
/// @return True when overlapping.
/// @satisfies TEM-005-03
static bool screenTriOverlapsRect(const ScreenTriangle3D& tri, const TileRect& rect) noexcept
{
    const int32_t rx0 { static_cast<int32_t>(rect.x) };
    const int32_t ry0 { static_cast<int32_t>(rect.y) };
    const int32_t rx1 { rx0 + static_cast<int32_t>(rect.width) };
    const int32_t ry1 { ry0 + static_cast<int32_t>(rect.height) };
    return (tri.maxX >= rx0) && (tri.minX < rx1) && (tri.maxY >= ry0) && (tri.minY < ry1);
}
/// @brief Implement `binTrianglesToTile`.

Status binTrianglesToTile(
    const ScreenTriangle3D* triangles, size_t triangleCount, const TileRect& tileRect, TileBinList& outList) noexcept
{
    outList.count = 0U;
    if ((triangles == nullptr) || (tileRect.width == 0U) || (tileRect.height == 0U)) {
        return Status::InvalidArgument;
    }
    for (size_t i { 0U }; i < triangleCount; ++i) {
        if (!screenTriOverlapsRect(triangles[i], tileRect)) {
            continue;
        }
        if (outList.count >= kMaxBinnedTriangles) {
            return Status::OutOfBounds;
        }
        outList.indices[outList.count] = static_cast<uint32_t>(i);
        ++outList.count;
    }
    return Status::Ok;
}

} // namespace temeraire
