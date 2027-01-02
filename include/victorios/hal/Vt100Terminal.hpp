#pragma once

#include "victorios/hal/FramebufferConsole.hpp"
#include "victorios/types/Freestanding.hpp"

#include <stdint.h>

namespace victorios::hal {

/// @brief Red-green-blue colour triple for the 16-colour `ANSI` palette.
/// @satisfies VICTORIOS-VTY-003-03
struct RgbColor {
    /// @brief Red channel intensity (`0..255`).
    uint8_t r;
    /// @brief Green channel intensity (`0..255`).
    uint8_t g;
    /// @brief Blue channel intensity (`0..255`).
    uint8_t b;
};

/// @brief Look up one entry from the standard 16-colour `ANSI` `SGR` palette.
/// @param colorIdx Palette index masked to `0..15`.
/// @return Corresponding red-green-blue triple.
/// @satisfies VICTORIOS-VTY-003-03
constexpr RgbColor ansiPaletteRgb(uint8_t colorIdx) noexcept
{
    static constexpr RgbColor kPalette[16] = {
        { 0x0CU, 0x14U, 0x20U }, // 0: deep naval slate black
        { 0xC8U, 0x3AU, 0x3AU }, // 1: red
        { 0x3AU, 0xB5U, 0x5AU }, // 2: green
        { 0xD4U, 0xA8U, 0x38U }, // 3: royal brass yellow
        { 0x3EU, 0x78U, 0xD8U }, // 4: blue
        { 0xA8U, 0x58U, 0xC8U }, // 5: magenta
        { 0x38U, 0xB4U, 0xC8U }, // 6: cyan
        { 0xD8U, 0xDEU, 0xE8U }, // 7: light grey
        { 0x5CU, 0x68U, 0x7AU }, // 8: bright black
        { 0xF0U, 0x60U, 0x60U }, // 9: bright red
        { 0x64U, 0xDCU, 0x80U }, // 10: bright green
        { 0xF4U, 0xD0U, 0x5CU }, // 11: bright yellow
        { 0x6CU, 0xA8U, 0xF8U }, // 12: bright blue
        { 0xD4U, 0x88U, 0xF0U }, // 13: bright magenta
        { 0x68U, 0xDCU, 0xF0U }, // 14: bright cyan
        { 0xF8U, 0xFAU, 0xFCU }, // 15: bright white
    };
    return kPalette[colorIdx & 0x0FU];
}

/// @brief One character cell stored inside the `RAM` shadow grid.
/// @satisfies VICTORIOS-VTY-003-03
struct TermCell {
    /// @brief Displayed ASCII character value.
    char ch { ' ' };
    /// @brief Foreground `ANSI` palette index (`0..15`).
    uint8_t fg { 7U };
    /// @brief Background `ANSI` palette index (`0..15`).
    uint8_t bg { 0U };
    /// @brief Attribute bitmask (`bit 0`: bold, `bit 1`: reverse video).
    uint8_t attr { 0U };
};

/// @brief Attribute bit enabling bold (bright foreground) rendering.
inline constexpr uint8_t kTermAttrBold = 0x01U;

/// @brief Attribute bit enabling inverted foreground and background colours.
inline constexpr uint8_t kTermAttrReverse = 0x02U;

/// @brief Maximum numeric parameters accepted in one `CSI` escape sequence.
inline constexpr uint32_t kMaxCsiParams = 4U;

/// @brief Maximum value accepted for any single `CSI` numeric parameter.
inline constexpr uint32_t kMaxCsiParamValue = 999U;

/// @brief Bounded `VT100`/`ANSI` terminal emulator backed by a `RAM` shadow grid.
/// @note Place instances in static storage (`.bss`), never on a small thread stack.
/// @satisfies VICTORIOS-VTY-003-03
class Vt100Terminal {
public:
    /// @brief Initialise terminal geometry, clear the shadow grid, and optionally clear the framebuffer.
    /// @param fb Optional framebuffer renderer pointer (`nullptr` enables headless shadow mode).
    /// @param fallbackCols Column count used when `fb` is `nullptr` or inactive.
    /// @param fallbackRows Row count used when `fb` is `nullptr` or inactive.
    void initialize(FramebufferConsole* fb, uint32_t fallbackCols = 80U, uint32_t fallbackRows = 24U) noexcept
    {
        m_fb                = fb;
        const bool live     = (fb != nullptr) && fb->isActive();
        const uint32_t rawC = live ? fb->cols() : fallbackCols;
        const uint32_t rawR = live ? fb->rows() : fallbackRows;
        m_cols              = clampDimension(rawC, kMaxFbCols);
        m_rows              = clampDimension(rawR, kMaxFbRows);
        m_cursorCol         = 0U;
        m_cursorRow         = 0U;
        m_savedCol          = 0U;
        m_savedRow          = 0U;
        m_fg                = 7U;
        m_bg                = 0U;
        m_attr              = 0U;
        m_cursorVisible     = true;
        m_blitEnabled       = live;
        m_state             = ParseState::Ground;
        m_utf8Len           = 0U;
        resetCsi();
        eraseGridRange(0U, 0U, m_cols, m_rows);
        if (m_blitEnabled && (m_fb != nullptr)) {
            m_fb->clear(packedColor(m_bg));
            drawCursor();
        }
    }

