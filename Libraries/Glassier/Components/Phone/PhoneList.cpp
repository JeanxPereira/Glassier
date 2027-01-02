// Addresses are UIKitCore's.
#include "PhoneList.h"

#include "PhoneControl.h"
#include "PhoneStage.h"
#include "PhoneSwipe.h"

#include "../List/RowTraits.h"
#include "../SwipeActions/SwipeRow.h"

#include <Glassier/Components/Button.h>
#include <Glassier/Components/ControlArt.h>
#include <Glassier/Components/Font.h>
#include <Glassier/Components/HierarchicalColors.h>
#include <Glassier/Components/Idiom.h>
#include <Glassier/Components/LabelMeasure.h>
#include <Glassier/Components/Primitives.h>
#include <Glassier/Components/ScrollContainer.h>
#include <Glassier/Components/Text.h>
#include <Glassier/Components/WindowActions.h>
#include <Glassier/Symbol/Name.h>
#include <GlassierWords/Strings.h>

#include <algorithm>
#include <cmath>
#include <limits>
#include <set>
#include <utility>

namespace Glassier::Components {

using namespace GlassierWords;

namespace {

constexpr double kInfinity = std::numeric_limits<double>::infinity();
// UITableConstants_IOS: a cell's corner in an inset group, its margins, and what is between its parts.
constexpr double kCorner = 26.0, kVertical = 15.0, kAccessory = 24.0, kAfterAccessory = 16.0, kBeforeAccessory = 8.0;
// _UIListMetrics' (184967964): over the first section, and half of what is between two.
constexpr double kFirst = 35.0, kHalfGap = 17.5, kLast = 20.0, kHeaderGap = 22.0;
// An accessory is taller than a line, and does not make its row so.
constexpr double kThin = -4.0;
constexpr double kContentMargin = 20.0, kMargin = 16.0, kWideMargin = 20.0;
constexpr double kHeaderMargin = 10.0, kFooterTop = 8.0, kFooterBottom = 6.0;
constexpr double kMovedOpacity = 0.8;
// UITableViewIndex: the letters' size, the width of the column and what is between two of them.
constexpr double kIndexPoints = 11.0, kIndexWidth = 15.0, kIndexGap = 6.0;
// The large phones, whose screens want the wider margins (18487f880).
constexpr double kLargePhone = 414.0;

//@own: a colour by its bytes
Color Bytes(double r, double g, double b, double a = 1.0) { return {static_cast<float>(r / 255.0), static_cast<float>(g / 255.0), static_cast<float>(b / 255.0), static_cast<float>(a)}; }

struct RowColors {
    Color ground, cell, selected, swiped, separator;
};
// systemGroupedBackground, secondarySystemGroupedBackground, systemGray4 and 5, and the separator.
//@re D UIKitCore +[UIColor secondarySystemGroupedBackgroundColor]
RowColors ColorsOf(bool grouped, bool elevated, Appearance appearance) {
    if (appearance != Appearance::Dark) return {grouped ? Bytes(242, 242, 247) : Bytes(255, 255, 255), Bytes(255, 255, 255), Bytes(209, 209, 214), Bytes(229, 229, 234), Bytes(60, 60, 67, 0.12)};
    const Color black = Bytes(0, 0, 0), raised = Bytes(28, 28, 30), above = Bytes(44, 44, 46), ground = elevated ? raised : black;
    return {ground, !grouped ? ground : elevated ? above : raised, Bytes(58, 58, 60), above, Bytes(84, 84, 88, 0.5)};
}

// UICollectionView's own animation of a table's changes: 0.3 seconds and no bounce.
//@re D UIKitCore +[UIView _animateCollectionTableAnimationWithDuration:delay:options:animations:completion:]
Runtime::Animation ListAnimation() { return Runtime::Animation::Spring(0.3, 1.0); }

struct Look {
    bool grouped = true, inset = true, editing = false, selects = false, single = false;
    RowColors colors;
    double side = 0.0;     // of a section's box
    double margin = 0.0;   // of what is in it
    double least = 52.0;   // a row's height
    double points = 17.0;  // the body's
    Appearance appearance = Appearance::Light;
    Color red;
    std::set<std::string> chosen;
};

// A finger on a row's handle: the row is its at once, and goes where it goes.
class MoveInput final : public Runtime::InputHandler {
public:
    //@own: over the rows a list has placed
    MoveInput(std::shared_ptr<const std::vector<Runtime::LazySection>> sections, std::shared_ptr<const Runtime::LazyRows> places, std::shared_ptr<ScrollModel> scroll, double top, double handle, bool mirrored, Runtime::State<std::optional<PhoneRowMove>> move, Runtime::State<std::string> swiped)
        : sections_(std::move(sections)), places_(std::move(places)), scroll_(std::move(scroll)), top_(top), handle_(handle), mirrored_(mirrored), move_(std::move(move)), swiped_(std::move(swiped)) {}
    //@own: the handles, which are at the rows' ends; not while a row shows its buttons there
    bool Contains(Point point, Size size) const override { return (*swiped_).empty() && (mirrored_ ? point.x < handle_ : point.x >= size.width - handle_) && RowAt(Down(point.y)) != nullptr; }
    bool KeepsTouch() const override { return true; }
    //@re D UIKitCore -[_UICollectionViewListCellReorderControl pan:]
    void OnPointer(Runtime::PointerPhase phase, Point point, Size, int, Runtime::KeyModifiers) override {
        using Phase = Runtime::PointerPhase;
        const double y = Down(point.y);
        if (phase == Phase::Down) {
            if (const Runtime::LazyRowPlace* row = RowAt(y)) move_ = std::optional(PhoneRowMove{row->section, row->row, row->row, y, row->start, row->length, 0.0});
            return;
        }
        const std::optional<PhoneRowMove> now = *move_;
        if (!now) return;
        if (phase == Phase::Move || phase == Phase::Drag) {
            PhoneRowMove next = MovedTo(*now, y, places_->placed);
            const std::size_t to = std::exchange(next.to, now->to);
            if (next != *now) move_ = std::optional(next);
            if (next.to != to) next.to = to, Runtime::WithAnimation(ListAnimation(), [&] { move_ = std::optional(next); });
            return;
        }
        if (phase != Phase::Up && phase != Phase::Cancel) return;
        Runtime::WithAnimation(ListAnimation(), [&] {
            move_ = std::optional<PhoneRowMove>();
            const auto& section = (*sections_)[now->section];
            if (phase == Phase::Up && now->to != now->from && section.move) section.move({now->from}, now->to > now->from ? now->to + 1 : now->to);
        });
    }

private:
    //@own: a height of the view in the rows' coordinates
    double Down(double y) const { return y + scroll_->Position().y - top_; }
    //@own: the row there, of a section whose rows move
    const Runtime::LazyRowPlace* RowAt(double y) const {
        for (const Runtime::LazyRowPlace& p : places_->placed)
            if (y >= p.start && y < p.start + p.length && p.section < sections_->size() && (*sections_)[p.section].move) return &p;
        return nullptr;
    }
    std::shared_ptr<const std::vector<Runtime::LazySection>> sections_;
    std::shared_ptr<const Runtime::LazyRows> places_;
    std::shared_ptr<ScrollModel> scroll_;
    double top_, handle_;
    bool mirrored_;
    Runtime::State<std::optional<PhoneRowMove>> move_;
    Runtime::State<std::string> swiped_;
};

// A finger along the letters: the list is at the section of each as soon as it is on it.
class IndexInput final : public Runtime::InputHandler {
public:
    //@own: over the letters that show, which stand for every title
    IndexInput(std::size_t count, double height, std::function<void(std::size_t)> go, std::shared_ptr<std::optional<std::size_t>> at) : count_(count), height_(height), go_(std::move(go)), at_(std::move(at)) {}
    bool KeepsTouch() const override { return true; }
    //@re D UIKitCore -[UITableViewIndex _updateSectionForTouch:withEvent:]
    void OnPointer(Runtime::PointerPhase phase, Point point, Size size, int, Runtime::KeyModifiers) override {
        using Phase = Runtime::PointerPhase;
        if (phase == Phase::Up || phase == Phase::Cancel) return at_->reset();
        if (phase != Phase::Down && !at_->has_value()) return;
        if (phase != Phase::Down && phase != Phase::Move && phase != Phase::Drag) return;
        const double top = (size.height - height_) * 0.5;
        const std::optional<std::size_t> now = IndexTitleAt(std::clamp(point.y, top, top + height_), top, height_, count_);
        if (!now || *at_ == now) return;
        *at_ = now;
        go_(*now);
    }

private:
    std::size_t count_;
    double height_;
    std::function<void(std::size_t)> go_;
    std::shared_ptr<std::optional<std::size_t>> at_;
};

// A row and the line under it, from the row's guide to its end.
class RowLine final : public Runtime::LayoutSpec {
public:
    //@own: the row's
    Size SizeThatFits(const Runtime::ProposedSize& proposal, std::span<Runtime::LayoutChild* const> children, const Runtime::LayoutContext&) const override { return children.front()->SizeThatFits(proposal); }
    //@own: the line at the row's foot
    std::vector<Runtime::Placement> Place(const Rect& bounds, const Runtime::ProposedSize& proposal, std::span<Runtime::LayoutChild* const> children, const Runtime::LayoutContext&) const override {
        const Size size{bounds.width, bounds.height};
        const double from = std::clamp(children.front()->AlignmentValue(Runtime::AlignmentKey::Horizontal(ListRowSeparatorLeading()), size), 0.0, size.width);
        const Rect line{bounds.x + from, bounds.y + size.height - 1.0, size.width - from, 1.0};
        return {{bounds, proposal}, {line, {line.width, line.height}}};
    }
    //@own: the row's guides
    std::optional<std::size_t> GuideChild(std::size_t) const override { return 0; }
};

struct PhoneListView {
    std::shared_ptr<const std::vector<Runtime::LazySection>> sections;
    std::function<std::string(std::size_t, std::size_t)> id;
    ListOptions options;
    Runtime::State<std::shared_ptr<ScrollModel>> scroll = std::make_shared<ScrollModel>();
    Runtime::State<std::shared_ptr<Runtime::LazyRows>> places = std::make_shared<Runtime::LazyRows>();
    Runtime::State<std::string> pressed = std::string(), swiped = std::string();
    Runtime::State<std::optional<PhoneRowMove>> move = std::optional<PhoneRowMove>();
    Runtime::State<std::shared_ptr<std::optional<std::size_t>>> letter = std::make_shared<std::optional<std::size_t>>();

