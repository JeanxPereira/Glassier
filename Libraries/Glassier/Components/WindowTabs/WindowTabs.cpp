#include <Glassier/Components/WindowTabs.h>

#include <Glassier/Components/ActionButton.h>
#include <Glassier/Components/Button.h>
#include <Glassier/Components/ControlParts.h>
#include <Glassier/Components/Font.h>
#include <Glassier/Components/HierarchicalColors.h>
#include <Glassier/Components/Menu.h>
#include <Glassier/Components/Primitives.h>
#include <Glassier/Components/ScrollContainer.h>
#include <Glassier/Components/Text.h>
#include <Glassier/Components/TitlebarAccessory.h>
#include <Glassier/Runtime/Input.h>
#include <Glassier/Runtime/Shortcut.h>
#include <Glassier/Symbol/Name.h>
#include <GlassierWords/Strings.h>

#include <algorithm>
#include <cmath>
#include <limits>
#include <memory>
#include <optional>
#include <span>
#include <tuple>
#include <utility>

namespace Glassier::Components {

using namespace GlassierWords;

namespace {

constexpr double kWhole = std::numeric_limits<double>::infinity();
constexpr double kBarHeight = 36.0, kTrackHeight = 28.0, kMargin = 8.0, kInset = 2.0, kTabHeight = 24.0, kLeastWidth = 120.0;
constexpr double kTabRadius = 12.0, kContentInset = 5.0, kCloseSide = 16.0, kCloseSymbol = 12.0;
constexpr double kAddWidth = 28.0, kAddGap = 4.0;
constexpr double kSeparatorInset = 4.0;
constexpr double kLayoutTime = 0.15, kCloseFade = 0.16;
constexpr double kDragAcross = 10.0, kDragDown = 15.0, kDetachBeyond = 80.0, kShrink = 0.09;

struct TabDrag {
    std::string id;
    double x = 0.0, width = 0.0;
    std::size_t to = 0;
    bool operator==(const TabDrag&) const = default;
};

// The tabs as they are laid out now, for the pointer.
struct TabRow {
    std::vector<WindowTab> tabs;
    std::vector<TabPlace> places;
    double room = 0.0;
    std::optional<Runtime::Binding<std::string>> chosen;
    WindowTabOptions options;
};

// The width rule: what is left over, less a point between two, goes a point to each of the first.
//@re D AppKit -[NSTabBar _buttonWidthForNumberOfButtons:inWidth:remainderWidth:]
double TabWidth(std::size_t count, double room, double& left) {
    const double n = static_cast<double>(count);
    double width = std::floor(room / n);
    left = std::floor(room - width * n);
    if (count > 1) {
        left -= n - 1.0;
        if (left < 0.0) width -= 1.0, left += n;
    }
    return width;
}

//@own: tabs of the rule from `x` on
void PlaceFrom(std::vector<TabPlace>& out, std::size_t count, double x, double room) {
    if (count == 0) return;
    double left = 0.0;
    const double width = TabWidth(count, room, left);
    for (std::size_t i = 0; i < count; ++i) {
        const double n = static_cast<double>(i);
        out.push_back({x + (width + 1.0) * n + std::min(n, left), n < left ? width + 1.0 : width});
    }
}

} // namespace

//@re D AppKit -[NSTabBar _centeringFrameForButtonAtIndex:]
std::vector<TabPlace> PlaceTabs(std::size_t count, double room) {
    std::vector<TabPlace> out;
    if (count == 0) return out;
    room = std::max(room, kLeastWidth);
    double left = 0.0;
    const double width = TabWidth(count, room, left);
    if (width < kLeastWidth) {
        for (std::size_t i = 0; i < count; ++i) out.push_back({(kLeastWidth + 1.0) * static_cast<double>(i), kLeastWidth});
        return out;
    }
    if (count < 3 || count > 5 || count % 2 == 0) {
        PlaceFrom(out, count, 0.0, room);
        return out;
    }
    const double middle = std::floor((room - width) * 0.5);
    PlaceFrom(out, count / 2, 0.0, middle - 1.0);
    out.push_back({middle, width});
    PlaceFrom(out, count / 2, middle + width + 1.0, room - middle - width - 1.0);
    return out;
}

//@own: see the header
std::size_t TabSlotAt(const std::vector<TabPlace>& places, double x, double width) {
    std::size_t best = 0;
    double nearest = kWhole;
    for (std::size_t i = 0; i < places.size(); ++i)
        if (const double off = std::abs(places[i].x + places[i].width * 0.5 - (x + width * 0.5)); off < nearest) nearest = off, best = i;
    return best;
}

namespace {

// The whole row's pointer: over the tabs, on a close button, and a tab dragged along the row or out of it.
class RowInput final : public Runtime::InputHandler {
public:
    // What a press holds, kept from one description to the next.
    struct Press {
        std::optional<std::size_t> tab;
        bool closing = false, dragging = false;
        Point from{};
    };