    /// @brief Enable or suppress live framebuffer blitting while keeping the shadow grid updated.
    /// @param enabled True to blit changes immediately, false to update only `RAM` cells.
    void setBlitEnabled(bool enabled) noexcept
    {
        m_blitEnabled = enabled && (m_fb != nullptr) && m_fb->isActive();
    }

    /// @brief Re-render the entire untouched `RAM` shadow grid and cursor to the bound framebuffer.
    void redrawAll() noexcept
    {
        if ((m_fb == nullptr) || !m_fb->isActive())
            return;
        m_blitEnabled = true;
        for (uint32_t r = 0U; r < m_rows; ++r) {
            for (uint32_t c = 0U; c < m_cols; ++c)
                blitCell(c, r, false);
        }
        drawCursor();
    }

    /// @brief Write a string slice through the `VT100` state machine and refresh the cursor once.
    /// @param text Input byte sequence to render.
    void write(victorios::types::StringView text) noexcept
    {
        if ((m_cols == 0U) || (m_rows == 0U))
            return;
        eraseCursor();
        for (char ch : text)
            processByte(ch);
        drawCursor();
    }

    /// @brief Write one single byte through the `VT100` state machine.
    /// @param ch Input byte to render.
    void putChar(char ch) noexcept
    {
        if ((m_cols == 0U) || (m_rows == 0U))
            return;
        eraseCursor();
        processByte(ch);
        drawCursor();
    }

    /// @brief Return active terminal width in character columns.
    /// @return Column count in `[1, kMaxFbCols]` after initialisation.
    uint32_t cols() const noexcept
    {
        return m_cols;
    }

    /// @brief Return active terminal height in character rows.
    /// @return Row count in `[1, kMaxFbRows]` after initialisation.
    uint32_t rows() const noexcept
    {
        return m_rows;
    }

    /// @brief Return current zero-based cursor column.
    /// @return Clamped column index strictly below `m_cols`.
    uint32_t cursorCol() const noexcept
    {
        return m_cursorCol;
    }

    /// @brief Return current zero-based cursor row.
    /// @return Clamped row index strictly below `m_rows`.
    uint32_t cursorRow() const noexcept
    {
        return m_cursorRow;
    }

    /// @brief Return whether software block cursor rendering is enabled.
    /// @return True when visible.
    bool cursorVisible() const noexcept
    {
        return m_cursorVisible;
    }

    /// @brief Inspect one cell inside the `RAM` shadow grid safely.
    /// @param col Zero-based column index.
    /// @param row Zero-based row index.
    /// @return Cell copy when in bounds, or a default blank cell otherwise.
    TermCell cellAt(uint32_t col, uint32_t row) const noexcept
    {
        if ((col >= m_cols) || (row >= m_rows))
            return TermCell {};
        return m_cells[row][col];
    }

private:
    /// @brief Parser states for bounded `ECMA-48` / `VT100` escape decoding.
    enum class ParseState : uint8_t { Ground = 0U, Esc = 1U, Csi = 2U, CsiPrivate = 3U, CsiIgnore = 4U };

    /// @brief Clamp a requested grid dimension into `[1, maxDim]`.
    /// @param value Requested dimension.
    /// @param maxDim Static ceiling.
    /// @return Clamped dimension.
    static constexpr uint32_t clampDimension(uint32_t value, uint32_t maxDim) noexcept
    {
        if (value == 0U)
            return 1U;
        return value < maxDim ? value : maxDim;
    }

