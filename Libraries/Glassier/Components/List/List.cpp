#include <Glassier/Components/List.h>

#include "RowTraits.h"

#include "../Phone/PhoneList.h"
#include "../SwipeActions/SwipeRow.h"
#include "../Table/RowsInput.h"

#include <Glassier/Components/Button.h>
#include <Glassier/Components/ColorPalettes.h>
#include <Glassier/Components/ControlArt.h>
#include <Glassier/Components/HierarchicalColors.h>
#include <Glassier/Components/Idiom.h>
#include <Glassier/Components/NavigationStack.h>
#include <Glassier/Components/PressInput.h>
#include <Glassier/Components/Primitives.h>
#include <Glassier/Components/ScrollContainer.h>
#include <Glassier/Components/TableView.h>
#include <Glassier/Components/WindowActions.h>
#include <GlassierWords/Strings.h>

#include <algorithm>
#include <limits>
#include <memory>
#include <utility>

namespace Glassier::Components {

using namespace GlassierWords;

namespace {

using RowIds = std::set<std::string>;

// A row of an outline as it stands among those that show.
struct OutlinePlace {
    OutlineItem item;
    int level = 0;
    bool expanded = false;
};

// The rows that show: those of an open row under it, one level in.
//@own: the outline's rows one after another
void AppendPlaces(const std::vector<OutlineItem>& items, const RowIds& open, int level, std::vector<OutlinePlace>& places) {
    for (const OutlineItem& item : items) {
        const bool expanded = item.children && open.contains(item.id);
        places.push_back({item, level, expanded});
        if (expanded) AppendPlaces(item.children(), open, level + 1, places);
    }
}

// The rows of every section one after another, as the selection counts them.
struct ListRows {
    std::vector<OutlinePlace> places;   // an outline's, one for each row
    std::vector<Runtime::LazySection> sections;
    std::vector<int> before;   // how many rows the sections before each have
    int count = 0;

    //@own: the sections' rows counted
    explicit ListRows(std::vector<Runtime::LazySection> all) : sections(std::move(all)) {
        for (const Runtime::LazySection& s : sections) before.push_back(count), count += static_cast<int>(s.count);
    }
    //@own: an outline's, in one section
    explicit ListRows(std::vector<OutlinePlace> outline) : ListRows(std::vector<Runtime::LazySection>{{.count = outline.size(),
        .row = [shown = outline](std::size_t row) { return shown[row].item.row(); }, .id = [shown = outline](std::size_t row) { return shown[row].item.id; }}}) {
        places = std::move(outline);
    }
    //@own: what a row is known by
    std::string Id(std::size_t section, std::size_t row) const {
        const Runtime::LazySection& s = sections[section];
        return s.id ? s.id(row) : std::to_string(before[section] + static_cast<int>(row));
    }
    //@own: the same by the row's number among all
    std::string Id(int row) const {
        const auto after = std::upper_bound(before.begin(), before.end(), row);
        const auto section = static_cast<std::size_t>(after - before.begin()) - 1;
        return Id(section, static_cast<std::size_t>(row - before[section]));
    }
};

// An outline's rows opened and closed, those inside with them where it is asked.
using Expander = std::function<void(const std::vector<std::string>& ids, bool open, bool inside)>;

// What a drag of rows carries: which list they are of, their section and their numbers in it.
struct DraggedRows {
    const void* list = nullptr;
    std::size_t section = 0;
    std::vector<std::size_t> rows;
};

// Where the rows of a drag would go: before the row of a number in their section, and how far down what scrolls that is.
struct DropPlace {
    std::size_t to = 0;
    double y = 0.0;
    bool operator==(const DropPlace&) const = default;
};

// A list that only takes rows between others splits each at its middle; one row alone over itself goes nowhere.
//@re D AppKit -[NSTableView _determineDropCandidateForDragInfo:]
std::optional<DropPlace> PlaceForRows(const Runtime::LazyRows& rows, const DraggedRows& dragged, double y) {
    std::optional<DropPlace> place;
    for (const Runtime::LazyRowPlace& p : rows.placed) {
        if (p.section != dragged.section) continue;
        const bool on = y >= p.start && y < p.start + p.length;
        if (on && dragged.rows.size() == 1 && dragged.rows.front() == p.row) return std::nullopt;
        if (!place || y >= p.start + p.length * 0.5) place = y < p.start + p.length * 0.5 ? DropPlace{p.row, p.start} : DropPlace{p.row + 1, p.start + p.length};
    }
    return place;
}

class ListInput final : public RowsInput {
public:
    //@own: the input over the list's rows, `top` below the start of what scrolls
    ListInput(RowsRules rules, std::shared_ptr<RowsState> state, std::shared_ptr<ScrollModel> scroll, Runtime::State<bool> focused, bool enabled, std::shared_ptr<const ListRows> rows,
              std::shared_ptr<const Runtime::LazyRows> places, Runtime::ScrollViewProxy proxy, double top, Expander expand, Runtime::State<std::string> swiped)
        : RowsInput(std::move(rules), std::move(state), std::move(scroll), std::move(focused), enabled), rows_(std::move(rows)), places_(std::move(places)), proxy_(std::move(proxy)), top_(top), expand_(std::move(expand)), swiped_(std::move(swiped)) {}