    //@own: the input of one description of the row
    RowInput(std::shared_ptr<const TabRow> row, std::shared_ptr<Press> press, Runtime::State<std::optional<std::size_t>> over, Runtime::State<bool> onClose, Runtime::State<bool> pressed, Runtime::State<std::optional<TabDrag>> drag)
        : row_(std::move(row)), press_(std::move(press)), over_(std::move(over)), onClose_(std::move(onClose)), pressed_(std::move(pressed)), drag_(std::move(drag)) {}

    // The press selects, but with Command; the tab is dragged past 10 points across or 15 down.
    //@re D AppKit -[NSTabBar _trackMouseEventsForEvent:onTabAtIndex:]
    void OnPointer(Runtime::PointerPhase phase, Point point, Size, int, Runtime::KeyModifiers modifiers) override {
        using Phase = Runtime::PointerPhase;
        const std::optional<std::size_t> at = TabAt(point);
        const bool close = at && row_->options.close && OnClose(*at, point);
        Press& p = *press_;
        switch (phase) {
        case Phase::Move: Hover(at, close); break;
        case Phase::Down:
            p = {at, close, false, point};
            Set(pressed_, close);
            if (at && !close && !modifiers.control) row_->chosen->Set(row_->tabs[*at].id);
            break;
        case Phase::Drag:
            if (p.closing) {
                Set(pressed_, close && at == p.tab);
            } else if (p.tab && *p.tab < row_->tabs.size()) {
                if (!p.dragging) p.dragging = (row_->options.move || row_->options.detach) && (std::abs(point.x - p.from.x) > kDragAcross || std::abs(point.y - p.from.y) > kDragDown);
                if (p.dragging) Follow(point);
            }
            break;
        case Phase::Up: {
            const Press was = std::exchange(p, {});
            Set(pressed_, false);
            if (was.closing && close && at == was.tab) row_->options.close(row_->tabs[*at].id);
            if (was.dragging) Drop(*was.tab, point);
            break;
        }
        case Phase::Leave:
        case Phase::Cancel:
            Hover(std::nullopt, false);
            if (phase == Phase::Leave && p.tab) break;
            p = {};
            Set(pressed_, false);
            if (drag_->has_value()) drag_ = std::optional<TabDrag>();
            break;
        }
    }

private:
    //@own: a State that is told only what is new
    template <class T>
    static void Set(Runtime::State<T>& state, const T& value) {
        if (*state != value) state = value;
    }
    //@own: the tab at a point of the row
    std::optional<std::size_t> TabAt(Point point) const {
        if (point.y < 0.0 || point.y >= kTabHeight) return std::nullopt;
        for (std::size_t i = 0; i < row_->places.size(); ++i)
            if (point.x >= row_->places[i].x && point.x < row_->places[i].x + row_->places[i].width) return i;
        return std::nullopt;
    }
    //@own: whether the point is on the tab's close button
    bool OnClose(std::size_t tab, Point point) const {
        const double x = point.x - row_->places[tab].x - kContentInset, y = point.y - (kTabHeight - kCloseSide) * 0.5;
        return x >= 0.0 && x < kCloseSide && y >= 0.0 && y < kCloseSide;
    }
    //@own: what is under the pointer now
    void Hover(std::optional<std::size_t> tab, bool close) { Set(over_, tab), Set(onClose_, close); }

