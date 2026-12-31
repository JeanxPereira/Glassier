#pragma once

#include <Glassier/Components/Button.h>
#include <Glassier/Components/ControlParts.h>
#include <Glassier/Runtime/View.h>
#include <Glassier/Types.h>

#include <array>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <limits>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace Glassier::Asset {
class Catalog;
} // namespace Glassier::Asset

// NSTableView and NSOutlineView of macOS 27.2.1 (26B131): the style metrics, the outline's indentation and disclosure frame, and the
// selection by mouse and keys, the sort and the width of a column by its header. Notes: AppKit\TableOutline26B131.md (and ColorPaletteTable26B131.md before it).
namespace Glassier::Components {

// NSTableViewStyle as the API names it.
enum class TableStyle : std::uint8_t { Automatic = 0, FullWidth = 1, Inset = 2, SourceList = 3, Plain = 4 };

// Where an automatic table sits: _setStyleDataFromStyle: resolves it to a source list in a sidebar split item, full width in a scroll
// view with a border, else inset.
struct TableStyleContext {
    bool inSidebar = false;
    bool borderedScrollView = false;
};

// NSTableViewBaseEffectiveStyleForStyle after the automatic resolution: plain 1, full width 2, inset 3, source list 5; an inset table
// narrower than its columns and twice rowContentInset becomes 4 (`narrow`).
int TableEffectiveStyle(TableStyle style, TableStyleContext context = {}, bool narrow = false);

// One row of defaultMetrics (0x18b7ba080, 15 doubles) as _updateProperties leaves it in the style data for an effective style.
struct TableMetrics {
    double rowHeight = 0.0;
    double groupRowHeight = 0.0;
    double intergroupSpacing = 0.0;
    double headerHeight = 0.0;
    Size intercellSpacing{};
    double rowContentPadding = 0.0;
    double topPadding = 0.0;
    double bottomPadding = 0.0;
    double rowContentInset = 0.0;
    double rowBackgroundInset = 0.0;
    double cornerRadius = 0.0;
    double indentationPerLevel = 0.0;
    double disclosureLeadingSpacing = 0.0;
    double disclosureWidth = 0.0;
    double disclosureTrailingSpacing = 0.0;
};

// The metrics of effective style 1 to 4 and 6 (the source list's come from the sidebar metrics: SidebarListView). `starMetrics` is
// NSTableViewCanUseStarMetrics (row 3, else row 1); under Solarium a style that sets a radius takes 8.
TableMetrics TableMetricsFor(int effectiveStyle, bool starMetrics, bool solarium = true);

// The outline cell's leading indentation (_outlineCellIndentation) and a row's content indentation at `level`
// (_indentationForRow:withLevel:isSourceListGroupRow:, a non-sidebar row): the disclosure's spacing and width, then level x per level.
double OutlineCellIndentation(const TableMetrics& metrics);
double OutlineContentIndentation(const TableMetrics& metrics, int level);
// The disclosure triangle's frame in a row (_frameOfOutlineCellAtRow:), left to right, from the outline column's x and width.
Rect OutlineDisclosureFrame(const TableMetrics& metrics, double columnX, double columnWidth, Rect row, int level);

// A table's selection and its anchor, the rows as indexes.
struct TableSelection {
    std::set<int> rows;
    std::optional<int> anchor;
};

struct TableSelectionRules {
    int rowCount = 0;
    bool allowsMultipleSelection = false;
    bool allowsEmptySelection = true;
    // A row the delegate's selectionIndexesForProposedSelection: refuses, or a hidden row; none means every row.
    std::function<bool(int)> selectable = {};
};

// A mouse-down on `row` (none: below the last row) with Command or Shift (-[NSTableView mouseDown:]). Command toggles the row and takes the
// anchor; Shift adds the anchor-to-row range and drops the selected runs beyond the row (when it was selected) and beyond the anchor, the
// anchor kept. A plain click on a row inside a multiple selection is deferred to the mouse-up: `deferred` is set and the selection kept.
TableSelection TableClick(const TableSelection& current, std::optional<int> row, bool command, bool shift, const TableSelectionRules& rules,
                          bool* deferred = nullptr);
// Up or Down (_selectRowsGoingUp:extendSelection:jumpToFirstOrLast:): one selectable row, no wrap; Shift extends from the anchor when
// the table allows several; Command jumps to the first or last.
TableSelection TableArrow(const TableSelection& current, bool up, bool shift, bool command, const TableSelectionRules& rules);

// The outline's rows animate in and out on ease out over 0.2 s (_animationGroupAnimationDuration, _beginAnimationGroupingWithDuration:).
//@re D AppKit -[NSTableView _animationGroupAnimationDuration]
inline constexpr double OutlineRowAnimationDuration = 0.2;

// The table's colours of an appearance, from its catalog: controlBackgroundColor, secondarySelectedControlColor (the unemphasized
// selection), controlTextColor, headerTextColor; the emphasized selection alternateSelectedControlColor of the accent, its text white.
struct TableLook {
    Color background, alternating, unemphasized, text, emphasized, emphasizedText, header, grid;
    Appearance appearance = Appearance::Light;
    std::shared_ptr<const Image> triangleRight, triangleDown, triangleLeft;   // the outline's disclosure art (element 95), white where it is opaque
    std::shared_ptr<const Image> sortAscending, sortDescending; // the header's sort indicators (element 123, part 25), 13 by 28 points
};
std::shared_ptr<const TableLook> LoadTableLook(const Asset::Catalog& catalog, Appearance appearance, std::string* error);

// A column: its title, the width it opens with and how far a drag of its edge takes it (an NSTableColumn's 100, 10 and no end), and the key its
// rows are sorted by when its header is clicked; none: it does not sort.
struct TableColumn {
    std::string title;
    double width = 100.0;
    std::string sort = {};
    double minWidth = 10.0;
    double maxWidth = std::numeric_limits<float>::max();
    std::string id = {};       // what a customization knows it by; none: its title
    bool reorders = true;      // whether the person may put it in another place, and hide it, in a table with a customization
    bool hides = true;
};

// TableColumnCustomization: how the person has the columns, by their ids. One that is not in the order keeps its place among the others.
struct TableCustomization {
    std::vector<std::string> order = {};
    std::set<std::string> hidden = {};
    bool operator==(const TableCustomization&) const = default;
};
// The columns by their numbers in the program's order, in the person's; the hidden ones too, or those that show alone.
std::vector<std::size_t> TableColumnOrder(const std::vector<TableColumn>& columns, const TableCustomization& customization, bool hidden);

// A row's cells, one a column; in an outline its level and whether it has children (and shows them). Its id is what it is known by when the
// rows change or change places: in the selection, and to the program; one without is known by its number, from "0".
struct TableRow {
    std::vector<std::string> cells;
    int level = 0;
    bool expandable = false;
    bool expanded = false;
    std::string id = {};
};

// What the rows are sorted by, the first key before the others (NSTableView's sortDescriptors).
struct TableSort {
    std::string key;
    bool ascending = true;
    bool operator==(const TableSort&) const = default;
};
// A click on the header of a column with a key: a new key comes first, ascending; the first one turns around; another comes first as it was.
std::vector<TableSort> TableSortClick(std::vector<TableSort> now, const std::string& key);

// Where the columns are in a table as wide as `width`: the last one takes the room the others leave (sizeLastColumnToFit), between its
// limits. `cellX` and `cellWidth` are its cells'.
struct TableColumnPlace {
    double x = 0.0, width = 0.0, cellX = 0.0, cellWidth = 0.0;
};
std::vector<TableColumnPlace> PlaceTableColumns(const std::vector<TableColumn>& columns, const TableMetrics& metrics, double width);
// The column whose right edge a pointer at `x` of the header drags: 5 points around it. The last column's follows the table.
std::optional<std::size_t> TableResizeColumnAt(const std::vector<TableColumn>& columns, const std::vector<TableColumnPlace>& places, double x);
// A column's width as its edge is dragged to `wanted`: between its limits, and no further than the last column gives way.
double TableColumnResize(const std::vector<TableColumn>& columns, const std::vector<TableColumnPlace>& places, std::size_t column, double wanted);

// The place a column `by` from its own takes: the furthest whose middle the edge it goes with has passed.
std::size_t TableColumnTarget(const std::vector<TableColumnPlace>& places, std::size_t column, double by, bool right);

// The selection while a press on `pressed` is dragged to `row`, from what was selected before it: the rows between the two; with Command each of
// them changed from what it was, with Shift as a Shift-click there.
TableSelection TableDrag(const TableSelection& before, int pressed, int row, bool command, bool shift, const TableSelectionRules& rules);
// The anchor once the press ends: a row that left the selection gives it to the nearest one below that is selected, else above.
TableSelection TableAnchored(TableSelection selection);

// A cell the program draws itself: its row's id and its column, and the colour a text has there.
struct TableCell {
    const std::string& row;
    std::size_t column;
    bool selected, emphasized;
    Color text;
};

struct TableOptions {
    // The ids of the rows selected; without one the table keeps them. An id with no row stays until the selection changes.
    std::optional<Runtime::Binding<std::set<std::string>>> selection = {};
    bool allowsMultipleSelection = true;
    std::function<bool(const std::string& id)> selectable = {};   // none: every row
    std::function<void(const std::string& id)> activate = {};     // a double click on a row (doubleAction)
    std::function<void(const std::string& id, bool expand)> expand = {};   // an outline's triangle, or Right and Left
    // What the rows are sorted by, which a click on a header changes: the program sorts them.
    std::optional<Runtime::Binding<std::vector<TableSort>>> sort = {};
    // A view in a cell's place, leading and centred; none: the row's own text.
    std::function<std::optional<Runtime::Element>(const TableCell& cell)> cell = {};
    // Which columns show and in which order. With it a header is dragged to another place, and a menu over the headers hides and shows them.
    std::optional<Runtime::Binding<TableCustomization>> customization = {};
};

// Table(rows, selection:, sortOrder:) { TableColumn } in the inset style (the automatic style outside a sidebar or a bordered scroll view): the
// header stays and the rows scroll under it, only those that show laid out and drawn. It takes the height it is proposed, that of its rows
// where nothing is. With the focus, which a press gives it, the arrows move the selection, Home, End, Page Up and Page Down scroll, and
// Control-A selects every row, and what is typed goes to the next row with a cell that begins with it.
// Open seams: TableHeaderMaterial (what is behind the header), TableReorderCursor (the hands of a column that is dragged, which Windows has no cursor for: the arrow stays),
// TableTypeSelectViews (a program's cell is found by the row's own text), TableDisabledArts (what the arrows of a disabled table look like).
Runtime::Element Table(std::vector<TableColumn> columns, std::vector<TableRow> rows, TableOptions options = {});
// The same over rows the program keeps, which are not copied when its view is described again.
using TableRows = std::shared_ptr<const std::vector<TableRow>>;
Runtime::Element TableOver(std::vector<TableColumn> columns, TableRows rows, TableOptions options = {});
template <std::convertible_to<TableRows> R>
Runtime::Element Table(std::vector<TableColumn> columns, R rows, TableOptions options = {}) {
    return TableOver(std::move(columns), std::move(rows), std::move(options));
}

inline constexpr const char* TableHeaderKind = "TableHeader";
inline constexpr const char* TableRowKind = "TableRow";

void AppendTables(Runtime::DrawSpan list, Point origin, std::vector<ControlOverlay>& parts);

} // namespace Glassier::Components