    // A press while a row shows its swipe actions only closes it.
    //@own: the closing of TableReorder26B131.md section 10.2
    void OnPointer(Runtime::PointerPhase phase, Point point, Size size, int clicks, Runtime::KeyModifiers modifiers) override {
        if (phase == Runtime::PointerPhase::Down && !swiped_->empty()) return static_cast<void>(swiped_ = std::string());
        RowsInput::OnPointer(phase, point, size, clicks, modifiers);
    }

protected:
    int Count() const override { return rows_->count; }
    std::string IdOf(int row) const override { return rows_->Id(row); }
    //@own: the row at a height, the one after it for a header; past those that show, the next one there
    int RowAt(double y) const override {
        const std::vector<Runtime::LazyRowPlace>& placed = places_->placed;
        if (placed.empty()) return y < top_ ? -1 : Count();
        for (const Runtime::LazyRowPlace& p : placed)
            if (y - top_ < p.start + p.length) return y - top_ < p.start && &p == &placed.front() ? Number(p) - 1 : Number(p);
        return Number(placed.back()) + 1;
    }
    //@own: by the row's id, whether or not it is described
    void Reveal(int row, bool smooth) const override {
        if (smooth) Runtime::WithAnimation(Runtime::Animation::Default(), [&] { proxy_.ScrollTo(IdOf(row)); });
        else proxy_.ScrollTo(IdOf(row));
    }
    //@own: a header is not a row
    bool Takes(int row, Point point, double) const override {
        return std::ranges::none_of(places_->placed, [&](const Runtime::LazyRowPlace& p) { return Number(p) == row && point.y - top_ >= p.start; });
    }

    bool Drags(int row) const override {
        const auto after = std::upper_bound(rows_->before.begin(), rows_->before.end(), row);
        return static_cast<bool>(rows_->sections[static_cast<std::size_t>(after - rows_->before.begin()) - 1].move);
    }
    bool Opens() const override { return !rows_->places.empty(); }
    Level LevelOf(int row) const override {
        const OutlinePlace& place = rows_->places[static_cast<std::size_t>(row)];
        return {place.level, static_cast<bool>(place.item.children), place.expanded};
    }
    void Expand(const std::vector<std::string>& ids, bool open, bool inside) const override { expand_(ids, open, inside); }

private:
    int Number(const Runtime::LazyRowPlace& p) const { return rows_->before[p.section] + static_cast<int>(p.row); }