    // The tab follows the pointer inside the row and a point beyond; past that it shrinks where it may leave.
    //@re D AppKit -[NSTabBar _layOutDraggedButtonAnimated:]
    void Follow(Point point) {
        const TabPlace& own = row_->places[*press_->tab];
        const double wanted = own.x + point.x - press_->from.x, last = std::max(row_->room, row_->places.back().x + row_->places.back().width) - own.width + 1.0;
        double x = std::clamp(wanted, -1.0, last), width = own.width;
        if (row_->options.detach && x != wanted) {
            const double less = std::min(std::floor(std::abs(wanted - x) * kShrink), width - kCloseSide);
            width -= less;
            if (wanted > x) x += less;
        }
        Set(drag_, std::optional<TabDrag>(TabDrag{row_->tabs[*press_->tab].id, x, width, row_->options.move ? TabSlotAt(row_->places, x, width) : *press_->tab}));
    }
    // Let go of more than 80 points outside the row it leaves the window.
    //@re D AppKit -[NSTabBar _shouldDetachTabForLocationInWindow:]
    void Drop(std::size_t tab, Point point) {
        const std::optional<TabDrag> drag = *drag_;
        drag_ = std::optional<TabDrag>();
        if (!drag || tab >= row_->tabs.size()) return;
        const bool out = point.x < -kDetachBeyond || point.y < -kDetachBeyond || point.x > row_->room + kDetachBeyond || point.y > kTabHeight + kDetachBeyond;
        const std::string id = row_->tabs[tab].id;
        if (out && row_->options.detach) return row_->options.detach(id);
        if (drag->to != tab && row_->options.move) row_->options.move(id, drag->to);
    }

    std::shared_ptr<const TabRow> row_;
    std::shared_ptr<Press> press_;
    Runtime::State<std::optional<std::size_t>> over_;
    Runtime::State<bool> onClose_, pressed_;
    Runtime::State<std::optional<TabDrag>> drag_;
};

// The window's backdrop brought a tenth toward the middle, and a line two thirds of a point wide around it.
//@re D AppKit sub_18B40247C
Runtime::Element Track(Appearance appearance, double scale) {
    const bool dark = appearance == Appearance::Dark;
    const float level = dark ? 30.0f / 255.0f + 0.10f : 1.0f - 0.09f, line = dark ? 1.0f : 0.0f;
    ControlOverlay border;
    border.color = Color{line, line, line, !dark ? 0.05f : scale >= 3.0 ? 0.1f : 0.08f};
    border.ring = std::max(std::round(scale * 2.0 / 3.0), 1.0) / scale;
    return Shape(ShapeKind::Capsule, Color{level, level, level, 1.0f}).Overlay(Shape(ShapeKind::Capsule, std::move(border)));
}

// A borderless symbol, its border there while the pointer is on it.
//@re D AppKit __NSTabCloseButtonSymbol
Runtime::Element CloseButton(bool over, bool pressed, Appearance appearance) {
    DrawnLeaf leaf;
    leaf.draw = [=](const Runtime::DrawItem& item, Point origin, std::optional<double>, double, std::vector<ControlOverlay>& parts) {
        const Rect frame{origin.x + item.frame.x, origin.y + item.frame.y, item.frame.width, item.frame.height};
        if (over) AppendControlFill(parts, frame, frame.height * 0.5, ControlFillKind::Plain, pressed ? InteractionState::Pressed : InteractionState::Idle, false, appearance);
        ControlOverlay symbol;
        symbol.frame = frame, symbol.symbol = "xmark"_symbol, symbol.pointSize = kCloseSymbol, symbol.weight = ImageScaleScalars(ImageScale::Small);
        symbol.color = HierarchicalColor(HierarchicalLevel::Secondary, appearance);
        parts.push_back(std::move(symbol));
        return false;
    };
    return Drawn(std::move(leaf), [](const Runtime::ProposedSize&) { return Size{kCloseSide, kCloseSide}; });
}

//@own: the next tab or the one before, around the ends
void Step(const std::vector<WindowTab>& tabs, const Runtime::Binding<std::string>& chosen, bool forward) {
    if (tabs.empty()) return;
    const auto at = std::ranges::find(tabs, chosen.Get(), &WindowTab::id);
    const std::size_t i = at == tabs.end() ? 0 : static_cast<std::size_t>(at - tabs.begin()), n = tabs.size();
    chosen.Set(tabs[forward ? (i + 1) % n : (i + n - 1) % n].id);
}

// The row's pointer over the whole of it, and each tab at its place, where a scroll view finds it.
struct RowLayout final : Runtime::LayoutSpec {
    double wide = 0.0;
    std::vector<TabPlace> places;   // of the children after the first
    //@own: the tabs' width together
    Size SizeThatFits(const Runtime::ProposedSize&, std::span<Runtime::LayoutChild* const>, const Runtime::LayoutContext&) const override { return {wide, kTabHeight}; }
    //@own: each at its place
    std::vector<Runtime::Placement> Place(const Rect& bounds, const Runtime::ProposedSize&, std::span<Runtime::LayoutChild* const> children, const Runtime::LayoutContext&) const override {
        std::vector<Runtime::Placement> out;
        for (std::size_t i = 0; i < children.size(); ++i) {
            const TabPlace at = i == 0 ? TabPlace{0.0, wide} : places[i - 1];
            out.push_back({{bounds.x + at.x, bounds.y, at.width, kTabHeight}, {at.width, kTabHeight}});
        }
        return out;
    }
};

struct TabRowView {
    std::vector<WindowTab> tabs;
    Runtime::Binding<std::string> chosen;
    WindowTabOptions options;
    double room = 0.0;
    Runtime::State<std::shared_ptr<RowInput::Press>> press = std::make_shared<RowInput::Press>();
    Runtime::State<std::optional<std::size_t>> over = std::optional<std::size_t>();
    Runtime::State<bool> onClose = false, pressed = false;
    Runtime::State<std::optional<TabDrag>> drag = std::optional<TabDrag>();

