#include <Glassier/Components/SidebarList.h>

#include <Glassier/Components/Button.h>
#include <Glassier/Components/HierarchicalColors.h>
#include <Glassier/Components/Primitives.h>
#include <Glassier/Components/ScrollContainer.h>
#include <Glassier/Components/SearchField.h>
#include <Glassier/Components/TableView.h>
#include <Glassier/Components/TextField.h>
#include <Glassier/Components/TitlebarAccessory.h>
#include <Glassier/Material/GlassTint.h>

#include <algorithm>
#include <limits>
#include <map>
#include <utility>

namespace Glassier::Components {

namespace {

// The table's style data for a source list (style 5) under Solarium, its first-column inset, column inset, row background inset,
// corner radius and top padding (+96, +104, +112, +120, +72), from the defaultMetrics row read at 0x18b7ba1e8 (fields [6], [9],
// [8]) and the Solarium corner radius (section 11.3, the fourth sidebar pass).
struct SourceListStyle {
    double firstColumnInset, columnInset, rowBackgroundInset, cornerRadius, topPadding;
};

//@re D AppKit -[NSTableViewStyleData _updateProperties]
SourceListStyle SolariumSourceList() {
    return {6.0, 10.0, 10.0, 8.0, 10.0};
}

// The table is one of a split view's sidebar, in a window whose content is as high as the window (_resolveContainingSidebarType, 0x18aa4391c): its
// first row is at the safe area's top.
//@re D AppKit -[NSTableView _styleInsetsIncludingContentPadding:]
double TopPadding(bool column) {
    return column ? 0.0 : SolariumSourceList().topPadding;
}

} // namespace

//@re D AppKit _NSSidebarMetricsForRowSize_isSolariumEnabled
SidebarMetricsRow SidebarMetrics(SidebarRowSize size, bool solarium) {
    if (solarium) {
        switch (size) {
        case SidebarRowSize::Small: return {11, 22, 6, 1, 16, 10, 12, 0, 24, 4, 0, 0, 0, 0};
        case SidebarRowSize::Medium: return {13, 26, 6, 3, 16, 10, 12, 0, 32, 2, 0, 0, 0, 0};
        case SidebarRowSize::Large: return {15, 28, 6, 6, 16, 10, 12, 0, 40, 9, 0, 0, 0, 0};
        }
    }
    switch (size) {
    case SidebarRowSize::Small: return {11, 16, 6, 4, 16, 10, 13, 0, 24, 4, 0, 0, 0, 0};
    case SidebarRowSize::Medium: return {13, 20, 6, 4, 16, 10, 13, 0, 28, 2, 0, 0, 0, 0};
    case SidebarRowSize::Large: return {15, 24, 6, 4, 16, 10, 13, 0, 32, 9, 0, 0, 0, 0};
    }
    return {};
}

// The row's interiorBackgroundStyle is Emphasized for a selected row of an emphasized table, a table that is first responder in the key
// window (section 13.3); the selection is then the accent fill. The title of an emphasized row is alternateSelectedControlTextColor
// (+[NSDynamicSystemColor alternateSelectedControlTextColor] returns whiteColor), as an NSTableCellView's text field draws it (14.3): the
// SwiftUI path of 26B131's sidebar row was not found to set it (sections 27 to 29), and System Settings 27.3 is seen drawing it white
// (section 35). Otherwise the label colour.
//@re D AppKit -[NSTableRowView interiorBackgroundStyle]
SidebarRowLook SidebarRowLookOf(bool selected, bool focused, bool active, Appearance appearance) {
    if (!selected) return {SidebarSelection::None, HierarchicalColor(HierarchicalLevel::Primary, appearance)};
    if (focused && active) return {SidebarSelection::Emphasized, Color{1.0f, 1.0f, 1.0f, 1.0f}};
    return {SidebarSelection::Unemphasized, HierarchicalColor(HierarchicalLevel::Primary, appearance)};
}

namespace {

// The selection: emphasized, controlAccentColor; otherwise a black layer composited with the glass's vibrant matrix of quaternaryLabelColor,
// quinaryLabelColor in an inactive window.
//@re D AppKit -[NSTableRowView drawSelectionInRect:]
Runtime::Element SelectionFill(SidebarSelection selection, double radius, bool active, Appearance appearance) {
    ControlOverlay look;
    look.cornerRadius = radius, look.continuous = true;
    if (selection == SidebarSelection::Emphasized) {
        look.color = AccentColor(appearance);
    } else {
        const Color tint = HierarchicalColor(active ? HierarchicalLevel::Quaternary : HierarchicalLevel::Quinary, appearance);
        const auto matrix = Material::Recipe::GlassAdaptiveColorMatrix(appearance == Appearance::Dark, Material::Recipe::ResolvedSRGB(tint.r, tint.g, tint.b, tint.a));
        look.color = {0.0f, 0.0f, 0.0f, 1.0f};
        look.backdropMatrix.emplace();
        std::copy(std::begin(matrix.M), std::end(matrix.M), look.backdropMatrix->begin());
    }
    return Shape(ShapeKind::RoundedRectangle, std::move(look));
}

// NSSidebarMetricsGroupRow's height and font size (Solarium's table, fields [8] and [0]), and the space over a group row that is not the first
// (NSSidebarMetrics' Golden inset, 0x18ab2f0f4). What is under it (NSSidebarGroupRowBottomSpacing) is not read: nothing here, seam
// SidebarHeaderSpacing.
constexpr double kHeaderHeight = 19.0, kHeaderFont = 11.0, kHeaderSpace = 13.0;

//@own: a row's height with the space over it
double RowHeight(const SidebarRow& row, bool first, double label) { return !row.header ? label : kHeaderHeight + (first ? 0.0 : kHeaderSpace); }

} // namespace

//@own: the rows' heights summed as body() stacks them
std::optional<std::pair<double, double>> SidebarListView::Span(const std::string& id, bool column) const {
    const double label = SidebarMetrics(size, true)[8];
    double y = TopPadding(column);
    for (std::size_t i = 0; i < rows.size(); ++i) {
        const double height = RowHeight(rows[i], i == 0, label);
        if (!rows[i].header && rows[i].id == id) return std::pair(y, height);
        y += height;
    }
    return std::nullopt;
}

// The table: rows from the top padding down, each the cell's height. A cell is the column's rectangle (inset by the column inset on
// both sides) less the first-column inset on both sides (-[NSTableView frameOfCellAtColumn:row:] 0x18a489efc); its SwiftUI content
// is framed to at least m[8] high and centred (CellContentModifier 0x19ad649a8), so a label row is m[8]
// high. A label row is SidebarRow_Mac: the icon framed to m[1] wide at the cell's leading
// edge, then the title after m[2] - 2 (0x19a6701a8); the selection is the row's background inset by the row background inset
// horizontally (-[NSTableRowView _selectionViewRect] 0x18af5a6e8). The trailing column inset is taken equal to the leading one
// (tableColumnInsets returns one value). A symbol of its own is at imageScale large and medium weight (0x19a670b9c), in the item's tint, the
// accent, and in Color.primary where the background is prominent (calistogaIconStyle 0x19a670c58). A header is a group row: the subheadline
// emphasized in tertiaryLabelColor (0x18ab2e9a0, 0x18ab2ed08).
//@re D SwiftUI SidebarRow_Mac.body
Runtime::Element SidebarListView::body() const {
    using namespace Runtime;
    const SourceListStyle style = SolariumSourceList();
    const SidebarMetricsRow m = SidebarMetrics(size, true);
    const Appearance appearance = Env<AppearanceKey>();
    const bool active = Env<AppearsActiveKey>();
    constexpr EdgeSet sides = EdgeSet::Horizontal;
    const double cellInset = style.columnInset + style.firstColumnInset, rowHeight = m[8];
    FlexFrameOptions fill;
    fill.maxWidth = std::numeric_limits<double>::infinity(), fill.alignment = Alignment::Leading();

    std::vector<Element> children;
    const int count = static_cast<int>(std::ranges::count(rows, false, &SidebarRow::header));
    int at = 0;
    const std::function<void(const std::string&)>& choose = select;
    for (std::size_t i = 0; i < rows.size(); ++i) {
        const SidebarRow& row = rows[i];
        if (row.header) {
            children.push_back(TextLine(row.title, kHeaderFont, HierarchicalColor(HierarchicalLevel::Tertiary, appearance), true)
                                   .AccessibilityAddTraits(AccessibilityTraits::IsHeader)
                                   .Frame(fill)
                                   .Padding(sides, cellInset)
                                   .Frame(std::nullopt, kHeaderHeight)
                                   .Padding(EdgeSet::Top, RowHeight(row, i == 0, rowHeight) - kHeaderHeight));
            continue;
        }
        const SidebarRowLook look = SidebarRowLookOf(selection == row.id, focused, active, appearance);
        Element icon = row.symbol.empty() ? row.icon
                                          : SymbolImage(row.symbol, m[0], Symbol::LargeMediumScalars, look.selection == SidebarSelection::Emphasized ? look.title : AccentColor(appearance));
        Element label = HStack({VerticalAlignment::Center, m[2] - 2.0}, std::move(icon).Frame(m[1], std::nullopt), TextLine(row.title, m[0], look.title));
        if (!row.badge.empty())
            label = std::move(label).Badge(row.badge).Environment<BackgroundProminenceKey>(look.selection == SidebarSelection::Emphasized ? BackgroundProminence::Increased : BackgroundProminence::Standard);
        Element cell = std::move(label)
                           .Frame(fill)
                           .Padding(sides, cellInset)
                           .Frame(std::nullopt, rowHeight);
        if (look.selection != SidebarSelection::None)
            cell = std::move(cell).Background(SelectionFill(look.selection, style.cornerRadius, active, appearance).Padding(sides, style.rowBackgroundInset));
        // The whole row is the table's, wherever its cell is.
        cell = std::move(cell).Background(input ? Area(input(row.id)) : PressArea([select = select, id = row.id] {
            if (select) select(id);
        }));
        ++at;
        cell = std::move(cell).Accessibility({.label = row.title, .value = row.badge.empty() ? std::nullopt : std::optional(row.badge), .role = AccessibilityRole::Row, .children = AccessibilityChildren::Ignore, .selected = selection == row.id, .position = at, .count = count,
                                              .select = choose ? std::function<void()>([choose = choose, id = row.id] { choose(id); }) : nullptr});
        children.push_back(std::move(cell).Id(row.id));
    }
    return VStack({HorizontalAlignment::Leading, 0.0}, std::move(children)).Padding(EdgeSet::Top, TopPadding(Env<SidebarColumnKey>())).Accessibility({.role = AccessibilityRole::Outline});
}

// Under Solarium the placement is an accessory at the top of the column's split view item (SearchFieldPlacement.sidebar, 0x19ad60334): the field at
// the large control size (0x19b8fb2d0), in the content insets the accessory applies by itself, 9 over and under it and 10 beside it
// (-[NSSplitViewItemAccessoryViewController _contentInsets], 0x18aca53ec). The list scrolls under it, and the soft edge effect reaches down over it
// (_setBarBackgroundRequirement: 500).
//@re D SwiftUI static AppKitSearchFieldAdaptor.embedOrUpdateAccessoryViewController(_:searchItem:splitViewItem:preferenceBridge:)
Runtime::Element SidebarSearchable(Runtime::Element list, Runtime::Element field) {
    Runtime::Element bar = std::move(field).Environment<ControlSizeKey>(ControlSize::Large).Padding(Runtime::EdgeInsets{9.0, 10.0, 9.0, 10.0}).Background(TitlebarMark(true));
    return std::move(list).SafeAreaInset(Runtime::Edge::Top, std::move(bar), 0.0);
}

namespace {

// A row as a part of its list: the press and the keys are the list's, whichever row has them.
class SidebarRowInput final : public Runtime::InputHandler {
public:
    SidebarRowInput(std::string id, std::shared_ptr<const std::vector<std::string>> order, Runtime::Binding<std::string> selection, Runtime::State<bool> focused, std::function<void(const std::string&)> reveal)
        : id_(std::move(id)), order_(std::move(order)), selection_(std::move(selection)), focused_(std::make_shared<Runtime::State<bool>>(focused)), reveal_(std::move(reveal)) {}
    void OnPointer(Runtime::PointerPhase phase, Point, Size, int, Runtime::KeyModifiers) override {
        if (phase == Runtime::PointerPhase::Down) selection_.Set(id_);
    }
    // The table's rule for the arrows, over the label rows.
    bool OnKey(Runtime::Key key, Runtime::KeyPhase phase, Runtime::KeyModifiers modifiers) override {
        const bool up = key == Runtime::Key::Up;
        if (!up && key != Runtime::Key::Down) return false;
        if (phase == Runtime::KeyPhase::Up || order_->empty()) return true;
        TableSelection now;
        if (const auto at = std::ranges::find(*order_, selection_.Get()); at != order_->end()) now.rows.insert(static_cast<int>(at - order_->begin()));
        const TableSelection next = TableArrow(now, up, false, modifiers.control, {.rowCount = static_cast<int>(order_->size())});
        if (next.rows.empty()) return true;
        const std::string& id = (*order_)[static_cast<std::size_t>(*next.rows.begin())];
        if (next.rows != now.rows) selection_.Set(id);
        reveal_(id);
        return true;
    }
    bool FocusOnPress() const override { return true; }
    // One stop for the list: the selected row, while none of its rows has the focus.
    bool AlwaysKeyView() const override {
        if (**focused_ || order_->empty()) return false;
        const std::string chosen = selection_.Get();
        return id_ == (std::ranges::find(*order_, chosen) != order_->end() ? chosen : order_->front());
    }
    void OnFocus(bool focused) override {
        if (**focused_ != focused) *focused_ = focused;
    }
    // A source list has no focus ring: its emphasized selection says it.
    FocusShape Focus(Size) const override { return {}; }

private:
    std::string id_;
    std::shared_ptr<const std::vector<std::string>> order_;
    Runtime::Binding<std::string> selection_;
    std::shared_ptr<Runtime::State<bool>> focused_;
    std::function<void(const std::string&)> reveal_;
};

struct SelectableSidebar {
    std::vector<SidebarSection> sections;
    Runtime::Binding<std::string> selection;
    SidebarListOptions options;
    Runtime::State<bool> focused = false;
    Runtime::State<std::shared_ptr<ScrollModel>> scroll = std::make_shared<ScrollModel>();
    //@own: the sections as the source list's rows, in a scroll view
    Runtime::Element body() {
        auto order = std::make_shared<std::vector<std::string>>();
        SidebarListView list;
        const Runtime::Element none = Runtime::HStack({}, std::vector<Runtime::Element>{});
        for (const SidebarSection& section : sections) {
            if (!section.title.empty()) list.rows.push_back({{}, section.title, none, {}, {}, true});
            for (const SidebarItem& item : section.items) {
                list.rows.push_back({item.id, item.title, none, item.symbol, item.badge});
                order->push_back(item.id);
            }
        }
        list.size = options.size, list.selection = selection.Get(), list.focused = *focused;
        auto spans = std::make_shared<std::map<std::string, std::pair<double, double>>>();
        for (const std::string& id : *order)
            if (const auto span = list.Span(id, Runtime::Env<SidebarColumnKey>())) spans->emplace(id, *span);
        const auto reveal = [spans, model = *scroll](const std::string& id) {
            if (const auto it = spans->find(id); it != spans->end()) model->Reveal(it->second.first, it->second.first + it->second.second);
        };
        list.select = [selection = selection](const std::string& id) mutable { selection.Set(id); };
        list.input = [order, reveal, selection = selection, focused = std::make_shared<Runtime::State<bool>>(focused)](const std::string& id) {
            return std::make_shared<SidebarRowInput>(id, order, selection, *focused, reveal);
        };
        Runtime::Element rows = ScrollContainer{{.model = *scroll}, Runtime::Element(std::move(list))};
        if (!options.search) return rows;
        return SidebarSearchable(std::move(rows), EditedSearchField(options.prompt, *options.search, false).Id("sidebar.search"));
    }
};

} // namespace

//@own: see the header
Runtime::Element SidebarList(std::vector<SidebarSection> sections, Runtime::Binding<std::string> selection, SidebarListOptions options) {
    return SelectableSidebar{std::move(sections), std::move(selection), std::move(options)};
}

} // namespace Glassier::Components
