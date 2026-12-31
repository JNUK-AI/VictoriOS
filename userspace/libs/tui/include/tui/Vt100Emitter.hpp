#pragma once

#include "tui/Canvas.hpp"
#include "tui/StyleEncoder.hpp"

#include <string>

/// @brief Reusable zero-dependency C++23 VT100 terminal user interface library.
namespace tui {

/// @brief Differential VT100 frame serialiser emitting minimal cursor and style updates.
/// @satisfies TUI-001-02
class Vt100Emitter final {
public:
    /// @brief Construct an emitter with explicit accessibility and glyph options.
    /// @param options Colour and ASCII options.
    explicit Vt100Emitter(RenderOptions options = {}) noexcept;

    /// @brief Serialise a complete frame after clearing the terminal display.
    /// @param current Target cell buffer to paint.
    /// @return Buffered VT100 byte sequence ready for a single write.
    [[nodiscard]] std::string fullFrame(const Canvas& current) const;

    /// @brief Diff `previous` against `current` and emit only changed cells.
    /// @param previous Previously flushed cell buffer.
    /// @param current New cell buffer to flush.
    /// @return Buffered VT100 diff sequence, falling back to `fullFrame` on size change.
    [[nodiscard]] std::string diffFrame(const Canvas& previous, const Canvas& current) const;

private:
    /// @brief Append a 1-based VT100 cursor positioning sequence into `out`.
    /// @param row Zero-based target row.
    /// @param col Zero-based target column.
    /// @param out Output byte buffer.
    static void appendCursorMove(int row, int col, std::string& out);

    /// @brief Append one cell's style transition and glyph bytes into `out`.
    /// @param cell Cell to serialise.
    /// @param activeStyle Currently active terminal style updated in place.
    /// @param out Output byte buffer.
    void appendCell(const Cell& cell, CellStyle& activeStyle, std::string& out) const;

    /// @brief Style encoder controlling SGR emission.
    StyleEncoder m_encoder {};
};

} // namespace tui