    std::shared_ptr<const ListRows> rows_;
    std::shared_ptr<const Runtime::LazyRows> places_;
    Runtime::ScrollViewProxy proxy_;
    double top_;
    Expander expand_;
    Runtime::State<std::string> swiped_;
};

// The triangle's press, which is a button's, with whether Option was held at its end.
class TriangleInput final : public PressInput {
public:
    //@own: the press over the row's action
    TriangleInput(Runtime::State<bool> pressed, std::function<void(bool inside)> toggle, bool enabled, std::shared_ptr<bool> option = std::make_shared<bool>(false))
        : PressInput(std::move(pressed), [toggle = std::move(toggle), option] { toggle(*option); }, enabled, {}), option_(option) {}
    //@re D AppKit -[NSOutlineView _outlineControlClicked:]
    void OnPointer(Runtime::PointerPhase phase, Point point, Size size, int clicks, Runtime::KeyModifiers modifiers) override {
        *option_ = modifiers.option;
        PressInput::OnPointer(phase, point, size, clicks, modifiers);
    }
    //@own: the arrows open and close, and Tab passes it
    bool Focusable() const override { return false; }

private:
    std::shared_ptr<bool> option_;
};

// NSOutlineButtonCell's: the catalog's art of its direction, which does not turn, in the colour of the row's text.
struct OutlineTriangle {
    bool open = false;
    bool emphasized = false;
    std::function<void(bool inside)> toggle;
    Runtime::State<bool> pressed = false;
    //@re D AppKit _CUIDisclosureImageWithState_direction_
    Runtime::Element body() {
        const Appearance appearance = Runtime::Env<AppearanceKey>();
        ControlOverlay look;
        if (const auto art = Runtime::Env<ControlArtKey>())
            if (const auto table = art->Table(appearance)) {
                const bool left = Runtime::Env<Runtime::LayoutDirectionKey>() == Runtime::LayoutDirection::RightToLeft;
                look.picture = open ? table->triangleDown : left ? table->triangleLeft : table->triangleRight;
                look.pictureKey = open ? "tableTriangleDown" : left ? "tableTriangleLeft" : "tableTriangleRight";
            }
        look.multiply = emphasized ? Color{1.0f, 1.0f, 1.0f, 1.0f} : HierarchicalColor(HierarchicalLevel::Primary, appearance);
        return Picture(std::move(look)).Overlay(Area(std::make_shared<TriangleInput>(pressed, toggle, Runtime::Env<IsEnabledKey>()))).Frame({.width = 13.0, .height = 13.0}).AccessibilityHidden();
    }
};

//@re D SwiftUI static Color.emphasizedGroupBackground
Color StripeColor(Appearance appearance) {
    return appearance == Appearance::Dark ? Color{1.0f, 1.0f, 1.0f, 0.05f} : Color{0.0f, 0.0f, 0.0f, 0.03f};
}

struct ListView {
    std::shared_ptr<const ListRows> rows;                      // or an outline, whose rows are those that show
    std::shared_ptr<const std::vector<OutlineItem>> outline;
    ListOptions options;
    Runtime::State<std::shared_ptr<RowsState>> state = std::make_shared<RowsState>();
    Runtime::State<std::shared_ptr<ScrollModel>> scroll = std::make_shared<ScrollModel>();
    Runtime::State<std::shared_ptr<Runtime::LazyRows>> places = std::make_shared<Runtime::LazyRows>();
    Runtime::State<bool> focused = false;
    Runtime::State<RowIds> own = RowIds{};   // the rows open, without the program's
    Runtime::State<std::string> swiped = std::string();   // the row whose swipe actions show
    Runtime::State<std::optional<DropPlace>> drop = std::optional<DropPlace>();   // where a drag of its rows would leave them
    Runtime::Element body();
    Runtime::Element Rows(const Runtime::ScrollViewProxy& proxy);
};

// What a list's rows are drawn with.
struct RowStyle {
    TableMetrics metrics;
    double minHeight = 0.0;
    std::shared_ptr<const TableLook> look;
    Color stripe;
    bool alternating = false, emphasized = false;
    RowIds selected;
    std::function<void(const std::string& id)> select;   // none for a list without a selection
    Expander expand;
    std::function<void(const std::string& id)> remove;   // onDelete, which gives a row without swipe actions one
    std::optional<Runtime::State<std::string>> swiped;
};

// A cell: its insets, 4 above and below, in the row's least height, from the table's content inset and padding on. Under it the ground of an
// alternating row, or the selection.
//@re D SwiftUI CellContentModifier.body(content:)
Runtime::Element Cell(Runtime::Element content, const RowStyle& style, double indentation = 0.0) {
    const auto* own = content.TraitOf<RowInsetsKey>();
    Runtime::FlexFrameOptions room;
    room.minHeight = style.minHeight, room.maxWidth = std::numeric_limits<double>::infinity(), room.alignment = Runtime::Alignment::Leading();
    const Runtime::EdgeInsets insets = own ? *own : Runtime::EdgeInsets{4.0, 0.0, 4.0, 0.0};
    return std::move(content)
        .Environment<LinkRowKey>({LinkPlace::List, insets})
        .Padding(insets)
        .Padding(Runtime::EdgeSet::Leading, indentation)
        .Frame(room)
        .Padding(Runtime::EdgeSet::Leading | Runtime::EdgeSet::Trailing, style.metrics.rowContentInset + style.metrics.rowContentPadding);
}

//@re D AppKit -[NSTableRowView drawSelectionInRect:]
Runtime::Element Ground(const Color& color, const TableMetrics& metrics) {
    return Shape(metrics.cornerRadius > 0.0 ? ShapeKind::RoundedRectangle : ShapeKind::Rectangle, color, metrics.cornerRadius)
        .Padding(Runtime::EdgeSet::Leading | Runtime::EdgeSet::Trailing, metrics.rowBackgroundInset);
}

// The line is the last point of the row, from its content to as far from the other side; none where one of the two rows it is between is selected,
// nor among alternating rows.
//@re D SwiftUI ListTableRowView.drawsSeparator()
Runtime::Element Row(const ListRows& rows, std::size_t section, std::size_t row, const RowStyle& style) {
    const Runtime::LazySection& s = rows.sections[section];
    const std::string id = rows.Id(section, row);
    const int number = rows.before[section] + static_cast<int>(row);
    const bool selected = style.selected.contains(id), next = number + 1 < rows.count && !style.selected.empty() && style.selected.contains(rows.Id(number + 1));
    Runtime::Element content = s.row(row);
    // Under an animation a row fades as it slides down into its place, and up out of it (recursivelyDiffRows, 0x19b0ff398).
    const auto* const transition = content.TraitOf<Runtime::TransitionKey>();
    const Runtime::Transition comes = transition ? *transition : Runtime::Transition::Move(Runtime::Edge::Top).Combined(Runtime::Transition::Opacity());
    const bool* const asked = content.TraitOf<RowSeparatorKey>();
    const Color* const tint = content.TraitOf<RowSeparatorTintKey>();
    const RowSwipes* const asks = content.TraitOf<RowSwipesKey>();
    RowSwipes swipes = asks ? *asks : RowSwipes{};
    if (asks == nullptr && style.remove) swipes.trailing = {{.title = "Delete"_localized, .action = [remove = style.remove, id] { remove(id); }, .destructive = true}};
    // Between two rows of an emphasized selection it is the quaternary level over one.
    const std::optional<Color> color = tint ? std::optional(*tint) : selected && style.emphasized ? std::optional(Color{1.0f, 1.0f, 1.0f, 0.2f}) : std::nullopt;
    const bool line = selected == next && (asked ? *asked : !style.alternating);
    const OutlinePlace* const place = rows.places.empty() ? nullptr : &rows.places[static_cast<std::size_t>(number)];
    const double indentation = place != nullptr ? OutlineContentIndentation(style.metrics, place->level) : 0.0;
    Runtime::Element cell = Cell(std::move(content), style, indentation);
    if (place != nullptr && place->item.children && place->item.triangle) {
        const double x = style.metrics.rowContentInset + style.metrics.disclosureLeadingSpacing + indentation - OutlineContentIndentation(style.metrics, 0);
        const auto toggle = [expand = style.expand, id, open = place->expanded](bool inside) { expand({id}, !open, inside); };
        cell = std::move(cell).Overlay(Runtime::Element(OutlineTriangle{place->expanded, selected && style.emphasized, toggle}).Padding(Runtime::EdgeSet::Leading, x), Runtime::Alignment::Leading());
    }
    // The same modifiers however the row stands: one that is selected is the same view, with its state and the drag that begins on it.
    cell = std::move(cell).Environment<BackgroundProminenceKey>(selected && style.emphasized ? BackgroundProminence::Increased : BackgroundProminence::Standard);
    if (style.look) {
        Runtime::Element ground = Runtime::Spacer(0.0);
        if (selected) ground = Ground(style.emphasized ? style.look->emphasized : style.look->unemphasized, style.metrics);
        else if (style.alternating && row % 2 == 1) ground = Ground(style.stripe, style.metrics);
        cell = std::move(cell).Background(std::move(ground));
    }
    Runtime::Element under = Runtime::Spacer(0.0);
    if (line) under = Divider(color).Padding(Runtime::EdgeSet::Leading, indentation).Padding(Runtime::EdgeSet::Leading | Runtime::EdgeSet::Trailing, style.metrics.rowContentInset + style.metrics.rowContentPadding);
    cell = std::move(cell).Overlay(std::move(under), {Runtime::HorizontalAlignment::Center, Runtime::VerticalAlignment::Bottom});
    if (swipes.Any()) cell = SwipingRow(std::move(cell), id, std::move(swipes), *style.swiped, style.metrics.rowBackgroundInset);
    Runtime::AccessibilityProperties said{.role = Runtime::AccessibilityRole::Row, .position = number + 1, .count = rows.count};
    if (style.select) said.selected = selected, said.select = [select = style.select, id] { select(id); };
    if (place != nullptr && place->item.children) {
        said.expanded = place->expanded;
        said.expand = [expand = style.expand, id](bool open) { expand({id}, open, false); };
    }
    return std::move(cell).Accessibility(std::move(said)).Transition(comes).Id(id);
}

//@own: the list in a reader, which brings its rows into view
Runtime::Element ListView::body() {
    if (!outline && Runtime::Env<InterfaceIdiomKey>() == InterfaceIdiom::Phone)
        return PhoneList({rows, &rows->sections}, [rows = rows](std::size_t section, std::size_t row) { return rows->Id(section, row); }, options);
    // The reader asks these later than the body, and a program's own value tells only the views whose bodies read it.
    if (options.selection) (void)options.selection->Get();
    if (options.expanded) (void)options.expanded->Get();
    return Runtime::ScrollViewReader([view = *this](const Runtime::ScrollViewProxy& proxy) mutable { return view.Rows(proxy); });
}

// NSDraggingDestinationView's of an outline: 10 high about the edge of the two rows, from 3 before the rows' content inset to 3 before the
// list's end; a circle of 6 stroked from 2 on and the line from 8 on, to 8 before its end; both 2 thick.
//@re D AppKit __NSTableViewDrawDropFeedback
Runtime::Element InsertionLine(double y, double contentInset, const Color& color) {
    ControlOverlay ring;
    ring.cornerRadius = 4.0, ring.ring = 2.0, ring.color = color;
    return Runtime::ZStack({Runtime::HorizontalAlignment::Leading, Runtime::VerticalAlignment::Center},
                           Shape(ShapeKind::Circle, std::move(ring)).Frame({.width = 8.0, .height = 8.0}).Padding(Runtime::EdgeSet::Leading, contentInset - 2.0),
                           Shape(ShapeKind::Rectangle, color).Frame({.height = 2.0}).Padding(Runtime::EdgeSet::Leading, contentInset + 5.0).Padding(Runtime::EdgeSet::Trailing, 11.0))
        .Frame({.height = 10.0})
        .Padding(Runtime::EdgeSet::Top, y - 5.0)
        .AllowsHitTesting(false);
}

// NSTableViewStyle 2 for an inset list, 1 (as wide as the list) for a plain or a bordered one, which SwiftUI strokes with a rounded rectangle of 3.
//@re D SwiftUI InsetListStyle.Body.body
Runtime::Element ListView::Rows(const Runtime::ScrollViewProxy& proxy) {
    const bool inset = options.style != ListStyle::Plain && options.style != ListStyle::Bordered;
    const Appearance appearance = Runtime::Env<AppearanceKey>();
    auto style = std::make_shared<RowStyle>();
    if (outline) {
        const Runtime::Binding<RowIds> open = options.expanded ? *options.expanded : Runtime::Binding<RowIds>(own);
        std::vector<OutlinePlace> places;
        AppendPlaces(*outline, open.Get(), 0, places);
        rows = std::make_shared<const ListRows>(std::move(places));
        style->expand = [open, outline = outline](const std::vector<std::string>& ids, bool opens, bool inside) {
            RowIds next = open.Get();
            const std::set<std::string> asked(ids.begin(), ids.end());
            const std::function<void(const std::vector<OutlineItem>&, bool)> walk = [&](const std::vector<OutlineItem>& items, bool all) {
                for (const OutlineItem& item : items) {
                    if (!item.children) continue;
                    const bool shown = open.Get().contains(item.id), now = all || asked.contains(item.id);
                    if (now && opens) next.insert(item.id);
                    if (now && !opens) next.erase(item.id);
                    if ((now && inside) || shown) walk(item.children(), now && inside);
                }
            };
            walk(*outline, false);
            Runtime::WithAnimation(Runtime::Animation::EaseOut(0.2), [&] { open.Set(next); });
        };
    }
    style->metrics = TableMetricsFor(TableEffectiveStyle(inset ? TableStyle::Inset : TableStyle::FullWidth), true);
    style->minHeight = options.minRowHeight.value_or(inset ? 28.0 : 24.0);
    if (const auto art = Runtime::Env<ControlArtKey>()) style->look = art->Table(appearance);
    style->alternating = options.alternatingRows;
    style->swiped.emplace(swiped);
    if (options.remove) style->remove = [remove = options.remove](const std::string& id) { remove({id}); };
    if (style->look) style->stripe = inset ? style->look->alternating : StripeColor(appearance);
    style->emphasized = *focused && Runtime::Env<AppearsActiveKey>();
    if (options.selection) {
        style->selected = options.selection->Get();
        style->select = [selection = *options.selection, selectable = options.selectable](const std::string& id) {
            if (!selectable || selectable(id)) selection.Set({id});
        };
    }

    std::vector<Runtime::LazySection> sections;
    for (std::size_t i = 0; i < rows->sections.size(); ++i) {
        const Runtime::LazySection& s = rows->sections[i];
        Runtime::LazySection section;
        const auto banner = [&](const Runtime::Element& view) {
            Runtime::Element cell = Cell(view, *style);
            return style->look && options.background ? std::move(cell).Background(Shape(ShapeKind::Rectangle, style->look->background)) : std::move(cell);
        };
        if (s.header) section.header = banner(*s.header);
        if (s.footer) section.footer = banner(*s.footer);
        section.count = s.count;
        section.id = [rows = rows, i](std::size_t row) { return rows->Id(i, row); };
        section.row = [rows = rows, style, i, list = static_cast<const void*>(state->get()), selection = options.selection](std::size_t row) {
            Runtime::Element view = Row(*rows, i, row, *style);
            if (!rows->sections[i].move) return view;
            Runtime::Gesture lift = Runtime::DragGesture();
            lift.row = true, lift.owner = list, lift.item = static_cast<std::size_t>(rows->before[i]) + row;
            // The row pressed, or all those selected with it.
            lift.lift = [rows, i, row, list, selection] {
                DraggedRows dragged{list, i, {}};
                const RowIds chosen = selection ? selection->Get() : RowIds{};
                if (!chosen.contains(rows->Id(i, row))) dragged.rows = {row};
                else
                    for (std::size_t r = 0; r < rows->sections[i].count; ++r)
                        if (chosen.contains(rows->Id(i, r))) dragged.rows.push_back(r);
                Runtime::DragGroup group{list, {}};
                for (const std::size_t r : dragged.rows) group.items.push_back(static_cast<std::size_t>(rows->before[i]) + r);
                Runtime::Transfer transfer = Runtime::Carrying(std::move(dragged));
                transfer.group = std::move(group);
                return transfer;
            };
            return std::move(view).ContentShape().Gesture(std::move(lift));
        };
        sections.push_back(std::move(section));
    }
    // One column has the same inset on every side (wantsUniformInsetsForSingleColumn).
    const double top = style->metrics.rowContentInset;
    Runtime::Element content = Runtime::LazyVStack({.alignment = Runtime::HorizontalAlignment::Leading, .spacing = 0.0, .pinned = {true, true}, .rows = *places}, std::move(sections))
                                   .Padding(Runtime::EdgeSet::Top | Runtime::EdgeSet::Bottom, top);
    const bool moves = std::ranges::any_of(rows->sections, [](const Runtime::LazySection& s) { return static_cast<bool>(s.move); });
    if (const std::optional<DropPlace> place = *drop)
        content = std::move(content).Overlay(InsertionLine(top + place->y, top, AlternateSelectedControlColor(AccentColor(appearance), appearance)), Runtime::Alignment::TopLeading());
    Runtime::Element list = ScrollContainer{{.model = *scroll}, std::move(content)};
    if (moves) {
        const auto placeOf = [places = *places, scroll = *scroll, top](const Runtime::Transfer& transfer, Point at) {
            return PlaceForRows(*places, *std::any_cast<DraggedRows>(&transfer.value), at.y + scroll->Position().y - top);
        };
        list = std::move(list).OnDrop({
            .accepts = [list = static_cast<const void*>(state->get())](const Runtime::Transfer& transfer) {
                const auto* const dragged = std::any_cast<DraggedRows>(&transfer.value);
                return dragged != nullptr && dragged->list == list;
            },
            .dropped = [placeOf, rows = rows](const Runtime::Transfer& transfer, Point at) {
                const std::optional<DropPlace> place = placeOf(transfer, at);
                const auto& dragged = *std::any_cast<DraggedRows>(&transfer.value);
                if (!place || dragged.section >= rows->sections.size() || !rows->sections[dragged.section].move) return false;
                // The table's own animation of its rows.
                Runtime::WithAnimation(Runtime::Animation::EaseOut(0.2), [&] { rows->sections[dragged.section].move(dragged.rows, place->to); });
                return true;
            },
            .updated = [placeOf, drop = drop](const Runtime::Transfer& transfer, Point at) mutable {
                const std::optional<DropPlace> place = placeOf(transfer, at);
                if (*drop != place) drop = place;
                return place ? Runtime::DropOperation::Move : Runtime::DropOperation::None;
            },
            .targeted = [drop = drop](bool over) mutable {
                if (!over && drop->has_value()) drop = std::optional<DropPlace>();
            },
        });
    }
    if (options.selection) {
        RowsRules rules{*options.selection, options.allowsMultipleSelection, options.selectable, options.activate, {}, Runtime::Env<Runtime::LayoutDirectionKey>() == Runtime::LayoutDirection::RightToLeft};
        rules.smooth = !Runtime::Env<ReduceMotionKey>();
        if (options.text) rules.texts = [text = options.text, rows = rows](int row) { return std::vector<std::string>{text(rows->Id(row))}; };
        if (options.remove) rules.remove = [remove = options.remove, selection = *options.selection] { remove(selection.Get()); };
        list = std::move(list).Background(Area(std::make_shared<ListInput>(std::move(rules), *state, *scroll, focused, Runtime::Env<IsEnabledKey>(), rows, *places, proxy, top, style->expand, swiped)));
    }
    list = std::move(list).Accessibility({.role = Runtime::AccessibilityRole::Outline});
    if (style->look && options.background) {
        Runtime::Element ground = Shape(ShapeKind::Rectangle, style->look->background);
        list = std::move(list).Background(options.style == ListStyle::Bordered ? std::move(ground) : Runtime::ReachSafeArea(Runtime::Env<Runtime::UnderTopBarKey>(), std::move(ground)));
    }
    if (options.style != ListStyle::Bordered) return list;
    ControlOverlay line;
    line.cornerRadius = 3.0, line.continuous = true, line.ring = 1.0, line.color = HierarchicalColor(HierarchicalLevel::Quinary, appearance);
    return std::move(list).Clipped(3.0).Overlay(Shape(ShapeKind::RoundedRectangle, std::move(line)));
}

} // namespace

//@own: see the header
Runtime::Element List(std::vector<Runtime::LazySection> sections, ListOptions options) {
    return ListView{std::make_shared<const ListRows>(std::move(sections)), nullptr, std::move(options)};
}

//@own: see the header
Runtime::Element List(std::vector<OutlineItem> items, ListOptions options) {
    return ListView{nullptr, std::make_shared<const std::vector<OutlineItem>>(std::move(items)), std::move(options)};
}

//@own: the options of a list that has one row selected at most
static ListOptions OverOne(ListOptions options, const Runtime::Binding<std::optional<std::string>>& selection) {
    options.allowsMultipleSelection = false;
    options.selection = Runtime::Binding<RowIds>(
        [selection] {
            const std::optional<std::string> id = selection.Get();
            return id ? RowIds{*id} : RowIds{};
        },
        [selection](RowIds ids) { selection.Set(ids.empty() ? std::nullopt : std::optional(*ids.begin())); });
    return options;
}

//@own: see the header
Runtime::Element List(std::vector<Runtime::LazySection> sections, Runtime::Binding<std::optional<std::string>> selection, ListOptions options) {
    return List(std::move(sections), OverOne(std::move(options), selection));
}

//@own: see the header
Runtime::Element List(std::vector<OutlineItem> items, Runtime::Binding<std::optional<std::string>> selection, ListOptions options) {
    return List(std::move(items), OverOne(std::move(options), selection));
}

} // namespace Glassier::Components

namespace Glassier::Runtime {

//@re D SwiftUI View.listRowInsets(_:)
Element Element::ListRowInsets(EdgeInsets insets) && { return std::move(*this).Trait<Components::RowInsetsKey>(insets); }
//@re D SwiftUI View.listRowSeparator(_:edges:)
Element Element::ListRowSeparator(bool visible) && { return std::move(*this).Trait<Components::RowSeparatorKey>(visible); }
//@re D SwiftUI View.listRowSeparatorTint(_:edges:)
Element Element::ListRowSeparatorTint(Color color) && { return std::move(*this).Trait<Components::RowSeparatorTintKey>(color); }

} // namespace Glassier::Runtime