    /// @brief Convert one palette index into a packed 32-bit pixel for the bound framebuffer.
    /// @param colorIdx Palette index (`0..15`).
    /// @return Packed pixel value, or zero when headless.
    uint32_t packedColor(uint8_t colorIdx) const noexcept
    {
        const RgbColor rgb = ansiPaletteRgb(colorIdx);
        const PixelOrder o = (m_fb != nullptr) ? m_fb->order() : PixelOrder::Bgrx32;
        return packPixelColor(rgb.r, rgb.g, rgb.b, o);
    }

    /// @brief Reset `CSI` parameter accumulators.
    void resetCsi() noexcept
    {
        for (uint32_t i = 0U; i < kMaxCsiParams; ++i)
            m_csiParams[i] = 0U;
        m_csiParamCount = 0U;
        m_csiHasDigit   = false;
        m_csiOverflow   = false;
    }

    /// @brief Blit one shadow cell to the bound framebuffer when live blitting is active.
    /// @param col Column index.
    /// @param row Row index.
    /// @param invert True to invert foreground and background for cursor display.
    void blitCell(uint32_t col, uint32_t row, bool invert) noexcept
    {
        if (!m_blitEnabled || (m_fb == nullptr) || (col >= m_cols) || (row >= m_rows))
            return;
        const TermCell cell = m_cells[row][col];
        uint8_t fgIdx       = cell.fg;
        uint8_t bgIdx       = cell.bg;
        if (((static_cast<uint32_t>(cell.attr) & static_cast<uint32_t>(kTermAttrBold)) != 0U) && (fgIdx < 8U))
            fgIdx = static_cast<uint8_t>(fgIdx + 8U);
        const bool flip
            = ((static_cast<uint32_t>(cell.attr) & static_cast<uint32_t>(kTermAttrReverse)) != 0U) != invert;
        if (flip) {
            const uint8_t tmp = fgIdx;
            fgIdx             = bgIdx;
            bgIdx             = tmp;
        }
        m_fb->drawGlyphCell(col, row, cell.ch, packedColor(fgIdx), packedColor(bgIdx));
    }

    /// @brief Restore the uninverted glyph beneath the current cursor.
    void eraseCursor() noexcept
    {
        if (m_cursorVisible)
            blitCell(m_cursorCol, m_cursorRow, false);
    }

    /// @brief Draw the inverted block cursor when enabled.
    void drawCursor() noexcept
    {
        if (m_cursorVisible)
            blitCell(m_cursorCol, m_cursorRow, true);
    }

    /// @brief Clear a rectangular range of shadow cells and repaint affected framebuffer cells.
    /// @param startCol Starting column.
    /// @param startRow Starting row.
    /// @param endCol Exclusive ending column.
    /// @param endRow Exclusive ending row.
    void eraseGridRange(uint32_t startCol, uint32_t startRow, uint32_t endCol, uint32_t endRow) noexcept
    {
        const TermCell blank { ' ', m_fg, m_bg, 0U };
        const uint32_t cMax = endCol < m_cols ? endCol : m_cols;
        const uint32_t rMax = endRow < m_rows ? endRow : m_rows;
        for (uint32_t r = startRow; r < rMax; ++r) {
            for (uint32_t c = startCol; c < cMax; ++c)
                m_cells[r][c] = blank;
        }
        if (m_blitEnabled && (m_fb != nullptr) && (startCol < cMax) && (startRow < rMax))
            m_fb->fillCellRect(startCol, startRow, cMax - startCol, rMax - startRow, packedColor(m_bg));
    }

    /// @brief Scroll the `RAM` shadow grid up by one row and issue write-only blits.
    void scrollUpOneRow() noexcept
    {
        if (m_rows <= 1U) {
            eraseGridRange(0U, 0U, m_cols, m_rows);
            return;
        }
        for (uint32_t r = 1U; r < m_rows; ++r) {
            for (uint32_t c = 0U; c < m_cols; ++c)
                m_cells[r - 1U][c] = m_cells[r][c];
        }
        const TermCell blank { ' ', m_fg, m_bg, 0U };
        for (uint32_t c = 0U; c < m_cols; ++c)
            m_cells[m_rows - 1U][c] = blank;
        if (m_blitEnabled && (m_fb != nullptr)) {
            for (uint32_t r = 0U; r < m_rows; ++r) {
                for (uint32_t c = 0U; c < m_cols; ++c)
                    blitCell(c, r, false);
            }
        }
    }

