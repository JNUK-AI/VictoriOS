#pragma once

#include "temeraire/Bounds.hpp"
#include "temeraire/Brush2D.hpp"
#include "temeraire/DamageTracker.hpp"
#include "temeraire/Math.hpp"
#include "temeraire/Path2D.hpp"
#include "temeraire/RenderTarget.hpp"

#include <stddef.h>
#include <stdint.h>

namespace temeraire {

/// @brief Maximum depth of the affine transform and scissor state stack.
/// @satisfies TEM-004-01
inline constexpr size_t kMaxStateStackDepth { 32U };

/// @brief Maximum immutable draw commands stored in one `CommandList2D`.
/// @satisfies TEM-004-01
inline constexpr size_t kMaxDrawCommands2D { 64U };

/// @brief Polygon fill winding rule.
/// @satisfies TEM-004-03
enum class FillRule : uint8_t {
    NonZero = 0U, ///< Fill pixels with non-zero signed winding count.
    EvenOdd, ///< Fill pixels with odd absolute winding count.
};

/// @brief Two-dimensional affine transformation matrix.
/// @satisfies TEM-004-01
struct Affine2D final {
    /// @brief X scale entry.
    float a { 1.0F };
    /// @brief Y skew entry.
    float b { 0.0F };
    /// @brief X skew entry.
    float c { 0.0F };
    /// @brief Y scale entry.
    float d { 1.0F };
    /// @brief X translation in pixels.
    float tx { 0.0F };
    /// @brief Y translation in pixels.
    float ty { 0.0F };

    /// @brief Transform a two-dimensional point.
    /// @param p Input point.
    /// @return Transformed point.
    [[nodiscard]] constexpr Vec2 apply(const Vec2& p) const noexcept
    {
        return Vec2 { (a * p.x) + (c * p.y) + tx, (b * p.x) + (d * p.y) + ty };
    }
};

/// @brief Integer scissor clip rectangle in device pixels.
/// @satisfies TEM-004-01
struct ScissorRect final {
    /// @brief Inclusive left coordinate.
    int32_t x0 { 0 };
    /// @brief Inclusive top coordinate.
    int32_t y0 { 0 };
    /// @brief Exclusive right coordinate.
    int32_t x1 { static_cast<int32_t>(kMaxCanvasWidth) };
    /// @brief Exclusive bottom coordinate.
    int32_t y1 { static_cast<int32_t>(kMaxCanvasHeight) };
};

/// @brief Immutable recorded two-dimensional filled-path draw command.
/// @satisfies TEM-004-01
struct DrawCommand2D final {
    /// @brief Pointer to transformed flattened edges in the command-list pool.
    const Edge2D* edges { nullptr };
    /// @brief Number of transformed edges belonging to this draw command.
    size_t edgeCount { 0U };
    /// @brief Brush used to shade covered pixels.
    Brush2D brush {};
    /// @brief Active fill rule (`NonZero` or `EvenOdd`).
    FillRule fillRule { FillRule::NonZero };
    /// @brief Active scissor clip rectangle.
    ScissorRect scissor {};
    /// @brief Tight axis-aligned bounding box X minimum.
    int32_t minX { 0 };
    /// @brief Tight axis-aligned bounding box Y minimum.
    int32_t minY { 0 };
    /// @brief Tight axis-aligned bounding box X maximum (exclusive).
    int32_t maxX { 0 };
    /// @brief Tight axis-aligned bounding box Y maximum (exclusive).
    int32_t maxY { 0 };
};

/// @brief Saved transform and scissor entry stored on the state stack.
/// @satisfies TEM-004-01
struct SavedState2D final {
    /// @brief Active affine transform.
    Affine2D transform {};
    /// @brief Active scissor clip rectangle.
    ScissorRect scissor {};
};

/// @brief Stateless-replay command recorder with a bounded `32`-level transform and scissor stack.
/// @satisfies TEM-004-01
class CommandList2D final {
public:
    /// @brief Construct an empty command list with identity transform and full-canvas scissor.
    CommandList2D() noexcept = default;

    /// @brief Destroy the command list.
    ~CommandList2D() noexcept = default;

