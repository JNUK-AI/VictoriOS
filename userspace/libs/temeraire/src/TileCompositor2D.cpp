#include "temeraire/CommandList2D.hpp"

#include <stddef.h>
#include <stdint.h>

namespace temeraire {

/// @brief Dirty-tile clearing, micro-tile compositing, and `MSAA` synchronisation helper.
/// @satisfies TEM-004-04
class TileCompositor final {
public:
    /// @brief Clear, replay overlapping commands, and sync `MSAA` colour for one dirty `64x64` tile.
    /// @param list Immutable command list.
    /// @param target Bound render target.
    /// @param tx Coarse tile column.
    /// @param ty Coarse tile row.
    /// @param background Clear colour applied before replaying commands.
    static void compositeDirtyTile64(const CommandList2D& list, RenderTarget& target, uint32_t tx, uint32_t ty,
        const LinearRgba& background) noexcept
    {
        const int32_t x0 { static_cast<int32_t>(tx * kTileSize) };
        const int32_t y0 { static_cast<int32_t>(ty * kTileSize) };
        const uint32_t ux0 { tx * kTileSize };
        const uint32_t uy0 { ty * kTileSize };
        const uint32_t ux1 { ((ux0 + kTileSize) > target.width()) ? target.width() : (ux0 + kTileSize) };
        const uint32_t uy1 { ((uy0 + kTileSize) > target.height()) ? target.height() : (uy0 + kTileSize) };
        const TileRect dirtyRect { ux0, uy0, ux1 - ux0, uy1 - uy0 };
        clearTileResolved(target, dirtyRect, background);
        const size_t cmdCount { list.commandCount() };
        for (size_t c { 0U }; c < cmdCount; ++c) {
            const DrawCommand2D& cmd { list.commands()[c] };
            if (!commandOverlapsTile(cmd, x0, y0, static_cast<int32_t>(kTileSize))) {
                continue;
            }
            for (int32_t my { 0 }; my < 64; my += 16) {
                for (int32_t mx { 0 }; mx < 64; mx += 16) {
                    if (commandOverlapsTile(cmd, x0 + mx, y0 + my, 16)) {
                        compositeMicroTile16(cmd, target, x0 + mx, y0 + my);
                    }
                }
            }
        }
        syncTileToMsaa(target, ux0, uy0, ux1, uy1);
    }

private:
    /// @brief Test whether a draw command bounding box overlaps a tile rectangle.
    /// @param cmd Recorded fill command.
    /// @param x0 Tile left coordinate.
    /// @param y0 Tile top coordinate.
    /// @param size Tile edge size in pixels.
    /// @return True when overlapping.
    [[nodiscard]] static bool commandOverlapsTile(
        const DrawCommand2D& cmd, int32_t x0, int32_t y0, int32_t size) noexcept
    {
        return (cmd.maxX > x0) && (cmd.minX < (x0 + size)) && (cmd.maxY > y0) && (cmd.minY < (y0 + size));
    }

    /// @brief Clear resolved colour inside `rect` to `background`.
    /// @param target Bound render target.
    /// @param rect Tile rectangle bounds.
    /// @param background Clear colour.
    static void clearTileResolved(RenderTarget& target, const TileRect& rect, const LinearRgba& background) noexcept
    {
        LinearRgba* dst { target.arena().resolvedColour };
        const size_t stride { static_cast<size_t>(target.width()) };
        for (uint32_t py { rect.y }; py < (rect.y + rect.height); ++py) {
            const size_t rowBase { static_cast<size_t>(py) * stride };
            for (uint32_t px { rect.x }; px < (rect.x + rect.width); ++px) {
                dst[rowBase + static_cast<size_t>(px)] = background;
            }
        }
    }

