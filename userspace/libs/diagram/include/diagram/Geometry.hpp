#pragma once
/// Portable diagram primitives.
namespace diagram {
/// Half-open rectangle in canvas coordinates.
/// @satisfies VICTORIOS-DIAGRAM-001
struct Box final {
    /// Visible identifier or zero.
    /// @satisfies VICTORIOS-DIAGRAM-001
    unsigned id {};
    /// Inclusive left edge.
    /// @satisfies VICTORIOS-DIAGRAM-001
    int left {};
    /// Inclusive top edge.
    /// @satisfies VICTORIOS-DIAGRAM-001
    int top {};
    /// Exclusive right edge.
    /// @satisfies VICTORIOS-DIAGRAM-001
    int right {};
    /// Exclusive bottom edge.
    /// @satisfies VICTORIOS-DIAGRAM-001
    int bottom {};
};
/// @brief Pick a point in reverse paint order.
/// @param boxes Rectangle storage.
/// @param count Number of rectangles.
/// @param x Horizontal coordinate.
/// @param y Vertical coordinate.
/// @return Last visible identifier or zero on a miss.
/// @satisfies VICTORIOS-DIAGRAM-002
unsigned pick(const Box* boxes, unsigned count, int x, int y) noexcept;
}