    //@own: the list by its width, in a reader that brings its rows into view
    Runtime::Element body() const {
        if (options.selection) (void)options.selection->Get();
        return Runtime::ScrollViewReader([view = *this](const Runtime::ScrollViewProxy& proxy) {
            return Runtime::GeometryReader([view, proxy](const Runtime::GeometryProxy& at) { return view.Rows(proxy, at.GetSize()); });
        });
    }

    //@re D UIKitCore -[UITableConstants_IOS _defaultMarginWidthForTableView:canUseLayoutMargins:]
    Look LookOf(double width) const {
        Look look;
        look.grouped = options.style == ListStyle::Automatic || options.style == ListStyle::InsetGrouped || options.style == ListStyle::Grouped;
        look.inset = look.grouped && options.style != ListStyle::Grouped;
        look.editing = options.editing;
        look.single = options.selection && !options.allowsMultipleSelection;
        look.selects = options.selection && options.allowsMultipleSelection && options.editing;
        look.appearance = Runtime::Env<AppearanceKey>();
        look.colors = ColorsOf(look.grouped, Runtime::Env<PhoneElevatedKey>(), look.appearance);
        const double margin = width >= kLargePhone ? kWideMargin : kMargin;
        look.side = look.inset ? margin : 0.0, look.margin = look.inset ? kContentMargin : margin;
        look.points = TextStyleSize(TextStyle::Body, InterfaceIdiom::Phone, Runtime::Env<DynamicTypeSizeKey>());
        look.least = options.minRowHeight.value_or(look.points + 35.0);
        if (const auto art = Runtime::Env<ControlArtKey>()) look.red = art->SystemColor("systemRedColor", look.appearance).value_or(Bytes(255, 56, 60));
        if (options.selection) look.chosen = options.selection->Get();
        return look;
    }

