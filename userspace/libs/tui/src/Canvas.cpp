#include "tui/Canvas.hpp"

#include <algorithm>

namespace tui {

namespace {

/// @brief Replace ASCII control characters and 8-bit `C1` bytes with spaces to protect terminal output.
/// @param ch Input byte.
/// @return Safe printable ASCII byte or space.
/// @satisfies TUI-001-01
char sanitiseAsciiByte(char ch) noexcept
{
    const auto raw = static_cast<unsigned char>(ch);
    if ((raw < 0x20U) || (raw >= 0x7FU))
        return ' ';
    return ch;
}

/// @brief Map a multi-byte UTF-8 lead byte to packed `(len << 16) | (minB1 << 8) | maxB1` bounds excluding `C1`.
/// @param b0 Lead byte (`>= 0x80`).
/// @return Packed `RFC 3629` sequence bounds, or `0` when invalid.
/// @satisfies TUI-001-01
std::uint32_t utf8ScalarBounds(unsigned char b0) noexcept
{
    if (b0 == 0xC2U)
        return 0x02A0BFU;
    if ((b0 >= 0xC3U) && (b0 <= 0xDFU))
        return 0x0280BFU;
    if (b0 == 0xE0U)
        return 0x03A0BFU;
    if (b0 == 0xEDU)
        return 0x03809FU;
    if ((b0 >= 0xE1U) && (b0 <= 0xEFU))
        return 0x0380BFU;
    if (b0 == 0xF0U)
        return 0x0490BFU;
    if (b0 == 0xF4U)
        return 0x04808FU;
    if ((b0 >= 0xF1U) && (b0 <= 0xF3U))
        return 0x0480BFU;
    return 0U;
}

/// @brief Compute the byte length of a single valid `RFC 3629` `UTF-8` scalar starting at `text[0]`.
/// @param text Remaining byte slice.
/// @return Valid scalar length in `[1, 4]` excluding `U+0080..U+009F` `C1` controls, or `0` when invalid.
/// @satisfies TUI-001-01
std::size_t validUtf8ScalarLength(std::string_view text) noexcept
{
    if (text.empty())
        return 0U;
    const auto b0 = static_cast<unsigned char>(text[0U]);
    if (b0 < 0x80U)
        return ((b0 >= 0x20U) && (b0 < 0x7FU)) ? 1U : 0U;
    const std::uint32_t rule = utf8ScalarBounds(b0);
    const std::size_t len    = rule >> 16U;
    if ((len == 0U) || (text.size() < len))
        return 0U;
    const auto minB1 = static_cast<unsigned char>((rule >> 8U) & 0xFFU);
    const auto maxB1 = static_cast<unsigned char>(rule & 0xFFU);
    const auto b1    = static_cast<unsigned char>(text[1U]);
    if ((b1 < minB1) || (b1 > maxB1))
        return 0U;
    for (std::size_t i = 2U; i < len; ++i) {
        if ((static_cast<unsigned char>(text[i]) & 0xC0U) != 0x80U)
            return 0U;
    }
    return len;
}

/// @brief Return bytes to skip for an invalid UTF-8 lead (two bytes for encoded `C1` `U+0080..U+009F`).
/// @param rem Remaining text view starting at the invalid byte.
/// @return Step size in bytes (`1` or `2`).
/// @satisfies TUI-001-01
std::size_t invalidUtf8Step(std::string_view rem) noexcept
{
    if (rem.size() >= 2U) {
        const auto b0 = static_cast<unsigned char>(rem[0U]);
        const auto b1 = static_cast<unsigned char>(rem[1U]);
        if ((b0 == 0xC2U) && (b1 >= 0x80U) && (b1 <= 0x9FU))
            return 2U;
    }
    return 1U;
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
    } else if ((glyph.size() <= 4U) && (validUtf8ScalarLength(glyph) == glyph.size())) {
        const auto len = static_cast<std::uint8_t>(glyph.size());
        for (std::uint8_t i = 0U; i < len; ++i)
            cell.utf8[i] = glyph[i];
        cell.length = len;
    } else {
        cell.utf8[0] = ' ';
        cell.length  = 1U;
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

    std::size_t offset = 0U;
    int colOffset      = 0;
    while ((offset < text.size()) && (colOffset < maxCols)) {
        const int targetX = x + colOffset;
        if (targetX >= static_cast<int>(m_cols))
            break;
        const std::string_view rem  = text.substr(offset);
        const std::size_t scalarLen = validUtf8ScalarLength(rem);
        const std::size_t step      = (scalarLen > 0U) ? scalarLen : invalidUtf8Step(rem);
        if (targetX >= 0)
            putCell(targetX, y, (scalarLen > 0U) ? rem.substr(0U, scalarLen) : std::string_view { " " }, style);
        offset += step;
        ++colOffset;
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
