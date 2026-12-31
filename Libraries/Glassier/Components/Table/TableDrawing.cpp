#include "TableDrawing.h"

#include <Glassier/Asset/Catalog.h>
#include <Glassier/Components/Button.h>
#include <Glassier/Components/ColorPalettes.h>
#include <Glassier/Components/HierarchicalColors.h>
#include <Glassier/Components/LabelMeasure.h>

#include <algorithm>
#include <cmath>
#include <utility>

namespace Glassier::Components {

namespace {

// The header cell's font: UICTFontTextStyleSubhead, 11 pt regular (TextStyleSizesMac26B131.md), with the bold trait while the cell is pressed
// or its column the one sorted by.
//@re D AppKit -[NSTableHeaderCell _currentFont]
constexpr double HeaderPointSize = 11.0, HeaderLineHeight = 14.0;
// The data cells' text: the system font at 13 (an NSTextFieldCell's default), line 16.
//@re D AppKit -[NSCell _textAttributesWithInteriorBackgroundStyle:]
constexpr double CellPointSize = 13.0, CellLineHeight = 16.0;
// The sort indicator: its art's canvas, how far it is from the column's edge, and the least column that has one.
//@re D AppKit -[NSTableHeaderCell sortIndicatorRectForBounds:]
constexpr double IndicatorWidth = 13.0, IndicatorHeight = 28.0, IndicatorInset = 8.0, IndicatorColumn = 38.0;

//@own: a line's width in the regular or the bold
double TextWidth(const TableShared& table, const std::string& text, double pointSize, bool bold) {
    if (!table.measure || text.empty()) return 0.0;
    if (bold) {
        const std::vector<double> offsets = table.measure->BoldOffsets(text, pointSize, table.scale);
        return offsets.empty() ? 0.0 : offsets.back();
    }
    std::vector<std::string> seams;
    return table.measure->Measure(text, pointSize, table.scale, seams).width;
}

// A cell's line break mode is 4: what does not fit ends in an ellipsis.
//@re D AppKit -[NSTableColumn initWithIdentifier:]
void AppendLine(const TableShared& table, ControlOverlay line, std::vector<ControlOverlay>& parts) {
    if (line.text.empty() || !(line.frame.width > 0.0)) return;
    if (TextWidth(table, line.text, line.pointSize, line.bold) > line.frame.width) line.squeeze.width = line.frame.width;
    parts.push_back(std::move(line));
}

//@own: an art's first frame `width` pixels wide, white where it is opaque (a template's art for contentsMultiplyColor)
std::shared_ptr<const Image> TemplateArt(const Asset::Bitmap& bitmap, int width) {
    const Image strip = Asset::BitmapImage(bitmap);
    if (width <= 0 || strip.height <= 0 || strip.width < width) return nullptr;
    Image frame = Image::Make(width, strip.height);
    for (int y = 0; y < strip.height; ++y)
        for (int x = 0; x < width; ++x) {
            const float a = strip.rgba[(static_cast<std::size_t>(y) * strip.width + x) * 4 + 3];
            float* p = &frame.rgba[(static_cast<std::size_t>(y) * width + x) * 4];
            p[0] = p[1] = p[2] = p[3] = a;
        }
    return std::make_shared<const Image>(std::move(frame));
}

// The catalog's DisclosureTriangle: element 95, part 0, direction 5 right and 3 down, @2x, the first frame of the strip.
//@re D AppKit _CUIDisclosureImageWithState_direction_
std::shared_ptr<const Image> TriangleArt(const Asset::Catalog& catalog, std::uint16_t direction, std::string* error) {
    const Asset::Attribute key[] = {{Asset::kElement, 95}, {Asset::kPart, 0}, {Asset::kDirection, direction}, {Asset::kScale, 2}};
    Asset::Bitmap bitmap;
    if (!catalog.Pixels(key, &bitmap, error)) return nullptr;
    return TemplateArt(bitmap, Asset::BitmapImage(bitmap).height);
}

// ButtonListHeader's indicator alone: element 123, part 25, @2x, dimension1 1 for the descending one.
//@re D CoreUI CUICoreThemeRenderer::DrawListHeader
std::shared_ptr<const Image> IndicatorArt(const Asset::Catalog& catalog, std::uint16_t descending, std::string* error) {
    const Asset::Attribute key[] = {{Asset::kElement, 123}, {Asset::kPart, 25}, {Asset::kDimension1, descending}, {Asset::kScale, 2}};
    Asset::Bitmap bitmap;
    if (!catalog.Pixels(key, &bitmap, error)) return nullptr;
    return TemplateArt(bitmap, static_cast<int>(IndicatorWidth) * 2);
}

// A disabled cell's text is at half its opacity.
//@re D AppKit -[NSTextFieldCell _textAttributes]
Color Dimmed(Color color, bool enabled) {
    if (!enabled) color.a *= 0.5f;
    return color;
}

// The titles in Subhead at the cells' x, centred, headerTextColor, and the translucent ButtonListHeader renditions (a clear body, a 1 point
// line along the bottom and a 1 point separator 16 high from y 6 at each column's right edge: black at 0.102 in Aqua, white at 0.102 and
// 0.141 in DarkAqua); the blur or fill behind it (material 10, an NSBannerView) is not read (seam TableHeaderMaterial): nothing. The title
// of the outline's column is inset by the outline cell's indentation. A title that reaches the indicator ends 6 before it.
//@re D AppKit -[NSTableHeaderCell drawInteriorWithFrame:inView:]
void AppendHeader(const TableHeaderDrawing& d, const Rect& frame, std::span<const double> values, std::vector<ControlOverlay>& parts) {
    const TableShared& table = *d.table;
    const TableLook& look = *table.look;
    const TableMetrics m = InsetTableMetrics();
    const bool dark = look.appearance == Appearance::Dark;
    const Color line = dark ? Color{1.0f, 1.0f, 1.0f, 0.102f} : Color{0.0f, 0.0f, 0.0f, 0.102f};
    const Color separator = dark ? Color{1.0f, 1.0f, 1.0f, 0.141f} : line;
    ControlOverlay bottom;
    bottom.frame = {frame.x, frame.y + frame.height - 1.0, frame.width, 1.0}, bottom.color = line;
    parts.push_back(std::move(bottom));
    for (const auto& [i, shown] : ShownTableColumns(table, values, frame.width)) {
        const TableColumnPlace& c = shown.place;
        const bool sorted = d.sort && !table.columns[i].sort.empty() && table.columns[i].sort == d.sort->key;
        double left = c.cellX;
        double right = c.cellX + c.cellWidth;
        if (shown.source == 0 && table.outline) left = c.x + OutlineCellIndentation(m);
        if (sorted && right - left >= IndicatorColumn) {
            const double x = c.x + c.width - (IndicatorWidth + IndicatorInset);
            const double over = right - x - 2.0;
            right = over <= 0.0 ? right - 1.0 : std::max(left, right - (over + 8.0));
            if (const std::shared_ptr<const Image>& art = d.sort->ascending ? look.sortAscending : look.sortDescending) {
                ControlOverlay arrow;
                arrow.frame = {frame.x + x, frame.y + std::round((frame.height - IndicatorHeight) * 0.5), IndicatorWidth, IndicatorHeight};
                arrow.picture = art, arrow.pictureKey = d.sort->ascending ? "tableSortAscending" : "tableSortDescending";
                arrow.multiply = dark ? Color{1.0f, 1.0f, 1.0f, 1.0f} : Color{0.0f, 0.0f, 0.0f, 1.0f};
                arrow.opacity = shown.opacity;
                parts.push_back(std::move(arrow));
            }
        }
        ControlOverlay title;
        title.frame = {frame.x + left, frame.y + std::round((frame.height - HeaderLineHeight) * 0.5), std::max(0.0, right - left), HeaderLineHeight};
        title.text = table.columns[i].title, title.pointSize = HeaderPointSize, title.color = Dimmed(look.header, table.enabled);
        title.bold = sorted || d.pressed == i;
        title.clip = title.frame, title.opacity = shown.opacity;
        AppendLine(table, std::move(title), parts);
        if (i + 1 < table.columns.size()) {
            ControlOverlay edge;
            edge.frame = {frame.x + c.x + c.width - 1.0, frame.y + 6.0, 1.0, 16.0}, edge.color = separator, edge.opacity = shown.opacity;
            parts.push_back(std::move(edge));
        }
    }
}

// The selection inset by rowBackgroundInset, radius 8 continuous, emphasized while the table has the focus. Cells in the system font at 13. In
// the outline column the content is indented by the level and the triangle drawn at OutlineDisclosureFrame, its art tinted with the text
// colour (the button cell's template tint is not read, seam OutlineTriangleTint).
//@re D AppKit -[NSTableRowView drawSelectionInRect:]
void AppendRow(const TableRowDrawing& d, const Rect& frame, bool rightToLeft, std::span<const double> values, std::vector<ControlOverlay>& parts) {
    const TableShared& table = *d.table;
    const TableLook& look = *table.look;
    const TableMetrics m = InsetTableMetrics();
    const TableRow& row = (*table.rows)[d.row];
    if (d.selected) {
        ControlOverlay fill;
        fill.frame = {frame.x + m.rowBackgroundInset, frame.y, frame.width - 2.0 * m.rowBackgroundInset, frame.height};
        fill.cornerRadius = m.cornerRadius, fill.continuous = true;
        fill.color = d.emphasized ? look.emphasized : look.unemphasized;
        parts.push_back(std::move(fill));
    }
    const Color text = Dimmed(d.selected && d.emphasized ? look.emphasizedText : look.text, table.enabled);
    const auto columns = ShownTableColumns(table, values, frame.width);
    const auto outlined = std::ranges::find(columns, std::size_t{0}, [](const auto& c) { return c.second.source; });
    if (row.expandable && outlined != columns.end()) {
        const TableColumnPlace& place = outlined->second.place;
        const Rect tri = OutlineDisclosureFrame(m, place.x, place.width, {0.0, 0.0, frame.width, frame.height}, row.level);
        if (const std::shared_ptr<const Image>& art = row.expanded ? look.triangleDown : rightToLeft ? look.triangleLeft : look.triangleRight) {
            ControlOverlay t;
            t.frame = {frame.x + tri.x, frame.y + (frame.height - tri.width) * 0.5, tri.width, tri.width};
            t.picture = art, t.pictureKey = row.expanded ? "tableTriangleDown" : rightToLeft ? "tableTriangleLeft" : "tableTriangleRight";
            t.multiply = text, t.opacity = outlined->second.opacity;
            parts.push_back(std::move(t));
        }
    }
    for (const auto& [i, shown] : columns) {
        if (shown.source >= row.cells.size() || (i < d.drawn.size() && d.drawn[i])) continue;
        const auto [x, width] = TableCellSpan(table, shown.place, shown.source, row.level);
        ControlOverlay cell;
        cell.frame = {frame.x + x, frame.y + std::floor((frame.height - CellLineHeight) * 0.5), width, CellLineHeight};
        cell.text = row.cells[shown.source], cell.pointSize = CellPointSize, cell.color = text;
        cell.clip = cell.frame, cell.opacity = shown.opacity;
        AppendLine(table, std::move(cell), parts);
    }
}

} // namespace

//@re D AppKit -[NSTableView _updateProperties]
TableMetrics InsetTableMetrics() { return TableMetricsFor(3, true); }

//@own: see the header
std::vector<double> TableColumnValues(const TableShared& table, const std::vector<std::size_t>& order) {
    std::vector<double> values(order.size() + 1);
    const std::vector<TableColumnPlace> places = PlaceTableColumns(table.columns, InsetTableMetrics(), 0.0);
    std::size_t shown = 0;
    for (const std::size_t source : order) {
        // A hidden one is where the next that shows is.
        values[source] = shown < places.size() ? places[shown].x : places.empty() ? 0.0 : places.back().x;
        if (shown < places.size() && table.source[shown] == source) ++shown;
    }
    if (table.lift && table.lift->held) values[table.lift->source] += table.lift->by, values.back() = 1.0;
    return values;
}

//@re D AppKit -[NSTableRowData _draggedColumnViewFrameForColumn:]
std::vector<std::pair<std::size_t, TableShownColumn>> ShownTableColumns(const TableShared& table, std::span<const double> values, double width) {
    const std::vector<TableColumnPlace> places = PlaceTableColumns(table.columns, InsetTableMetrics(), width);
    std::vector<std::pair<std::size_t, TableShownColumn>> out;
    std::optional<std::pair<std::size_t, TableShownColumn>> over;
    for (std::size_t i = 0; i < places.size(); ++i) {
        TableShownColumn column{places[i], table.source[i]};
        if (column.source + 1 < values.size()) {
            const double moved = values[column.source] - column.place.x;
            column.place.x += moved, column.place.cellX += moved;
        }
        if (table.lift && table.lift->source == column.source) {
            if (!values.empty()) column.opacity = 1.0 - (1.0 - TableLiftOpacity) * values.back();
            over = {i, column};
        } else {
            out.push_back({i, column});
        }
    }
    if (over) out.push_back(*over);
    return out;
}

//@re D AppKit -[NSOutlineView _indentationForRow:withLevel:isSourceListGroupRow:]
std::pair<double, double> TableCellSpan(const TableShared& table, const TableColumnPlace& place, std::size_t column, int level) {
    if (column != 0 || !table.outline) return {place.cellX, place.cellWidth};
    const double indent = OutlineContentIndentation(InsetTableMetrics(), level);
    return {place.x + indent, std::max(0.0, place.cellX + place.cellWidth - place.x - indent)};
}

// The widest cell and a point, in whole points, between the column's limits.
//@re D AppKit -[NSTableView _sizeToFitWidthOfColumn:]
double TableFitWidth(const TableShared& table, std::size_t column, std::size_t first, std::size_t last) {
    if (!table.measure || column >= table.columns.size()) return 0.0;
    const std::size_t source = table.source[column];
    const TableMetrics m = InsetTableMetrics();
    const double half = std::floor(m.intercellSpacing.width * 0.5);
    double widest = -1.0;
    for (std::size_t r = first; r < std::min(last, table.rows->size()); ++r) {
        const TableRow& row = (*table.rows)[r];
        if (source >= row.cells.size()) continue;
        const double leading = column != 0 && !(table.outline && source == 0) ? half : table.outline && source == 0 ? OutlineContentIndentation(m, row.level) : m.rowContentPadding;
        const double cell = TextWidth(table, row.cells[source], CellPointSize, false) + leading + half - m.intercellSpacing.width;
        widest = std::max(widest, std::trunc(cell + 1.0));
    }
    return std::min(std::max(widest, table.columns[column].minWidth), table.columns[column].maxWidth);
}

// The colours from the catalog, as the palette table's (ColorPanelWindow's PaletteLook) and headerTextColor.
//@own: an appearance's colours and arts, from its catalog
std::shared_ptr<const TableLook> LoadTableLook(const Asset::Catalog& catalog, Appearance appearance, std::string* error) {
    auto look = std::make_shared<TableLook>();
    const auto named = [&](const char* name) { return catalog.SystemColor(name).value_or(Color{}); };
    look->background = named("controlBackgroundColor");
    look->alternating = named("controlAlternatingRowColor");
    look->unemphasized = named("secondarySelectedControlColor");
    look->text = named("controlTextColor");
    look->header = named("headerTextColor");
    look->grid = named("gridColor");
    look->emphasizedText = {1.0f, 1.0f, 1.0f, 1.0f};
    look->emphasized = AlternateSelectedControlColor(AccentColor(appearance), appearance);
    look->appearance = appearance;
    look->triangleRight = TriangleArt(catalog, 5, error);
    look->triangleDown = TriangleArt(catalog, 3, error);
    look->triangleLeft = TriangleArt(catalog, 4, error);
    look->sortAscending = IndicatorArt(catalog, 0, error);
    look->sortDescending = IndicatorArt(catalog, 1, error);
    return look;
}

//@own: the headers and the rows of a list, each by its own part maker
void AppendTables(Runtime::DrawSpan list, Point origin, std::vector<ControlOverlay>& parts) {
    for (const Runtime::DrawItem& item : list) {
        if (item.payload == nullptr || (item.kind != TableHeaderKind && item.kind != TableRowKind)) continue;
        const ContainerCut cut(item, origin, parts);
        const Rect frame{origin.x + item.frame.x, origin.y + item.frame.y, item.frame.width, item.frame.height};
        if (item.kind == TableHeaderKind) {
            const auto& header = *static_cast<const TableHeaderDrawing*>(item.payload.get());
            if (header.table->look) AppendHeader(header, frame, item.values, parts);
        } else {
            const auto& row = *static_cast<const TableRowDrawing*>(item.payload.get());
            if (row.table->look) AppendRow(row, frame, item.mirrored, item.values, parts);
        }
    }
}

} // namespace Glassier::Components
