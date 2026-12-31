#include "tui/Vt100Emitter.hpp"

namespace tui {

Vt100Emitter::Vt100Emitter(RenderOptions options) noexcept
    : m_encoder(options)
{
}

/// @brief Append a terminal cursor positioning sequence.
void Vt100Emitter::appendCursorMove(int row, int col, std::string& out)
{
    out += "\x1b[";
    out += std::to_string(row + 1);
    out += ';';
    out += std::to_string(col + 1);
    out += 'H';
}

/// @brief Append one styled cell to the output buffer.
void Vt100Emitter::appendCell(const Cell& cell, CellStyle& activeStyle, std::string& out) const
{
    if (!(cell.style == activeStyle)) {
        m_encoder.appendSgr(cell.style, out);
        activeStyle = cell.style;
    }
    out.append(cell.utf8, cell.length);
}

/// @brief Serialise one complete terminal frame.
std::string Vt100Emitter::fullFrame(const Canvas& current) const
{
    std::string out {};
    const auto estimated = static_cast<std::size_t>(current.cols()) * static_cast<std::size_t>(current.rows()) * 4U;
    out.reserve(estimated + 64U);
    out += "\x1b[0m\x1b[2J\x1b[H";

    CellStyle activeStyle {};
    const int rows = static_cast<int>(current.rows());
    const int cols = static_cast<int>(current.cols());
    for (int y = 0; y < rows; ++y) {
        appendCursorMove(y, 0, out);
        for (int x = 0; x < cols; ++x)
            appendCell(current.cellAt(x, y), activeStyle, out);
    }
    out += "\x1b[0m";
    return out;
}

/// @brief Serialise minimal cell differences between frames.
std::string Vt100Emitter::diffFrame(const Canvas& previous, const Canvas& current) const
{
    if ((previous.cols() != current.cols()) || (previous.rows() != current.rows()))
        return fullFrame(current);

    std::string out {};
    out.reserve(4096U);

    CellStyle activeStyle {};
    bool styleInitialised = false;
    int cursorRow         = -1;
    int cursorCol         = -1;
    const int rows        = static_cast<int>(current.rows());
    const int cols        = static_cast<int>(current.cols());

    for (int y = 0; y < rows; ++y) {
        for (int x = 0; x < cols; ++x) {
            const Cell cur = current.cellAt(x, y);
            if (cur == previous.cellAt(x, y))
                continue;
            if ((cursorRow != y) || (cursorCol != x))
                appendCursorMove(y, x, out);
            if (!styleInitialised) {
                m_encoder.appendSgr(cur.style, out);
                activeStyle      = cur.style;
                styleInitialised = true;
            }
            appendCell(cur, activeStyle, out);
            cursorRow = y;
            cursorCol = x + 1;
        }
    }

    if (!out.empty())
        out += "\x1b[0m";
    return out;
}

} // namespace tui
