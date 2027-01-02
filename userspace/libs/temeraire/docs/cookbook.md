# Cookbook — `userspace/libs/temeraire/`

These two minimal `C++23` recipes demonstrate exact caller-owned buffer setup, validation, rendering, and frame commits.

## 1. 2D Segmented Surface and Atomic `DreadnoughtBridge` Commit

Allocate backing memory outside `Temeraire`, replay only dirty `64x64` tiles, blit to the surface, and build an atomic commit.

```cpp
#include "temeraire/CommandList2D.hpp"
#include "temeraire/DreadnoughtBridge.hpp"

temeraire::Status renderAndCommit2D(temeraire::RenderTarget& target, uint8_t* segBytes,
    uint32_t segSize, uint64_t sequence, temeraire::FrameCommit2D& outCommit) noexcept
{
    temeraire::Path2D rect {};
    if (rect.addRect(0.0F, 0.0F, 80.0F, 80.0F) != temeraire::Status::Ok) {
        return temeraire::Status::InvalidArgument;
    }
    temeraire::Brush2D brush {};
    brush.kind  = temeraire::BrushKind::Solid;
    brush.solid = { 0.2F, 0.6F, 1.0F, 1.0F };

    temeraire::CommandList2D list {};
    if (list.recordFill(rect, brush, temeraire::FillRule::NonZero) != temeraire::Status::Ok) {
        return temeraire::Status::OutOfBounds;
    }
    temeraire::DamageTracker damage {};
    if (damage.reset(target.width(), target.height()) != temeraire::Status::Ok) {
        return temeraire::Status::OutOfBounds;
    }
    damage.markTileDirty(0U, 0U);
    if (temeraire::renderCommandList2D(list, target, damage) != temeraire::Status::Ok) {
        return temeraire::Status::InvalidState;
    }

    temeraire::MultiRegionSurface surface {};
    surface.width        = target.width();
    surface.height       = target.height();
    surface.format       = temeraire::PixelFormat::Rgba16Float; // 8 B/px HDR stride.
    surface.pitchBytes   = surface.width * temeraire::bytesPerPixel(surface.format);
    surface.segmentCount = 1U;
    surface.segments[0]  = { segBytes, segSize };
    if (temeraire::blitTargetLinearScaled(target, surface) != temeraire::Status::Ok) {
        return temeraire::Status::InvalidArgument;
    }
    return temeraire::buildAtomicFrameCommit(surface, damage, sequence, outCommit);
}
```

Use `temeraire::bytesPerPixel(surface.format)` for every pitch calculation.
`Rgba16Float` requires `8` bytes per pixel, so `pitchBytes` must be at least `8 * width` and `8`-byte aligned.

## 2. 3D Offscreen `OrionFacade` Render, Translucent Blending, and Picking

Bind five caller-owned buffers in `AttachmentArena`, submit opaque and translucent draws, query picked entity identifiers, and present to a surface.

```cpp
#include "temeraire/OrionFacade.hpp"

temeraire::Status renderScene3D(const temeraire::AttachmentArena& arena,
    temeraire::MultiRegionSurface& destination, uint32_t& outPickedId) noexcept
{
    temeraire::RendererFacade facade {};
    if (facade.setSamples(2U) != temeraire::Status::Ok) {
        return temeraire::Status::InvalidArgument;
    }
    if (facade.bindTarget({ 128U, 128U }, arena) != temeraire::Status::Ok) {
        return temeraire::Status::OutOfBounds;
    }
    const temeraire::Vertex3D backTri[3] {
        { { -2.0F, -2.0F, -1.0F }, { 0.0F, 0.0F, 1.0F }, { 0.0F, 0.0F, 1.0F }, 1.0F, 1.0F },
        { { 2.0F, -2.0F, -1.0F }, { 0.0F, 0.0F, 1.0F }, { 0.0F, 0.0F, 1.0F }, 1.0F, 1.0F },
        { { 0.0F, 2.0F, -1.0F }, { 0.0F, 0.0F, 1.0F }, { 0.0F, 0.0F, 1.0F }, 1.0F, 1.0F },
    };
    const temeraire::Vertex3D glassTri[3] {
        { { -2.0F, -2.0F, 0.5F }, { 0.0F, 0.0F, 1.0F }, { 1.0F, 0.0F, 0.0F }, 1.0F, 0.5F },
        { { 2.0F, -2.0F, 0.5F }, { 0.0F, 0.0F, 1.0F }, { 1.0F, 0.0F, 0.0F }, 1.0F, 0.5F },
        { { 0.0F, 2.0F, 0.5F }, { 0.0F, 0.0F, 1.0F }, { 1.0F, 0.0F, 0.0F }, 1.0F, 0.5F },
    };
    const temeraire::DrawSubmission3D draws[2] {
        { 1U, temeraire::Mat4::identity(), { backTri, 3U }, { 0.0F, 1.0F } },
        { 2U, temeraire::Mat4::identity(), { glassTri, 3U }, { 0.0F, 1.0F } },
    };
    temeraire::SceneFrame3D frame {};
    frame.view.eye  = { 0.0F, 0.0F, 4.0F };
    frame.draws     = draws;
    frame.drawCount = 2U;
    if (facade.render(frame) != temeraire::Status::Ok) {
        return temeraire::Status::InvalidArgument;
    }
    outPickedId = facade.pick(64, 64);
    return facade.present(destination);
}
```

Make sure `arena.sampleCapacity >= 128 * 128 * 2` and `arena.pixelCapacity >= 128 * 128` before calling `bindTarget`.
`facade.render` draws `backTri` in the opaque pass and blends `glassTri` back-to-front without depth writes.
