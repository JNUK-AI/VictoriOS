#pragma once

#include "temeraire/Bounds.hpp"

#include <stddef.h>
#include <stdint.h>

namespace temeraire {

/// @brief Coarse damage tile edge length in pixels.
/// @satisfies TEM-002-03
inline constexpr uint32_t kTileSize { 64U };

/// @brief Maximum coarse tile columns across a `3840`-pixel canvas.
/// @satisfies TEM-002-03
inline constexpr uint32_t kMaxTileCols { 60U };

/// @brief Maximum coarse tile rows across a `2160`-pixel canvas.
/// @satisfies TEM-002-03
inline constexpr uint32_t kMaxTileRows { 34U };

/// @brief Total coarse tile flags in the `4K` damage bitmap.
/// @satisfies TEM-002-03
inline constexpr size_t kMaxTileCount { static_cast<size_t>(kMaxTileCols) * static_cast<size_t>(kMaxTileRows) };

/// @brief Maximum coalesced damage rectangles emitted per frame submission.
/// @satisfies TEM-002-03
inline constexpr size_t kMaxDamageRects { 32U };

/// @brief Tile-aligned axis-aligned rectangle in device pixels.
/// @satisfies TEM-002-03
struct TileRect final {
    /// @brief Left pixel coordinate (multiple of `64`).
    uint32_t x { 0U };
    /// @brief Top pixel coordinate (multiple of `64`).
    uint32_t y { 0U };
    /// @brief Width in pixels clamped to viewport edge.
    uint32_t width { 0U };
    /// @brief Height in pixels clamped to viewport edge.
    uint32_t height { 0U };
};

/// @brief Bounded batch of coalesced `64x64` damage rectangles.
/// @satisfies TEM-002-03
struct DamageBatch final {
    /// @brief Number of valid entries in `rects` (`<= 32`).
    size_t count { 0U };
    /// @brief Coalesced tile-aligned rectangles.
    TileRect rects[kMaxDamageRects] {};
};

/// @brief Tracks dirty `64x64` pixel tiles and coalesces them into at most `32` rectangles.
/// @satisfies TEM-002-03
class DamageTracker final {
public:
    /// @brief Construct a cleared damage tracker for default bounds.
    DamageTracker() noexcept = default;

    /// @brief Configure active viewport dimensions and clear all dirty flags.
    /// @param width Viewport width in pixels in `[1, 3840]`.
    /// @param height Viewport height in pixels in `[1, 2160]`.
    /// @return `Status::Ok` when valid, otherwise error leaving prior state intact.
    [[nodiscard]] Status reset(uint32_t width, uint32_t height) noexcept
    {
        if ((width == 0U) || (height == 0U) || (width > kMaxCanvasWidth) || (height > kMaxCanvasHeight)) {
            return Status::OutOfBounds;
        }
        m_width    = width;
        m_height   = height;
        m_tileCols = (width / kTileSize) + (((width % kTileSize) != 0U) ? 1U : 0U);
        m_tileRows = (height / kTileSize) + (((height % kTileSize) != 0U) ? 1U : 0U);
        clear();
        return Status::Ok;
    }

    /// @brief Clear every dirty tile flag.
    void clear() noexcept
    {
        const size_t activeCount { static_cast<size_t>(m_tileRows) * static_cast<size_t>(m_tileCols) };
        const size_t bound { (activeCount > kMaxTileCount) ? kMaxTileCount : activeCount };
        for (size_t i { 0U }; i < bound; ++i) {
            m_dirty[i] = 0U;
        }
    }

    /// @brief Mark one coarse tile coordinate `(tx, ty)` dirty.
    /// @param tx Tile column index.
    /// @param ty Tile row index.
    void markTileDirty(uint32_t tx, uint32_t ty) noexcept
    {
        if ((tx >= m_tileCols) || (ty >= m_tileRows)) {
            return;
        }
        m_dirty[(static_cast<size_t>(ty) * static_cast<size_t>(m_tileCols)) + static_cast<size_t>(tx)] = 1U;
    }

