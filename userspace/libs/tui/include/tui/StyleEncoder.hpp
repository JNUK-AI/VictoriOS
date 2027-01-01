#pragma once

#include <cstdint>
#include <string>
#include <string_view>

/// @brief Reusable zero-dependency C++23 VT100 terminal user interface library.
namespace tui {

/// @brief Standard 16-colour `ANSI` terminal palette identifiers.
/// @satisfies TUI-001-03
enum class Colour : std::uint8_t {
    Default       = 0U, ///< Terminal default colour.
    Black         = 1U, ///< Standard black.
    Red           = 2U, ///< Standard red.
    Green         = 3U, ///< Standard green.
    Yellow        = 4U, ///< Standard yellow.
    Blue          = 5U, ///< Standard blue.
    Magenta       = 6U, ///< Standard magenta.
    Cyan          = 7U, ///< Standard cyan.
    White         = 8U, ///< Standard white.
    BrightBlack   = 9U, ///< Bright grey or muted accent.
    BrightRed     = 10U, ///< Bright red alert accent.
    BrightGreen   = 11U, ///< Bright green healthy accent.
    BrightYellow  = 12U, ///< Bright yellow warning accent.
    BrightBlue    = 13U, ///< Bright blue highlight accent.
    BrightMagenta = 14U, ///< Bright magenta highlight accent.
    BrightCyan    = 15U, ///< Bright cyan highlight accent.
    BrightWhite   = 16U ///< Bright white emphasis accent.
};

/// @brief Visual style attributes applied to a single terminal cell.
/// @satisfies TUI-001-03
struct CellStyle final {
    /// @brief Foreground palette colour.
    Colour foreground { Colour::Default };
    /// @brief Background palette colour.
    Colour background { Colour::Default };
    /// @brief Bold text emphasis flag.
    bool bold { false };
    /// @brief Reverse video emphasis flag.
    bool reverse { false };

    /// @brief Compare two cell styles for exact equality.
    /// @param other Style to compare against.
    /// @return True when every style attribute matches.
    [[nodiscard]] bool operator==(const CellStyle& other) const noexcept
    {
        return (foreground == other.foreground) && (background == other.background) && (bold == other.bold)
            && (reverse == other.reverse);
    }
};

/// @brief Semantic glyph kinds supporting Unicode box-drawing and pure ASCII fallback.
/// @satisfies TUI-001-03
enum class GlyphKind : std::uint8_t {
    BoxHorizontal  = 0U, ///< Horizontal border bar.
    BoxVertical    = 1U, ///< Vertical border bar.
    BoxTopLeft     = 2U, ///< Top-left box corner.
    BoxTopRight    = 3U, ///< Top-right box corner.
    BoxBottomLeft  = 4U, ///< Bottom-left box corner.
    BoxBottomRight = 5U, ///< Bottom-right box corner.
    BarFilled      = 6U, ///< Filled progress bar segment.
    BarEmpty       = 7U, ///< Empty progress bar segment.
    Spark0         = 8U, ///< Sparkline level 0 (lowest).
    Spark1         = 9U, ///< Sparkline level 1.
    Spark2         = 10U, ///< Sparkline level 2.
    Spark3         = 11U, ///< Sparkline level 3.
    Spark4         = 12U, ///< Sparkline level 4.
    Spark5         = 13U, ///< Sparkline level 5.
    Spark6         = 14U, ///< Sparkline level 6.
    Spark7         = 15U ///< Sparkline level 7 (highest).
};

/// @brief Accessibility and terminal encoding options for frame output.
/// @satisfies TUI-001-03
struct RenderOptions final {
    /// @brief Suppress every `ANSI` colour escape sequence when true.
    bool noColour { false };
    /// @brief Substitute pure ASCII glyphs instead of Unicode box and block glyphs when true.
    bool asciiOnly { false };
};

/// @brief Encodes `ANSI` SGR sequences and resolves Unicode or ASCII glyphs.
/// @satisfies TUI-001-03
class StyleEncoder final {
public:
    /// @brief Construct a style encoder with explicit accessibility options.
    /// @param options Colour and glyph encoding options.
    explicit StyleEncoder(RenderOptions options = {}) noexcept;

    /// @brief Access the active render options.
    /// @return Constant reference to render options.
    [[nodiscard]] const RenderOptions& options() const noexcept;

    /// @brief Append the `ANSI` SGR sequence for `style` into `out`.
    /// @param style Cell style attributes to encode.
    /// @param out Destination buffer appended in place.
    void appendSgr(const CellStyle& style, std::string& out) const;

    /// @brief Resolve a semantic glyph to a UTF-8 or pure ASCII string slice.
    /// @param kind Semantic glyph identifier.
    /// @return Static string view representing the glyph.
    [[nodiscard]] std::string_view glyphFor(GlyphKind kind) const noexcept;

    /// @brief Resolve whether colour output stays disabled from flags and `NO_COLOR`.
    /// @param cliNoColour True when the caller explicitly requested no colour.
    /// @param envNoColour Value of the `NO_COLOR` environment variable or nullptr.
    /// @return True when colour escape sequences stay suppressed.
    [[nodiscard]] static bool resolveNoColour(bool cliNoColour, const char* envNoColour) noexcept;

private:
    /// @brief Active colour and glyph options.
    RenderOptions m_options {};
};

} // namespace tui
