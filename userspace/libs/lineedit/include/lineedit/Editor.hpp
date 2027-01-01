#pragma once

#include "lineedit/Completion.hpp"
#include "lineedit/History.hpp"
#include "lineedit/Vt100.hpp"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace lineedit {

/// @brief Callback classifying line buffer bytes into semantic highlight spans.
/// @satisfies VICTORIOS-LINEEDIT-019
using HighlightFn = std::function<std::vector<HighlightSpan>(std::string_view)>;

/// @brief Callback supplying supplemental completion items for the active line.
/// @satisfies VICTORIOS-LINEEDIT-019
using ExtraCompleteFn = std::function<std::vector<CompletionItem>(std::string_view)>;

/// @brief Termination status returned by `LineEditor::readLine`.
/// @satisfies VICTORIOS-LINEEDIT-019
enum class ReadStatus : std::uint8_t {
    Line, ///< User committed a line with Enter.
    Interrupted, ///< User cancelled the line with `Ctrl-C`.
    EndOfFile ///< User pressed `Ctrl-D` on an empty buffer or input closed.
};

/// @brief Result record returned by one interactive `readLine` call.
/// @satisfies VICTORIOS-LINEEDIT-019
struct ReadResult final {
    /// @brief Outcome status of the read session.
    ReadStatus status { ReadStatus::EndOfFile };
    /// @brief Committed line text when `status == ReadStatus::Line`.
    std::string line;
};

/// @brief Bounded editable line buffer keeping `cursor <= text.size()` at all times.
/// @satisfies VICTORIOS-LINEEDIT-019
class LineBuffer final {
public:
    /// @brief Insert one character at the cursor and advance the cursor.
    /// @param[in] ch Character byte to insert.
    void insertChar(char ch);

    /// @brief Replace the full buffer text and place the cursor at the end.
    /// @param[in] value Replacement text.
    void replace(std::string_view value);

    /// @brief Delete one byte immediately before the cursor.
    void backspace();

    /// @brief Delete one byte at the cursor position.
    void deleteAtCursor();

    /// @brief Erase all bytes from the start of the buffer to the cursor.
    void killToStart();

    /// @brief Erase all bytes from the cursor to the end of the buffer.
    void killToEnd();

    /// @brief Erase the word immediately preceding the cursor.
    void killPrevWord();

    /// @brief Move the cursor left by one byte when above zero.
    void moveLeft() noexcept;

    /// @brief Move the cursor right by one character when below text length.
    void moveRight() noexcept;

    /// @brief Move the cursor left to the start of the previous word.
    void moveWordLeft() noexcept;

    /// @brief Move the cursor right to the end of the next word.
    void moveWordRight() noexcept;

    /// @brief Move the cursor to byte offset zero.
    void moveHome() noexcept;

    /// @brief Move the cursor to `text().size()`.
    void moveEnd() noexcept;

    /// @brief Clear the buffer text and reset the cursor to zero.
    void clear() noexcept;

    /// @brief Return read-only access to the buffer contents.
    /// @return Buffer string view.
    [[nodiscard]] std::string_view text() const noexcept;

    /// @brief Return the current byte cursor offset.
    /// @return Cursor offset inside `[0, text().size()]`.
    [[nodiscard]] std::size_t cursor() const noexcept;

private:
    /// @brief Editable line text storage.
    std::string m_text;
    /// @brief Cursor byte offset invariant: `m_cursor <= m_text.size()`.
    std::size_t m_cursor { 0U };
};

/// @brief Interactive line editor combining highlighting, autosuggestions, history search, and menus.
/// @satisfies VICTORIOS-LINEEDIT-020
class LineEditor final {
public:
    /// @brief Construct an editor wired to caller-owned history and completion stores.
    /// @param[in,out] history Persistent history store.
    /// @param[in] completions Declarative completion registry.
    explicit LineEditor(HistoryStore& history, const CompletionRegistry& completions);