    /// @brief Advance the cursor downward by one row, scrolling at the bottom edge.
    void lineFeed() noexcept
    {
        if ((m_cursorRow + 1U) >= m_rows) {
            scrollUpOneRow();
            m_cursorRow = m_rows - 1U;
        } else {
            ++m_cursorRow;
        }
    }

    /// @brief Store one printable ASCII character at the cursor and advance.
    /// @param ch Printable character byte.
    void emitPrintable(char ch) noexcept
    {
        m_cells[m_cursorRow][m_cursorCol] = TermCell { ch, m_fg, m_bg, m_attr };
        blitCell(m_cursorCol, m_cursorRow, false);
        if ((m_cursorCol + 1U) >= m_cols) {
            m_cursorCol = 0U;
            lineFeed();
        } else {
            ++m_cursorCol;
        }
    }

    /// @brief Decode one 3-byte `UTF-8` sequence (`U+2500..U+259F`) to an `ASCII` fallback glyph.
    /// @param b0 First `UTF-8` byte.
    /// @param b1 Second `UTF-8` byte.
    /// @param b2 Third `UTF-8` byte.
    /// @return Mapped printable `ASCII` character, or `'\0'` to ignore.
    static constexpr char mapUtf8GlyphToAscii(uint8_t b0, uint8_t b1, uint8_t b2) noexcept
    {
        if (b0 != 0xE2U)
            return '\0';
        if (b1 == 0x94U) {
            if ((b2 == 0x80U) || (b2 == 0x81U))
                return '-';
            if ((b2 == 0x82U) || (b2 == 0x83U))
                return '|';
            return '+';
        }
        if (b1 == 0x96U) {
            static constexpr char kBlocks[7] = { '_', '.', ':', '-', '=', '+', '*' };
            if ((b2 >= 0x81U) && (b2 <= 0x87U))
                return kBlocks[b2 - 0x81U];
            if ((b2 >= 0x91U) && (b2 <= 0x93U))
                return '.';
            return '#';
        }
        return '\0';
    }

    /// @brief Consume one `UTF-8` lead or continuation byte inside the `Ground` state.
    /// @param u Unsigned byte value.
    /// @return True when consumed as part of a `UTF-8` sequence, false to handle as `ASCII`.
    bool consumeUtf8Byte(uint8_t u) noexcept
    {
        if (m_utf8Len > 0U) {
            if ((u & 0xC0U) == 0x80U) {
                m_utf8Buf[m_utf8Len++] = u;
                if (m_utf8Len >= m_utf8Expected) {
                    const char mapped
                        = (m_utf8Expected == 3U) ? mapUtf8GlyphToAscii(m_utf8Buf[0], m_utf8Buf[1], u) : '\0';
                    m_utf8Len = 0U;
                    if (mapped != '\0')
                        emitPrintable(mapped);
                }
                return true;
            }
            m_utf8Len = 0U;
        }
        if ((u >= 0xC2U) && (u <= 0xDFU)) {
            m_utf8Expected = 2U;
        } else if ((u >= 0xE0U) && (u <= 0xEFU)) {
            m_utf8Expected = 3U;
        } else if ((u >= 0xF0U) && (u <= 0xF4U)) {
            m_utf8Expected = 4U;
        } else {
            return false;
        }
        m_utf8Buf[0] = u;
        m_utf8Len    = 1U;
        return true;
    }

    /// @brief Handle one byte in the `Ground` parser state.
    /// @param ch Incoming byte.
    void processGroundByte(char ch) noexcept
    {
        const uint8_t u = static_cast<uint8_t>(ch);
        if (u == 0x1BU) {
            m_state = ParseState::Esc;
            return;
        }
        if (u == '\r') {
            m_cursorCol = 0U;
        } else if ((u == '\n') || (u == '\f') || (u == '\v')) {
            m_cursorCol = 0U;
            lineFeed();
        } else if (u == '\b') {
            if (m_cursorCol > 0U)
                --m_cursorCol;
        } else if (u == '\t') {
            const uint32_t next = (m_cursorCol + 8U) & ~7U;
            m_cursorCol         = next < m_cols ? next : (m_cols - 1U);
        } else if ((u >= 0x20U) && (u <= 0x7EU)) {
            emitPrintable(ch);
        } else {
            return;
        }
    }

