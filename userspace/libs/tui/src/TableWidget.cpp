#include "tui/TableWidget.hpp"

#include <algorithm>

namespace tui {

/// @brief Truncate table text with ellipsis bounds.
std::string TableWidget::truncateCell(std::string_view text, int width)
{
    if (width <= 0)
        return {};

    const auto limit = static_cast<std::size_t>(width);
    if (text.size() <= limit)
        return std::string(text);
    if (limit <= 3U)
        return std::string(text.substr(0U, limit));

    std::string out(text.substr(0U, limit - 3U));
    out += "...";
    return out;
}

/// @brief Compute per-column widths within total width.
std::vector<int> TableWidget::resolveWidths(const std::vector<TableColumn>& columns, int totalWidth)
{
    std::vector<int> widths(columns.size(), 0);
    if ((totalWidth <= 0) || columns.empty())
        return widths;

    const int gapTotal    = static_cast<int>(columns.size() > 1U ? columns.size() - 1U : 0U);
    int remaining         = std::max(0, totalWidth - gapTotal);
    std::size_t flexCount = 0U;

    for (std::size_t i = 0U; i < columns.size(); ++i) {
        if (columns[i].width > 0) {
            const int take = std::min(columns[i].width, remaining);
            widths[i]      = take;
            remaining -= take;
        } else {
            ++flexCount;
        }
    }

    if ((flexCount > 0U) && (remaining > 0)) {
        const int base = remaining / static_cast<int>(flexCount);
        int extra      = remaining % static_cast<int>(flexCount);
        for (std::size_t i = 0U; i < columns.size(); ++i) {
            if (columns[i].width <= 0) {
                widths[i] = base + (extra > 0 ? 1 : 0);
                if (extra > 0)
                    --extra;
            }
        }
    }
    return widths;
}

/// @brief Paint one aligned table row.
void TableWidget::paintRow(Canvas& canvas, const RowContext& ctx, int y, const std::vector<std::string>& cells)
{
    if ((ctx.widths == nullptr) || (ctx.columns == nullptr))
        return;

    int cursorX = ctx.bounds.x;
    for (std::size_t i = 0U; i < ctx.widths->size(); ++i) {
        const int colWidth = (*ctx.widths)[i];
        if (colWidth > 0) {
            const std::string_view raw = i < cells.size() ? std::string_view(cells[i]) : std::string_view {};
            const std::string fitted   = truncateCell(raw, colWidth);
            const int pad              = colWidth - static_cast<int>(fitted.size());
            const int textX            = ((*ctx.columns)[i].align == ColumnAlign::Right) ? (cursorX + pad) : cursorX;
            canvas.putClippedText(
                cursorX, y, colWidth, std::string(static_cast<std::size_t>(colWidth), ' '), ctx.style);
            canvas.putClippedText(textX, y, colWidth, fitted, ctx.style);
        }
        cursorX += colWidth + 1;
    }
}

namespace {

/// @brief Adjust scroll offset so the selected row remains inside the visible window.
/// @param view Active table view state.
/// @param bodyRows Visible body row count.
/// @return Adjusted zero-based first visible row index.
/// @satisfies TUI-002-03
std::size_t computeEffectiveScroll(const TableView& view, int bodyRows) noexcept
{
    std::size_t start = std::min(view.scrollOffset, view.rows.size());
    if (!view.highlightSelected || view.rows.empty())
        return start;

    const std::size_t sel         = std::min(view.selectedRow, view.rows.size() - 1U);
    const std::size_t visibleRows = static_cast<std::size_t>(bodyRows);
    if (sel < start) {
        start = sel;
    } else if (sel >= (start + visibleRows)) {
        start = (sel + 1U) - visibleRows;
    } else {
        // Selection already lies inside the visible window.
    }
    return start;
}

} // namespace

/// @brief Render the widget onto the canvas.
void TableWidget::render(Canvas& canvas, const Rect& bounds, const TableView& view, const CellStyle& headerStyle)
{
    if (bounds.empty() || view.columns.empty())
        return;

    const std::vector<int> widths = resolveWidths(view.columns, bounds.width);
    std::vector<std::string> headers {};
    headers.reserve(view.columns.size());
    for (const TableColumn& col : view.columns)
        headers.push_back(col.title);

    CellStyle hdr = headerStyle;
    hdr.bold      = true;
    RowContext headerCtx { bounds, &widths, &view.columns, hdr };
    paintRow(canvas, headerCtx, bounds.y, headers);

    const int bodyRows = bounds.height - 1;
    if (bodyRows <= 0)
        return;

    const std::size_t start = computeEffectiveScroll(view, bodyRows);
    for (int rowOffset = 0; rowOffset < bodyRows; ++rowOffset) {
        const std::size_t idx = start + static_cast<std::size_t>(rowOffset);
        if (idx >= view.rows.size())
            break;
        CellStyle rowStyle {};
        rowStyle.reverse = view.highlightSelected && (idx == view.selectedRow);
        RowContext rowCtx { bounds, &widths, &view.columns, rowStyle };
        paintRow(canvas, rowCtx, bounds.y + 1 + rowOffset, view.rows[idx]);
    }
}

} // namespace tui
