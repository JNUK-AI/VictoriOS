#pragma once

#include "temeraire/Bounds.hpp"
#include "temeraire/Colour.hpp"
#include "temeraire/Math.hpp"
#include "temeraire/RenderTarget.hpp"

#include <stddef.h>
#include <stdint.h>

namespace temeraire {

/// @brief Maximum triangles emitted when clipping one triangle against six frustum planes.
/// @satisfies TEM-005-02
inline constexpr size_t kMaxClippedTriangles { 8U };

/// @brief Fine micro-tile raster bin edge length in pixels.
/// @satisfies TEM-005-03
inline constexpr uint32_t kFineBinSize { 16U };

/// @brief Maximum triangles queued per coarse or fine tile bin list.
/// @satisfies TEM-005-03
inline constexpr size_t kMaxBinnedTriangles { 256U };

/// @brief Immutable triangle corner attributes matching `Orion` `Vertex` semantics.
/// @satisfies TEM-005-01
struct Vertex3D final {
    /// @brief Object-space corner position in metres.
    Vec3 position {};
    /// @brief Object-space surface normal before normal-matrix transform.
    Vec3 normal { 0.0F, 1.0F, 0.0F };
    /// @brief Linear `RGB` tint multiplier in `[0, 1]`.
    Vec3 tint { 1.0F, 1.0F, 1.0F };
    /// @brief Blend factor from shaded (`0`) to unlit (`1`).
    float unlit { 0.0F };
    /// @brief Interpolated surface opacity in `[0, 1]`.
    float opacity { 1.0F };
    /// @brief Repeating texture coordinates in tiles.
    Vec2 uv {};
    /// @brief One-based detail material layer index, or zero for none.
    uint32_t detailLayer { 0U };
    /// @brief Point-light retroreflection gain in `[0, 1]`.
    float retroreflection { 0.0F };
    /// @brief Switched lamp emission blend in `[0, 1]`.
    float switched { 0.0F };
};

/// @brief Non-owning immutable triangle list view.
/// @satisfies TEM-005-01
struct MeshView3D final {
    /// @brief Pointer to contiguous `Vertex3D` triples.
    const Vertex3D* vertices { nullptr };
    /// @brief Vertex count (must be a positive multiple of three).
    size_t vertexCount { 0U };
};

/// @brief Winding-order face culling mode applied to projected 3D triangles.
/// @satisfies TEM-005-01
enum class CullMode : uint8_t {
    None = 0U, ///< Rasterise both front-facing and back-facing triangles.
    Back, ///< Discard back-facing triangles relative to Y-down screen space.
    Front, ///< Discard front-facing triangles relative to Y-down screen space.
};

/// @brief One submitted object instance with transform, identity, and coverage band.
/// @satisfies TEM-005-01
struct DrawSubmission3D final {
    /// @brief Stable picking identifier (`0` disables picking).
    uint32_t entityId { 0U };
    /// @brief Object-to-world transformation matrix.
    Mat4 model { Mat4::identity() };
    /// @brief Shared immutable triangle mesh view.
    MeshView3D mesh {};
    /// @brief Half-open pixel coverage acceptance interval `[min, max]`.
    Vec2 coverageBand { 0.0F, 1.0F };
    /// @brief Triangle face-culling mode (defaults to back-face culling).
    CullMode cullMode { CullMode::Back };
};

/// @brief Clip-space triangle corner carrying interpolated shading attributes.
/// @satisfies TEM-005-02
struct ClipVertex3D final {
    /// @brief Homogeneous clip-space position `(x, y, z, w)`.
    Vec4 clip {};
    /// @brief World-space normal.
    Vec3 normal { 0.0F, 1.0F, 0.0F };
    /// @brief World-space position in metres.
    Vec3 worldPos {};
    /// @brief Linear `RGB` tint.
    Vec3 tint { 1.0F, 1.0F, 1.0F };
    /// @brief Interpolated unlit factor.
    float unlit { 0.0F };
    /// @brief Interpolated opacity factor.
    float opacity { 1.0F };
    /// @brief Texture coordinates.
    Vec2 uv {};
    /// @brief One-based material detail layer.
    uint32_t detailLayer { 0U };
    /// @brief Retroreflection factor.
    float retroreflection { 0.0F };
    /// @brief Switched lamp emission factor.
    float switched { 0.0F };
};

/// @brief Stack-allocated fan of at most eight frustum-clipped triangles.
/// @satisfies TEM-005-02
struct ClippedTriangleFan final {
    /// @brief Active clipped triangle count in `[0, 8]`.
    size_t count { 0U };
    /// @brief Three vertices per emitted triangle (`count * 3`).
    ClipVertex3D vertices[kMaxClippedTriangles * 3U] {};
};

/// @brief Projected screen-space triangle ready for tile binning and rasterisation.
/// @satisfies TEM-005-03
struct ScreenTriangle3D final {
    /// @brief Picking entity ID.
    uint32_t entityId { 0U };
    /// @brief Screen-space corners `(x, y)` in device pixels.
    Vec2 screenPos[3] {};
    /// @brief Reversed-Z `NDC` depth in `[0, 1]` at each corner.
    float ndcDepth[3] {};
    /// @brief Reciprocal clip `W` at each corner for perspective interpolation.
    float invW[3] {};
    /// @brief Source clip vertices carrying world and material attributes.
    ClipVertex3D attrs[3] {};
    /// @brief Half-open coverage acceptance interval.
    Vec2 coverageBand { 0.0F, 1.0F };
    /// @brief Bounding box minimum pixel X.
    int32_t minX { 0 };
    /// @brief Bounding box minimum pixel Y.
    int32_t minY { 0 };
    /// @brief Bounding box maximum pixel X.
    int32_t maxX { 0 };
    /// @brief Bounding box maximum pixel Y.
    int32_t maxY { 0 };
};

/// @brief Bounded list of triangle indices overlapping one coarse or fine tile.
/// @satisfies TEM-005-03
struct TileBinList final {
    /// @brief Active triangle index count.
    size_t count { 0U };
    /// @brief Deterministic ordered triangle indices.
    uint32_t indices[kMaxBinnedTriangles] {};
};

/// @brief Perspective-interpolated fragment attributes passed to a typed shading callback.
/// @satisfies TEM-005-04
struct FragmentInput3D final {
    /// @brief Pixel column coordinate.
    int32_t pixelX { 0 };
    /// @brief Pixel row coordinate.
    int32_t pixelY { 0 };
    /// @brief Interpolated reversed-Z depth in `[0, 1]`.
    float depth { 0.0F };
    /// @brief Interpolated world-space position.
    Vec3 worldPos {};
    /// @brief Interpolated normalised world-space normal.
    Vec3 normal { 0.0F, 1.0F, 0.0F };
    /// @brief Interpolated tint colour.
    Vec3 tint { 1.0F, 1.0F, 1.0F };
    /// @brief Interpolated unlit blend.
    float unlit { 0.0F };
    /// @brief Interpolated opacity.
    float opacity { 1.0F };
    /// @brief Interpolated texture coordinates.
    Vec2 uv {};
    /// @brief Detail material layer index.
    uint32_t detailLayer { 0U };
    /// @brief Retroreflection factor.
    float retroreflection { 0.0F };
    /// @brief Switched emission factor.
    float switched { 0.0F };
};

/// @brief Typed `C++23` fragment shader callback pointer (zero runtime shader compilation).
/// @satisfies TEM-005-04
using FragmentShaderFn = LinearRgba (*)(const FragmentInput3D& input, const void* userData) noexcept;

/// @brief Return whether every floating-point attribute of a `Vertex3D` is finite.
/// @param vertex Source vertex to inspect.
/// @return True when position, normal, tint, UVs, unlit, opacity, retroreflection, and switched are finite.
/// @satisfies TEM-005-01
[[nodiscard]] inline bool isFiniteVertex3D(const Vertex3D& vertex) noexcept
{
    return isFiniteVec3(vertex.position) && isFiniteVec3(vertex.normal) && isFiniteVec3(vertex.tint)
        && (__builtin_isfinite(vertex.unlit) != 0) && (__builtin_isfinite(vertex.opacity) != 0)
        && (__builtin_isfinite(vertex.uv.x) != 0) && (__builtin_isfinite(vertex.uv.y) != 0)
        && (__builtin_isfinite(vertex.retroreflection) != 0) && (__builtin_isfinite(vertex.switched) != 0);
}

/// @brief Validate mesh vertex multiplicity, attribute finiteness, and invertibility of upper `3x3` transform.
/// @param submission Draw submission to check.
/// @param outNormalMat Output matrix receiving inverse-transpose upper `3x3` normal matrix.
/// @return `Status::Ok` when valid, otherwise `Status::InvalidArgument`.
/// @satisfies TEM-005-01
[[nodiscard]] inline Status validateMeshAndTransform(
    const DrawSubmission3D& submission, Mat4* outNormalMat = nullptr) noexcept
{
    if ((submission.mesh.vertices == nullptr) || (submission.mesh.vertexCount == 0U)
        || ((submission.mesh.vertexCount % 3U) != 0U) || (!isFiniteMat4(submission.model))) {
        return Status::InvalidArgument;
    }
    for (size_t i { 0U }; i < submission.mesh.vertexCount; ++i) {
        if (!isFiniteVertex3D(submission.mesh.vertices[i])) {
            return Status::InvalidArgument;
        }
    }
    const float* m { submission.model.m };
    const float c00 { (m[5] * m[10]) - (m[9] * m[6]) };
    const float c10 { (m[8] * m[6]) - (m[4] * m[10]) };
    const float c20 { (m[4] * m[9]) - (m[8] * m[5]) };
    const float det { (m[0] * c00) + (m[1] * c10) + (m[2] * c20) };
    if ((!(__builtin_isfinite(det) != 0)) || (__builtin_fabsf(det) <= 1.0e-8F)) {
        return Status::InvalidArgument;
    }
    if (outNormalMat != nullptr) {
        const float invDet { 1.0F / det };
        Mat4 nm { Mat4::identity() };
        nm.m[0]  = c00 * invDet;
        nm.m[1]  = c10 * invDet;
        nm.m[2]  = c20 * invDet;
        nm.m[4]  = ((m[9] * m[2]) - (m[1] * m[10])) * invDet;
        nm.m[5]  = ((m[0] * m[10]) - (m[8] * m[2])) * invDet;
        nm.m[6]  = ((m[8] * m[1]) - (m[0] * m[9])) * invDet;
        nm.m[8]  = ((m[1] * m[6]) - (m[5] * m[2])) * invDet;
        nm.m[9]  = ((m[4] * m[2]) - (m[0] * m[6])) * invDet;
        nm.m[10] = ((m[0] * m[5]) - (m[4] * m[1])) * invDet;

        *outNormalMat = nm;
    }
    return Status::Ok;
}

/// @brief Clip one triangle in homogeneous clip space against all six reversed-Z frustum planes.
/// @param v0 First clip-space vertex.
/// @param v1 Second clip-space vertex.
/// @param v2 Third clip-space vertex.
/// @param outFan Destination receiving at most eight clipped triangles.
/// @return `Status::Ok` on success, otherwise `Status::OutOfBounds`.
/// @satisfies TEM-005-02
[[nodiscard]] Status clipTriangleToFrustum(
    const ClipVertex3D& v0, const ClipVertex3D& v1, const ClipVertex3D& v2, ClippedTriangleFan& outFan) noexcept;

/// @brief Collect screen-space triangles overlapping one tile rectangle deterministically.
/// @param triangles Input array of projected triangles.
/// @param triangleCount Number of triangles in `triangles`.
/// @param tileRect Axis-aligned tile bounds in device pixels.
/// @param outList Output index bin list.
/// @return `Status::Ok` when all fit, or `Status::OutOfBounds` when capped.
/// @satisfies TEM-005-03
[[nodiscard]] Status binTrianglesToTile(
    const ScreenTriangle3D* triangles, size_t triangleCount, const TileRect& tileRect, TileBinList& outList) noexcept;

/// @brief Rasterise one screen triangle inside a `16x16` micro-tile with `MSAA` and reversed depth.
/// @param tri Projected triangle.
/// @param binOrigin Micro-tile top-left pixel coordinates `(x, y)`.
/// @param target Bound render target.
/// @param shader Typed fragment shader callback (or `nullptr` for vertex tint).
/// @param userData Opaque shader parameter struct pointer.
/// @satisfies TEM-005-04
void rasteriseTriangleInBin16x16(const ScreenTriangle3D& tri, const TileRect& binOrigin, RenderTarget& target,
    FragmentShaderFn shader, const void* userData) noexcept;

/// @brief Rasterise one translucent screen triangle blending premultiplied linear over destination without depth
/// writes.
/// @param tri Projected translucent triangle.
/// @param binOrigin Micro-tile top-left pixel coordinates `(x, y)`.
/// @param target Bound render target.
/// @param shader Typed fragment shader callback (or `nullptr` for vertex tint).
/// @param userData Opaque shader parameter struct pointer.
/// @satisfies TEM-005-04
void rasteriseTranslucentTriangleInBin16x16(const ScreenTriangle3D& tri, const TileRect& binOrigin,
    RenderTarget& target, FragmentShaderFn shader, const void* userData) noexcept;

/// @brief Parameters for rasterising one triangle into a tile-local or full-frame `MSAA` bin.
/// @satisfies TEM-005-04
struct TileBinRasterPass final {
    /// @brief Micro-tile rectangle in device pixels.
    TileRect binOrigin {};
    /// @brief Enclosing coarse tile origin when targeting a `bindTileScratch` buffer.
    TileRect coarseTileOrigin {};
    /// @brief Optional per-sample pick-depth buffer.
    float* pickDepth { nullptr };
    /// @brief Typed fragment shader callback (or `nullptr` for premultiplied vertex tint).
    FragmentShaderFn shader { nullptr };
    /// @brief Opaque shader parameter struct pointer.
    const void* userData { nullptr };
    /// @brief True for translucent back-to-front blending without depth writes.
    bool translucent { false };
    /// @brief True when `pickDepth` is indexed relative to `coarseTileOrigin`.
    bool pickDepthTileLocal { false };
};

/// @brief Rasterise one screen triangle into a fine bin with centroid shading and optional pick-depth tracking.
/// @param tri Projected triangle.
/// @param target Bound render target.
/// @param pass Tile bin bounds, pick-depth pointer, shader callback, and blend mode.
/// @satisfies TEM-005-04
void rasteriseTriangleInTileBin(
    const ScreenTriangle3D& tri, RenderTarget& target, const TileBinRasterPass& pass) noexcept;

} // namespace temeraire