    /// @brief Return one parsed `CSI` parameter with default substitution when zero or absent.
    /// @param idx Zero-based parameter slot.
    /// @param defVal Default value when omitted or zero.
    /// @return Effective parameter value.
    uint32_t csiParamOr(uint32_t idx, uint32_t defVal) const noexcept
    {
        if (idx >= m_csiParamCount)
            return defVal;
        return m_csiParams[idx] == 0U ? defVal : m_csiParams[idx];
    }

    /// @brief Apply one `SGR` foreground or background colour code (`30..37`, `40..47`, `90..97`, `100..107`).
    /// @param code `SGR` parameter value.
    void applySgrColor(uint32_t code) noexcept
    {
        if ((code >= 30U) && (code <= 37U)) {
            m_fg = static_cast<uint8_t>(code - 30U);
        } else if ((code >= 90U) && (code <= 97U)) {
            m_fg = static_cast<uint8_t>((code - 90U) + 8U);
        } else if (code == 39U) {
            m_fg = 7U;
        } else if ((code >= 40U) && (code <= 47U)) {
            m_bg = static_cast<uint8_t>(code - 40U);
        } else if ((code >= 100U) && (code <= 107U)) {
            m_bg = static_cast<uint8_t>((code - 100U) + 8U);
        } else if (code == 49U) {
            m_bg = 0U;
        } else {
            return;
        }
    }

    /// @brief Apply one `SGR` (`CSI ... m`) numeric attribute code.
    /// @param code `SGR` parameter value.
    void applySgrCode(uint32_t code) noexcept
    {
        const uint32_t attr = static_cast<uint32_t>(m_attr);
        switch (code) {
        case 0U:
            m_fg   = 7U;
            m_bg   = 0U;
            m_attr = 0U;
            return;
        case 1U:
            m_attr = static_cast<uint8_t>(attr | static_cast<uint32_t>(kTermAttrBold));
            return;
        case 7U:
            m_attr = static_cast<uint8_t>(attr | static_cast<uint32_t>(kTermAttrReverse));
            return;
        case 22U:
            m_attr = static_cast<uint8_t>(attr & ~static_cast<uint32_t>(kTermAttrBold));
            return;
        case 27U:
            m_attr = static_cast<uint8_t>(attr & ~static_cast<uint32_t>(kTermAttrReverse));
            return;
        default:
            applySgrColor(code);
            return;
        }
    }

    /// @brief Handle `CSI J` (erase display) and `CSI K` (erase line) commands.
    /// @param finalByte Either `'J'` or `'K'`.
    void executeErase(char finalByte) noexcept
    {
        const uint32_t mode = m_csiParamCount > 0U ? m_csiParams[0] : 0U;
        if (finalByte == 'J') {
            if (mode == 2U) {
                eraseGridRange(0U, 0U, m_cols, m_rows);
            } else if (mode == 0U) {
                eraseGridRange(m_cursorCol, m_cursorRow, m_cols, m_cursorRow + 1U);
                eraseGridRange(0U, m_cursorRow + 1U, m_cols, m_rows);
            } else if (mode == 1U) {
                eraseGridRange(0U, 0U, m_cols, m_cursorRow);
                eraseGridRange(0U, m_cursorRow, m_cursorCol + 1U, m_cursorRow + 1U);
            } else {
                return;
            }
            return;
        }
        if (mode == 2U) {
            eraseGridRange(0U, m_cursorRow, m_cols, m_cursorRow + 1U);
        } else if (mode == 0U) {
            eraseGridRange(m_cursorCol, m_cursorRow, m_cols, m_cursorRow + 1U);
        } else if (mode == 1U) {
            eraseGridRange(0U, m_cursorRow, m_cursorCol + 1U, m_cursorRow + 1U);
        } else {
            return;
        }
    }

    /// @brief Handle absolute positioning and save/restore cursor `CSI` finals.
    /// @param finalByte `CSI` final command character (`G`, `H`, `f`, `s`, `u`).
    void executeCursorAbsOrSave(char finalByte) noexcept
    {
        switch (finalByte) {
        case 'G': {
            const uint32_t c = csiParamOr(0U, 1U) - 1U;
            m_cursorCol      = c < m_cols ? c : (m_cols - 1U);
            return;
        }
        case 'H':
        case 'f':
            setCursorOneBased(csiParamOr(0U, 1U), csiParamOr(1U, 1U));
            return;
        case 's':
            m_savedCol = m_cursorCol;
            m_savedRow = m_cursorRow;
            return;
        case 'u':
            m_cursorCol = m_savedCol < m_cols ? m_savedCol : (m_cols - 1U);
            m_cursorRow = m_savedRow < m_rows ? m_savedRow : (m_rows - 1U);
            return;
        default:
            return;
        }
    }

