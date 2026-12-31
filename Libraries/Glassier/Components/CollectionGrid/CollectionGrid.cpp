#include <Glassier/Components/CollectionGrid.h>

#include "Geometry.h"

#include <Glassier/Components/ColorPalettes.h>
#include <Glassier/Components/HierarchicalColors.h>
#include <Glassier/Components/Primitives.h>
#include <Glassier/Components/ScrollContainer.h>
#include <Glassier/Components/TableView.h>
#include <Glassier/Components/WindowActions.h>
#include <Glassier/Runtime/Input.h>

#include <algorithm>
#include <any>
#include <limits>
#include <map>
#include <memory>
#include <utility>

namespace Glassier::Components {

namespace {

using Ids = std::set<std::string>;
using Highlights = std::map<std::string, CollectionHighlight>;

struct GridItems {
    std::vector<std::string> ids;   // of all the sections
    std::vector<CollectionSection> sections;
    std::vector<CollectionExtent> extents;
    CollectionGridOptions options;
    bool rightToLeft = false;
    bool smooth = true;   // the keys scroll with a motion
    bool Moves() const { return options.move || options.regroup; }
};

// The items' places for the lazy grid, kept for the width they were asked for last.
class GridPlan final : public Runtime::LazyPlan {
public:
    //@own: the plan of a grid's items
    explicit GridPlan(std::shared_ptr<const GridItems> items) : items_(std::move(items)) {}
    //@own: the columns, each as wide as an item
    std::vector<Runtime::GridColumn> Columns(double across) const override {
        std::vector<Runtime::GridColumn> out;
        for (const double x : In(across).Columns()) out.push_back({x, items_->options.itemSize.width, 0.0, 0.0});
        return out;
    }
    Runtime::LazySpan Header(double across, std::size_t section) const override { return In(across).Header(section); }
    Runtime::LazySpan Footer(double across, std::size_t section) const override { return In(across).Footer(section); }
    Runtime::LazySpan Line(double across, std::size_t section, std::size_t line) const override { return In(across).Line(section, line); }
    double Length(double across) const override { return In(across).Length(); }

private:
    //@own: from the leading edge, which the lazy grid mirrors itself
    const CollectionGeometry& In(double across) const {
        if (!geometry_ || across != across_) across_ = across, geometry_.emplace(items_->extents, across, items_->options, false);
        return *geometry_;
    }
    std::shared_ptr<const GridItems> items_;
    mutable double across_ = 0.0;
    mutable std::optional<CollectionGeometry> geometry_;
};

// What the grid keeps between two events, whichever description of it they come to.
struct GridState {
    std::optional<std::string> recent;   // the item selected last
    struct Press {
        std::optional<std::string> item;       // none: between the items
        std::optional<std::string> deselect;   // goes when the button does, unless a drag began
        Ids before;                            // the selection a rectangle goes over
        Point from{}, last{};                  // of what scrolls, and of what shows
        std::optional<double> scrolls;         // when the grid next goes on under a pointer past its edge
    };
    std::optional<Press> press;
};

struct DraggedItems {
    const void* grid = nullptr;
    std::vector<std::size_t> items;
};

// Over the room the items show in. Control stands for Command.
class GridInput final : public Runtime::InputHandler {
public:
    //@own: the input over the grid's state
    GridInput(std::shared_ptr<const GridItems> items, std::shared_ptr<GridState> state, std::shared_ptr<ScrollModel> scroll, Runtime::State<Highlights> highlights, Runtime::State<std::optional<Rect>> band,
              Runtime::State<bool> focused, bool enabled)
        : items_(std::move(items)), state_(std::move(state)), scroll_(std::move(scroll)), highlights_(std::move(highlights)), band_(std::move(band)), focused_(std::move(focused)), enabled_(enabled) {}

    void OnPointer(Runtime::PointerPhase phase, Point point, Size size, int clicks, Runtime::KeyModifiers modifiers) override;
    bool OnKey(Runtime::Key key, Runtime::KeyPhase phase, Runtime::KeyModifiers modifiers) override;
    std::optional<double> Wake(double now) override;
    bool Focusable() const override { return enabled_; }
    bool FocusOnPress() const override { return enabled_; }
    bool AlwaysKeyView() const override { return enabled_; }
    //@own: the items are told whether the grid has the keys
    void OnFocus(bool focused) override {
        if (*focused_ != focused) focused_ = focused;
    }
    //@own: the grid draws no ring of its own
    FocusShape Focus(Size) const override { return {}; }

private:
    CollectionGeometry Geometry() const { return {items_->extents, scroll_->Viewport().width, items_->options, items_->rightToLeft}; }
    bool Selectable(const std::string& id) const { return !items_->options.selectable || items_->options.selectable(id); }
    Ids Selected() const { return items_->options.selection->Get(); }
    void Select(Ids ids) {
        if (ids != Selected()) items_->options.selection->Set(std::move(ids));
    }
    void Highlight(Highlights next) {
        if (*highlights_ != next) highlights_ = std::move(next);
    }
    void Commit();
    void Stretch();
    bool Arrow(CollectionDirection direction, bool extends);