    //@re D UIKitCore -[UICellAccessoryManager _updateAccessories:previousAccessories:withLayout:edge:]
    Runtime::Element Row(const Look& look, std::size_t section, std::size_t row) const {
        using namespace Runtime;
        const LazySection& s = (*sections)[section];
        const std::string name = id(section, row);
        const std::optional<PhoneRowMove> moving = move->has_value() && (*move)->section == section ? *move : std::nullopt;
        const bool moved = moving && moving->from == row;
        const std::size_t place = moving ? moving->PlaceOf(row) : row;
        const bool first = place == 0, last = place + 1 == s.count;
        const bool chosen = look.chosen.contains(name), pressing = *pressed == name, open = *swiped == name;
        Element content = s.row(row);
        const auto* const transition = content.TraitOf<TransitionKey>();
        const Transition comes = transition ? *transition : Transition::Move(Edge::Top).Combined(Transition::Opacity());
        const EdgeInsets* const own = content.TraitOf<RowInsetsKey>();
        const EdgeInsets insets = own ? *own : EdgeInsets{kVertical, look.margin, kVertical, look.margin};
        const bool* const line = content.TraitOf<RowSeparatorKey>();
        const Color* const tint = content.TraitOf<RowSeparatorTintKey>();
        const RowSwipes* const asks = content.TraitOf<RowSwipesKey>();
        RowSwipes swipes = asks ? *asks : RowSwipes{};
        if (swipes.trailing.empty() && options.remove)
            swipes.trailing = {{.title = "Delete"_localized, .action = [remove = options.remove, name] { WithAnimation(ListAnimation(), [&] { remove({name}); }); }, .destructive = true}};

        const double scale = look.points / 17.0, wide = kAccessory * scale;
        const auto symbol = [&](const char* named, const Color& color) { return SymbolImage(named, look.points, Symbol::LargeRegularScalars, color).Frame(wide, wide).Padding(EdgeSet::Top | EdgeSet::Bottom, kThin); };
        // The white under what a filled circle leaves open.
        const auto filled = [&](const char* named, const Color& color) { return symbol(named, color).Background(Shape(ShapeKind::Circle, Color{1.0f, 1.0f, 1.0f, 1.0f}).Frame(look.points * 0.85, look.points * 0.85)).CompositingGroup(); };
        const auto link = std::make_shared<PhoneRowLink>();
        std::vector<Element> parts;
        if (look.selects)
            parts.push_back((chosen ? filled("checkmark.circle.fill"_symbol, AccentColor(look.appearance)).Id("on") : symbol("circle"_symbol, HierarchicalColor(HierarchicalLevel::Tertiary, look.appearance)).Id("off"))
                                .Padding(EdgeSet::Trailing, kAfterAccessory).AccessibilityHidden().Transition(Transition::Move(Edge::Leading).Combined(Transition::Opacity())).Id("before"));
        else if (look.editing && options.remove)
            parts.push_back(filled("minus.circle.fill"_symbol, look.red)
                                .Overlay(TapArea([swiped = swiped, name]() mutable { swiped = *swiped == name ? std::string() : name; }))
                                .Accessibility({.label = "Delete"_localized, .role = AccessibilityRole::Button})
                                .Padding(EdgeSet::Trailing, kAfterAccessory).Transition(Transition::Move(Edge::Leading).Combined(Transition::Opacity())).Id("before"));
        FlexFrameOptions fills;
        fills.maxWidth = kInfinity, fills.alignment = Alignment::Leading();
        parts.push_back(std::move(content).Environment<PhoneRowKey>(link).AlignmentGuide(ListRowSeparatorLeading(), [](const ViewDimensions& d) { return d[ListRowSeparatorLeading()]; }).Frame(fills).Id("content"));
        if (look.editing && s.move)
            parts.push_back(symbol("line.horizontal.3"_symbol, HierarchicalColor(HierarchicalLevel::Tertiary, look.appearance)).Padding(EdgeSet::Leading, kBeforeAccessory).AccessibilityHidden()
                                .Transition(Transition::Move(Edge::Trailing).Combined(Transition::Opacity())).Id("after"));
        fills.minHeight = look.least;
        Element cell = HStack({.spacing = 0.0}, std::move(parts)).Padding(EdgeInsets{insets.top, insets.leading, insets.bottom, 0.0}).Frame(fills);

        // Between two rows, and not beside one whose ground is another.
        const auto stands = [&](std::size_t at) {
            if (at >= s.count) return false;
            const std::string other = id(section, at);
            return *pressed == other || *swiped == other || ((look.single || look.selects) && look.chosen.contains(other));
        };
        const bool separates = (!last || !look.grouped) && !moved && !stands(row) && !stands(row + 1) && (line == nullptr || *line);
        Element under = Shape(ShapeKind::Rectangle, tint ? *tint : look.colors.separator).Frame(FlexFrameOptions{.maxWidth = kInfinity}).Frame(std::nullopt, 1.0).Opacity(separates ? 1.0 : 0.0);
        static const auto lined = std::make_shared<const RowLine>();
        cell = CustomLayout(lined, {std::move(cell).Id("cell"), std::move(under).Id("line")});
        // At the box, not at the margins: a control goes past its own frame as it is pressed.
        cell = std::move(cell).Padding(EdgeSet::Trailing, insets.trailing).Clipped();

        const Color color = open ? look.colors.swiped : pressing || ((look.single || look.selects) && chosen) ? look.colors.selected : look.colors.cell;
        const double corner = look.inset || open ? kCorner : 0.0;
        const auto press = [this, &name, &look, link] {
            const bool selectable = options.selection && (look.selects || (look.single && !look.editing)) && (!options.selectable || options.selectable(name));
            const auto act = [link, selectable, many = look.selects, editing = look.editing, selection = options.selection, name] {
                if (selectable) {
                    std::set<std::string> next = selection->Get();
                    if (!many) next = {name};
                    else if (!next.erase(name)) next.insert(name);
                    selection->Set(next);
                } else if (!editing && link->go) link->go();
            };
            const auto told = [link, selectable, editing = look.editing, pressed = pressed, name](bool down) mutable {
                if (down && !selectable && (editing || !link->go)) return;
                if (down) pressed = name;
                else if (*pressed == name) pressed = std::string();
            };
            return TapArea(act, told);
        }();
        // The box of a section is cut into its rows, past where a continuous corner's curve ends: 1.528665 of its radius.
        const double past = std::ceil(corner * 1.528665);
        Element ground = Shape(ShapeKind::RoundedRectangle, color, corner)
                             .Padding(EdgeInsets{first || open || moved ? 0.0 : -past, 0.0, last || open || moved ? 0.0 : -past, 0.0}).Clipped();
        cell = std::move(cell).Background(std::move(press)).Background(std::move(ground));
        if (swipes.Any()) cell = PhoneSwipingRow(std::move(cell), name, std::move(swipes), swiped, look.side);
        AccessibilityProperties said{.role = AccessibilityRole::Row, .position = static_cast<int>(row) + 1, .count = static_cast<int>(s.count)};
        if (options.selection) said.selected = chosen;
        return std::move(cell).Padding(EdgeSet::Leading | EdgeSet::Trailing, look.side).Opacity(moved ? kMovedOpacity : 1.0).Offset(0.0, moved ? moving->by : moving ? moving->ShiftOf(row) : 0.0)
            .Accessibility(std::move(said)).ZIndex(moved ? 1.0 : 0.0).Transition(comes).Id(name);
    }