    /// @brief Mark every coarse tile intersecting `[x, x + w) x [y, y + h)` dirty.
    /// @param x Left pixel coordinate.
    /// @param y Top pixel coordinate.
    /// @param w Rectangle width in pixels.
    /// @param h Rectangle height in pixels.
    void markRectDirty(int32_t x, int32_t y, int32_t w, int32_t h) noexcept
    {
        if ((w <= 0) || (h <= 0) || (m_width == 0U) || (m_height == 0U)) {
            return;
        }
        const int64_t x0 { clampAxis(x, m_width) };
        const int64_t y0 { clampAxis(y, m_height) };
        const int64_t x1 { clampAxis(static_cast<int64_t>(x) + static_cast<int64_t>(w), m_width) };
        const int64_t y1 { clampAxis(static_cast<int64_t>(y) + static_cast<int64_t>(h), m_height) };
        if ((x1 <= x0) || (y1 <= y0)) {
            return;
        }
        const uint32_t tx0 { static_cast<uint32_t>(x0) / kTileSize };
        const uint32_t ty0 { static_cast<uint32_t>(y0) / kTileSize };
        const uint32_t tx1 { static_cast<uint32_t>(x1 - 1) / kTileSize };
        const uint32_t ty1 { static_cast<uint32_t>(y1 - 1) / kTileSize };
        for (uint32_t ty { ty0 }; ty <= ty1; ++ty) {
            for (uint32_t tx { tx0 }; tx <= tx1; ++tx) {
                markTileDirty(tx, ty);
            }
        }
    }

    /// @brief Query whether tile `(tx, ty)` is currently marked dirty.
    /// @param tx Tile column index.
    /// @param ty Tile row index.
    /// @return True when dirty.
    [[nodiscard]] bool isTileDirty(uint32_t tx, uint32_t ty) const noexcept
    {
        if ((tx >= m_tileCols) || (ty >= m_tileRows)) {
            return false;
        }
        return m_dirty[(static_cast<size_t>(ty) * static_cast<size_t>(m_tileCols)) + static_cast<size_t>(tx)] != 0U;
    }

    /// @brief Count currently dirty coarse tiles.
    /// @return Number of dirty `64x64` tiles.
    [[nodiscard]] uint32_t dirtyTileCount() const noexcept
    {
        uint32_t count { 0U };
        for (uint32_t ty { 0U }; ty < m_tileRows; ++ty) {
            for (uint32_t tx { 0U }; tx < m_tileCols; ++tx) {
                if (isTileDirty(tx, ty)) {
                    ++count;
                }
            }
        }
        return count;
    }

    /// @brief Coalesce all dirty tiles into at most `32` tile-aligned rectangles covering every dirty tile.
    /// @return Populated `DamageBatch` with `count <= 32`.
    [[nodiscard]] DamageBatch coalesce() const noexcept
    {
        DamageBatch batch {};
        uint32_t minTx { m_tileCols };
        uint32_t minTy { m_tileRows };
        uint32_t maxTx { 0U };
        uint32_t maxTy { 0U };
        bool overflowed { false };
        for (uint32_t ty { 0U }; ty < m_tileRows; ++ty) {
            const TileRect rowRect { buildRowRun(ty, minTx, minTy, maxTx, maxTy) };
            if (rowRect.width == 0U) {
                continue;
            }
            if (batch.count < kMaxDamageRects) {
                batch.rects[batch.count] = rowRect;
                ++batch.count;
            } else {
                overflowed = true;
            }
        }
        if (overflowed) {
            batch.count    = 1U;
            batch.rects[0] = makePixelRect(minTx, minTy, maxTx, maxTy);
        }
        return batch;
    }

    /// @brief Return active viewport width in pixels.
    /// @return Width in pixels.
    [[nodiscard]] uint32_t width() const noexcept
    {
        return m_width;
    }

