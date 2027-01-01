#pragma once

#include "tui/Canvas.hpp"
#include "tui/Layout.hpp"

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

/// @brief Reusable zero-dependency C++23 VT100 terminal user interface library.
namespace tui {

/// @brief Horizontal text alignment inside a table column.
/// @satisfies TUI-002-03
enum class ColumnAlign : std::uint8_t {
    Left  = 0U, ///< Left-aligned text.
    Right = 1U ///< Right-aligned text.
};

/// @brief Column header and layout specification for `TableWidget`.
/// @satisfies TUI-002-03
struct TableColumn final {
    /// @brief Column header caption.
    std::string title {};
    /// @brief Fixed column width in cells (`0` allocates remaining space).
    int width { 0 };
    /// @brief Horizontal text alignment.
    ColumnAlign align { ColumnAlign::Left };
};

/// @brief Scrollable table state and row strings rendered by `TableWidget`.
/// @satisfies TUI-002-03
struct TableView final {
    /// @brief Ordered column definitions.
    std::vector<TableColumn> columns {};
    /// @brief Table body rows matching `columns.size()` entries per row.
    std::vector<std::vector<std::string>> rows {};
    /// @brief Zero-based index of the first visible body row.
    std::size_t scrollOffset { 0U };
    /// @brief Zero-based index of the selected row when `highlightSelected` is true.
    std::size_t selectedRow { 0U };
    /// @brief Highlight `selectedRow` with reverse video when true.
    bool highlightSelected { false };
};

/// @brief Scrollable selectable table renderer with bounded ellipsis truncation.
/// @satisfies TUI-002-03
class TableWidget final {
public:
    /// @brief Truncate `text` to fit within `width` cells using `...` when clipped.
    /// @param text Source text string.
    /// @param width Target column width in cells.
    /// @return Fitted string of length `<= width`.
    [[nodiscard]] static std::string truncateCell(std::string_view text, int width);

    /// @brief Render `view` inside `bounds` with header row and scrolled visible rows.
    /// @param canvas Destination cell buffer.
    /// @param bounds Target table rectangle.
    /// @param view Columns, rows, scroll offset, and selection state.
    /// @param headerStyle Style for the header row.
    static void render(Canvas& canvas, const Rect& bounds, const TableView& view, const CellStyle& headerStyle = {});

private:
    /// @brief Resolve effective positive widths for every column inside `totalWidth`.
    /// @param columns Column specifications.
    /// @param totalWidth Available width in cells.
    /// @return Resolved per-column widths summing to `<= totalWidth`.
    [[nodiscard]] static std::vector<int> resolveWidths(const std::vector<TableColumn>& columns, int totalWidth);

    /// @brief Internal row rendering context bounded to at most 5 parameters.
    /// @satisfies TUI-002-03
    struct RowContext final {
        /// @brief Table bounding rectangle.
        Rect bounds {};
        /// @brief Resolved per-column widths.
        const std::vector<int>* widths { nullptr };
        /// @brief Column specifications.
        const std::vector<TableColumn>* columns { nullptr };
        /// @brief Active row style.
        CellStyle style {};
    };

    /// @brief Paint one aligned row at terminal row `y`.
    /// @param canvas Destination cell buffer.
    /// @param ctx Shared row rendering context.
    /// @param y Target canvas row.
    /// @param cells Column text values for this row.
    static void paintRow(Canvas& canvas, const RowContext& ctx, int y, const std::vector<std::string>& cells);
};

} // namespace tui
