#include <Glassier/Components/ColorPalettes.h>

#include <Glassier/Components/Button.h>
#include <Glassier/Components/ColorPanel.h>
#include <Glassier/Components/LabelMeasure.h>
#include <Glassier/Components/Menu.h>
#include <Glassier/Components/PopUpButton.h>
#include <Glassier/Components/TextField.h>
#include <Glassier/Runtime/Input.h>
#include <GlassierWords/Strings.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <memory>
#include <string>
#include <vector>

namespace Glassier::Components {

using namespace GlassierWords;

namespace {

// NSColorPickerPageableNameList.nib: the pop-ups 24 high, the action pop-up 25 wide a standard space (8) after the list pop-up at the
// trailing edge, the search field 10 below them and 24 high, the add and remove control 44 wide a standard space after it, the scroll view
// 10 below them to the bottom.
//@own: NSColorPickerPageableNameList.nib's constraints, a resource with no function behind it
constexpr double LineHeight = 24.0, ActionWidth = 25.0, Space = 8.0, Gap = 10.0, AddRemoveWidth = 44.0;

// The table: NSRowHeight 20, intercell spacing (3, 0); the inset style's uniform insets for one column, all rowContentInset (10): the first
// row at 10, 10 below the last; the selection NSInsetRect(row, rowBackgroundInset 10, 0), corner radius 8 under Solarium.
//@re D AppKit -[NSTableViewStyleData _updateProperties]
constexpr double RowHeight = 20.0, Inset = 10.0, SelectionRadius = 8.0;
// The column starts rowContentInset (10) in; a lone column's cell rowContentPadding (6) inside it, and as much short of its end.
//@re D AppKit -[NSTableView frameOfCellAtColumn:row:]
constexpr double CellPadding = 6.0;
// NSColorSwatchCell: the swatch 10 into the cell, 18 wide and the row's height less 2, centred; radius 3; the title the swatch's width, 10
// and 6 to its right.
//@re D AppKit -[NSColorSwatchCell _swatchRectForCellFrame:]
constexpr double SwatchInset = 10.0, SwatchWidth = 18.0, SwatchRadius = 3.0, TitleGap = 6.0;
// The cell's font: the system font at 13 (the nib's).
//@own: NSColorPickerPageableNameList.nib's data cell font, a resource with no function behind it
constexpr double TitlePointSize = 13.0;

struct Row {
    std::string title;
    std::optional<Color> color;
};

struct Drawing {
    std::shared_ptr<ColorPalettesState> state;
    std::vector<Row> rows;
    std::optional<int> selected;   // a row of `rows`
    ColorPaletteLook look;
    bool active = true;
    double lineHeight = 0.0;
};

//@own: ASCII lower case, for the search's case-insensitive match
std::string Lower(std::string text) {
    for (char& c : text) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return text;
}

//@own: two colours the same in every channel
bool Same(const Color& a, const Color& b) { return a.r == b.r && a.g == b.g && a.b == b.b && a.a == b.a; }

// A press selects the row under it (single selection, empty allowed); the selection is told when it changed (tableViewSelectionDidChange:)
// and when the same row is clicked again (selectColor:, the table's action). Dragging over the rows is not read (seam PaletteDragSelect).
// acceptsFirstResponder: a press gives the table the focus.
class Input final : public Runtime::InputHandler {
public:
    Input(std::shared_ptr<ColorPalettesState> state, int count, std::optional<int> selected, std::function<void(int)> chosen)
        : state_(std::move(state)), count_(count), selected_(selected), chosen_(std::move(chosen)) {}

    bool Focusable() const override { return true; }
    bool FocusOnPress() const override { return true; }
    void OnFocus(bool focused) override { state_->focused = focused; }
    FocusShape Focus(Size size) const override { return {{0.0, 0.0, size.width, size.height}, 0.0, true}; }

