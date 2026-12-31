#include "tui/Canvas.hpp"

#include <algorithm>

namespace tui {

namespace {

/// @brief Replace ASCII control characters with spaces to protect terminal output.
/// @param ch Input byte.
/// @return Safe printable ASCII byte or space.
/// @satisfies TUI-001-01
char sanitiseAsciiByte(char ch) noexcept
{
    const auto raw = static_cast<unsigned char>(ch);
    if ((raw < 0x20U) || (raw == 0x7FU))
        return ' ';
    return ch;
}

} // namespace

/// @brief Compare two terminal cells for equality.
bool Cell::operator==(const Cell& other) const noexcept
{
    if ((length != other.length) || !(style == other.style))
        return false;
    for (std::uint8_t i = 0U; i < length; ++i) {
        if (utf8[i] != other.utf8[i])
            return false;
    }
    return true;
}

Canvas::Canvas(std::uint16_t cols, std::uint16_t rows)
{
    resize(cols, rows);
}

/// @brief Clamp one canvas dimension within bounds.
std::uint16_t Canvas::clampDim(std::uint16_t raw, std::uint16_t ceiling) noexcept
{
    if (raw == 0U)
        return 1U;
    return raw > ceiling ? ceiling : raw;
}

/// @brief Resize the backing cell grid within bounds.
void Canvas::resize(std::uint16_t cols, std::uint16_t rows)
{
    m_cols           = clampDim(cols, kMaxCanvasCols);
    m_rows           = clampDim(rows, kMaxCanvasRows);
    const auto total = static_cast<std::size_t>(m_cols) * static_cast<std::size_t>(m_rows);
    m_cells.assign(total, Cell {});
}

/// @brief Fill every cell with default blank spaces.
void Canvas::clear(const CellStyle& style)
{
    Cell blank {};
    blank.style = style;
    std::fill(m_cells.begin(), m_cells.end(), blank);
}

/// @brief Write one glyph cell inside canvas bounds.
void Canvas::putCell(int x, int y, std::string_view glyph, const CellStyle& style) noexcept
{
    if ((x < 0) || (y < 0) || (x >= static_cast<int>(m_cols)) || (y >= static_cast<int>(m_rows)))
        return;

    Cell cell {};
    cell.style = style;
    if (glyph.empty()) {
        cell.utf8[0] = ' ';
        cell.length  = 1U;
    } else if (glyph.size() == 1U) {
        cell.utf8[0] = sanitiseAsciiByte(glyph[0]);
        cell.length  = 1U;
    } else {
        const auto len = static_cast<std::uint8_t>(std::min<std::size_t>(glyph.size(), 4U));
        for (std::uint8_t i = 0U; i < len; ++i)
            cell.utf8[i] = glyph[i];
        cell.length = len;
    }

    const auto idx = static_cast<std::size_t>(y) * static_cast<std::size_t>(m_cols) + static_cast<std::size_t>(x);
    m_cells[idx]   = cell;
}

/// @brief Write text across one horizontal canvas row.
void Canvas::putText(int x, int y, std::string_view text, const CellStyle& style) noexcept
{
    putClippedText(x, y, static_cast<int>(m_cols), text, style);
}

/// @brief Write clipped text across one canvas row.
void Canvas::putClippedText(int x, int y, int maxCols, std::string_view text, const CellStyle& style) noexcept
{
    if ((maxCols <= 0) || (y < 0) || (y >= static_cast<int>(m_rows)))
        return;

    const auto limit = std::min<std::size_t>(text.size(), static_cast<std::size_t>(maxCols));
    for (std::size_t i = 0U; i < limit; ++i) {
        const int targetX = x + static_cast<int>(i);
        if (targetX >= static_cast<int>(m_cols))
            break;
        if (targetX >= 0)
            putCell(targetX, y, text.substr(i, 1U), style);
    }
}

/// @brief Read one cell or return a blank default.
Cell Canvas::cellAt(int x, int y) const noexcept
{
    if ((x < 0) || (y < 0) || (x >= static_cast<int>(m_cols)) || (y >= static_cast<int>(m_rows)))
        return Cell {};
    const auto idx = static_cast<std::size_t>(y) * static_cast<std::size_t>(m_cols) + static_cast<std::size_t>(x);
    return m_cells[idx];
}

/// @brief Return active canvas column count.
std::uint16_t Canvas::cols() const noexcept
{
    return m_cols;
}

/// @brief Return active canvas row count.
std::uint16_t Canvas::rows() const noexcept
{
    return m_rows;
}

/// @brief Extract one row as plain text.
std::string Canvas::rowText(int y) const
{
    if ((y < 0) || (y >= static_cast<int>(m_rows)))
        return {};

    std::string out {};
    out.reserve(static_cast<std::size_t>(m_cols));
    for (std::uint16_t x = 0U; x < m_cols; ++x) {
        const Cell cell = cellAt(static_cast<int>(x), y);
        out.append(cell.utf8, cell.length);
    }
    return out;
}

} // namespace tui
