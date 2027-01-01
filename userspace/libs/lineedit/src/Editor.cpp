#include "lineedit/Editor.hpp"

#include "lineedit/SafeIo.hpp"

#include <algorithm>

namespace lineedit {

namespace {

/// @brief Find the start offset of the active token ending at `cursor`.
/// @param[in] text Line buffer text.
/// @param[in] cursor Cursor offset.
/// @return Byte offset of token start.
/// @satisfies VICTORIOS-LINEEDIT-022
[[nodiscard]] std::size_t tokenStartAt(std::string_view text, std::size_t cursor) noexcept
{
    const std::size_t clamped { (cursor <= text.size()) ? cursor : text.size() };
    const std::size_t sep { text.substr(0U, clamped).find_last_of(" \t|;&{") };
    return (sep == std::string_view::npos) ? 0U : (sep + 1U);
}

/// @brief Compute the wrapped cursor row offset for `prompt` and `prefix`.
/// @param[in] prompt Active prompt text.
/// @param[in] prefix Buffer slice before the cursor.
/// @param[in] termCols Active terminal width in columns.
/// @return Zero-based row offset from the prompt start line.
/// @satisfies VICTORIOS-LINEEDIT-022
[[nodiscard]] std::size_t computeCursorRow(
    std::string_view prompt, std::string_view prefix, std::size_t termCols) noexcept
{
    const std::size_t safeCols { (termCols == 0U) ? 80U : termCols };
    const std::size_t total { Vt100Renderer::visibleColumnWidth(prompt) + Vt100Renderer::visibleColumnWidth(prefix) };
    return total / safeCols;
}

/// @brief Return whether `byte` is a Unicode continuation byte (`10xxxxxx`).
/// @param[in] byte Raw byte value.
/// @return True for continuation bytes.
/// @satisfies VICTORIOS-LINEEDIT-021
[[nodiscard]] bool isContinuationByte(char byte) noexcept
{
    return (static_cast<std::uint8_t>(byte) & 0xC0U) == 0x80U;
}

/// @brief Format completion menu items into terminal display rows.
/// @param[in] menu Active completion menu state.
/// @return Vector of formatted rows.
/// @satisfies VICTORIOS-LINEEDIT-022
[[nodiscard]] std::vector<std::string> formatMenuRows(const CompletionMenuState& menu)
{
    std::vector<std::string> rows;
    rows.reserve(menu.items.size());
    for (const CompletionItem& item : menu.items) {
        if (item.description.empty()) {
            rows.push_back(item.text);
        } else {
            rows.push_back(item.text + "  - " + item.description);
        }
    }
    return rows;
}

} // namespace

/// @satisfies VICTORIOS-LINEEDIT-021
void LineBuffer::insertChar(char ch)
{
    m_text.insert(m_cursor, 1U, ch);
    ++m_cursor;
}

/// @satisfies VICTORIOS-LINEEDIT-021
void LineBuffer::replace(std::string_view value)
{
    m_text.assign(value);
    m_cursor = m_text.size();
}

/// @satisfies VICTORIOS-LINEEDIT-021
void LineBuffer::backspace()
{
    if (m_cursor == 0U) {
        return;
    }
    const std::size_t end { m_cursor };
    --m_cursor;
    for (std::size_t step { 0U }; (step < 3U) && (m_cursor > 0U) && isContinuationByte(m_text[m_cursor]); ++step) {
        --m_cursor;
    }
    m_text.erase(m_cursor, end - m_cursor);
}

/// @satisfies VICTORIOS-LINEEDIT-021
void LineBuffer::deleteAtCursor()
{
    if (m_cursor >= m_text.size()) {
        return;
    }
    std::size_t end { m_cursor + 1U };
    for (std::size_t step { 0U }; (step < 3U) && (end < m_text.size()) && isContinuationByte(m_text[end]); ++step) {
        ++end;
    }
    m_text.erase(m_cursor, end - m_cursor);
}

/// @satisfies VICTORIOS-LINEEDIT-021
void LineBuffer::killToStart()
{
    if (m_cursor == 0U) {
        return;
    }
    m_text.erase(0U, m_cursor);
    m_cursor = 0U;
}

/// @satisfies VICTORIOS-LINEEDIT-021
void LineBuffer::killToEnd()
{
    if (m_cursor < m_text.size()) {
        m_text.erase(m_cursor);
    }
}

/// @satisfies VICTORIOS-LINEEDIT-021
void LineBuffer::killPrevWord()
{
    std::size_t start { m_cursor };
    while ((start > 0U) && (m_text[start - 1U] == ' ')) {
        --start;
    }
    while ((start > 0U) && (m_text[start - 1U] != ' ')) {
        --start;
    }
    m_text.erase(start, m_cursor - start);
    m_cursor = start;
}

/// @satisfies VICTORIOS-LINEEDIT-021
void LineBuffer::moveLeft() noexcept
{
    if (m_cursor == 0U) {
        return;
    }
    --m_cursor;
    for (std::size_t step { 0U }; (step < 3U) && (m_cursor > 0U) && isContinuationByte(m_text[m_cursor]); ++step) {
        --m_cursor;
    }
}

/// @satisfies VICTORIOS-LINEEDIT-021
void LineBuffer::moveRight() noexcept
{
    if (m_cursor >= m_text.size()) {
        return;
    }
    ++m_cursor;
    std::size_t step { 0U };
    while ((step < 3U) && (m_cursor < m_text.size()) && isContinuationByte(m_text[m_cursor])) {
        ++m_cursor;
        ++step;
    }
}

/// @satisfies VICTORIOS-LINEEDIT-021
void LineBuffer::moveWordLeft() noexcept
{
    while ((m_cursor > 0U) && (m_text[m_cursor - 1U] == ' ')) {
        --m_cursor;
    }
    while ((m_cursor > 0U) && (m_text[m_cursor - 1U] != ' ')) {
        --m_cursor;
    }
}

/// @satisfies VICTORIOS-LINEEDIT-021
void LineBuffer::moveWordRight() noexcept
{
    while ((m_cursor < m_text.size()) && (m_text[m_cursor] == ' ')) {
        ++m_cursor;
    }
    while ((m_cursor < m_text.size()) && (m_text[m_cursor] != ' ')) {
        ++m_cursor;
    }
}

/// @satisfies VICTORIOS-LINEEDIT-021
void LineBuffer::moveHome() noexcept
{
    m_cursor = 0U;
}

/// @satisfies VICTORIOS-LINEEDIT-021
void LineBuffer::moveEnd() noexcept
{
    m_cursor = m_text.size();
}

/// @satisfies VICTORIOS-LINEEDIT-021
void LineBuffer::clear() noexcept
{
    m_text.clear();
    m_cursor = 0U;
}

/// @satisfies VICTORIOS-LINEEDIT-021
std::string_view LineBuffer::text() const noexcept
{
    return m_text;
}

/// @satisfies VICTORIOS-LINEEDIT-021
std::size_t LineBuffer::cursor() const noexcept
{
    return m_cursor;
}

/// @satisfies VICTORIOS-LINEEDIT-022
LineEditor::LineEditor(HistoryStore& history, const CompletionRegistry& completions)
    : m_history(history)
    , m_completions(completions)
{
}

/// @satisfies VICTORIOS-LINEEDIT-022
void LineEditor::setHighlighter(HighlightFn fn)
{
    m_highlighter = std::move(fn);
}

/// @satisfies VICTORIOS-LINEEDIT-022
void LineEditor::setKnownCommands(std::vector<std::string> commands)
{
    m_knownCommands = std::move(commands);
}

/// @satisfies VICTORIOS-LINEEDIT-022
void LineEditor::setExtraCompleter(ExtraCompleteFn fn)
{
    m_extraCompleter = std::move(fn);
}

/// @satisfies VICTORIOS-LINEEDIT-022
void LineEditor::redraw(std::string_view prompt, TerminalIo& io)
{
    const std::string_view text { m_buffer.text() };
    std::string suggestion;
    if (!m_searchMode && !text.empty()) {
        const std::optional<std::string_view> match { m_history.suggestPrefix(text) };
        if (match.has_value() && (match->size() > text.size())) {
            suggestion = std::string(match->substr(text.size()));
        }
    }
    const std::vector<HighlightSpan> spans {
        ((m_highlighter != nullptr) && (!m_searchMode)) ? m_highlighter(text) : std::vector<HighlightSpan> {}
    };
    std::vector<std::string> menuRows;
    std::string activePrompt { prompt };
    if (m_searchMode) {
        activePrompt = "(fuzzy-search) `" + sanitiseTerminalText(m_searchQuery) + "`: ";
        const std::vector<FuzzyMatch> hits { m_history.fuzzySearch(m_searchQuery, 8U) };
        for (const FuzzyMatch& hit : hits) {
            menuRows.push_back(hit.text);
        }
    } else if (m_menu.active) {
        menuRows = formatMenuRows(m_menu);
    } else {
        // Leave menuRows empty when neither search nor completion is active.
    }
    const RenderFrame frame { activePrompt, text, m_buffer.cursor(), suggestion, &spans, &menuRows,
        m_menu.selectedIndex, m_lastCursorRow };
    const TerminalSize term { io.querySize() };
    const bool ok { io.writeAll(Vt100Renderer::renderFrame(frame, term.cols)) };
    m_lastCursorRow = computeCursorRow(activePrompt, text.substr(0U, m_buffer.cursor()), term.cols);
    if (!ok) {
        return;
    }
}

/// @satisfies VICTORIOS-LINEEDIT-022
void LineEditor::redrawFinal(std::string_view prompt, TerminalIo& io)
{
    const std::string_view text { m_buffer.text() };
    const std::vector<HighlightSpan> spans { (m_highlighter != nullptr) ? m_highlighter(text)
                                                                        : std::vector<HighlightSpan> {} };
    const std::vector<std::string> emptyMenu;
    const RenderFrame frame { prompt, text, text.size(), "", &spans, &emptyMenu, 0U, m_lastCursorRow };
    const TerminalSize term { io.querySize() };
    const bool ok { io.writeAll(Vt100Renderer::renderFrame(frame, term.cols)) };
    m_lastCursorRow = 0U;
    if (!ok) {
        return;
    }
}

/// @satisfies VICTORIOS-LINEEDIT-022
void LineEditor::acceptMenuSelection()
{
    const std::optional<std::string_view> chosen { m_menu.selectedText() };
    if (!chosen.has_value()) {
        return;
    }
    const std::string_view text { m_buffer.text() };
    const std::size_t start { (m_menu.prefixStart <= text.size()) ? m_menu.prefixStart : text.size() };
    const std::size_t cursor { m_buffer.cursor() };
    std::string updated { text.substr(0U, start) };
    updated.append(*chosen);
    updated.append(text.substr(cursor));
    const std::size_t newCursor { start + chosen->size() };
    m_buffer.replace(updated);
    while (m_buffer.cursor() > newCursor) {
        m_buffer.moveLeft();
    }
    m_menu.dismiss();
}

/// @satisfies VICTORIOS-LINEEDIT-022
void LineEditor::handleTab()
{
    if (m_menu.active) {
        m_menu.next();
        return;
    }
    std::vector<CompletionItem> candidates { m_completions.complete(
        m_buffer.text(), m_buffer.cursor(), m_knownCommands) };
    if (m_extraCompleter != nullptr) {
        const std::vector<CompletionItem> extra { m_extraCompleter(m_buffer.text()) };
        for (const CompletionItem& item : extra) {
            candidates.push_back(item);
        }
    }
    if (candidates.size() == 1U) {
        m_menu.open(candidates, tokenStartAt(m_buffer.text(), m_buffer.cursor()));
        acceptMenuSelection();
        return;
    }
    m_menu.open(candidates, tokenStartAt(m_buffer.text(), m_buffer.cursor()));
}

/// @satisfies VICTORIOS-LINEEDIT-022
void LineEditor::handleVertical(bool up)
{
    if (m_menu.active) {
        if (up) {
            m_menu.prev();
        } else {
            m_menu.next();
        }
        return;
    }
    const std::vector<std::string>& entries { m_history.entries() };
    if (up) {
        if (m_historyIndex == 0U) {
            return;
        }
        if (m_historyIndex == entries.size()) {
            m_savedDraft = std::string(m_buffer.text());
        }
        --m_historyIndex;
        m_buffer.replace(entries[m_historyIndex]);
    } else {
        if (m_historyIndex >= entries.size()) {
            return;
        }
        ++m_historyIndex;
        m_buffer.replace((m_historyIndex == entries.size()) ? m_savedDraft : entries[m_historyIndex]);
    }
}

/// @satisfies VICTORIOS-LINEEDIT-022
void LineEditor::handleSearchKey(const KeyEvent& event)
{
    if (event.kind == KeyKind::Char) {
        m_searchQuery.push_back(event.ch);
    } else if ((event.kind == KeyKind::Backspace) && !m_searchQuery.empty()) {
        m_searchQuery.pop_back();
    } else if ((event.kind == KeyKind::Enter) || (event.kind == KeyKind::Escape) || (event.kind == KeyKind::CtrlC)) {
        if (event.kind == KeyKind::Enter) {
            const std::vector<FuzzyMatch> hits { m_history.fuzzySearch(m_searchQuery, 1U) };
            if (!hits.empty()) {
                m_buffer.replace(hits[0].text);
            }
        }
        m_searchMode = false;
        m_searchQuery.clear();
    } else {
        return;
    }
}

/// @brief Move cursor right or accept an active prefix autosuggestion.
/// @param[in,out] buffer Editable line buffer.
/// @param[in] history History store providing prefix suggestions.
/// @param[in] endKey True when triggered by the `End` key.
/// @satisfies VICTORIOS-LINEEDIT-022
void acceptSuggestionOrMove(LineBuffer& buffer, const HistoryStore& history, bool endKey)
{
    if (buffer.cursor() == buffer.text().size()) {
        const std::optional<std::string_view> match { history.suggestPrefix(buffer.text()) };
        if (match.has_value()) {
            buffer.replace(*match);
            return;
        }
    }
    if (endKey) {
        buffer.moveEnd();
    } else {
        buffer.moveRight();
    }
}

/// @satisfies VICTORIOS-LINEEDIT-022
bool LineEditor::handleNavigationKey(const KeyEvent& event)
{
    if (event.kind == KeyKind::Left) {
        m_buffer.moveLeft();
        return true;
    }
    if (event.kind == KeyKind::WordLeft) {
        m_buffer.moveWordLeft();
        return true;
    }
    if (event.kind == KeyKind::WordRight) {
        m_buffer.moveWordRight();
        return true;
    }
    if ((event.kind == KeyKind::Right) || (event.kind == KeyKind::End)) {
        acceptSuggestionOrMove(m_buffer, m_history, event.kind == KeyKind::End);
        return true;
    }
    if ((event.kind == KeyKind::Home) || (event.kind == KeyKind::CtrlA)) {
        m_buffer.moveHome();
        return true;
    }
    if (event.kind == KeyKind::CtrlE) {
        m_buffer.moveEnd();
        return true;
    }
    if ((event.kind == KeyKind::Up) || (event.kind == KeyKind::Down)) {
        handleVertical(event.kind == KeyKind::Up);
        return true;
    }
    return false;
}

/// @satisfies VICTORIOS-LINEEDIT-022
std::optional<ReadResult> LineEditor::handleKey(const KeyEvent& event, TerminalIo& io)
{
    if (handleNavigationKey(event)) {
        return std::nullopt;
    }
    if (event.kind == KeyKind::Char) {
        m_menu.dismiss();
        m_buffer.insertChar(event.ch);
        return std::nullopt;
    }
    if (event.kind == KeyKind::Enter) {
        if (m_menu.active) {
            acceptMenuSelection();
            return std::nullopt;
        }
        return ReadResult { ReadStatus::Line, std::string(m_buffer.text()) };
    }
    if ((event.kind == KeyKind::Backspace) || (event.kind == KeyKind::Delete)) {
        m_menu.dismiss();
        if (event.kind == KeyKind::Backspace) {
            m_buffer.backspace();
        } else {
            m_buffer.deleteAtCursor();
        }
        return std::nullopt;
    }
    if ((event.kind == KeyKind::Tab) || (event.kind == KeyKind::ShiftTab)) {
        if (event.kind == KeyKind::Tab) {
            handleTab();
        } else {
            m_menu.prev();
        }
        return std::nullopt;
    }
    return handleControlKey(event, io);
}

/// @satisfies VICTORIOS-LINEEDIT-022
std::optional<ReadResult> LineEditor::handleControlKey(const KeyEvent& event, TerminalIo& io)
{
    if (event.kind == KeyKind::CtrlU) {
        m_buffer.killToStart();
        return std::nullopt;
    }
    if (event.kind == KeyKind::CtrlK) {
        m_buffer.killToEnd();
        return std::nullopt;
    }
    if (event.kind == KeyKind::CtrlW) {
        m_buffer.killPrevWord();
        return std::nullopt;
    }
    if (event.kind == KeyKind::CtrlL) {
        m_lastCursorRow = 0U;
        return io.writeAll(Vt100Renderer::clearScreenSequence()) ? std::optional<ReadResult> {}
                                                                 : std::optional<ReadResult> {};
    }
    if (event.kind == KeyKind::CtrlR) {
        m_searchMode = true;
        m_searchQuery.clear();
        m_menu.dismiss();
        return std::nullopt;
    }
    if (event.kind == KeyKind::CtrlC) {
        m_menu.dismiss();
        m_buffer.clear();
        return ReadResult { ReadStatus::Interrupted, "" };
    }
    if (event.kind == KeyKind::CtrlD) {
        if (m_buffer.text().empty()) {
            return ReadResult { ReadStatus::EndOfFile, "" };
        }
        m_buffer.deleteAtCursor();
        return std::nullopt;
    }
    if (event.kind == KeyKind::Escape) {
        m_menu.dismiss();
    }
    return std::nullopt;
}

/// @satisfies VICTORIOS-LINEEDIT-022
ReadResult LineEditor::readLine(std::string_view prompt, TerminalIo& io)
{
    m_buffer.clear();
    m_menu.dismiss();
    m_searchMode = false;
    m_searchQuery.clear();
    m_historyIndex = m_history.entries().size();
    m_savedDraft.clear();
    m_lastCursorRow = 0U;
    Vt100Decoder decoder;
    redraw(prompt, io);
    std::uint8_t byte { 0U };
    while (io.readByte(byte)) {
        std::optional<KeyEvent> event { decoder.feed(byte) };
        if ((!event.has_value()) && decoder.hasPendingEscape() && (!io.waitForByte(25))) {
            event = decoder.flushPendingEscape();
        }
        if (!event.has_value()) {
            continue;
        }
        if (m_searchMode) {
            handleSearchKey(*event);
        } else {
            const std::optional<ReadResult> done { handleKey(*event, io) };
            if (done.has_value()) {
                redrawFinal(prompt, io);
                const bool wroteNl { io.writeAll("\r\n") };
                if (!wroteNl) {
                    return *done;
                }
                return *done;
            }
        }
        redraw(prompt, io);
    }
    return ReadResult { ReadStatus::EndOfFile, "" };
}

} // namespace lineedit