    //@re D UIKitCore sub_184967964
    Runtime::Element Rows(const Runtime::ScrollViewProxy& proxy, Size size) const {
        using namespace Runtime;
        const auto look = std::make_shared<const Look>(LookOf(size.width));
        FlexFrameOptions wide;
        wide.maxWidth = kInfinity, wide.alignment = Alignment::Leading();
        std::vector<LazySection> shown;
        for (std::size_t i = 0; i < sections->size(); ++i) {
            const LazySection& s = (*sections)[i];
            const double beside = look->side + look->margin;
            const bool end = i + 1 == sections->size();
            LazySection section;
            if (s.header) {
                section.header = Element(*s.header).Font(Font::Headline()).ForegroundStyle(HierarchicalLevel::Secondary).Padding(EdgeInsets{kHeaderMargin, beside, kHeaderMargin, beside}).Frame(wide)
                                     .AccessibilityAddTraits(AccessibilityTraits::IsHeader);
                if (!look->grouped) section.header = std::move(*section.header).Background(Shape(ShapeKind::Rectangle, look->colors.ground));
            } else if (look->grouped) section.header = Spacer(0.0).Frame(std::nullopt, i == 0 ? kFirst : kHalfGap);
            const double under = look->grouped ? s.footer ? 0.0 : end ? kLast : kHalfGap : !end && (*sections)[i + 1].header ? kHeaderGap : 0.0;
            if (s.footer) section.footer = Element(*s.footer).Font(Font::Footnote()).ForegroundStyle(HierarchicalLevel::Secondary).Padding(EdgeInsets{kFooterTop, beside, kFooterBottom + under, beside}).Frame(wide);
            else if (under > 0.0) section.footer = Spacer(0.0).Frame(std::nullopt, under);
            section.count = s.count;
            section.id = [id = id, i](std::size_t row) { return id(i, row); };
            section.row = [view = *this, look, i](std::size_t row) { return view.Row(*look, i, row); };
            shown.push_back(std::move(section));
        }
        const double top = !look->grouped && !sections->empty() && sections->front().header ? kHeaderGap : 0.0;
        Element list = ScrollContainer{{.model = *scroll}, LazyVStack({.alignment = HorizontalAlignment::Leading, .spacing = 0.0, .pinned = {!look->grouped, false}, .rows = *places}, std::move(shown)).Padding(EdgeSet::Top, top)};
        const bool moves = look->editing && std::ranges::any_of(*sections, [](const LazySection& s) { return static_cast<bool>(s.move); });
        const double handle = look->side + look->margin + kAccessory * look->points / 17.0 + kBeforeAccessory;
        // Over it in both, so that it stays the same list as it begins to be edited.
        list = std::move(list).Overlay(moves ? Area(std::make_shared<MoveInput>(sections, *places, *scroll, top, handle, Env<LayoutDirectionKey>() == LayoutDirection::RightToLeft, move, swiped)).Id("moves")
                                             : Spacer(0.0).Frame(0.0, 0.0).Id("still"));
        if (options.indexLabel) list = std::move(list).Overlay(Index(proxy, size), Alignment::Trailing());
        list = std::move(list).Animation(ListAnimation(), options.editing).Accessibility({.role = AccessibilityRole::Outline});
        if (!options.background) return list;
        return std::move(list).Preference<PhoneGroundKey>(look->colors.ground).Background(ReachSafeArea(Env<UnderTopBarKey>(), Shape(ShapeKind::Rectangle, look->colors.ground)));
    }