    // NSPageableTableView's keyDown: takes Delete only (removing a colour of a list that can be edited); the arrows go to NSTableView,
    // which moves the selection a row up or down. Its stop at the ends and the arrows with no row selected are not read (seam
    // PaletteArrowEnds): nothing moves there.
    //@re D AppKit -[NSTableView _selectRowsFromArrowKey:]
    bool OnKey(Runtime::Key key, Runtime::KeyPhase phase, Runtime::KeyModifiers) override {
        if (key != Runtime::Key::Up && key != Runtime::Key::Down) return false;
        if (phase == Runtime::KeyPhase::Up || !selected_) return true;
        const int next = *selected_ + (key == Runtime::Key::Up ? -1 : 1);
        if (next < 0 || next >= count_) return true;
        state_->reveal = next;
        if (chosen_) chosen_(next);
        return true;
    }

    //@re D AppKit -[NSColorPickerPageableNameList selectColor:]
    void OnPointer(Runtime::PointerPhase phase, Point at, Size, int, Runtime::KeyModifiers) override {
        if (phase != Runtime::PointerPhase::Down) return;
        if (const std::optional<int> row = ColorPaletteRowAt(at.y, count_); row && chosen_) chosen_(*row);
    }

private:
    std::shared_ptr<ColorPalettesState> state_;
    int count_ = 0;
    std::optional<int> selected_;
    std::function<void(int)> chosen_;
};

} // namespace

//@own: NSColorPickerPageableNameList.nib's constraints, a resource with no function behind it
ColorPalettesLayout ColorPalettesLayoutOf(Size bounds, bool editable) {
    ColorPalettesLayout layout;
    const double actionX = bounds.width - ActionWidth;
    layout.listPopUp = {0.0, 0.0, std::max(0.0, actionX - Space), LineHeight};
    layout.actionPopUp = {actionX, 0.0, ActionWidth, LineHeight};
    const double searchY = LineHeight + Gap;
    layout.addRemove = {bounds.width - AddRemoveWidth, searchY, AddRemoveWidth, LineHeight};
    layout.search = {0.0, searchY, std::max(0.0, editable ? bounds.width - AddRemoveWidth - Space : bounds.width), LineHeight};
    const double tableY = searchY + LineHeight + Gap;
    layout.table = {0.0, tableY, bounds.width, std::max(0.0, bounds.height - tableY)};
    return layout;
}

// _updateSortedColorListNames keeps the list's order; the filter drops every name whose localized name does not hold the search string
// (rangeOfString:options: 1, case-insensitive, anywhere).
//@re D AppKit -[NSColorPickerPageableNameList _updateSortedColorListNames]
std::vector<int> ColorPaletteRows(const ColorPalette& palette, const std::string& filter) {
    std::vector<int> rows;
    const std::string wanted = Lower(filter);
    for (std::size_t i = 0; i < palette.colors.size(); ++i)
        if (wanted.empty() || Lower(palette.colors[i].title).find(wanted) != std::string::npos) rows.push_back(static_cast<int>(i));
    return rows;
}

// computeSpanOfRow:: row n at the top inset (10) plus 20 n, 20 high; nothing in the insets.
//@re D AppKit -[NSTableView computeSpanOfRow:]
std::optional<int> ColorPaletteRowAt(double y, int count) {
    const double inContent = y - Inset;
    if (inContent < 0.0) return std::nullopt;
    const int row = static_cast<int>(std::floor(inContent / RowHeight));
    if (row >= count) return std::nullopt;
    return row;
}

// _totalHeightOfTableView: the rows' span and the insets above and below.
//@re D AppKit -[NSTableView _totalHeightOfTableView]
double ColorPaletteContentHeight(int count) { return count * RowHeight + 2.0 * Inset; }

//@own: an entry's colour in the appearance it is drawn in
std::optional<Color> ColorPaletteColor(const ColorPaletteEntry& entry, Appearance appearance) {
    return appearance == Appearance::Dark ? entry.dark : entry.light;
}

// _colorIndexInTableView: the current row stays while it matches; else every row is scanned for the best. Of _matchQualityOfColorAtIndex:'s
// qualities only isEqual: (5) is ported; the Lab distance's (fRGB_to_fLab, below 20) is not (seam PaletteNearMatch).
//@re D AppKit -[NSColorPickerPageableNameList _colorIndexInTableView]
std::optional<int> ColorPaletteMatch(const ColorPalette& palette, const std::vector<int>& rows, std::optional<int> current, const Color& color,
                                     Appearance appearance) {
    const auto matches = [&](int index) {
        const std::optional<Color> c = ColorPaletteColor(palette.colors[static_cast<std::size_t>(index)], appearance);
        return c && Same(*c, color);
    };
    if (current && std::find(rows.begin(), rows.end(), *current) != rows.end() && matches(*current)) return current;
    for (int index : rows)
        if (matches(index)) return index;
    return std::nullopt;
}

// provideNewView: loads the nib: the list pop-up (each list's localized name), the action pop-up (New, Open..., Rename..., Remove), the
// search field ("Search"), the table. The system's lists cannot be edited (refreshUI hides the add and remove control and the search field
// takes its place); making, opening, renaming and removing lists is not ported, so the action menu's items do nothing (seam
// PaletteListEditing).
//@re D AppKit -[NSColorPickerPageableNameList provideNewView:]
Runtime::Element ColorPalettesView::body() {
    (void)revision.Get();
    const Appearance appearance = Runtime::Env<AppearanceKey>();
    const std::shared_ptr<ColorPalettesState> s = state ? state : std::make_shared<ColorPalettesState>();
    const std::vector<ColorPalette> none;
    const std::vector<ColorPalette>& lists = palettes ? *palettes : none;
    if (s->list < 0 || s->list >= static_cast<int>(lists.size())) s->list = 0;
    const auto bump = std::make_shared<Runtime::State<std::uint64_t>>(revision);

    std::vector<Runtime::Element> children;
    std::vector<std::string> titles;
    for (const ColorPalette& p : lists) titles.push_back(p.title);
    // switchList: -> switchToListNamed:: the list changes, its name is saved, the search stays.
    children.push_back(PopUpButton(titles, s->list, [s, bump, lists = palettes, told = listChosen](int index) {
        if (!lists || index < 0 || index >= static_cast<int>(lists->size()) || index == s->list) return;
        s->list = index, s->selected.reset();
        s->scroll->SetOffset(0.0);
        if (told) told((*lists)[static_cast<std::size_t>(index)].name);
        bump->Set(bump->Get() + 1);
    }));
    std::vector<MenuItem> actions;
    for (const std::string& title : {std::string("New"_localized), std::string("Open..."_localized), std::string("Rename..."_localized), std::string("Remove"_localized)}) {
        MenuItem item;
        item.title = title;
        actions.push_back(std::move(item));
    }
    children.push_back(ArrowlessPopUp(std::move(actions)));
    // controlTextDidChange: -> _reloadColorListTableViewForFilterChange: the rows again, the table reloaded, the panel's colour reselected.
    children.push_back(EditedSearchField("Search"_localized, s->filter, [s, bump](std::string text) {
        if (text == s->filter) return;
        s->filter = std::move(text);
        s->scroll->SetOffset(0.0);
        bump->Set(bump->Get() + 1);
    }, false));

    auto drawing = std::make_shared<Drawing>();
    drawing->state = s;
    drawing->active = Runtime::Env<AppearsActiveKey>();
    const std::shared_ptr<const ColorPaletteLook> look = appearance == Appearance::Dark ? dark : light;
    if (look) drawing->look = *look;
    if (const std::shared_ptr<const LabelMeasure> measure = Runtime::Env<LabelMeasureKey>()) {
        std::vector<std::string> seams;
        drawing->lineHeight = measure->Measure("", TitlePointSize, Runtime::Env<DisplayScaleKey>(), seams).height;
    }
    std::vector<int> rows;
    if (!lists.empty()) {
        const ColorPalette& palette = lists[static_cast<std::size_t>(s->list)];
        rows = ColorPaletteRows(palette, s->filter);
        // _selectColorAtIndex: selects the best row and scrolls it into view.
        const std::optional<int> before = s->selected;
        s->selected = ColorPaletteMatch(palette, rows, s->selected, color, appearance);
        if (s->selected && s->selected != before)
            s->reveal = static_cast<int>(std::find(rows.begin(), rows.end(), *s->selected) - rows.begin());
        for (std::size_t i = 0; i < rows.size(); ++i) {
            const ColorPaletteEntry& entry = palette.colors[static_cast<std::size_t>(rows[i])];
            drawing->rows.push_back({entry.title, ColorPaletteColor(entry, appearance)});
            if (s->selected && *s->selected == rows[i]) drawing->selected = static_cast<int>(i);
        }
    }
    // tableViewSelectionDidChange: sets the panel's colour unless it is equal already; selectColor: sets it when the same row is clicked.
    const auto chosen = [s, bump, rows, lists = palettes, appearance, told = changed](int row) {
        if (!lists || row < 0 || row >= static_cast<int>(rows.size())) return;
        const ColorPaletteEntry& entry = (*lists)[static_cast<std::size_t>(s->list)].colors[static_cast<std::size_t>(rows[static_cast<std::size_t>(row)])];
        s->selected = rows[static_cast<std::size_t>(row)];
        if (const std::optional<Color> c = ColorPaletteColor(entry, appearance); c && told) told(*c);
        bump->Set(bump->Get() + 1);
    };
    const int count = static_cast<int>(rows.size());
    Runtime::LeafOptions leaf;
    leaf.kind = ColorPaletteTableKind, leaf.mirrors = false;
    leaf.sizing = [](const Runtime::ProposedSize& p) { return Size{p.width.value_or(0.0), p.height.value_or(0.0)}; };
    leaf.payload = drawing;
    leaf.input = std::make_shared<Input>(s, count, drawing->selected, chosen);
    // The table is its rows' height, and the clip view's at least.
    children.push_back(Runtime::GeometryReader([s, count, leaf](const Runtime::GeometryProxy& proxy) {
        const Size room = proxy.GetSize();
        const double content = std::max(ColorPaletteContentHeight(count), room.height);
        // scrollRowToVisible: the row's rectangle into the clip, moved the least (scrollRectToVisible:'s rule is not read: seam
        // PaletteScrollToRow).
        if (s->reveal && room.height > 0.0) {
            s->scroll->SetGeometry(room, {room.width, content});
            const double top = Inset + RowHeight * *s->reveal, bottom = top + RowHeight, offset = s->scroll->Offset();
            if (top < offset) s->scroll->SetOffset(top);
            else if (bottom > offset + room.height) s->scroll->SetOffset(bottom - room.height);
            s->reveal.reset();
        }
        return Runtime::Element(ScrollContainer{{.model = s->scroll}, Runtime::Leaf(leaf).Frame(room.width, content)});
    }));

    auto rects = [](Size bounds, std::span<Runtime::LayoutChild* const>) {
        const ColorPalettesLayout l = ColorPalettesLayoutOf(bounds);
        return std::vector<Rect>{l.listPopUp, l.actionPopUp, l.search, l.table};
    };
    return Runtime::CustomLayout(std::make_shared<ColorPanelRects>(rects), std::move(children));
}

// CopyCustomColorCore finds alternateSelectedControlColor's effect style (16) and builds its preset from the appearance's rendition (element
// 197, part 178; Notes\AppKit\ColorPaletteOpen26B131.md, section 1); applyCustomForegroundColor puts the tint in the tintable overlay and
// newColorByProcessingColor composites the overlays in a 1 x 1 sRGB context. Aqua: the tint, multiply black at 0.06, plusDarker black at
// 0.06; DarkAqua: the tint, multiply grey 212 at 1, colorBurn grey 236 at 1. plusDarker over the opaque destination is DAplusdDA's
// max(0, d + s - sa) (judged, ColorPanelLast26B131.md section 4); multiply's and colorBurn's formulas and the 8-bit context's rounding of the
// float fills are not read (seam EffectRounding).
//@re D CoreUI -[CUIShapeEffectStack newColorByProcessingColor:]
Color AlternateSelectedControlColor(const Color& accent, Appearance appearance) {
    const auto each = [&](auto f) { return Color{static_cast<float>(f(accent.r)), static_cast<float>(f(accent.g)), static_cast<float>(f(accent.b)), 1.0f}; };
    if (appearance == Appearance::Dark) {
        const double grey = 212.0 / 255.0, burn = 236.0 / 255.0;
        return each([&](double c) {
            const double m = c * grey;
            return m >= 1.0 ? 1.0 : std::max(0.0, 1.0 - (1.0 - m) / burn);
        });
    }
    const double a = 0.06;
    return each([&](double c) { return std::max(0.0, c * (1.0 - a) - a); });
}

// The clip view's controlBackgroundColor under the table; for each row in view: the selection (highlightSelectionInClipRect:, the row inset
// 10 on each side, a continuous rounded rectangle of radius 8, the accent fill when the table is first responder in an active window, else
// secondarySelectedControlColor), then the cell: the swatch filled with its colour and its 2 point tertiaryLabelColor stroke clipped to its
// inside, the name at 13 in controlTextColor, white over the accent. The name is clipped to its title rect (the cell's truncation is not
// read: seam PaletteNameTruncation). The scroller is the container's.
//@re D AppKit -[NSTableView _highlightRegularSelectionInRange:clipRect:]
void AppendColorPaletteTables(Runtime::DrawSpan list, Point origin, std::vector<ControlOverlay>& parts) {
    for (const Runtime::DrawItem& item : list) {
        if (item.kind != ColorPaletteTableKind || item.payload == nullptr) continue;
        const auto& d = *static_cast<const Drawing*>(item.payload.get());
        const Rect shows = item.viewport.value_or(item.frame), table{origin.x + shows.x, origin.y + shows.y, shows.width, shows.height};
        ControlOverlay background;
        background.frame = table, background.color = d.look.background;
        parts.push_back(std::move(background));
        const double top = origin.y + item.frame.y + Inset;
        const bool emphasized = d.state && d.state->focused && d.active;
        const double cellX = table.x + Inset + CellPadding, cellRight = table.x + table.width - Inset - CellPadding;
        for (std::size_t i = 0; i < d.rows.size(); ++i) {
            const double y = top + RowHeight * static_cast<double>(i);
            if (y + RowHeight <= table.y || y >= table.y + table.height) continue;
            const bool selected = d.selected && *d.selected == static_cast<int>(i);
            if (selected) {
                ControlOverlay fill;
                fill.frame = {table.x + Inset, y, table.width - 2.0 * Inset, RowHeight};
                fill.cornerRadius = SelectionRadius, fill.continuous = true, fill.clip = table;
                fill.color = emphasized ? d.look.emphasized : d.look.unemphasized;
                parts.push_back(std::move(fill));
            }
            const Rect swatch{cellX + SwatchInset, y + std::floor((RowHeight - (RowHeight - 2.0)) * 0.5), SwatchWidth, RowHeight - 2.0};
            if (d.rows[i].color) {
                ControlOverlay fill;
                fill.frame = swatch, fill.cornerRadius = SwatchRadius, fill.color = *d.rows[i].color, fill.clip = table;
                parts.push_back(std::move(fill));
            }
            ControlOverlay rim;
            rim.frame = swatch, rim.cornerRadius = SwatchRadius, rim.ring = 1.0, rim.color = d.look.rim, rim.clip = table;
            parts.push_back(std::move(rim));
            const double titleX = cellX + SwatchWidth + SwatchInset + TitleGap;
            const double titleY = y + std::floor((RowHeight - d.lineHeight) * 0.5);
            const double titleWidth = std::max(0.0, cellRight - titleX);
            ControlOverlay title;
            title.frame = {titleX, titleY, titleWidth, d.lineHeight};
            title.text = d.rows[i].title, title.pointSize = TitlePointSize;
            title.color = selected && emphasized ? d.look.emphasizedText : d.look.text;
            const double top = std::max(table.y, titleY), bottom = std::min(table.y + table.height, titleY + d.lineHeight);
            title.clip = Rect{titleX, top, titleWidth, std::max(0.0, bottom - top)};
            parts.push_back(std::move(title));
        }
    }
}

} // namespace Glassier::Components