    // The tabs by their places from the left, whichever way the language goes: the first is at the leading end.
    //@re D AppKit -[NSTabBar _recalculateLayout]
    Runtime::Element body() const {
        const Appearance appearance = Runtime::Env<AppearanceKey>();
        const bool active = Runtime::Env<AppearsActiveKey>(), mirrored = Runtime::Env<Runtime::LayoutDirectionKey>() == Runtime::LayoutDirection::RightToLeft;
        std::vector<TabPlace> places = PlaceTabs(tabs.size(), room);
        const double wide = std::max(room, places.empty() ? 0.0 : places.back().x + places.back().width);
        if (mirrored)
            for (TabPlace& p : places) p.x = wide - p.x - p.width;
        auto row = std::make_shared<TabRow>(TabRow{tabs, places, room, chosen, options});
        const std::optional<TabDrag> dragged = *drag;
        const std::string now = chosen.Get();
        const auto index = [&](const std::string& id) { return static_cast<std::size_t>(std::ranges::find(tabs, id, &WindowTab::id) - tabs.begin()); };
        const std::size_t held = dragged ? index(dragged->id) : tabs.size(), selected = index(now);
        // Where each stands while one is dragged: the others make room for it.
        const auto slot = [&](std::size_t i) {
            if (held >= tabs.size()) return i;
            if (i == held) return dragged->to;
            const std::size_t among = i > held ? i - 1 : i;
            return among >= dragged->to ? among + 1 : among;
        };
        const std::optional<std::size_t> hovered = dragged ? std::nullopt : *over;
        std::vector<Runtime::Element> parts;
        parts.push_back(Area(std::make_shared<RowInput>(row, *press, over, onClose, pressed, drag)).Frame(wide, kTabHeight));
        std::optional<Runtime::Element> top;
        auto layout = std::make_shared<RowLayout>();
        layout->wide = wide;
        for (std::size_t i = 0; i < tabs.size(); ++i) {
            const bool isSelected = i == selected, isHeld = i == held, isOver = hovered == i;
            const TabPlace at = isHeld ? TabPlace{dragged->x, dragged->width} : places[slot(i)];
            const HierarchicalLevel level = isHeld ? HierarchicalLevel::Primary : !active ? HierarchicalLevel::Tertiary : isSelected ? HierarchicalLevel::Primary : HierarchicalLevel::Secondary;
            const double side = kContentInset + kCloseSide;
            // Each part by its name, so that a tab stays itself whatever it shows.
            std::vector<Runtime::Element> layers;
            if (isSelected) layers.push_back(GlassBackground(Material::Recipe::GlassVariant::Tab, 0, kTabRadius).Id("glass"));
            layers.push_back(Text(tabs[i].title).Font(Components::Font::Subheadline()).LineLimit(1).ForegroundStyle(HierarchicalColor(level, appearance))
                                 .Padding(Runtime::EdgeInsets{0.0, side, 0.0, side}).Frame(Runtime::FlexFrameOptions{.maxWidth = kWhole}).Id("title"));
            if (options.close)
                layers.push_back(CloseButton(isOver && *onClose, isOver && *pressed, appearance)
                                     .Opacity(isOver ? 1.0 : 0.0)
                                     .Animation(Runtime::Animation::EaseInOut(kCloseFade), isOver)
                                     .Offset(kContentInset, 0.0)
                                     .Frame(Runtime::FlexFrameOptions{.maxWidth = kWhole, .alignment = Runtime::Alignment::Leading()}).Id("close"));
            // No line on the last one, nor beside the selected or the hovered one.
            const std::size_t place = slot(i);
            const auto quiet = [&](std::size_t other) { return other == selected || hovered == other || other == held; };
            std::size_t next = tabs.size();
            for (std::size_t k = 0; k < tabs.size(); ++k)
                if (slot(k) == place + 1) next = k;
            if (next < tabs.size() && !quiet(i) && !quiet(next))
                layers.push_back(Shape(ShapeKind::Rectangle, HierarchicalColor(HierarchicalLevel::Quaternary, appearance)).Frame(1.0, kTabHeight - 2.0 * kSeparatorInset).Offset(mirrored ? -1.0 : 1.0, 0.0)
                                     .Frame(Runtime::FlexFrameOptions{.maxWidth = kWhole, .alignment = mirrored ? Runtime::Alignment::Leading() : Runtime::Alignment::Trailing()})
                                     .Transition(Runtime::Transition::Identity()).Id("line"));
            Runtime::Element tab = Runtime::ZStack(Runtime::Alignment{}, std::move(layers)).Frame(at.width, kTabHeight);
            Runtime::AccessibilityProperties said{.label = tabs[i].title, .role = Runtime::AccessibilityRole::Tab, .children = Runtime::AccessibilityChildren::Ignore, .selected = isSelected,
                                                  .position = static_cast<int>(i) + 1, .count = static_cast<int>(tabs.size())};
            said.press = [chosen = chosen, id = tabs[i].id] { chosen.Set(id); };
            tab = std::move(tab).AllowsHitTesting(false).Accessibility(std::move(said))
                      .Animation(isHeld ? Runtime::Animation::None() : Runtime::Animation::EaseInOut(kLayoutTime), std::pair(at.x, at.width)).Id(tabs[i].id);
            if (isHeld) top = std::move(tab);
            else parts.push_back(std::move(tab)), layout->places.push_back(at);
        }
        // The one that is dragged over the others.
        if (top) parts.push_back(std::move(*top)), layout->places.push_back({dragged->x, dragged->width});
        return Runtime::CustomLayout(std::move(layout), std::move(parts))
            .ScrollTargetLayout()
            .Environment<Runtime::LayoutDirectionKey>(Runtime::LayoutDirection::LeftToRight)
            .ContextMenu([row, over = over] { return Menu(*row, *over); });
    }

