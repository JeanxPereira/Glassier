#include "TableDrawing.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace Glassier::Components {

// A key that is not there is put first as its prototype has it, the first one is reversed, any other is moved to the front.
//@re D AppKit -[NSTableView _changeSortDescriptorsForClickOnColumn:secondary:]
std::vector<TableSort> TableSortClick(std::vector<TableSort> now, const std::string& key) {
    const auto at = std::ranges::find(now, key, &TableSort::key);
    if (at == now.end()) now.insert(now.begin(), TableSort{key, true});
    else if (at == now.begin()) at->ascending = !at->ascending;
    else std::rotate(now.begin(), at, at + 1);
    return now;
}

// A column's rect starts where the one before ends, the first at rowContentInset; each is its width plus the intercell width. Its cell
// is inset rowContentPadding at the outer ends and half the intercell width between columns (tableColumnInsetsWithIntercellSpacingWidth:
// isFullWidthColumn:isFirstColumn:isLastColumn:; which flag is which is not pinned, seam TableColumnInsets). The last column is sized to the
// room (sizeLastColumnToFit, column autoresizing style 4).
//@re D AppKit -[NSTableView sizeLastColumnToFit]
std::vector<TableColumnPlace> PlaceTableColumns(const std::vector<TableColumn>& columns, const TableMetrics& m, double width) {
    std::vector<TableColumnPlace> out;
    double x = m.rowContentInset;
    const double half = std::floor(m.intercellSpacing.width * 0.5);
    for (std::size_t i = 0; i < columns.size(); ++i) {
        const bool last = i + 1 == columns.size();
        TableColumnPlace c;
        c.x = x;
        c.width = last ? std::max(columns[i].minWidth, std::min(width - m.rowContentInset - x, columns[i].maxWidth)) : columns[i].width + m.intercellSpacing.width;
        const double leading = i == 0 ? m.rowContentPadding : half, trailing = last ? m.rowContentPadding : half;
        c.cellX = x + leading, c.cellWidth = std::max(0.0, c.width - leading - trailing);
        out.push_back(c);
        x += c.width;
    }
    return out;
}

//@own: what a customization knows a column by
const std::string& TableColumnId(const TableColumn& column) { return column.id.empty() ? column.title : column.id; }

// Those in the order take, in it, the places they have between them.
//@own: see the header
std::vector<std::size_t> TableColumnOrder(const std::vector<TableColumn>& columns, const TableCustomization& customization, bool hidden) {
    const auto rank = [&](std::size_t i) { return std::ranges::find(customization.order, TableColumnId(columns[i])) - customization.order.begin(); };
    const auto last = static_cast<std::ptrdiff_t>(customization.order.size());
    std::vector<std::size_t> placed, out;
    for (std::size_t i = 0; i < columns.size(); ++i)
        if (rank(i) < last) placed.push_back(i);
    std::ranges::stable_sort(placed, {}, rank);
    auto next = placed.begin();
    for (std::size_t i = 0; i < columns.size(); ++i) out.push_back(rank(i) < last ? *next++ : i);
    if (!hidden) std::erase_if(out, [&](std::size_t i) { return customization.hidden.contains(TableColumnId(columns[i])); });
    return out;
}

//@re D AppKit -[NSTableHeaderView _columnClosestToColumn:draggedAmount:increasingMouseX:]
std::size_t TableColumnTarget(const std::vector<TableColumnPlace>& places, std::size_t column, double by, bool right) {
    const auto middle = [&](std::size_t i) { return places[i].x + places[i].width * 0.5; };
    std::size_t to = column;
    if (right) {
        for (std::size_t i = column + 1; i < places.size(); ++i)
            if (places[column].x + places[column].width + by > middle(i)) to = i;
    } else {
        for (std::size_t i = column; i-- > 0;)
            if (places[column].x + by < middle(i)) to = i;
    }
    return to;
}

// Centred on the edge, x = the next column's less (5 + 1) / 2.
//@re D AppKit -[NSTableHeaderView _cursorRectForColumn:width:]
std::optional<std::size_t> TableResizeColumnAt(const std::vector<TableColumn>& columns, const std::vector<TableColumnPlace>& places, double x) {
    constexpr double kWidth = 5.0;
    for (std::size_t i = 0; i + 1 < places.size() && i < columns.size(); ++i) {
        const double left = std::round(places[i + 1].x) - (kWidth + 1.0) * 0.5;
        if (x >= left && x < left + kWidth && columns[i].minWidth < columns[i].maxWidth) return i;
    }
    return std::nullopt;
}

//@re D AppKit -[NSTableHeaderView _resizeColumn:withEvent:]
double TableColumnResize(const std::vector<TableColumn>& columns, const std::vector<TableColumnPlace>& places, std::size_t column, double wanted) {
    const double room = std::max(0.0, places.back().width - columns.back().minWidth);
    const double most = std::min(columns[column].maxWidth, columns[column].width + room);
    return std::max(columns[column].minWidth, std::min(wanted, most));
}

} // namespace Glassier::Components