    //@re D UIKitCore -[UITableViewIndex drawRect:]
    Runtime::Element Index(const Runtime::ScrollViewProxy& proxy, Size size) const {
        using namespace Runtime;
        std::vector<std::string> titles;
        std::vector<std::string> to;   // the first row of each one's section
        for (std::size_t i = 0; i < sections->size(); ++i)
            if (std::string title = options.indexLabel(i); !title.empty() && (*sections)[i].count > 0) titles.push_back(std::move(title)), to.push_back(id(i, 0));
        const auto measure = Env<LabelMeasureKey>();
        const double letter = measure ? std::round(kIndexPoints * 0.705) : 8.0, line = letter + kIndexGap;
        const EdgeInsets safe = Env<SafeAreaInsetsKey>();
        const std::vector<std::string> shown = IndexTitles(titles, size.height - safe.top - safe.bottom, line);
        const Color color = AccentColor(Env<AppearanceKey>());
        std::vector<Element> letters;
        for (std::size_t i = 0; i < shown.size(); ++i)
            letters.push_back((shown[i] == "•" ? Shape(ShapeKind::Circle, color).Frame(4.0, 4.0) : Text(shown[i]).Font(Font::System(kIndexPoints, FontWeight::Bold)).ForegroundStyle(color).FixedSize(true, true)).Frame(kIndexWidth, line).Id(std::to_string(i)));
        // The section's first row, as far down as its header is high.
        const double points = TextStyleSize(TextStyle::Body, InterfaceIdiom::Phone, Env<DynamicTypeSizeKey>());
        const double header = 2.0 * kHeaderMargin + (measure ? measure->MeasureIn("X", points, {.weight = FontWeight::Semibold}, Env<DisplayScaleKey>()).height : points);
        const double rest = size.height - safe.top - safe.bottom - options.minRowHeight.value_or(points + 35.0);
        const auto go = [proxy, to, at = UnitPoint{0.5, rest > 0.0 ? header / rest : 0.0}](std::size_t i) { proxy.ScrollTo(to[i], at); };
        return VStack({.spacing = 0.0}, std::move(letters)).Frame(FlexFrameOptions{.maxHeight = kInfinity}).Overlay(Area(std::make_shared<IndexInput>(titles.size(), line * static_cast<double>(shown.size()), go, *this->letter)))
            .Padding(EdgeInsets{safe.top, 0.0, safe.bottom, 0.0}).AccessibilityHidden();
    }
};

} // namespace

//@own: the rows between its two places stand one further
std::size_t PhoneRowMove::PlaceOf(std::size_t row) const {
    if (row == from) return to;
    if (row > from && row <= to) return row - 1;
    return row < from && row >= to ? row + 1 : row;
}

//@own: the length of the row that left
double PhoneRowMove::ShiftOf(std::size_t row) const {
    const std::size_t place = PlaceOf(row);
    return place == row || row == from ? 0.0 : place < row ? -length : length;
}

//@own: the row the middle is on, held to those of the section
PhoneRowMove MovedTo(PhoneRowMove move, double y, std::span<const Runtime::LazyRowPlace> rows) {
    move.by = y - move.pressed;
    const double middle = move.start + move.length * 0.5 + move.by;
    std::optional<std::size_t> first, last;
    double top = 0.0, bottom = 0.0;
    for (const Runtime::LazyRowPlace& p : rows) {
        if (p.section != move.section) continue;
        if (!first) first = p.row, top = p.start;
        last = p.row, bottom = p.start + p.length;
        if (middle >= p.start && middle < p.start + p.length) return move.to = p.row, move;
    }
    if (first && middle < top) move.to = *first;
    if (last && middle >= bottom) move.to = *last;
    return move;
}

// The search's glass and the number sign stay at the ends, and the first and the last of the others.
//@re D UIKitCore -[UITableViewIndex _displayTitles]
std::vector<std::string> IndexTitles(const std::vector<std::string>& titles, double height, double line) {
    if (titles.empty() || line <= std::floor(height / static_cast<double>(titles.size()))) return titles;
    const std::string search = "{search}", number = "#", dot = "•";
    std::vector<std::string> all;
    std::ranges::copy_if(titles, std::back_inserter(all), [&](const std::string& t) { return t != dot; });
    if (all.empty()) return all;
    const auto most = static_cast<std::ptrdiff_t>(std::floor(std::max(height, 0.0) / line)), count = static_cast<std::ptrdiff_t>(all.size());
    const bool searchFirst = all.front() == search, searchLast = count > 1 && all.back() == search, numberFirst = all.front() == number, numberLast = count > 1 && all.back() == number;
    const std::ptrdiff_t ends = (numberFirst || numberLast ? 1 : 0) + (searchFirst || searchLast ? 1 : 0), end = count - 1 - ends;
    std::vector<std::string> shown;
    if (searchFirst) shown.push_back(search);
    if (numberFirst) shown.push_back(number);
    const std::ptrdiff_t room = most - ends, steps = std::max<std::ptrdiff_t>((room + (room & 1) - 1) / 2, 1);
    for (double i = searchFirst || numberFirst ? 1.0 : 0.0; i < static_cast<double>(end); i += static_cast<double>(end) / static_cast<double>(steps)) {
        shown.push_back(all[static_cast<std::size_t>(i)]);
        shown.push_back(dot);
    }
    const std::string& last = all[static_cast<std::size_t>(std::max<std::ptrdiff_t>(count - 1 - (searchLast || numberLast ? 1 : 0), 0))];
    if (std::ranges::find(shown, last) == shown.end()) shown.push_back(last);
    else if (shown.back() == dot) shown.pop_back();
    if (searchLast) shown.push_back(search);
    if (numberLast) shown.push_back(number);
    return shown;
}

//@re D UIKitCore -[UITableViewIndex _indexForEntryAtPoint:]
std::optional<std::size_t> IndexTitleAt(double y, double top, double height, std::size_t count) {
    if (count == 0 || height <= 0.0 || y < top || y > top + height) return std::nullopt;
    return std::min(static_cast<std::size_t>((y - top) / (height / static_cast<double>(count))), count - 1);
}

//@own: see the header
Runtime::Element PhoneList(std::shared_ptr<const std::vector<Runtime::LazySection>> sections, std::function<std::string(std::size_t, std::size_t)> id, ListOptions options) {
    return PhoneListView{std::move(sections), std::move(id), std::move(options)};
}

//@re D SwiftUI static HorizontalAlignment.listRowSeparatorLeading.getter
Runtime::HorizontalAlignment ListRowSeparatorLeading() {
    static const Runtime::HorizontalAlignment guide = Runtime::NewHorizontalAlignment([](const Runtime::ViewDimensions&) { return 0.0; });
    return guide;
}

} // namespace Glassier::Components