    /// @brief Return active viewport height in pixels.
    /// @return Height in pixels.
    [[nodiscard]] uint32_t height() const noexcept
    {
        return m_height;
    }

    /// @brief Return coarse tile column count.
    /// @return Number of tile columns.
    [[nodiscard]] uint32_t tileCols() const noexcept
    {
        return m_tileCols;
    }

    /// @brief Return coarse tile row count.
    /// @return Number of tile rows.
    [[nodiscard]] uint32_t tileRows() const noexcept
    {
        return m_tileRows;
    }

private:
    /// @brief Clamp a signed coordinate into `[0, limit]`.
    /// @param value Coordinate value.
    /// @param limit Exclusive upper viewport bound.
    /// @return Clamped coordinate in `[0, limit]`.
    [[nodiscard]] static constexpr int64_t clampAxis(int64_t value, uint32_t limit) noexcept
    {
        if (value < 0) {
            return 0;
        }
        const int64_t hi { static_cast<int64_t>(limit) };
        return (value > hi) ? hi : value;
    }

    /// @brief Convert inclusive tile bounds into a clipped pixel rectangle.
    /// @param minTx First dirty tile column.
    /// @param minTy First dirty tile row.
    /// @param maxTx Last dirty tile column.
    /// @param maxTy Last dirty tile row.
    /// @return Clipped tile-aligned `TileRect`.
    [[nodiscard]] TileRect makePixelRect(uint32_t minTx, uint32_t minTy, uint32_t maxTx, uint32_t maxTy) const noexcept
    {
        const uint32_t x0 { minTx * kTileSize };
        const uint32_t y0 { minTy * kTileSize };
        const uint32_t spanX { maxTx - minTx };
        const uint32_t spanY { maxTy - minTy };
        const uint32_t x1Raw { (minTx + spanX + 1U) * kTileSize };
        const uint32_t y1Raw { (minTy + spanY + 1U) * kTileSize };
        const uint32_t x1 { (x1Raw > m_width) ? m_width : x1Raw };
        const uint32_t y1 { (y1Raw > m_height) ? m_height : y1Raw };
        return TileRect { x0, y0, x1 - x0, y1 - y0 };
    }

    /// @brief Build the tight dirty tile span for one row while updating global dirty bounds.
    /// @param ty Tile row index.
    /// @param minTx Global minimum dirty column accumulator.
    /// @param minTy Global minimum dirty row accumulator.
    /// @param maxTx Global maximum dirty column accumulator.
    /// @param maxTy Global maximum dirty row accumulator.
    /// @return Row bounding rectangle, or zero-width rectangle when clean.
    [[nodiscard]] TileRect buildRowRun(
        uint32_t ty, uint32_t& minTx, uint32_t& minTy, uint32_t& maxTx, uint32_t& maxTy) const noexcept
    {
        uint32_t rowMin { m_tileCols };
        uint32_t rowMax { 0U };
        bool found { false };
        for (uint32_t tx { 0U }; tx < m_tileCols; ++tx) {
            if (!isTileDirty(tx, ty)) {
                continue;
            }
            if (!found) {
                rowMin = tx;
                found  = true;
            }
            rowMax = tx;
        }
        if (!found) {
            return TileRect {};
        }
        if (rowMin < minTx) {
            minTx = rowMin;
        }
        if (rowMax > maxTx) {
            maxTx = rowMax;
        }
        if (ty < minTy) {
            minTy = ty;
        }
        if (ty > maxTy) {
            maxTy = ty;
        }
        return makePixelRect(rowMin, ty, rowMax, ty);
    }

    uint32_t m_width { 0U }; ///< Active width in pixels.
    uint32_t m_height { 0U }; ///< Active height in pixels.
    uint32_t m_tileCols { 0U }; ///< Active tile columns.
    uint32_t m_tileRows { 0U }; ///< Active tile rows.
    uint8_t m_dirty[kMaxTileCount] {}; ///< Flat row-major dirty tile bitmap.
};

} // namespace temeraire