    /// @brief Copy-construct a command list and rebind every command edge slice into local storage.
    /// @param other Source command list to copy.
    CommandList2D(const CommandList2D& other) noexcept
    {
        copyFromAndRebind(other);
    }

    /// @brief Copy-assign a command list and rebind every command edge slice into local storage.
    /// @param other Source command list to copy.
    /// @return Reference to `*this`.
    CommandList2D& operator=(const CommandList2D& other) noexcept
    {
        if (this != &other) {
            copyFromAndRebind(other);
        }
        return *this;
    }

    /// @brief Move-construct a command list by rebinding edge slices and resetting `other`.
    /// @param other Source command list left empty after move.
    CommandList2D(CommandList2D&& other) noexcept
    {
        copyFromAndRebind(other);
        other.reset();
    }

    /// @brief Move-assign a command list by rebinding edge slices and resetting `other`.
    /// @param other Source command list left empty after move.
    /// @return Reference to `*this`.
    CommandList2D& operator=(CommandList2D&& other) noexcept
    {
        if (this != &other) {
            copyFromAndRebind(other);
            other.reset();
        }
        return *this;
    }

    /// @brief Clear all commands and reset the state stack.
    void reset() noexcept
    {
        m_commandCount = 0U;
        m_edgeCount    = 0U;
        m_stackDepth   = 0U;
        m_current      = SavedState2D {};
    }

    /// @brief Push the current transform and scissor onto the bounded `32`-level stack.
    /// @return `Status::Ok` on success, or `Status::OutOfBounds` when stack is full.
    [[nodiscard]] Status pushState() noexcept
    {
        if (m_stackDepth >= kMaxStateStackDepth) {
            return Status::OutOfBounds;
        }
        m_stack[m_stackDepth] = m_current;
        ++m_stackDepth;
        return Status::Ok;
    }

    /// @brief Pop the most recently saved transform and scissor from the stack.
    /// @return `Status::Ok` on success, or `Status::InvalidState` when stack is empty.
    [[nodiscard]] Status popState() noexcept
    {
        if (m_stackDepth == 0U) {
            return Status::InvalidState;
        }
        --m_stackDepth;
        m_current = m_stack[m_stackDepth];
        return Status::Ok;
    }

    /// @brief Set the active affine transform after checking all entries are finite.
    /// @param transform New affine transform.
    /// @return `Status::Ok` when finite, otherwise `Status::InvalidArgument`.
    [[nodiscard]] Status setTransform(const Affine2D& transform) noexcept
    {
        const bool finite { (__builtin_isfinite(transform.a) != 0) && (__builtin_isfinite(transform.b) != 0)
            && (__builtin_isfinite(transform.c) != 0) && (__builtin_isfinite(transform.d) != 0)
            && (__builtin_isfinite(transform.tx) != 0) && (__builtin_isfinite(transform.ty) != 0) };
        if (!finite) {
            return Status::InvalidArgument;
        }
        m_current.transform = transform;
        return Status::Ok;
    }

    /// @brief Intersect the active scissor rectangle with `clip`.
    /// @param clip Additional clip rectangle.
    /// @return `Status::Ok` when valid, otherwise `Status::InvalidArgument`.
    [[nodiscard]] Status intersectScissor(const ScissorRect& clip) noexcept
    {
        if ((clip.x1 < clip.x0) || (clip.y1 < clip.y0)) {
            return Status::InvalidArgument;
        }
        m_current.scissor.x0 = (clip.x0 > m_current.scissor.x0) ? clip.x0 : m_current.scissor.x0;
        m_current.scissor.y0 = (clip.y0 > m_current.scissor.y0) ? clip.y0 : m_current.scissor.y0;
        m_current.scissor.x1 = (clip.x1 < m_current.scissor.x1) ? clip.x1 : m_current.scissor.x1;
        m_current.scissor.y1 = (clip.y1 < m_current.scissor.y1) ? clip.y1 : m_current.scissor.y1;
        return Status::Ok;
    }

    /// @brief Clamp a float coordinate safely into `[-16384, 16384]` before `int32_t` cast.
    /// @param v Candidate floating coordinate.
    /// @return Clamped integer coordinate.
    [[nodiscard]] static constexpr int32_t clampToBoundInt(float v) noexcept
    {
        if (!((v >= -16384.0F) && (v <= 16384.0F))) {
            return (v > 16384.0F) ? 16384 : ((v < -16384.0F) ? -16384 : 0);
        }
        return static_cast<int32_t>(v);
    }

