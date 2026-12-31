#pragma once

#include "tui/StyleEncoder.hpp"

#include <cstddef>
#include <cstdint>
#include <string_view>
#include <vector>

/// @brief Reusable zero-dependency C++23 VT100 terminal user interface library.
namespace tui {

/// @brief Maximum supported horizontal canvas dimension in cells.
/// @satisfies TUI-001-01
inline constexpr std::uint16_t kMaxCanvasCols = 320U;

/// @brief Maximum supported vertical canvas dimension in cells.
/// @satisfies TUI-001-01
inline constexpr std::uint16_t kMaxCanvasRows = 120U;

/// @brief Default fallback terminal width in columns.
/// @satisfies TUI-001-01
inline constexpr std::uint16_t kDefaultCanvasCols = 80U;

/// @brief Default fallback terminal height in rows.
/// @satisfies TUI-001-01
inline constexpr std::uint16_t kDefaultCanvasRows = 24U;

/// @brief Single terminal character cell storing a UTF-8 glyph up to 4 bytes and style.
/// @satisfies TUI-001-01
struct Cell final {
    /// @brief UTF-8 encoded glyph bytes for one terminal column.
    char utf8[4] { ' ', '\0', '\0', '\0' };
    /// @brief Active byte length of `utf8` in `[1, 4]`.
    std::uint8_t length { 1U };
    /// @brief Style attributes applied to this cell.
    CellStyle style {};

    /// @brief Compare two terminal cells for exact visual equality.
    /// @param other Cell to compare against.
    /// @return True when glyph bytes, length, and style match.
    [[nodiscard]] bool operator==(const Cell& other) const noexcept;
};

/// @brief Bounded 2D terminal cell grid clipping every out-of-bounds write silently.
/// @satisfies TUI-001-01
class Canvas final {
public:
    /// @brief Construct a bounded cell canvas clamped within 320 by 120 cells.
    /// @param cols Initial width in columns.
    /// @param rows Initial height in rows.
    Canvas(std::uint16_t cols = kDefaultCanvasCols, std::uint16_t rows = kDefaultCanvasRows);

    /// @brief Resize the canvas while clamping dimensions into `[1, 320]` by `[1, 120]`.
    /// @param cols Requested width in columns.
    /// @param rows Requested height in rows.
    void resize(std::uint16_t cols, std::uint16_t rows);

    /// @brief Fill every cell with spaces using `style`.
    /// @param style Background fill style.
    void clear(const CellStyle& style = {});

    /// @brief Write one single-column glyph at `(x, y)` inside canvas bounds.
    /// @param x Zero-based column index.
    /// @param y Zero-based row index.
    /// @param glyph UTF-8 slice for one display column.
    /// @param style Cell style attributes.
    void putCell(int x, int y, std::string_view glyph, const CellStyle& style = {}) noexcept;

    /// @brief Write sanitised ASCII text horizontally starting at `(x, y)` with clipping.
    /// @param x Zero-based starting column.
    /// @param y Zero-based row index.
    /// @param text Text slice to paint.
    /// @param style Cell style attributes.
    void putText(int x, int y, std::string_view text, const CellStyle& style = {}) noexcept;

    /// @brief Write sanitised ASCII text clipped to `maxCols` columns starting at `(x, y)`.
    /// @param x Zero-based starting column.
    /// @param y Zero-based row index.
    /// @param maxCols Maximum horizontal columns to write.
    /// @param text Text slice to paint.
    /// @param style Cell style attributes.
    void putClippedText(int x, int y, int maxCols, std::string_view text, const CellStyle& style = {}) noexcept;

    /// @brief Read the cell at `(x, y)` or return a blank default cell for out-of-bounds coordinates.
    /// @param x Zero-based column index.
    /// @param y Zero-based row index.
    /// @return Copy of the cell at `(x, y)` or a blank cell.
    [[nodiscard]] Cell cellAt(int x, int y) const noexcept;

    /// @brief Return active canvas width in columns.
    /// @return Clamped width in `[1, 320]`.
    [[nodiscard]] std::uint16_t cols() const noexcept;

    /// @brief Return active canvas height in rows.
    /// @return Clamped height in `[1, 120]`.
    [[nodiscard]] std::uint16_t rows() const noexcept;

    /// @brief Extract one row as plain text for unit testing and accessibility checks.
    /// @param y Zero-based row index.
    /// @return Concatenated UTF-8 text of row `y`, or empty string when out of bounds.
    [[nodiscard]] std::string rowText(int y) const;

private:
    /// @brief Clamp one dimension into `[1, ceiling]`.
    /// @param raw Requested dimension.
    /// @param ceiling Upper inclusive limit.
    /// @return Clamped dimension.
    [[nodiscard]] static std::uint16_t clampDim(std::uint16_t raw, std::uint16_t ceiling) noexcept;

    /// @brief Active column count.
    std::uint16_t m_cols { kDefaultCanvasCols };
    /// @brief Active row count.
    std::uint16_t m_rows { kDefaultCanvasRows };
    /// @brief Row-major backing cell storage.
    std::vector<Cell> m_cells {};
};

} // namespace tui