    /// @brief Handle cursor movement `CSI` finals (`A`, `B`, `C`, `D`, `H`, `f`, `s`, `u`).
    /// @param finalByte `CSI` final command character.
    void executeCursorCmd(char finalByte) noexcept
    {
        const uint32_t n = csiParamOr(0U, 1U);
        switch (finalByte) {
        case 'A':
            m_cursorRow = m_cursorRow > n ? (m_cursorRow - n) : 0U;
            return;
        case 'B':
            m_cursorRow = (m_cursorRow + n) < m_rows ? (m_cursorRow + n) : (m_rows - 1U);
            return;
        case 'C':
            m_cursorCol = (m_cursorCol + n) < m_cols ? (m_cursorCol + n) : (m_cols - 1U);
            return;
        case 'D':
            m_cursorCol = m_cursorCol > n ? (m_cursorCol - n) : 0U;
            return;
        default:
            executeCursorAbsOrSave(finalByte);
            return;
        }
    }

    /// @brief Set cursor position from clamped 1-based row and column coordinates.
    /// @param row1 One-based row coordinate.
    /// @param col1 One-based column coordinate.
    void setCursorOneBased(uint32_t row1, uint32_t col1) noexcept
    {
        const uint32_t r = row1 - 1U;
        const uint32_t c = col1 - 1U;
        m_cursorRow      = r < m_rows ? r : (m_rows - 1U);
        m_cursorCol      = c < m_cols ? c : (m_cols - 1U);
    }

    /// @brief Execute a finalised `CSI` sequence.
    /// @param finalByte Final command byte in `0x40..0x7E`.
    void executeCsi(char finalByte) noexcept
    {
        if (m_state == ParseState::CsiPrivate) {
            if ((m_csiParamCount > 0U) && (m_csiParams[0] == 25U)) {
                if (finalByte == 'h')
                    m_cursorVisible = true;
                else if (finalByte == 'l')
                    m_cursorVisible = false;
            }
            return;
        }
        if ((finalByte == 'J') || (finalByte == 'K')) {
            executeErase(finalByte);
            return;
        }
        if (finalByte == 'm') {
            if (m_csiParamCount == 0U) {
                applySgrCode(0U);
                return;
            }
            for (uint32_t i = 0U; i < m_csiParamCount; ++i)
                applySgrCode(m_csiParams[i]);
            return;
        }
        executeCursorCmd(finalByte);
    }

    /// @brief Dispatch one byte through the bounded `VT100` finite state machine.
    /// @param ch Input byte.
    void processByte(char ch) noexcept
    {
        if (static_cast<uint8_t>(ch) == 0x1BU) {
            m_state   = ParseState::Esc;
            m_utf8Len = 0U;
            return;
        }
        if (m_state == ParseState::Ground) {
            if (consumeUtf8Byte(static_cast<uint8_t>(ch)))
                return;
            processGroundByte(ch);
            return;
        }
        if (m_state == ParseState::Esc) {
            m_state = (ch == '[') ? ParseState::Csi : ParseState::Ground;
            if (m_state == ParseState::Csi)
                resetCsi();
            return;
        }
        processCsiByte(ch);
    }

    /// @brief Handle one byte while inside `CsiIgnore` parser state.
    /// @param ch Input byte.
    /// @param u Unsigned byte value.
    void processCsiIgnoreByte(char ch, uint8_t u) noexcept
    {
        if ((u >= 0x40U) && (u <= 0x7EU))
            m_state = ParseState::Ground;
        else if (u < 0x20U)
            processGroundByte(ch);
        else {
            // Sink intermediate and malformed bytes until final byte.
        }
    }

    /// @brief Advance `CSI` parameter state on `';'` without concatenating overflow parameters.
    void handleCsiSemicolon() noexcept
    {
        if (!m_csiHasDigit) {
            if (m_csiParamCount < kMaxCsiParams)
                ++m_csiParamCount;
            else
                m_csiOverflow = true;
        }
        m_csiHasDigit = false;
    }