    /// @brief Update axis-aligned bounding extrema with a transformed vertex.
    /// @param p Transformed vertex.
    /// @param lo Minimum corner accumulator.
    /// @param hi Maximum corner accumulator.
    static constexpr void expandBounds(const Vec2& p, Vec2& lo, Vec2& hi) noexcept
    {
        lo.x = (p.x < lo.x) ? p.x : lo.x;
        lo.y = (p.y < lo.y) ? p.y : lo.y;
        hi.x = (p.x > hi.x) ? p.x : hi.x;
        hi.y = (p.y > hi.y) ? p.y : hi.y;
    }

    /// @brief Record a filled path draw command using active transform and scissor state.
    /// @param path Flattened input path.
    /// @param brush Brush definition.
    /// @param fillRule Winding rule.
    /// @return `Status::Ok` on success, otherwise error status.
    [[nodiscard]] Status recordFill(
        const Path2D& path, const Brush2D& brush, FillRule fillRule = FillRule::NonZero) noexcept
    {
        const size_t nEdges { path.edgeCount() };
        if (nEdges == 0U) {
            return Status::InvalidArgument;
        }
        if ((m_commandCount >= kMaxDrawCommands2D) || ((m_edgeCount + nEdges) > kMaxPathEdges)) {
            return Status::OutOfBounds;
        }
        Vec2 lo { 1.0e9F, 1.0e9F };
        Vec2 hi { -1.0e9F, -1.0e9F };
        for (size_t i { 0U }; i < nEdges; ++i) {
            const Edge2D& e { path.edges()[i] };
            const Vec2 p0 { m_current.transform.apply(e.p0) };
            const Vec2 p1 { m_current.transform.apply(e.p1) };
            if (!isFiniteEdge(p0, p1)) {
                return Status::InvalidArgument;
            }
            m_edgePool[m_edgeCount + i] = Edge2D { p0, p1 };
            expandBounds(p0, lo, hi);
            expandBounds(p1, lo, hi);
        }
        DrawCommand2D& cmd { m_commands[m_commandCount] };
        cmd.edges     = &m_edgePool[m_edgeCount];
        cmd.edgeCount = nEdges;
        cmd.brush     = brush;
        cmd.fillRule  = fillRule;
        cmd.scissor   = m_current.scissor;
        const int32_t rawMinX { clampToBoundInt(lo.x) - 1 };
        const int32_t rawMinY { clampToBoundInt(lo.y) - 1 };
        const int32_t rawMaxX { clampToBoundInt(hi.x) + 2 };
        const int32_t rawMaxY { clampToBoundInt(hi.y) + 2 };
        cmd.minX = (rawMinX > m_current.scissor.x0) ? rawMinX : m_current.scissor.x0;
        cmd.minY = (rawMinY > m_current.scissor.y0) ? rawMinY : m_current.scissor.y0;
        cmd.maxX = (rawMaxX < m_current.scissor.x1) ? rawMaxX : m_current.scissor.x1;
        cmd.maxY = (rawMaxY < m_current.scissor.y1) ? rawMaxY : m_current.scissor.y1;
        m_edgeCount += nEdges;
        ++m_commandCount;
        return Status::Ok;
    }

    /// @brief Return recorded command count.
    /// @return Active draw command count.
    [[nodiscard]] size_t commandCount() const noexcept
    {
        return m_commandCount;
    }

    /// @brief Access immutable draw command array.
    /// @return Pointer to first recorded command.
    [[nodiscard]] const DrawCommand2D* commands() const noexcept
    {
        return m_commands;
    }