    /// @brief Install the live syntax highlighting classifier callback.
    /// @param[in] fn Pure highlight callback invoked on every redraw.
    void setHighlighter(HighlightFn fn);

    /// @brief Update the list of known builtin and executable command names.
    /// @param[in] commands Command name list used for first-token completion.
    void setKnownCommands(std::vector<std::string> commands);

    /// @brief Install a supplemental completion callback invoked on tab presses.
    /// @param[in] fn Callback returning extra completion candidates.
    void setExtraCompleter(ExtraCompleteFn fn);

    /// @brief Read one interactive line using `prompt` and `io`.
    /// @param[in] prompt Rendered prompt string prefix.
    /// @param[in,out] io Terminal input/output adapter.
    /// @return `ReadResult` indicating line commit, interrupt, or end of file.
    [[nodiscard]] ReadResult readLine(std::string_view prompt, TerminalIo& io);

private:
    /// @brief Render the current buffer, suggestion, highlight spans, and menu state.
    /// @param[in] prompt Active prompt string.
    /// @param[in,out] io Output terminal adapter.
    void redraw(std::string_view prompt, TerminalIo& io);

    /// @brief Render the committed buffer without suggestions or completion menus.
    /// @param[in] prompt Active prompt string.
    /// @param[in,out] io Output terminal adapter.
    void redrawFinal(std::string_view prompt, TerminalIo& io);

    /// @brief Apply a single decoded key event during normal editing mode.
    /// @param[in] event Decoded key event.
    /// @param[in,out] io Terminal adapter.
    /// @return Optional final `ReadResult` when reading finishes.
    [[nodiscard]] std::optional<ReadResult> handleKey(const KeyEvent& event, TerminalIo& io);

    /// @brief Apply cursor movement, history, and autosuggestion keys.
    /// @param[in] event Decoded key event.
    /// @return True when the event was handled.
    [[nodiscard]] bool handleNavigationKey(const KeyEvent& event);

    /// @brief Apply control, kill-ring, search, and session-signal keys.
    /// @param[in] event Decoded key event.
    /// @param[in,out] io Terminal adapter.
    /// @return Optional final `ReadResult` when reading finishes.
    [[nodiscard]] std::optional<ReadResult> handleControlKey(const KeyEvent& event, TerminalIo& io);

    /// @brief Apply a single decoded key event while in `Ctrl-R` fuzzy history search mode.
    /// @param[in] event Decoded key event.
    void handleSearchKey(const KeyEvent& event);

    /// @brief Handle `Tab` completion open or cycling.
    void handleTab();

    /// @brief Handle `Up` or `Down` navigation across history or active menu.
    /// @param[in] up True for `Up`, false for `Down`.
    void handleVertical(bool up);

    /// @brief Replace the active menu prefix token with the selected completion text.
    void acceptMenuSelection();

    /// @brief Caller-owned persistent history store.
    HistoryStore& m_history;
    /// @brief Caller-owned completion registry.
    const CompletionRegistry& m_completions;
    /// @brief Optional syntax highlight classifier.
    HighlightFn m_highlighter;
    /// @brief Optional supplemental completion callback.
    ExtraCompleteFn m_extraCompleter;
    /// @brief Last rendered cursor row offset for wrapped line cleanup.
    std::size_t m_lastCursorRow { 0U };
    /// @brief Known command names for first-token completion.
    std::vector<std::string> m_knownCommands;
    /// @brief Active editable line buffer.
    LineBuffer m_buffer;
    /// @brief Active completion menu state.
    CompletionMenuState m_menu;
    /// @brief True while incremental `Ctrl-R` fuzzy search is active.
    bool m_searchMode { false };
    /// @brief Current `Ctrl-R` fuzzy search query.
    std::string m_searchQuery;
    /// @brief Active history index (`m_history.entries().size()` means current draft).
    std::size_t m_historyIndex { 0U };
    /// @brief Draft line preserved when browsing history.
    std::string m_savedDraft;
};

} // namespace lineedit