    /// @brief Composite one `16x16` micro-tile into `target`'s resolved colour buffer.
    /// @param cmd Draw command overlapping this micro-tile.
    /// @param target Bound render target.
    /// @param mx0 Micro-tile left coordinate.
    /// @param my0 Micro-tile top coordinate.
    static void compositeMicroTile16(const DrawCommand2D& cmd, RenderTarget& target, int32_t mx0, int32_t my0) noexcept
    {
        float coverage[256] {};
        rasteriseTile16x16Coverage(cmd, mx0, my0, coverage);
        const int32_t w { static_cast<int32_t>(target.width()) };
        const int32_t h { static_cast<int32_t>(target.height()) };
        for (int32_t ry { 0 }; ry < 16; ++ry) {
            const int32_t py { my0 + ry };
            if ((py < 0) || (py >= h)) {
                continue;
            }
            const size_t rowBase { static_cast<size_t>(py) * static_cast<size_t>(target.width()) };
            for (int32_t rx { 0 }; rx < 16; ++rx) {
                const int32_t px { mx0 + rx };
                if ((px < 0) || (px >= w)) {
                    continue;
                }
                const float cov { coverage[static_cast<size_t>((ry * 16) + rx)] };
                if (cov <= 1.0e-4F) {
                    continue;
                }
                LinearRgba src { evaluateBrush2D(
                    cmd.brush, static_cast<float>(px) + 0.5F, static_cast<float>(py) + 0.5F) };
                src.r *= cov;
                src.g *= cov;
                src.b *= cov;
                src.a *= cov;
                const size_t idx { rowBase + static_cast<size_t>(px) };
                target.arena().resolvedColour[idx] = blendLinearOver(src, target.arena().resolvedColour[idx]);
            }
        }
    }

    /// @brief Mirror resolved colour into full-frame `MSAA` samples so `resolve()` preserves 2D output.
    /// @param target Bound render target.
    /// @param ux0 Inclusive left column.
    /// @param uy0 Inclusive top row.
    /// @param ux1 Exclusive right column.
    /// @param uy1 Exclusive bottom row.
    static void syncTileToMsaa(RenderTarget& target, uint32_t ux0, uint32_t uy0, uint32_t ux1, uint32_t uy1) noexcept
    {
        if (target.isTileScratch()) {
            return;
        }
        const uint32_t samples { target.samples() };
        const size_t stride { static_cast<size_t>(target.width()) };
        const LinearRgba* resolved { target.arena().resolvedColour };
        LinearRgba* msaa { target.arena().msaaColour };
        for (uint32_t py { uy0 }; py < uy1; ++py) {
            const size_t rowBase { static_cast<size_t>(py) * stride };
            for (uint32_t px { ux0 }; px < ux1; ++px) {
                const size_t pIdx { rowBase + static_cast<size_t>(px) };
                const LinearRgba col { resolved[pIdx] };
                const size_t base { pIdx * static_cast<size_t>(samples) };
                for (uint32_t s { 0U }; s < samples; ++s) {
                    msaa[base + static_cast<size_t>(s)] = col;
                }
            }
        }
    }
};

/// @brief Implement `renderCommandList2D` using `target.clearColour()`.
Status renderCommandList2D(const CommandList2D& list, RenderTarget& target, const DamageTracker& damage) noexcept
{
    return renderCommandList2D(list, target, damage, target.clearColour());
}

/// @brief Implement `renderCommandList2D` with an explicit dirty-tile clear colour.
Status renderCommandList2D(
    const CommandList2D& list, RenderTarget& target, const DamageTracker& damage, const LinearRgba& background) noexcept
{
    if (!target.isBound()) {
        return Status::InvalidState;
    }
    if ((damage.width() != target.width()) || (damage.height() != target.height())) {
        return Status::InvalidArgument;
    }
    for (uint32_t ty { 0U }; ty < damage.tileRows(); ++ty) {
        for (uint32_t tx { 0U }; tx < damage.tileCols(); ++tx) {
            if (!damage.isTileDirty(tx, ty)) {
                continue;
            }
            TileCompositor::compositeDirtyTile64(list, target, tx, ty, background);
        }
    }
    target.markResolvedValid();
    return Status::Ok;
}

} // namespace temeraire
