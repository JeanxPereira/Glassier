#pragma once

#include <Glassier/Components/TableView.h>

#include <memory>
#include <optional>
#include <span>
#include <utility>
#include <vector>

// What the header and the rows of one table are drawn from (TableDrawing.cpp), as its view describes them (TableViewBody.cpp).
namespace Glassier::Components {

class LabelMeasure;

// The inset style with star metrics (effective 3, row 3 of defaultMetrics): rows 24, radius 8 under Solarium, content and background
// inset 10, paddings 6, top 5, intercell (17, 0).
TableMetrics InsetTableMetrics();
inline constexpr double TableHeaderHeight = 28.0;

// What a table's header and rows share. The columns have the widths the person gave them.
struct TableShared {
    std::vector<TableColumn> columns;    // those that show, in the person's order
    std::vector<std::size_t> source;     // the program's number of each
    // The column a person drags, by the program's number, and how far it is from its place; it is drawn over the others.
    struct Lift {
        std::size_t source = 0;
        double by = 0.0;
        bool held = false;               // false while it settles
    };
    std::optional<Lift> lift;
    std::shared_ptr<const std::vector<TableRow>> rows;
    bool outline = false;
    bool enabled = true;
    std::shared_ptr<const TableLook> look;
    std::shared_ptr<const LabelMeasure> measure;
    double scale = 1.0;
};

struct TableHeaderDrawing {
    std::shared_ptr<const TableShared> table;
    std::optional<std::size_t> pressed;
    std::optional<TableSort> sort;   // the first
};

struct TableRowDrawing {
    std::shared_ptr<const TableShared> table;
    std::size_t row = 0;
    bool selected = false, emphasized = false;
    std::vector<bool> drawn;   // the cells the program draws; empty: none
};

// What a customization knows a column by.
const std::string& TableColumnId(const TableColumn& column);

// A dragged column's opacity.
inline constexpr double TableLiftOpacity = 0.6;
// Where each of the program's columns stands and how much one is lifted, for the runtime to carry from one arrangement to the next: the x of
// each by its number, then the lift. `order` is all of them, the hidden ones too.
std::vector<double> TableColumnValues(const TableShared& table, const std::vector<std::size_t>& order);
// The columns' places with those values, and the opacity of each.
struct TableShownColumn {
    TableColumnPlace place;
    std::size_t source = 0;
    double opacity = 1.0;
};
// In the order they are drawn, a lifted one last. `at` is a place's number among those that show.
std::vector<std::pair<std::size_t, TableShownColumn>> ShownTableColumns(const TableShared& table, std::span<const double> values, double width);

// Where a cell's content is in its row, from its left edge: x and width. The outline column's is indented by the row's level.
std::pair<double, double> TableCellSpan(const TableShared& table, const TableColumnPlace& place, std::size_t column, int level);
// The width a double click on a column's edge gives it, that of its widest text among the rows from `first` to `last`; 0 without a measure.
double TableFitWidth(const TableShared& table, std::size_t column, std::size_t first, std::size_t last);

} // namespace Glassier::Components
