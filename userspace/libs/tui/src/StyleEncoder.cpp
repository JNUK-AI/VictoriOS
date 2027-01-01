#include "tui/StyleEncoder.hpp"

#include <array>

namespace tui {

namespace {

/// @brief Map palette `Colour` to `ANSI` SGR foreground parameter code.
/// @param colour Palette colour identifier.
/// @return `ANSI` SGR foreground code or 39 for terminal default.
/// @satisfies TUI-001-03
int foregroundCode(Colour colour) noexcept
{
    static constexpr std::array<int, 17U> kCodes
        = { 39, 30, 31, 32, 33, 34, 35, 36, 37, 90, 91, 92, 93, 94, 95, 96, 97 };
    const auto idx = static_cast<std::size_t>(colour);
    return idx < kCodes.size() ? kCodes[idx] : 39;
}

/// @brief Map palette `Colour` to `ANSI` SGR background parameter code.
/// @param colour Palette colour identifier.
/// @return `ANSI` SGR background code or 49 for terminal default.
/// @satisfies TUI-001-03
int backgroundCode(Colour colour) noexcept
{
    static constexpr std::array<int, 17U> kCodes
        = { 49, 40, 41, 42, 43, 44, 45, 46, 47, 100, 101, 102, 103, 104, 105, 106, 107 };
    const auto idx = static_cast<std::size_t>(colour);
    return idx < kCodes.size() ? kCodes[idx] : 49;
}

} // namespace

StyleEncoder::StyleEncoder(RenderOptions options) noexcept
    : m_options(options)
{
}

/// @brief Return active style encoding options.
const RenderOptions& StyleEncoder::options() const noexcept
{
    return m_options;
}

/// @brief Append terminal style escape codes.
void StyleEncoder::appendSgr(const CellStyle& style, std::string& out) const
{
    out += "\x1b[0";
    if (style.bold)
        out += ";1";
    if (style.reverse)
        out += ";7";
    if (!m_options.noColour) {
        if (style.foreground != Colour::Default) {
            out += ';';
            out += std::to_string(foregroundCode(style.foreground));
        }
        if (style.background != Colour::Default) {
            out += ';';
            out += std::to_string(backgroundCode(style.background));
        }
    }
    out += 'm';
}

/// @brief Resolve one semantic terminal glyph.
std::string_view StyleEncoder::glyphFor(GlyphKind kind) const noexcept
{
    static constexpr std::array<std::string_view, 16U> kUnicodeGlyphs
        = { "\xe2\x94\x80", "\xe2\x94\x82", "\xe2\x94\x8c", "\xe2\x94\x90", "\xe2\x94\x94", "\xe2\x94\x98",
              "\xe2\x96\x88", "\xe2\x96\x91", "\xe2\x96\x81", "\xe2\x96\x82", "\xe2\x96\x83", "\xe2\x96\x84",
              "\xe2\x96\x85", "\xe2\x96\x86", "\xe2\x96\x87", "\xe2\x96\x88" };
    static constexpr std::array<std::string_view, 16U> kAsciiGlyphs
        = { "-", "|", "+", "+", "+", "+", "#", ".", "_", ".", ":", "-", "=", "+", "*", "#" };
    const auto idx = static_cast<std::size_t>(kind);
    if (idx >= kUnicodeGlyphs.size())
        return " ";
    return m_options.asciiOnly ? kAsciiGlyphs[idx] : kUnicodeGlyphs[idx];
}

/// @brief Resolve monochrome mode from options.
bool StyleEncoder::resolveNoColour(bool cliNoColour, const char* envNoColour) noexcept
{
    if (cliNoColour)
        return true;
    return (envNoColour != nullptr) && (envNoColour[0] != '\0');
}

} // namespace tui
