#include "tui/Canvas.hpp"
#include "tui/GraphWidgets.hpp"
#include "tui/KeyDecoder.hpp"
#include "tui/Layout.hpp"
#include "tui/StyleEncoder.hpp"
#include "tui/TableWidget.hpp"
#include "tui/TerminalSession.hpp"
#include "tui/Vt100Emitter.hpp"

#include <gtest/gtest.h>

#include <array>
#include <chrono>
#include <csignal>
#include <cstdint>
#include <string>
#include <vector>

namespace {

TEST(TuiCanvasTest, ClampsBoundsAndClipsOutOfRangeWrites)
{
    tui::Canvas tiny(0U, 0U);
    EXPECT_EQ(tiny.cols(), 1U);
    EXPECT_EQ(tiny.rows(), 1U);

    tui::Canvas huge(999U, 999U);
    EXPECT_EQ(huge.cols(), tui::kMaxCanvasCols);
    EXPECT_EQ(huge.rows(), tui::kMaxCanvasRows);

    tui::Canvas canvas(10U, 4U);
    canvas.putCell(-1, 0, "X");
    canvas.putCell(10, 0, "X");
    canvas.putCell(0, -1, "X");
    canvas.putCell(0, 4, "X");
    canvas.putText(7, 1, "ABCDE");
    EXPECT_EQ(canvas.rowText(1).substr(7U, 3U), "ABC");
    EXPECT_EQ(canvas.cellAt(10, 1).utf8[0], ' ');

    canvas.putText(0, 2,
        std::string("A\x1b"
                    "B\nC",
            5U));
    EXPECT_EQ(canvas.rowText(2).substr(0U, 5U), "A B C");
}

TEST(TuiEmitterTest, DiffEmitsMinimalUpdateWithinTenMilliseconds)
{
    tui::Canvas prev(128U, 48U);
    tui::Canvas curr(128U, 48U);
    prev.putText(0, 0, "VictoriOS vtop");
    prev.putText(20, 10, "_________");
    curr.putText(0, 0, "VictoriOS vtop");
    curr.putText(20, 10, "CPU 42.5%");

    tui::Vt100Emitter emitter(tui::RenderOptions { false, false });
    const std::string full = emitter.fullFrame(curr);
    EXPECT_FALSE(full.empty());

    const auto start       = std::chrono::steady_clock::now();
    const std::string diff = emitter.diffFrame(prev, curr);
    const auto end         = std::chrono::steady_clock::now();
    const auto ms          = std::chrono::duration_cast<std::chrono::milliseconds>(end - start).count();

    EXPECT_LE(ms, 10);
    EXPECT_LT(diff.size(), full.size());
    EXPECT_NE(diff.find("CPU 42.5%"), std::string::npos);

    const std::string noChange = emitter.diffFrame(curr, curr);
    EXPECT_TRUE(noChange.empty());
}

TEST(TuiStyleTest, NoColourSuppressesEscapesAndAsciiSubstitutesGlyphs)
{
    EXPECT_TRUE(tui::StyleEncoder::resolveNoColour(true, nullptr));
    EXPECT_TRUE(tui::StyleEncoder::resolveNoColour(false, "1"));
    EXPECT_FALSE(tui::StyleEncoder::resolveNoColour(false, ""));
    EXPECT_FALSE(tui::StyleEncoder::resolveNoColour(false, nullptr));

    tui::StyleEncoder noColourEnc(tui::RenderOptions { true, true });
    tui::CellStyle styled {};
    styled.foreground = tui::Colour::Red;
    styled.background = tui::Colour::Blue;
    styled.bold       = true;

    std::string sgr {};
    noColourEnc.appendSgr(styled, sgr);
    EXPECT_EQ(sgr, "\x1b[0;1m");

    for (std::uint8_t idx = 0U; idx < 16U; ++idx) {
        const auto glyph = noColourEnc.glyphFor(static_cast<tui::GlyphKind>(idx));
        ASSERT_EQ(glyph.size(), 1U);
        EXPECT_GE(static_cast<unsigned char>(glyph[0]), 0x20U);
        EXPECT_LE(static_cast<unsigned char>(glyph[0]), 0x7EU);
    }
}

TEST(TuiLayoutTest, ConservesAreaExactlyAcrossHorizontalAndVerticalSplits)
{
    const tui::Rect root { 0, 0, 128, 48 };
    const std::array<std::uint32_t, 3U> weights = { 3U, 2U, 2U };
    const auto horiz                            = tui::Layout::splitHorizontal(root, weights);
    ASSERT_EQ(horiz.size(), 3U);

    int widthSum  = 0;
    int expectedX = 0;
    for (const auto& r : horiz) {
        EXPECT_EQ(r.x, expectedX);
        EXPECT_EQ(r.height, 48);
        widthSum += r.width;
        expectedX += r.width;
    }
    EXPECT_EQ(widthSum, 128);

    const auto vert = tui::Layout::splitVertical(root, weights);
    ASSERT_EQ(vert.size(), 3U);
    int heightSum = 0;
    for (const auto& r : vert)
        heightSum += r.height;
    EXPECT_EQ(heightSum, 48);

    const tui::Rect shrunk = tui::Layout::inset(tui::Rect { 2, 3, 1, 1 }, 5);
    EXPECT_TRUE(shrunk.empty());
}

TEST(TuiWidgetsTest, DrawsBoxBarSparklineAndTruncatedTable)
{
    tui::Canvas canvas(40U, 10U);
    tui::StyleEncoder enc(tui::RenderOptions { true, true });

    const tui::Rect inner = tui::drawBox(canvas, tui::Rect { 0, 0, 40, 10 }, "Metrics", enc);
    EXPECT_EQ(inner.width, 38);
    EXPECT_EQ(inner.height, 8);
    EXPECT_NE(canvas.rowText(0).find("Metrics"), std::string::npos);

    tui::drawBar(canvas, tui::Rect { inner.x, inner.y, 10, 1 }, 50.0, enc);
    EXPECT_EQ(canvas.rowText(inner.y).substr(static_cast<std::size_t>(inner.x), 10U), "#####.....");

    const std::array<double, 4U> series = { 0.0, 50.0, 100.0, 25.0 };
    tui::drawSparkline(canvas, tui::Rect { inner.x, inner.y + 1, 4, 1 }, series, 100.0, enc);
    const std::string spark = canvas.rowText(inner.y + 1).substr(static_cast<std::size_t>(inner.x), 4U);
    EXPECT_EQ(spark[0], '_');
    EXPECT_EQ(spark[2], '#');

    EXPECT_EQ(tui::TableWidget::truncateCell("very_long_process_name", 10), "very_lo...");
    EXPECT_EQ(tui::TableWidget::truncateCell("abc", 2), "ab");

    tui::TableView table {};
    table.columns           = { tui::TableColumn { "PID", 5, tui::ColumnAlign::Right },
        tui::TableColumn { "CMD", 0, tui::ColumnAlign::Left } };
    table.rows              = { { "1", "init" }, { "42", "very_long_command_line_name_for_truncation_test" } };
    table.selectedRow       = 1U;
    table.highlightSelected = true;

    tui::TableWidget::render(canvas, tui::Rect { inner.x, inner.y + 2, 20, 4 }, table);
    EXPECT_NE(canvas.rowText(inner.y + 2).find("PID"), std::string::npos);
    EXPECT_NE(canvas.rowText(inner.y + 4).find("..."), std::string::npos);
    EXPECT_TRUE(canvas.cellAt(inner.x, inner.y + 4).style.reverse);

    // Selection past the visible window must auto-scroll the selected row into view.
    table.rows.push_back({ "50", "row_three" });
    table.rows.push_back({ "60", "row_four" });
    table.rows.push_back({ "70", "row_five" });
    table.scrollOffset = 0U;
    table.selectedRow  = 4U;
    tui::TableWidget::render(canvas, tui::Rect { inner.x, inner.y + 2, 20, 3 }, table);
    EXPECT_NE(canvas.rowText(inner.y + 4).find("row_five"), std::string::npos);
    EXPECT_TRUE(canvas.cellAt(inner.x, inner.y + 4).style.reverse);
}

TEST(TuiKeyDecoderTest, DecodesVt100NavigationAndFuzzesMalformedStreams)
{
    tui::KeyDecoder dec {};
    EXPECT_EQ(dec.feedByte('q', 10ULL), (tui::KeyEvent { tui::KeyKind::Char, 'q' }));
    EXPECT_EQ(dec.feedByte(0x03U, 10ULL), (tui::KeyEvent { tui::KeyKind::CtrlC, '\0' }));
    EXPECT_EQ(dec.feedByte('\r', 10ULL), (tui::KeyEvent { tui::KeyKind::Enter, '\0' }));

    // Up arrow: ESC [ A
    EXPECT_FALSE(dec.feedByte(0x1BU, 100ULL).has_value());
    EXPECT_FALSE(dec.feedByte('[', 101ULL).has_value());
    EXPECT_EQ(dec.feedByte('A', 102ULL), (tui::KeyEvent { tui::KeyKind::Up, '\0' }));

    // PageDown: ESC [ 6 ~
    EXPECT_FALSE(dec.feedByte(0x1BU, 200ULL).has_value());
    EXPECT_FALSE(dec.feedByte('[', 201ULL).has_value());
    EXPECT_FALSE(dec.feedByte('6', 202ULL).has_value());
    EXPECT_EQ(dec.feedByte('~', 203ULL), (tui::KeyEvent { tui::KeyKind::PageDown, '\0' }));

    // Standalone Escape expires after 50 ms.
    EXPECT_FALSE(dec.feedByte(0x1BU, 300ULL).has_value());
    EXPECT_FALSE(dec.flushTimeout(340ULL).has_value());
    EXPECT_EQ(dec.flushTimeout(350ULL), (tui::KeyEvent { tui::KeyKind::Escape, '\0' }));

    // Bounded fuzz sweep across deterministic pseudo-random byte sequences.
    std::uint32_t state = 0x12345678U;
    for (int i = 0; i < 4096; ++i) {
        state = static_cast<std::uint32_t>(
            (static_cast<std::uint64_t>(state) * 1664525ULL + 1013904223ULL) & 0xFFFFFFFFULL);
        const auto byte = static_cast<std::uint8_t>((state >> 24U) & 0xFFU);
        const auto ev   = dec.feedByte(byte, static_cast<std::uint64_t>(i));
        if (ev.has_value() && (ev->kind == tui::KeyKind::Char)) {
            EXPECT_GE(static_cast<unsigned char>(ev->ch), 0x20U);
            EXPECT_LE(static_cast<unsigned char>(ev->ch), 0x7EU);
        }
        if ((i % 31) == 0) {
            const auto flushed = dec.flushTimeout(static_cast<std::uint64_t>(i) + 60ULL);
            if (flushed.has_value())
                EXPECT_EQ(flushed->kind, tui::KeyKind::Escape);
        }
    }
}

TEST(TuiCanvasTest, FiltersEightBitAndUtf8C1Controls)
{
    tui::Canvas canvas(16U, 2U);
    canvas.putCell(0, 0, "\x9B", tui::CellStyle {});
    EXPECT_EQ(canvas.cellAt(0, 0).utf8[0], ' ');
    canvas.putCell(1, 0, "\xC2\x9B", tui::CellStyle {});
    EXPECT_EQ(canvas.cellAt(1, 0).utf8[0], ' ');
    canvas.putCell(2, 0, "\x1B]", tui::CellStyle {});
    EXPECT_EQ(canvas.cellAt(2, 0).utf8[0], ' ');
    canvas.putClippedText(0, 1, 8, "ok\x9B\xC2\x9D!", tui::CellStyle {});
    EXPECT_EQ(canvas.rowText(1).substr(0U, 5U), "ok  !");
}

TEST(TuiSessionTest, TracksSignalsAndRestoresGracefullyOnNonTty)
{
    tui::TerminalSession::resetSignalsForTest();
    {
        tui::TerminalSession session(-1, -1);
        EXPECT_TRUE(session.enter());
        EXPECT_TRUE(session.isActive());
        const tui::TerminalSize sz = session.querySize();
        EXPECT_EQ(sz.cols, 80U);
        EXPECT_EQ(sz.rows, 24U);
        EXPECT_FALSE(tui::TerminalSession::consumeResize());
        EXPECT_FALSE(tui::TerminalSession::terminationRequested());
        session.restore();
        EXPECT_FALSE(session.isActive());
    }
}

} // namespace