    /// @brief Return current saved stack depth.
    /// @return Stack depth in `[0, 32]`.
    [[nodiscard]] size_t stackDepth() const noexcept
    {
        return m_stackDepth;
    }

private:
    /// @brief Copy recorded state and rebind each command's edge pointer into `m_edgePool`.
    /// @param other Source command list.
    void copyFromAndRebind(const CommandList2D& other) noexcept
    {
        const size_t safeEdges { (other.m_edgeCount <= kMaxPathEdges) ? other.m_edgeCount : kMaxPathEdges };
        for (size_t i { 0U }; i < safeEdges; ++i) {
            m_edgePool[i] = other.m_edgePool[i];
        }
        m_edgeCount = safeEdges;
        const size_t safeCmds { (other.m_commandCount <= kMaxDrawCommands2D) ? other.m_commandCount
                                                                             : kMaxDrawCommands2D };
        size_t offset { 0U };
        for (size_t i { 0U }; i < safeCmds; ++i) {
            DrawCommand2D cmd { other.m_commands[i] };
            const size_t avail { (offset <= m_edgeCount) ? (m_edgeCount - offset) : 0U };
            const size_t clamped { (cmd.edgeCount <= avail) ? cmd.edgeCount : avail };
            cmd.edges     = (clamped > 0U) ? &m_edgePool[offset] : nullptr;
            cmd.edgeCount = clamped;
            m_commands[i] = cmd;
            offset += clamped;
        }
        m_commandCount = safeCmds;
        const size_t safeDepth { (other.m_stackDepth <= kMaxStateStackDepth) ? other.m_stackDepth
                                                                             : kMaxStateStackDepth };
        for (size_t i { 0U }; i < safeDepth; ++i) {
            m_stack[i] = other.m_stack[i];
        }
        m_stackDepth = safeDepth;
        m_current    = other.m_current;
    }

    /// @brief Check that both transformed endpoints of a flattened edge are finite.
    /// @param p0 Edge start point.
    /// @param p1 Edge end point.
    /// @return True when all four components are finite.
    [[nodiscard]] static bool isFiniteEdge(const Vec2& p0, const Vec2& p1) noexcept
    {
        return (__builtin_isfinite(p0.x) != 0) && (__builtin_isfinite(p0.y) != 0) && (__builtin_isfinite(p1.x) != 0)
            && (__builtin_isfinite(p1.y) != 0);
    }

    DrawCommand2D m_commands[kMaxDrawCommands2D] {}; ///< Recorded immutable draw batches.
    size_t m_commandCount { 0U }; ///< Active command count.
    Edge2D m_edgePool[kMaxPathEdges] {}; ///< Shared pool holding transformed flattened edges.
    size_t m_edgeCount { 0U }; ///< Active edge count in `m_edgePool`.
    SavedState2D m_stack[kMaxStateStackDepth] {}; ///< Saved transform/scissor stack.
    size_t m_stackDepth { 0U }; ///< Active stack depth.
    SavedState2D m_current {}; ///< Active transform and scissor state.
};

/// @brief Compute analytic pixel coverage for one `16x16` micro-tile from a draw command.
/// @param cmd Recorded vector fill command.
/// @param tileX0 Micro-tile origin X in device pixels.
/// @param tileY0 Micro-tile origin Y in device pixels.
/// @param outCoverage Output buffer of `256` floats in `[0, 1]` row-major order.
/// @satisfies TEM-004-03
void rasteriseTile16x16Coverage(const DrawCommand2D& cmd, int32_t tileX0, int32_t tileY0, float* outCoverage) noexcept;

/// @brief Render recorded commands onto dirty `64x64` tiles only, skipping clean tiles.
/// @param list Immutable vector command list.
/// @param target Bound render target.
/// @param damage Damage tracker defining dirty `64x64` tiles.
/// @return `Status::Ok` on success, otherwise error status.
/// @satisfies TEM-004-04
[[nodiscard]] Status renderCommandList2D(
    const CommandList2D& list, RenderTarget& target, const DamageTracker& damage) noexcept;

/// @brief Clear dirty `64x64` tiles to `background` and replay recorded vector commands.
/// @param list Immutable vector command list.
/// @param target Bound render target.
/// @param damage Damage tracker defining dirty `64x64` tiles.
/// @param background Linear clear colour applied to each dirty tile before compositing.
/// @return `Status::Ok` on success, otherwise error status.
/// @satisfies TEM-004-04
[[nodiscard]] Status renderCommandList2D(const CommandList2D& list, RenderTarget& target, const DamageTracker& damage,
    const LinearRgba& background) noexcept;

} // namespace temeraire