    //@re D AppKit -[NSWindowStackController _currentTabMenuTargetedForWindow:]
    static std::vector<MenuItem> Menu(const TabRow& row, std::optional<std::size_t> at) {
        std::vector<MenuItem> items;
        if (!at || *at >= row.tabs.size()) return items;
        const std::string id = row.tabs[*at].id;
        const WindowTabOptions& o = row.options;
        if (o.close) {
            items.push_back({.title = "Close Tab"_localized, .action = [close = o.close, id] { close(id); }});
            items.push_back({.title = "Close Other Tabs"_localized, .enabled = row.tabs.size() > 1, .action = [close = o.close, tabs = row.tabs, id] {
                for (const WindowTab& tab : tabs)
                    if (tab.id != id) close(tab.id);
            }});
        }
        if (o.detach) items.push_back({.title = "Move Tab to New Window"_localized, .enabled = row.tabs.size() > 1, .action = [detach = o.detach, id] { detach(id); }});
        return items;
    }
};

struct TabBarView {
    std::vector<WindowTab> tabs;
    Runtime::Binding<std::string> chosen;
    WindowTabOptions options;

    //@re D AppKit -[NSTabBar _commonTabBarViewInit]
    Runtime::Element body() const {
        const Appearance appearance = Runtime::Env<AppearanceKey>();
        Runtime::Element row = Runtime::GeometryReader([tabs = tabs, chosen = chosen, options = options](const Runtime::GeometryProxy& proxy) {
            const double room = proxy.GetSize().width;
            Runtime::Element row = TabRowView{tabs, chosen, options, room};
            const std::vector<TabPlace> places = PlaceTabs(tabs.size(), room);
            if (places.empty() || places.back().x + places.back().width <= room) return row;
            return Runtime::Element(ScrollContainer{{.horizontal = true, .vertical = false, .turns = true}, std::move(row)})
                .ScrollPosition(Runtime::Binding<std::optional<std::string>>::Constant(chosen.Get()))
                .ScrollIndicators(Runtime::ScrollIndicatorVisibility::Never);
        });
        std::vector<Runtime::Element> across;
        across.push_back(std::move(row).Padding(kInset).Frame(Runtime::FlexFrameOptions{.maxWidth = kWhole, .minHeight = kTrackHeight, .maxHeight = kTrackHeight})
                             .ClipShape(ButtonBorderShape{ButtonBorderShape::Kind::Capsule, 0.0})
                             .Background(Track(appearance, Runtime::Env<DisplayScaleKey>())));
        if (options.add)
            across.push_back(ActionButton("", "plus"_symbol, options.add).ControlSize(ControlSize::Large).ButtonBorderShape(ButtonBorderShape{ButtonBorderShape::Kind::Circle, 0.0})
                                 .ButtonStyle(ButtonStyle::GlassStyle()).Frame(kAddWidth, kTrackHeight).AccessibilityLabel("New Tab"_localized));
        return Runtime::HStack(Runtime::HStackOptions{Runtime::VerticalAlignment::Top, kAddGap}, std::move(across))
            .Padding(Runtime::EdgeInsets{0.0, kMargin, kBarHeight - kTrackHeight, kMargin})
            .Environment<Runtime::UnderTopBarKey>(0.0)
            .Environment<Runtime::SafeAreaInsetsKey>({});
    }
};

struct TabbedView {
    Runtime::Element content;
    std::vector<WindowTab> tabs;
    Runtime::Binding<std::string> chosen;
    WindowTabOptions options;

