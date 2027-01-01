#include "victorios/hal/Vt100Terminal.hpp"

#include <gtest/gtest.h>
#include <memory>
#include <vector>

using victorios::hal::ansiPaletteRgb;
using victorios::hal::FramebufferConsole;
using victorios::hal::FramebufferSurface;
using victorios::hal::kTermAttrBold;
using victorios::hal::kTermAttrReverse;
using victorios::hal::PixelOrder;
using victorios::hal::Vt100Terminal;

TEST(Vt100TerminalTest, WritesControlsWrapsAndScrolls)
{
    auto term = std::make_unique<Vt100Terminal>();
    std::vector<uint32_t> pixels(160U * 64U, 0U);
    FramebufferConsole fb;
    ASSERT_TRUE(fb.initialize(FramebufferSurface { pixels.data(), 160U, 64U, 160U, PixelOrder::Bgrx32 }));

    term->initialize(&fb);
    EXPECT_EQ(term->cols(), 20U);
    EXPECT_EQ(term->rows(), 4U);
    EXPECT_TRUE(term->cursorVisible());

    term->write("A\tB\bC\rD\nE\nF\nG\nH");
    EXPECT_EQ(term->cursorRow(), 3U);
    EXPECT_EQ(term->cursorCol(), 1U);
    EXPECT_EQ(term->cellAt(0U, 3U).ch, 'H');
    EXPECT_EQ(term->cellAt(99U, 99U).ch, ' ');

    // Wrap across end of line triggers automatic scroll.
    term->write("\x1b[4;19HXYZ");
    EXPECT_EQ(term->cursorRow(), 3U);
    EXPECT_EQ(term->cursorCol(), 1U);
}

TEST(Vt100TerminalTest, HandlesCsiCursorEraseSgrAndShadowRedraw)
{
    auto term = std::make_unique<Vt100Terminal>();
    std::vector<uint32_t> pixels(160U * 64U, 0U);
    FramebufferConsole fb;
    ASSERT_TRUE(fb.initialize(FramebufferSurface { pixels.data(), 160U, 64U, 160U, PixelOrder::Rgbx32 }));
    term->initialize(&fb);

    term->write("\x1b[1;33;44mHi\x1b[7m!\x1b[22;27;39;49m");
    EXPECT_EQ(term->cellAt(0U, 0U).fg, 3U);
    EXPECT_EQ(term->cellAt(0U, 0U).bg, 4U);
    EXPECT_NE(term->cellAt(0U, 0U).attr & kTermAttrBold, 0U);
    EXPECT_NE(term->cellAt(2U, 0U).attr & kTermAttrReverse, 0U);

    term->write("\x1b[91;102m*\x1b[m");
    EXPECT_EQ(term->cellAt(3U, 0U).fg, 9U);
    EXPECT_EQ(term->cellAt(3U, 0U).bg, 10U);

    term->write("\x1b[2;3H\x1b[s\x1b[1B\x1b[2C\x1b[1A\x1b[1D");
    EXPECT_EQ(term->cursorRow(), 1U);
    EXPECT_EQ(term->cursorCol(), 3U);
    term->write("\x1b[u");
    EXPECT_EQ(term->cursorRow(), 1U);
    EXPECT_EQ(term->cursorCol(), 2U);

    // Cursor visibility toggle, erase line/display, and malformed escape recovery.
    term->write("\x1b[?25l");
    EXPECT_FALSE(term->cursorVisible());
    term->write("\x1b[?25h");
    EXPECT_TRUE(term->cursorVisible());
    term->write("\x1b[0K\x1b[1K\x1b[2K\x1b[0J\x1b[1J\x1b[2J");
    term->write("\x1bX\x1b[999999;888888H\x1b[");
    EXPECT_EQ(term->cursorRow(), 3U);
    EXPECT_EQ(term->cursorCol(), 19U);

    // Verify overlay isolation: disable blitting, write text, wipe FB, then redrawAll().
    term->setBlitEnabled(false);
    term->write("\x1b[1;1HSaved");
    fb.clear(0x112233U);
    term->redrawAll();
    EXPECT_EQ(term->cellAt(0U, 0U).ch, 'S');
    EXPECT_NE(pixels[0], 0x112233U);
    EXPECT_EQ(ansiPaletteRgb(0U).r, 0x0CU);
    term->putChar('!');
    EXPECT_EQ(term->cellAt(5U, 0U).ch, '!');
}

TEST(Vt100TerminalTest, HeadlessClampingAndSingleRowScroll)
{
    auto term = std::make_unique<Vt100Terminal>();
    term->initialize(nullptr, 0U, 0U);
    EXPECT_EQ(term->cols(), 1U);
    EXPECT_EQ(term->rows(), 1U);
    term->write("AB\nC");
    EXPECT_EQ(term->cursorCol(), 0U);
    EXPECT_EQ(term->cursorRow(), 0U);
    term->redrawAll();
}

TEST(Vt100TerminalTest, SinksCsiIntermediateAndIgnoresOverflowParams)
{
    auto term = std::make_unique<Vt100Terminal>();
    term->initialize(nullptr, 20U, 4U);
    // Intermediate byte sequence ESC[1;2 q and malformed private byte ESC[1?2m must not leak text.
    term->write("\x1b[1;2 q\x1b[1?2mZ");
    EXPECT_EQ(term->cellAt(0U, 0U).ch, 'Z');
    // More than 4 SGR parameters must not concatenate parameter 5 onto slot 3 (fg=33, bg=44, not 447).
    term->write("\x1b[0;1;33;44;7mX");
    EXPECT_EQ(term->cellAt(1U, 0U).ch, 'X');
    EXPECT_EQ(term->cellAt(1U, 0U).fg, 3U);
    EXPECT_EQ(term->cellAt(1U, 0U).bg, 4U);
}
