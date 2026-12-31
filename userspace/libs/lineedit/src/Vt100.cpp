#include "lineedit/Vt100.hpp"

#include "lineedit/SafeIo.hpp"

#include <poll.h>
#include <sys/ioctl.h>
#include <termios.h>
#include <unistd.h>

#include <cerrno>
#include <cstring>

namespace lineedit {

namespace {

/// @brief Look up the highlight style covering `index` using a monotonic cursor hint.
/// @param[in] spans Ordered syntax highlight spans.
/// @param[in] index Byte offset in the line buffer.
/// @param[in,out] hint Index into `spans` advanced monotonically.
/// @return Matching `TokenStyle` or `TokenStyle::Default`.
/// @satisfies VICTORIOS-LINEEDIT-006
[[nodiscard]] TokenStyle styleAt(const std::vector<HighlightSpan>& spans, std::size_t index, std::size_t& hint) noexcept
{
    while ((hint < spans.size()) && ((spans[hint].start + spans[hint].length) <= index)) {
        ++hint;
    }
    if ((hint < spans.size()) && (index >= spans[hint].start) && (index < (spans[hint].start + spans[hint].length))) {
        return spans[hint].style;
    }
    return TokenStyle::Default;
}

/// @brief Append a styled line buffer emitting `SGR` codes only when style changes and sanitising control bytes.
/// @param[in,out] out Destination escape sequence buffer.
/// @param[in] buffer Editable line bytes.
/// @param[in] spans Optional highlight spans pointer.
/// @satisfies VICTORIOS-LINEEDIT-006
void appendStyledBuffer(std::string& out, std::string_view buffer, const std::vector<HighlightSpan>* spans)
{
    if ((spans == nullptr) || spans->empty()) {
        out.append(sanitiseTerminalText(buffer));
        return;
    }
    TokenStyle activeStyle { TokenStyle::Default };
    std::size_t hint { 0U };
    for (std::size_t i { 0U }; i < buffer.size(); ++i) {
        const TokenStyle nextStyle { styleAt(*spans, i, hint) };
        if (nextStyle != activeStyle) {
            out.append(sgrForStyle(nextStyle));
            activeStyle = nextStyle;
        }
        const std::uint8_t byte { static_cast<std::uint8_t>(buffer[i]) };
        const bool isC1Lead { (byte == 0xC2U) && ((i + 1U) < buffer.size())
            && (static_cast<std::uint8_t>(buffer[i + 1U]) >= 0x80U)
            && (static_cast<std::uint8_t>(buffer[i + 1U]) <= 0x9FU) };
        if (isC1Lead) {
            out.push_back('?');
            ++i;
            continue;
        }
        out.push_back(((byte < 0x20U) || (byte == 0x7FU)) ? '?' : buffer[i]);
    }
    if (activeStyle != TokenStyle::Default) {
        out.append(sgrForStyle(TokenStyle::Default));
    }
}

/// @brief Check whether `params` contains the control modifier sequence `;5`.
/// @param[in] params Parameter byte pointer.
/// @param[in] len Number of valid parameter bytes.
/// @return True when control modifier is present.
/// @satisfies VICTORIOS-LINEEDIT-005
[[nodiscard]] bool hasCtrlModifier(const char* params, std::size_t len) noexcept
{
    for (std::size_t i { 0U }; (i + 1U) < len; ++i) {
        if ((params[i] == ';') && (params[i + 1U] == '5')) {
            return true;
        }
    }
    return false;
}

/// @brief Append up to 8 visible completion or fuzzy search menu rows below the prompt.
/// @param[in,out] out Destination escape sequence buffer.
/// @param[in] frame Render frame containing menu rows.
/// @param[in] termCols Terminal width used to clip long rows.
/// @satisfies VICTORIOS-LINEEDIT-006
void appendMenuRows(std::string& out, const RenderFrame& frame, std::size_t termCols)
{
    if ((frame.menuRows == nullptr) || frame.menuRows->empty()) {
        return;
    }
    static constexpr std::size_t kWindow { 8U };
    const std::size_t total { frame.menuRows->size() };
    const std::size_t count { (total < kWindow) ? total : kWindow };
    const std::size_t selected { (frame.selectedMenuRow < total) ? frame.selectedMenuRow : 0U };
    const std::size_t start { (selected >= count) ? ((selected + 1U) - count) : 0U };
    const std::size_t clip { (termCols > 2U) ? (termCols - 2U) : 1U };
    for (std::size_t i { 0U }; i < count; ++i) {
        const std::size_t rowIdx { start + i };
        out.append("\r\n\x1b[2K");
        const bool isSelected { rowIdx == selected };
        out.append(isSelected ? "\x1b[7m" : "");
        const std::string safeRow { sanitiseTerminalText((*frame.menuRows)[rowIdx]) };
        const std::size_t take { (safeRow.size() < clip) ? safeRow.size() : clip };
        out.append(safeRow.data(), take);
        if (isSelected) {
            out.append("\x1b[0m");
        }
    }
    out.append("\x1b[" + std::to_string(count) + "A");
}

} // namespace

/// @satisfies VICTORIOS-LINEEDIT-006
std::string_view sgrForStyle(TokenStyle style) noexcept
{
    switch (style) {
    case TokenStyle::Default:
        return "\x1b[0m";
    case TokenStyle::CommandValid:
        return "\x1b[32m";
    case TokenStyle::CommandInvalid:
        return "\x1b[31m";
    case TokenStyle::Keyword:
        return "\x1b[35m";
    case TokenStyle::String:
        return "\x1b[33m";
    case TokenStyle::Variable:
        return "\x1b[36m";
    case TokenStyle::Flag:
        return "\x1b[94m";
    case TokenStyle::Operator:
        return "\x1b[96m";
    case TokenStyle::Comment:
        return "\x1b[90m";
    case TokenStyle::Suggestion:
        return "\x1b[90m";
    case TokenStyle::Error:
        return "\x1b[91m";
    default:
        return "\x1b[0m";
    }
}

/// @satisfies VICTORIOS-LINEEDIT-005
KeyEvent Vt100Decoder::decodeControl(std::uint8_t byte) noexcept
{
    /// @brief Control byte to key kind mapping entry.
    /// @satisfies VICTORIOS-LINEEDIT-005
    struct ControlEntry final {
        /// @brief Control byte value.
        std::uint8_t code;
        /// @brief Decoded key kind.
        KeyKind kind;
    };
    static constexpr ControlEntry kTable[] {
        { 0x01U, KeyKind::CtrlA },
        { 0x03U, KeyKind::CtrlC },
        { 0x04U, KeyKind::CtrlD },
        { 0x05U, KeyKind::CtrlE },
        { 0x08U, KeyKind::Backspace },
        { 0x09U, KeyKind::Tab },
        { 0x0AU, KeyKind::Enter },
        { 0x0BU, KeyKind::CtrlK },
        { 0x0CU, KeyKind::CtrlL },
        { 0x0DU, KeyKind::Enter },
        { 0x12U, KeyKind::CtrlR },
        { 0x15U, KeyKind::CtrlU },
        { 0x17U, KeyKind::CtrlW },
        { 0x7FU, KeyKind::Backspace },
    };
    for (const ControlEntry& entry : kTable) {
        if (entry.code == byte) {
            return KeyEvent { entry.kind, '\0' };
        }
    }
    return KeyEvent { KeyKind::Unknown, '\0' };
}

/// @brief Decode one `CSI` tilde-terminated navigation sequence.
/// @param[in] firstParam First parameter byte before `~`.
/// @return Decoded key event.
/// @satisfies VICTORIOS-LINEEDIT-005
[[nodiscard]] KeyEvent decodeCsiTilde(char firstParam) noexcept
{
    if ((firstParam == '1') || (firstParam == '7')) {
        return KeyEvent { KeyKind::Home, '\0' };
    }
    if ((firstParam == '4') || (firstParam == '8')) {
        return KeyEvent { KeyKind::End, '\0' };
    }
    return (firstParam == '3') ? KeyEvent { KeyKind::Delete, '\0' } : KeyEvent { KeyKind::Unknown, '\0' };
}

/// @satisfies VICTORIOS-LINEEDIT-005
KeyEvent Vt100Decoder::decodeCsi(std::uint8_t finalByte) noexcept
{
    const char firstParam { (m_paramLen > 0U) ? m_params[0] : '\0' };
    const bool ctrl { hasCtrlModifier(m_params, m_paramLen) };
    m_state    = State::Ground;
    m_paramLen = 0U;
    if (finalByte == '~') {
        return decodeCsiTilde(firstParam);
    }
    if (finalByte == 'C') {
        return KeyEvent { ctrl ? KeyKind::WordRight : KeyKind::Right, '\0' };
    }
    if (finalByte == 'D') {
        return KeyEvent { ctrl ? KeyKind::WordLeft : KeyKind::Left, '\0' };
    }
    static constexpr std::pair<std::uint8_t, KeyKind> kMap[] {
        { 'A', KeyKind::Up },
        { 'B', KeyKind::Down },
        { 'H', KeyKind::Home },
        { 'F', KeyKind::End },
        { 'Z', KeyKind::ShiftTab },
    };
    for (const std::pair<std::uint8_t, KeyKind>& entry : kMap) {
        if (entry.first == finalByte) {
            return KeyEvent { entry.second, '\0' };
        }
    }
    return KeyEvent { KeyKind::Unknown, '\0' };
}

/// @satisfies VICTORIOS-LINEEDIT-005
std::optional<KeyEvent> Vt100Decoder::feed(std::uint8_t byte) noexcept
{
    if (m_state == State::Ground) {
        if (byte == 0x1BU) {
            m_state = State::Esc;
            return std::nullopt;
        }
        if ((byte >= 0x20U) && (byte != 0x7FU)) {
            return KeyEvent { KeyKind::Char, static_cast<char>(byte) };
        }
        return decodeControl(byte);
    }
    if (m_state == State::Esc) {
        if (byte == '[') {
            m_state    = State::Csi;
            m_paramLen = 0U;
            return std::nullopt;
        }
        if (byte == 'O') {
            m_state = State::Ss3;
            return std::nullopt;
        }
        m_state = State::Ground;
        return KeyEvent { KeyKind::Escape, '\0' };
    }
    if (m_state == State::Ss3) {
        return decodeCsi(byte);
    }
    if ((byte >= 0x40U) && (byte <= 0x7EU)) {
        return decodeCsi(byte);
    }
    if (m_paramLen < sizeof(m_params)) {
        m_params[m_paramLen] = static_cast<char>(byte);
        ++m_paramLen;
    } else {
        reset();
        return KeyEvent { KeyKind::Unknown, '\0' };
    }
    return std::nullopt;
}

/// @satisfies VICTORIOS-LINEEDIT-005
void Vt100Decoder::reset() noexcept
{
    m_state    = State::Ground;
    m_paramLen = 0U;
}

/// @satisfies VICTORIOS-LINEEDIT-005
bool Vt100Decoder::hasPendingEscape() const noexcept
{
    return m_state == State::Esc;
}

/// @satisfies VICTORIOS-LINEEDIT-005
std::optional<KeyEvent> Vt100Decoder::flushPendingEscape() noexcept
{
    if (m_state != State::Esc) {
        return std::nullopt;
    }
    reset();
    return KeyEvent { KeyKind::Escape, '\0' };
}

/// @satisfies VICTORIOS-LINEEDIT-006
std::size_t Vt100Renderer::visibleColumnWidth(std::string_view text) noexcept
{
    std::size_t cols { 0U };
    bool inEsc { false };
    bool inCsi { false };
    for (const char ch : text) {
        const std::uint8_t byte { static_cast<std::uint8_t>(ch) };
        if (inCsi) {
            if ((byte >= 0x40U) && (byte <= 0x7EU)) {
                inCsi = false;
            }
            continue;
        }
        if (inEsc) {
            inEsc = false;
            if (byte == '[') {
                inCsi = true;
            }
            continue;
        }
        if (byte == 0x1BU) {
            inEsc = true;
            continue;
        }
        if ((byte & 0xC0U) != 0x80U) {
            ++cols;
        }
    }
    return cols;
}

/// @satisfies VICTORIOS-LINEEDIT-006
std::string Vt100Renderer::renderFrame(const RenderFrame& frame, std::size_t termCols)
{
    const std::size_t safeCols { (termCols == 0U) ? 80U : termCols };
    std::string out;
    out.reserve(frame.prompt.size() + frame.buffer.size() + frame.suggestion.size() + 96U);
    if (frame.prevCursorRow > 0U) {
        out.append("\x1b[" + std::to_string(frame.prevCursorRow) + "A");
    }
    out.append("\r\x1b[2K\x1b[J");
    out.append(frame.prompt);
    appendStyledBuffer(out, frame.buffer, frame.spans);
    if (!frame.suggestion.empty()) {
        out.append(sgrForStyle(TokenStyle::Suggestion));
        out.append(sanitiseTerminalText(frame.suggestion));
        out.append(sgrForStyle(TokenStyle::Default));
    }
    const std::size_t promptCols { visibleColumnWidth(frame.prompt) };
    const std::size_t bufCols { visibleColumnWidth(frame.buffer) };
    const std::size_t suggCols { visibleColumnWidth(frame.suggestion) };
    const std::size_t clampedCursor { (frame.cursor <= frame.buffer.size()) ? frame.cursor : frame.buffer.size() };
    const std::size_t cursorCols { visibleColumnWidth(frame.buffer.substr(0U, clampedCursor)) };
    const std::size_t totalCols { promptCols + bufCols + suggCols };
    const std::size_t endRow { (totalCols > 0U) ? ((totalCols - 1U) / safeCols) : 0U };
    const std::size_t cursorRow { (promptCols + cursorCols) / safeCols };
    const std::size_t col { ((promptCols + cursorCols) % safeCols) + 1U };
    appendMenuRows(out, frame, safeCols);
    if (endRow > cursorRow) {
        out.append("\x1b[" + std::to_string(endRow - cursorRow) + "A");
    }
    out.append("\r\x1b[" + std::to_string(col) + "G");
    return out;
}

/// @satisfies VICTORIOS-LINEEDIT-006
std::string_view Vt100Renderer::clearScreenSequence() noexcept
{
    return "\x1b[2J\x1b[H";
}

/// @satisfies VICTORIOS-LINEEDIT-005
PosixTerminalIo::PosixTerminalIo(int inFd, int outFd) noexcept
    : m_inFd(inFd)
    , m_outFd(outFd)
{
}

/// @satisfies VICTORIOS-LINEEDIT-005
PosixTerminalIo::~PosixTerminalIo() noexcept
{
    leaveRawMode();
}

/// @satisfies VICTORIOS-LINEEDIT-005
void PosixTerminalIo::leaveRawMode() noexcept
{
    if (!m_rawActive) {
        return;
    }
    struct termios saved {};
    std::memcpy(&saved, m_savedTermios, sizeof(saved));
    const int rc { tcsetattr(m_inFd, TCSAFLUSH, &saved) };
    if (rc == 0) {
        m_rawActive = false;
    }
}

/// @satisfies VICTORIOS-LINEEDIT-005
bool TerminalIo::waitForByte(int timeoutMs) const
{
    return timeoutMs >= 0;
}

/// @satisfies VICTORIOS-LINEEDIT-005
bool PosixTerminalIo::enterRawMode() noexcept
{
    static_assert(sizeof(struct termios) <= sizeof(m_savedTermios), "termios buffer too small");
    if (m_rawActive) {
        return true;
    }
    if (isatty(m_inFd) == 0) {
        return false;
    }
    struct termios orig {};
    if (tcgetattr(m_inFd, &orig) != 0) {
        return false;
    }
    std::memcpy(m_savedTermios, &orig, sizeof(orig));
    struct termios raw { orig };
    raw.c_iflag &= ~static_cast<tcflag_t>(BRKINT | ICRNL | INPCK | ISTRIP | IXON);
    raw.c_oflag &= ~static_cast<tcflag_t>(OPOST);
    raw.c_cflag |= static_cast<tcflag_t>(CS8);
    raw.c_lflag &= ~static_cast<tcflag_t>(ECHO | ICANON | IEXTEN | ISIG);
    raw.c_cc[VMIN]  = 1U;
    raw.c_cc[VTIME] = 0U;
    if (tcsetattr(m_inFd, TCSAFLUSH, &raw) != 0) {
        return false;
    }
    m_rawActive = true;
    return true;
}

/// @satisfies VICTORIOS-LINEEDIT-005
bool PosixTerminalIo::readByte(std::uint8_t& outByte)
{
    for (std::size_t attempt { 0U }; attempt < 64U; ++attempt) {
        const ssize_t n { ::read(m_inFd, &outByte, 1U) };
        if (n == 1) {
            return true;
        }
        if ((n < 0) && (errno == EINTR)) {
            continue;
        }
        return false;
    }
    return false;
}

/// @satisfies VICTORIOS-LINEEDIT-005
bool PosixTerminalIo::writeAll(std::string_view data)
{
    std::size_t written { 0U };
    while (written < data.size()) {
        const ssize_t n { ::write(m_outFd, data.data() + written, data.size() - written) };
        if (n < 0) {
            if (errno == EINTR) {
                continue;
            }
            return false;
        }
        if (n == 0) {
            return false;
        }
        written += static_cast<std::size_t>(n);
    }
    return true;
}

/// @satisfies VICTORIOS-LINEEDIT-005
bool PosixTerminalIo::waitForByte(int timeoutMs) const
{
    struct pollfd pfd {};
    pfd.fd     = m_inFd;
    pfd.events = POLLIN;
    for (std::size_t attempt { 0U }; attempt < 16U; ++attempt) {
        const int rc { ::poll(&pfd, 1U, timeoutMs) };
        if (rc > 0) {
            return true;
        }
        if ((rc < 0) && (errno == EINTR)) {
            continue;
        }
        return false;
    }
    return false;
}

/// @satisfies VICTORIOS-LINEEDIT-005
TerminalSize PosixTerminalIo::querySize() const
{
    struct winsize ws {};
    if ((ioctl(m_outFd, TIOCGWINSZ, &ws) == 0) && (ws.ws_col > 0U) && (ws.ws_row > 0U)) {
        return TerminalSize { static_cast<std::size_t>(ws.ws_row), static_cast<std::size_t>(ws.ws_col) };
    }
    return TerminalSize { 24U, 80U };
}

} // namespace lineedit