    //@re D AppKit -[NSWindowStackController _tabBarShouldBeVisible]
    Runtime::Element body() const {
        const bool shown = tabs.size() > 1 || (options.always && !tabs.empty());
        Runtime::Element view = Runtime::Element(content);
        if (tabs.size() > 1)
            for (const auto& [key, modifiers, forward] : {std::tuple(Runtime::Key::RightBracket, Runtime::KeyModifiers{true, true, false, false}, true), std::tuple(Runtime::Key::LeftBracket, Runtime::KeyModifiers{true, true, false, false}, false),
                                                          std::tuple(Runtime::Key::Tab, Runtime::KeyModifiers{false, true, false, false}, true), std::tuple(Runtime::Key::Tab, Runtime::KeyModifiers{true, true, false, false}, false)})
                view = std::move(view).OnKeyboardShortcut({key, modifiers}, [tabs = tabs, chosen = chosen, forward] { Step(tabs, chosen, forward); });
        return TitlebarBar(std::move(view), TabBarView{tabs, chosen, options}, shown, kBarHeight, true);
    }
};

} // namespace

} // namespace Glassier::Components

namespace Glassier::Runtime {

//@own: the view under its bar of tabs
Element Element::WindowTabs(std::vector<Components::WindowTab> tabs, Binding<std::string> chosen, Components::WindowTabOptions options) && {
    Element own = std::move(*this);
    return Element(Components::TabbedView{own, std::move(tabs), std::move(chosen), std::move(options)}).Carrying(own);
}

} // namespace Glassier::Runtime