    /// @brief Check whether `ch` introduces a private `CSI` sequence (`ESC [ ?`).
    /// @param ch Input byte.
    /// @return True when `ch` is `'?'` at the start of a normal `CSI` sequence.
    bool isCsiPrivatePrefix(char ch) const noexcept
    {
        return (ch == '?') && (m_state == ParseState::Csi) && (m_csiParamCount == 0U) && !m_csiHasDigit;
    }

    /// @brief Handle one byte while inside `Csi`, `CsiPrivate`, or `CsiIgnore` parser state.
    /// @param ch Input byte.
    void processCsiByte(char ch) noexcept
    {
        const uint8_t u = static_cast<uint8_t>(ch);
        if (m_state == ParseState::CsiIgnore) {
            processCsiIgnoreByte(ch, u);
            return;
        }
        if (isCsiPrivatePrefix(ch)) {
            m_state = ParseState::CsiPrivate;
            return;
        }
        if ((ch >= '0') && (ch <= '9')) {
            appendCsiDigit(ch);
            return;
        }
        if (ch == ';') {
            handleCsiSemicolon();
            return;
        }
        if ((u >= 0x20U) && (u <= 0x3FU)) {
            m_state = ParseState::CsiIgnore;
            return;
        }
        if ((u >= 0x40U) && (u <= 0x7EU))
            executeCsi(ch);
        m_state = ParseState::Ground;
    }

    /// @brief Append one decimal digit to the active `CSI` parameter slot with clamping.
    /// @param ch ASCII digit character (`'0'..'9'`).
    void appendCsiDigit(char ch) noexcept
    {
        if (!m_csiHasDigit) {
            m_csiHasDigit = true;
            if (m_csiParamCount < kMaxCsiParams)
                ++m_csiParamCount;
            else
                m_csiOverflow = true;
        }
        if (m_csiOverflow || (m_csiParamCount == 0U))
            return;
        const uint32_t slot = m_csiParamCount - 1U;
        const uint32_t next = (m_csiParams[slot] * 10U) + static_cast<uint32_t>(ch - '0');
        m_csiParams[slot]   = next <= kMaxCsiParamValue ? next : kMaxCsiParamValue;
    }

    /// @brief Optional bound framebuffer renderer.
    FramebufferConsole* m_fb { nullptr };
    /// @brief Active terminal columns.
    uint32_t m_cols { 0U };
    /// @brief Active terminal rows.
    uint32_t m_rows { 0U };
    /// @brief Current zero-based cursor column.
    uint32_t m_cursorCol { 0U };
    /// @brief Current zero-based cursor row.
    uint32_t m_cursorRow { 0U };
    /// @brief Saved cursor column for `CSI s`/`CSI u`.
    uint32_t m_savedCol { 0U };
    /// @brief Saved cursor row for `CSI s`/`CSI u`.
    uint32_t m_savedRow { 0U };
    /// @brief Current foreground palette index.
    uint8_t m_fg { 7U };
    /// @brief Current background palette index.
    uint8_t m_bg { 0U };
    /// @brief Current `SGR` attribute flags.
    uint8_t m_attr { 0U };
    /// @brief Cursor visibility flag (`CSI ?25h`/`?25l`).
    bool m_cursorVisible { true };
    /// @brief Flag controlling immediate framebuffer blitting.
    bool m_blitEnabled { false };
    /// @brief Active parser state.
    ParseState m_state { ParseState::Ground };
    /// @brief Buffered `UTF-8` sequence bytes.
    uint8_t m_utf8Buf[4] {};
    /// @brief Number of buffered `UTF-8` bytes.
    uint8_t m_utf8Len { 0U };
    /// @brief Expected length of the active `UTF-8` sequence (`2..4`).
    uint8_t m_utf8Expected { 0U };
    /// @brief Parsed numeric `CSI` parameters.
    uint32_t m_csiParams[kMaxCsiParams] {};
    /// @brief Count of valid entries in `m_csiParams`.
    uint32_t m_csiParamCount { 0U };
    /// @brief True once at least one digit appeared in the current parameter slot.
    bool m_csiHasDigit { false };
    /// @brief True when more than `kMaxCsiParams` parameters were seen in the current `CSI`.
    bool m_csiOverflow { false };
    /// @brief Static `RAM` shadow cell grid avoiding uncached `MMIO` reads.
    TermCell m_cells[kMaxFbRows][kMaxFbCols] {};
};

} // namespace victorios::hal