    std::shared_ptr<const GridItems> items_;
    std::shared_ptr<GridState> state_;
    std::shared_ptr<ScrollModel> scroll_;
    Runtime::State<Highlights> highlights_;
    Runtime::State<std::optional<Rect>> band_;
    Runtime::State<bool> focused_;
    bool enabled_;
};

//@re D AppKit -[NSCollectionViewMouseSession commitSelectionAndClearHighlighting]
void GridInput::Commit() {
    const Highlights shown = *highlights_;
    Highlight({});
    if (shown.empty()) return;
    Ids next = Selected();
    for (const auto& [id, highlight] : shown)
        if (highlight == CollectionHighlight::ForSelection) next.insert(id), state_->recent = id;
        else next.erase(id);
    Select(std::move(next));
}

// Shift is Command in a grid: neither takes a range. An item that is selected already is not alone after a plain click on it.
//@re D AppKit -[NSCollectionViewMouseSession handleEvent:]
void GridInput::OnPointer(Runtime::PointerPhase phase, Point point, Size, int clicks, Runtime::KeyModifiers modifiers) {
    using Phase = Runtime::PointerPhase;
    GridState& state = *state_;
    if (!enabled_ || phase == Phase::Cancel) {
        // A drag of the item pressed selects it.
        if (state.press && state.press->item) Commit();
        else Highlight({});
        if (band_->has_value()) band_ = std::optional<Rect>();
        return state.press.reset();
    }
    const Point on{point.x, point.y + scroll_->Position().y};
    if (phase == Phase::Down) {
        const std::optional<std::size_t> at = Geometry().At(on);
        const bool adds = modifiers.shift || modifiers.control;
        const Ids selected = Selected();
        GridState::Press press;
        press.from = on, press.last = point;
        if (!at) {
            if (!adds && items_->options.allowsEmptySelection) Select({}), state.recent.reset();
            press.before = Selected();
        } else {
            const std::string& id = items_->ids[*at];
            press.item = id;
            const bool one = !items_->options.allowsMultipleSelection;
            if (adds) {
                if (selected.contains(id)) {
                    if (items_->options.allowsEmptySelection || selected.size() > 1) press.deselect = id;
                } else if (Selectable(id)) {
                    Ids next = one ? Ids{} : selected;
                    next.insert(id), state.recent = id;
                    Select(std::move(next));
                }
            } else if (clicks % 2 == 1 && !selected.contains(id) && Selectable(id)) {
                Highlights next{{id, CollectionHighlight::ForSelection}};
                for (const std::string& other : selected) next[other] = CollectionHighlight::ForDeselection;
                Highlight(std::move(next));
            }
        }
        state.press = std::move(press);
        return;
    }
    if (!state.press) return;
    if (phase == Phase::Drag) {
        state.press->last = point;
        if (state.press->item || !items_->options.allowsMultipleSelection) return;
        Stretch();
    } else if (phase == Phase::Up) {
        const GridState::Press ended = *std::exchange(state.press, std::nullopt);
        if (band_->has_value()) band_ = std::optional<Rect>();
        Commit();
        if (ended.deselect) {
            Ids next = Selected();
            next.erase(*ended.deselect);
            Select(std::move(next));
        }
        if (clicks == 2 && ended.item && items_->options.activate && !modifiers.shift && !modifiers.control) items_->options.activate(*ended.item);
    }
}

// An item it meets is to be as it was not when the rectangle began, the others are as they were.
//@re D AppKit -[NSCollectionViewMouseSession updateDragSelectionForEvent:]
void GridInput::Stretch() {
    const GridState::Press& press = *state_->press;
    const Point to{press.last.x, press.last.y + scroll_->Position().y};
    const Rect band{std::min(press.from.x, to.x), std::min(press.from.y, to.y), std::max(std::abs(to.x - press.from.x), 1.0), std::max(std::abs(to.y - press.from.y), 1.0)};
    Highlights next;
    for (const std::size_t i : Geometry().In(band))
        if (const std::string& id = items_->ids[i]; Selectable(id)) next[id] = press.before.contains(id) ? CollectionHighlight::ForDeselection : CollectionHighlight::ForSelection;
    Highlight(std::move(next));
    if (*band_ != std::optional(band)) band_ = std::optional(band);
}

// Each 0.05 s while the pointer is held past an edge, by as much as brings the point there in sight.
//@re D AppKit -[NSCollectionViewMouseSession setState:]
std::optional<double> GridInput::Wake(double now) {
    constexpr double kInterval = 0.05;
    if (!state_->press || !band_->has_value()) return std::nullopt;
    GridState::Press& press = *state_->press;
    if (!press.scrolls) press.scrolls = now + kInterval;
    if (now < *press.scrolls) return press.scrolls;
    press.scrolls = now + kInterval;
    const double height = scroll_->Viewport().height, past = press.last.y < 0.0 ? press.last.y : press.last.y > height ? press.last.y - height : 0.0;
    if (past != 0.0 && scroll_->MoveBy(past, now, Axis::Vertical)) Stretch();
    return press.scrolls;
}

//@re D AppKit -[NSCollectionView _startingIndexPathForMove:]
bool GridInput::Arrow(CollectionDirection direction, bool extends) {
    const Ids ids = Selected();
    std::set<std::size_t> selected;
    std::optional<std::size_t> recent;
    for (std::size_t i = 0; i < items_->ids.size(); ++i) {
        if (!ids.contains(items_->ids[i])) continue;
        selected.insert(i);
        if (state_->recent == items_->ids[i]) recent = i;
    }
    if (selected.empty()) return true;
    const bool forward = direction == CollectionDirection::Down || direction == (items_->rightToLeft ? CollectionDirection::Left : CollectionDirection::Right);
    const std::size_t from = selected.size() == 1 ? *selected.begin() : recent ? *recent : forward ? *selected.rbegin() : *selected.begin();
    const CollectionGeometry geometry = Geometry();
    const std::optional<std::size_t> to = geometry.Next(from, direction);
    if (!to || !Selectable(items_->ids[*to])) return true;
    Ids next;
    if (extends && items_->options.allowsMultipleSelection) {
        for (const std::size_t i : CollectionRun(selected, from, *to))
            if (Selectable(items_->ids[i])) next.insert(items_->ids[i]);
    } else {
        next.insert(items_->ids[*to]);
    }
    state_->recent = items_->ids[*to];
    Select(std::move(next));
    const Rect frame = geometry.Frame(*to);
    scroll_->Reveal(frame.y, frame.y + frame.height, Axis::Vertical, items_->smooth && !extends);
    return true;
}

//@re D AppKit -[NSCollectionView keyDown:]
bool GridInput::OnKey(Runtime::Key key, Runtime::KeyPhase phase, Runtime::KeyModifiers modifiers) {
    using Key = Runtime::Key;
    if (!enabled_ || phase == Runtime::KeyPhase::Up) return false;
    if (key == Key::Escape) {
        if (!state_->press || state_->press->item) return false;
        const bool drawn = band_->has_value();
        state_->press.reset(), Highlight({});
        if (drawn) band_ = std::optional<Rect>(), Select({});
        return true;
    }
    if (key == Key::A && modifiers.control) {
        if (!items_->options.allowsMultipleSelection) return false;
        Ids all = Selected();
        for (const std::string& id : items_->ids)
            if (Selectable(id)) all.insert(id);
        return Select(std::move(all)), true;
    }
    if (modifiers.control || modifiers.option) return false;
    const bool smooth = items_->smooth && !modifiers.shift;
    switch (key) {
    case Key::Left: return Arrow(CollectionDirection::Left, modifiers.shift);
    case Key::Right: return Arrow(CollectionDirection::Right, modifiers.shift);
    case Key::Up: return Arrow(CollectionDirection::Up, modifiers.shift);
    case Key::Down: return Arrow(CollectionDirection::Down, modifiers.shift);
    case Key::Home: return scroll_->GoTo(0.0, smooth), true;
    case Key::End: return scroll_->GoTo(std::numeric_limits<double>::max(), smooth), true;
    case Key::PageUp:
    case Key::PageDown: return scroll_->Page(key == Key::PageDown, Axis::Vertical, smooth), true;
    case Key::Backspace:
    case Key::Delete:
        if (!items_->options.remove || Selected().empty()) return false;
        return items_->options.remove(Selected()), true;
    default: return false;
    }
}

//@re D AppKit -[_NSCollectionViewRubberband updateLayer]
Runtime::Element Band(const Rect& frame, Appearance appearance) {
    ControlOverlay line;
    line.ring = 1.0, line.color = HierarchicalColor(HierarchicalLevel::Tertiary, appearance);
    return Shape(ShapeKind::Rectangle, HierarchicalColor(HierarchicalLevel::Quaternary, appearance))
        .Overlay(Shape(ShapeKind::Rectangle, std::move(line)))
        .Frame({.width = frame.width, .height = frame.height})
        .Offset(frame.x, frame.y)
        .AllowsHitTesting(false);
}

struct GridView {
    std::shared_ptr<GridItems> items;
    std::function<Runtime::Element(const std::string&, const CollectionItemState&)> item;
    Runtime::State<std::shared_ptr<GridState>> state = std::make_shared<GridState>();
    Runtime::State<std::shared_ptr<ScrollModel>> scroll = std::make_shared<ScrollModel>();
    Runtime::State<Highlights> highlights = Highlights{};
    Runtime::State<std::optional<Rect>> band = std::optional<Rect>();
    Runtime::State<std::optional<CollectionGap>> gap = std::optional<CollectionGap>();
    Runtime::State<Ids> lifted = Ids{};   // the items a drag has, which are not in the grid while it goes on
    Runtime::State<bool> focused = false;
    Runtime::Element body();
};

//@re D AppKit NSCollectionView
Runtime::Element GridView::body() {
    const CollectionGridOptions& o = items->options;
    const Appearance appearance = Runtime::Env<AppearanceKey>();
    const bool rightToLeft = Runtime::Env<Runtime::LayoutDirectionKey>() == Runtime::LayoutDirection::RightToLeft, enabled = Runtime::Env<IsEnabledKey>();
    items->rightToLeft = rightToLeft, items->smooth = !Runtime::Env<ReduceMotionKey>();
    const Ids selected = o.selection ? o.selection->Get() : Ids{};
    const bool keys = *focused && Runtime::Env<AppearsActiveKey>();
    const void* const own = state->get();

    const auto cellAt = [items = items, item = item, selected, shown = *highlights, keys, own, lifted = lifted, away = *lifted](std::size_t i) {
        const std::string& id = items->ids[i];
        const auto highlight = shown.find(id);
        const CollectionItemState now{selected.contains(id), highlight != shown.end() ? highlight->second : CollectionHighlight::None, keys};
        Runtime::AccessibilityProperties said{.role = Runtime::AccessibilityRole::Row, .position = static_cast<int>(i) + 1, .count = static_cast<int>(items->ids.size())};
        if (items->options.selection) {
            said.selected = now.selected;
            said.select = [items, id] {
                if (!items->options.selectable || items->options.selectable(id)) items->options.selection->Set({id});
            };
        }
        Runtime::Element cell = item(id, now).Frame({.width = items->options.itemSize.width, .height = items->options.itemSize.height}).Accessibility(std::move(said));
        if (!items->Moves()) return cell;
        Runtime::Gesture lift = Runtime::DragGesture();
        lift.row = true, lift.rowAcross = 3.0, lift.owner = own, lift.item = i;
        // The item pressed, or all those selected with it.
        lift.lift = [items, i, own, lifted] {
            DraggedItems dragged{own, {}};
            const Ids chosen = items->options.selection ? items->options.selection->Get() : Ids{};
            if (!chosen.contains(items->ids[i])) dragged.items = {i};
            else
                for (std::size_t k = 0; k < items->ids.size(); ++k)
                    if (chosen.contains(items->ids[k])) dragged.items.push_back(k);
            Ids ids;
            for (const std::size_t k : dragged.items) ids.insert(items->ids[k]);
            Runtime::DragGroup group{own, dragged.items, true};
            Runtime::Transfer transfer = Runtime::Carrying(std::move(dragged));
            transfer.group = std::move(group);
            transfer.ended = [lifted](bool) { lifted.Set({}); };
            lifted.Set(std::move(ids));
            return transfer;
        };
        return std::move(cell).Opacity(away.contains(id) ? 0.0 : 1.0).ContentShape().Gesture(std::move(lift));
    };
    std::vector<Runtime::LazySection> sections;
    std::size_t first = 0;
    for (const CollectionSection& each : items->sections) {
        Runtime::LazySection section;
        section.count = each.ids.size();
        section.id = [items = items, first](std::size_t i) { return items->ids[first + i]; };
        section.row = [cellAt, first](std::size_t i) { return cellAt(first + i); };
        const auto beside = [](const Runtime::Element& view, double height) {
            Runtime::FlexFrameOptions whole;
            whole.maxWidth = std::numeric_limits<double>::infinity(), whole.alignment = Runtime::Alignment::Leading();
            return Runtime::Element(view).Frame(whole).Frame({.height = height});
        };
        if (each.header) section.header = beside(*each.header, each.headerHeight);
        if (each.footer) section.footer = beside(*each.footer, each.footerHeight);
        first += section.count;
        sections.push_back(std::move(section));
    }
    Runtime::FlexFrameOptions wide;
    wide.maxWidth = std::numeric_limits<double>::infinity(), wide.alignment = Runtime::Alignment::TopLeading();
    Runtime::Element content = Runtime::LazyVGrid({.columns = {Runtime::GridItem::Fixed(o.itemSize.width)}, .pinned = {o.pinsHeaders, o.pinsFooters}, .plan = std::make_shared<GridPlan>(items)}, std::move(sections)).Frame(wide);
    // Over the items, from the left whichever way they go.
    const auto over = [](Runtime::Element view) { return std::move(view).Environment<Runtime::LayoutDirectionKey>(Runtime::LayoutDirection::LeftToRight); };
    const Runtime::Alignment left{rightToLeft ? Runtime::HorizontalAlignment::Trailing : Runtime::HorizontalAlignment::Leading, Runtime::VerticalAlignment::Top};
    if (const std::optional<Rect> drawn = *band) content = std::move(content).Overlay(over(Band(*drawn, appearance)), left);
    if (const std::optional<CollectionGap> at = *gap) {
        const Rect& line = at->line;
        content = std::move(content).Overlay(over(Shape(ShapeKind::Rectangle, AlternateSelectedControlColor(AccentColor(appearance), appearance)).Frame({.width = line.width, .height = line.height}).Offset(line.x, line.y).AllowsHitTesting(false)), left);
    }
    Runtime::Element grid = ScrollContainer{{.model = *scroll}, std::move(content)};
    if (items->Moves()) {
        // Over an item it goes to the side of it the pointer is nearer.
        const auto gapOf = [items = items, scroll = *scroll](Point at) { return CollectionGeometry(items->extents, scroll->Viewport().width, items->options, items->rightToLeft).GapAt({at.x, at.y + scroll->Position().y}); };
        grid = std::move(grid).OnDrop({
            .accepts = [own](const Runtime::Transfer& transfer) {
                const auto* const dragged = std::any_cast<DraggedItems>(&transfer.value);
                return dragged != nullptr && dragged->grid == own;
            },
            .dropped = [gapOf, items = items](const Runtime::Transfer& transfer, Point at) {
                const std::vector<std::size_t>& from = std::any_cast<DraggedItems>(&transfer.value)->items;
                const CollectionGap to = gapOf(at);
                if (items->options.regroup) {
                    std::vector<std::string> ids;
                    for (const std::size_t i : from) ids.push_back(items->ids[i]);
                    items->options.regroup(ids, to.section, to.to);
                } else {
                    std::size_t before = to.to;
                    for (std::size_t s = 0; s < to.section; ++s) before += items->extents[s].count;
                    items->options.move(from, before);
                }
                return true;
            },
            .updated = [gapOf, gap = gap](const Runtime::Transfer&, Point at) mutable {
                const std::optional<CollectionGap> next = gapOf(at);
                if (*gap != next) gap = next;
                return Runtime::DropOperation::Move;
            },
            .targeted = [gap = gap](bool over) mutable {
                if (!over && gap->has_value()) gap = std::optional<CollectionGap>();
            },
        });
    }
    if (o.selection) grid = std::move(grid).Background(Area(std::make_shared<GridInput>(items, *state, *scroll, highlights, band, focused, enabled)));
    return std::move(grid).Accessibility({.role = Runtime::AccessibilityRole::Outline});
}

} // namespace

//@own: see the header
Runtime::Element CollectionGrid(std::vector<std::string> ids, std::function<Runtime::Element(const std::string&, const CollectionItemState&)> item, CollectionGridOptions options) {
    std::vector<CollectionSection> one;
    one.push_back({std::move(ids)});
    return CollectionGrid(std::move(one), std::move(item), std::move(options));
}
//@own: see the header
Runtime::Element CollectionGrid(std::vector<CollectionSection> sections, std::function<Runtime::Element(const std::string&, const CollectionItemState&)> item, CollectionGridOptions options) {
    auto items = std::make_shared<GridItems>();
    items->options = std::move(options);
    for (const CollectionSection& section : sections) {
        items->ids.insert(items->ids.end(), section.ids.begin(), section.ids.end());
        items->extents.push_back({section.ids.size(), section.header ? section.headerHeight : 0.0, section.footer ? section.footerHeight : 0.0});
    }
    items->sections = std::move(sections);
    return GridView{std::move(items), std::move(item)};
}

} // namespace Glassier::Components
