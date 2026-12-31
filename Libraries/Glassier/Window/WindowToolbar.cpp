#include <Glassier/Components/WindowToolbar.h>

#include <Glassier/Components/Button.h>
#include <Glassier/Components/HierarchicalColors.h>
#include <Glassier/Components/PopUpButton.h>
#include <Glassier/Components/Primitives.h>
#include <Glassier/Components/ToolbarCustomization.h>
#include <Glassier/Components/WindowActions.h>
#include <Glassier/Runtime/Animators.h>
#include <Glassier/Symbol/Name.h>
#include <GlassierWords/Strings.h>

#include "Components/Glass/GlassPress.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <functional>
#include <limits>
#include <memory>
#include <span>
#include <utility>

namespace Glassier::Components {

using namespace GlassierWords;

namespace {

// GlassGroupContext: whether an item is the first and the last of its glass group, which AppKitToolbarItem writes for each item's view.
struct GlassGroupContext {
    bool first = true, last = true;
    bool operator==(const GlassGroupContext&) const = default;
};
struct GlassGroupContextKey {
    using Value = GlassGroupContext;
    static Value DefaultValue() { return {}; }
};

// MacToolbarButton at the toolbar's control size, extraLarge: its fill's height and least width, and what is around it. Alone in its group it is
// the glass's 36 (0x195F98FA8) whole; beside others it is 28 (0x195F98F70), 4 in at the group's ends and 3 before or 2 after within it.
struct ToolbarButtonMetrics {
    double width = 0.0, height = 0.0;
    Runtime::EdgeInsets padding;
};
//@re D DesignLibrary sub_195DFA30C
ToolbarButtonMetrics ToolbarButtonMetricsOf(const GlassGroupContext& group) {
    constexpr double kGlass = 36.0, kInner = 28.0, kLeast = 20.0, kBefore = 3.0, kAfter = 2.0;
    const double inset = group.first && group.last ? 0.0 : (kGlass - kInner) * 0.5;
    const double height = kGlass - 2.0 * inset;
    return {std::max(height, 2.0 * std::ceil(height / 6.0) + kLeast), height, {inset, group.first ? inset : kBefore, inset, group.last ? inset : kAfter}};
}

//@own: the layout of the items in a toolbar of a width
Window::ToolbarLayout LayoutIn(const std::vector<Window::ToolbarItemSpec>& items, double width, double divider, double leading) {
    Window::ToolbarLayoutInput input;
    input.width = input.windowWidth = width, input.sidebarDividerPosition = divider, input.leadingSpace = leading, input.items = items;
    return Window::LayoutToolbar(input);
}

//@own: an item's place in its group, alone without one
GlassGroupContext GroupOf(const Window::ToolbarLayout& layout, std::size_t i) {
    const std::optional<int>& platter = layout.items[i].platter;
    return {!platter || i == 0 || layout.items[i - 1].platter != platter, !platter || i + 1 == layout.items.size() || layout.items[i + 1].platter != platter};
}

// The items' contents in their order, each platter's glass before its first and the end of it after its last.
class UnifiedToolbarLayout final : public Runtime::LayoutSpec {
public:
    //@own: the items' rules and the divider they align on
    UnifiedToolbarLayout(std::vector<Window::ToolbarItemSpec> items, double divider, double leading) : items_(std::move(items)), divider_(divider), leading_(leading) {}
    //@re D AppKit defaultUnifiedMetrics
    Size SizeThatFits(const Runtime::ProposedSize& proposal, std::span<Runtime::LayoutChild* const>, const Runtime::LayoutContext&) const override {
        return {proposal.width.value_or(0.0), Window::UnifiedToolbarMetrics()[5]};
    }
    //@re D AppKit -[NSToolbarView _layoutItems:withAttributes:supportsGlass:]
    std::vector<Runtime::Placement> Place(const Rect& bounds, const Runtime::ProposedSize&, std::span<Runtime::LayoutChild* const>, const Runtime::LayoutContext&) const override {
        const Window::ToolbarLayout layout = LayoutIn(items_, bounds.width, divider_, leading_);
        std::vector<Runtime::Placement> places;
        const auto add = [&](const Rect& r) { places.push_back({{bounds.x + r.x, bounds.y + r.y, r.width, r.height}, {r.width, r.height}}); };
        for (std::size_t i = 0; i < layout.items.size(); ++i) {
            const Window::ToolbarPlacedItem& item = layout.items[i];
            const GlassGroupContext group = GroupOf(layout, i);
            if (item.platter && group.first) add(layout.platters[static_cast<std::size_t>(*item.platter)]);
            add(item.content);
            if (item.platter && group.last) add({item.content.x, item.content.y, 0.0, 0.0});
        }
        return places;
    }

private:
    std::vector<Window::ToolbarItemSpec> items_;
    double divider_, leading_;
};

// The chevrons are MacToolbarButton labels: system 13 medium at imageScale medium in the toolbar's extraLarge size class,
// MacGlassButtonTertiaryStyle's colour (0x195e04fec): primary, tertiary at rest in an inactive window; disabled, tertiary and quaternary.
// Behind them MacButtonGlassInteractionFill (0x195e04f60) in the border shape, a capsule at this size: .quinary under the pointer, .quaternary
// pressed, clear at rest.
struct ToolbarSymbolView {
    std::string symbol;
    std::function<void()> action;
    std::vector<MenuItem> menu = {};   // or a menu under it
    Runtime::State<bool> pressed = false, hovered = false;
    //@re D DesignLibrary DesignLibrary_MacToolbarButton_body_getter
    Runtime::Element body() {
        const bool active = Runtime::Env<AppearsActiveKey>();
        const bool live = action || !menu.empty();
        const HierarchicalLevel level = !live                           ? (active ? HierarchicalLevel::Tertiary : HierarchicalLevel::Quaternary)
                                        : active || *pressed || *hovered ? HierarchicalLevel::Primary
                                                                         : HierarchicalLevel::Tertiary;
        const auto told = [](Runtime::State<bool>& of) {
            return [state = std::make_shared<Runtime::State<bool>>(of)](bool now) {
                if (**state != now) *state = now;
            };
        };
        const Appearance appearance = Runtime::Env<AppearanceKey>();
        const ToolbarButtonMetrics metrics = ToolbarButtonMetricsOf(Runtime::Env<GlassGroupContextKey>());
        Runtime::FlexFrameOptions least;
        least.minWidth = metrics.width;
        const bool lit = live && (*pressed || *hovered);
        return SymbolImage(symbol, 13.0, Symbol::MediumMediumScalars, HierarchicalColor(level, appearance))
            .Frame(least)
            .Frame(std::nullopt, metrics.height)
            .Background(lit ? Shape(ShapeKind::Capsule, HierarchicalColor(*pressed ? HierarchicalLevel::Quaternary : HierarchicalLevel::Quinary, appearance))
                            : Runtime::HStack({}, std::vector<Runtime::Element>{}))
            .Padding(metrics.padding)
            .Overlay(!menu.empty() ? MenuArea([items = menu] { return items; }, pressed, told(hovered))
                     : action      ? TapArea(action, told(pressed), told(hovered))
                                   : Runtime::HStack({}, std::vector<Runtime::Element>{}))
            .Accessibility({.role = menu.empty() ? Runtime::AccessibilityRole::Button : Runtime::AccessibilityRole::MenuButton, .enabled = live});
    }
};

// Title3 with the bold symbolic trait, 15 semibold (kTypeHierarchySpecMac row 94), labelColor in either state, its text centred in the
// toolbar's height (titleStack.centerY), cut at its box.
struct ToolbarTitleView {
    std::string title;
    //@re D AppKit -[NSToolbarTitleView layout]
    Runtime::Element body() const {
        Runtime::FlexFrameOptions fill;
        fill.maxWidth = fill.maxHeight = std::numeric_limits<double>::infinity(), fill.minWidth = 0.0, fill.alignment = Runtime::Alignment::Leading();
        return TextLine(title, 15.0, HierarchicalColor(HierarchicalLevel::Primary, Runtime::Env<AppearanceKey>()), true).FixedSize(true, false).Frame(fill).Clipped();
    }
};

} // namespace

//@own: see the header
WindowToolbarItem ToolbarSidebarTracking() { return {{Window::ToolbarItemSpec::Kind::SidebarTracking}, Runtime::Spacer()}; }

//@own: see the header
WindowToolbarItem ToolbarTracking(double divider) {
    WindowToolbarItem item{{Window::ToolbarItemSpec::Kind::Tracking}, Runtime::Spacer()};
    item.spec.divider = divider;
    return item;
}

//@own: see the header
WindowToolbarItem ToolbarFlexibleSpace() { return {{Window::ToolbarItemSpec::Kind::FlexibleSpace}, Runtime::Spacer()}; }

// The symbol sidebar.leading, glassBehavior 1, not navigational.
//@re D AppKit sub_18A87F6E0
WindowToolbarItem ToolbarToggleSidebar(std::function<void()> action) {
    WindowToolbarItem item = ToolbarSymbolItem("sidebar.leading"_symbol, std::move(action), false, "Toggle Sidebar"_localized);
    item.spec.glassBehavior = 1;
    return item;
}

// glassBehavior 2 with the indicator hidden: the items of one kind side by side share a platter. The icon view's own width is MacToolbarButton's,
// by its place in the group (WindowToolbarView::body).
//@own: see the header
WindowToolbarItem ToolbarSymbolItem(std::string symbol, std::function<void()> action, bool navigational, std::string label) {
    // Enabled and disabled are two views: a button disabled under the pointer is never told that it left, and comes back at rest.
    const std::string id = symbol + (action ? ".enabled" : ".disabled");
    MenuItem menu;
    menu.title = label, menu.symbol = symbol, menu.enabled = static_cast<bool>(action), menu.action = action;
    Runtime::Element content = Runtime::Element(ToolbarSymbolView{std::move(symbol), std::move(action)}).Id(id);
    if (!label.empty()) content = std::move(content).AccessibilityLabel(std::move(label));
    return {{Window::ToolbarItemSpec::Kind::Icon, 2, navigational}, std::move(content), std::move(menu)};
}

//@own: see the header
WindowToolbarItem ToolbarMenuItem(std::string symbol, std::vector<MenuItem> items, bool navigational, std::string label) {
    MenuItem menu;
    menu.title = label, menu.symbol = symbol, menu.submenu = items;
    const std::string id = symbol + ".menu";
    Runtime::Element content = Runtime::Element(ToolbarSymbolView{std::move(symbol), {}, std::move(items)}).Id(id);
    if (!label.empty()) content = std::move(content).AccessibilityLabel(std::move(label));
    return {{Window::ToolbarItemSpec::Kind::Icon, 2, navigational}, std::move(content), std::move(menu)};
}

//@own: see the header
WindowToolbarItem ToolbarTitle(std::string title) { return {{Window::ToolbarItemSpec::Kind::Title}, ToolbarTitleView{std::move(title)}}; }

namespace {

// Each clipped item's menu form in their order; one without a title is its submenu's items, one with nothing to show is left out.
//@re D AppKit -[NSToolbarClippedItemsIndicator _computeMenuForClippedItems]
std::vector<MenuItem> ClippedItemsMenu(const std::vector<WindowToolbarItem>& items, const std::vector<bool>& clipped, std::size_t begin, std::size_t end) {
    std::vector<MenuItem> menu;
    for (std::size_t i = begin; i < end; ++i) {
        if (!clipped[i] || !items[i].menu) continue;
        const MenuItem& form = *items[i].menu;
        if (form.title.empty() && !form.submenu.empty()) menu.insert(menu.end(), form.submenu.begin(), form.submenu.end());
        else if (!form.title.empty() || !form.symbol.empty() || form.picture) menu.push_back(form);
    }
    return menu;
}

// The button of the clipped items: a platter of its own, never clipped itself.
//@re D AppKit -[NSToolbarClippedItemsIndicator initWithFrame:]
WindowToolbarItem ClippedItemsIndicator(std::vector<MenuItem> menu) {
    WindowToolbarItem item = ToolbarMenuItem("chevron.forward.2"_symbol, std::move(menu), false, "More toolbar items"_localized);
    item.spec.glassBehavior = 1;
    return item;
}

//@own: the width of each item's button, by its place in its group, but of one that has a width of its own
void Measure(std::vector<Window::ToolbarItemSpec>& specs, double divider, double leading) {
    // The platters are the items', whatever the width.
    const Window::ToolbarLayout groups = LayoutIn(specs, 0.0, divider, leading);
    for (std::size_t i = 0; i < specs.size(); ++i)
        if (specs[i].kind == Window::ToolbarItemSpec::Kind::Icon && specs[i].iconWidth == 0.0) {
            const ToolbarButtonMetrics metrics = ToolbarButtonMetricsOf(GroupOf(groups, i));
            specs[i].iconWidth = metrics.padding.leading + metrics.width + metrics.padding.trailing;
        }
}

//@own: the items' rules
std::vector<Window::ToolbarItemSpec> SpecsOf(const std::vector<WindowToolbarItem>& items) {
    std::vector<Window::ToolbarItemSpec> specs;
    for (const WindowToolbarItem& item : items) specs.push_back(item.spec);
    return specs;
}

// The item as it is while the toolbar is customised: it sways a point to either side, each at a pace of its own, and a press takes it along.
struct SwayingItem {
    Runtime::Element content;
    std::string id;
    bool sways = true;
    //@re D AppKit -[NSToolbarItemViewer _updateJiggle:]
    Runtime::Element body() const {
        Runtime::Element view = Runtime::Element(content).AllowsHitTesting(false);
        if (!sways || Runtime::Env<ReduceMotionKey>()) return view;
        // The address there is the id's hash here.
        const std::uint64_t p = std::hash<std::string>{}(id);
        const double pace = static_cast<double>((1061 * (p + (p >> 5))) % 1009) / 1009.0;
        return Runtime::PhaseAnimator(std::vector{-1.0, 1.0}, [view](const double& x) { return Runtime::Element(view).Offset(x, 0.0); }, [pace](const double&) { return Runtime::Animation::EaseInOut(0.3 + 0.1 * pace); });
    }
};

//@own: an item of a customised toolbar with its drag and its menu
Runtime::Element Customised(Runtime::Element content, const WindowToolbarItem& item) {
    const bool space = item.spec.kind == Window::ToolbarItemSpec::Kind::FlexibleSpace;
    const std::shared_ptr<const ToolbarEditing> editing = item.editing;
    const std::string id = item.id + (space ? "." + std::to_string(item.slot) : "");
    Runtime::Gesture lift = Runtime::DragGesture(editing->open ? 0.0 : 10.0);
    lift.lift = [editing, slot = item.slot] { return editing->carries(slot); };
    if (editing->open) return Runtime::Element(SwayingItem{std::move(content), id, !space}).ContentShape().Gesture(std::move(lift)).Id(id + ".customizing");
    if (space) return std::move(content).Id(id);
    lift.modifiers = Runtime::KeyModifiers{.control = true};
    return std::move(content).Gesture(std::move(lift)).ContextMenu([editing, slot = item.slot] { return editing->menu(slot); }).Id(id);
}

// Where the items of a customisation are without the gap, so that they do not move under the drag that moves them.
//@own: their numbers and middles, in the order of the toolbar's leading edge
std::vector<ToolbarSlot> SlotsOf(const std::vector<WindowToolbarItem>& items, const std::shared_ptr<const ToolbarEditing>& editing, double width, double divider, double leading) {
    std::vector<WindowToolbarItem> still;
    for (const WindowToolbarItem& item : items)
        if (!item.gap) still.push_back(item);
    std::vector<Window::ToolbarItemSpec> specs = SpecsOf(still);
    Measure(specs, divider, leading);
    const Window::ToolbarLayout layout = LayoutIn(specs, width, divider, leading);
    std::vector<ToolbarSlot> slots;
    for (std::size_t i = 0; i < still.size(); ++i)
        if (still[i].editing == editing) slots.push_back({still[i].slot, layout.items[i].content.x + layout.items[i].content.width * 0.5});
    return slots;
}

} // namespace

// What fits the width, with the button of what does not at the end of each part.
//@re D AppKit -[NSToolbarView _assembleLayoutViewsIfNecessary]
Runtime::Element WindowToolbarView::body() const {
    return Runtime::GeometryReader([view = *this](const Runtime::GeometryProxy& geometry) {
               const double width = geometry.GetSize().width;
               Window::ToolbarLayoutInput input;
               input.width = input.windowWidth = width, input.sidebarDividerPosition = view.sidebarDivider, input.leadingSpace = view.leadingSpace;
               input.items = SpecsOf(view.items);
               Measure(input.items, view.sidebarDivider, view.leadingSpace);
               const std::array<double, 26> m = Window::UnifiedToolbarMetrics();
               const Window::ToolbarOverflow overflow = Window::OverflowOf(input, ToolbarButtonMetricsOf({}).width + 2.0 * m[18]);
               if (overflow.indicators.empty()) return view.Items(width);
               WindowToolbarView shown = view;
               shown.items.clear();
               std::size_t begin = 0;
               auto next = overflow.indicators.begin();
               for (std::size_t i = 0; i <= view.items.size(); ++i) {
                   if (next != overflow.indicators.end() && *next == i) {
                       std::vector<MenuItem> menu = ClippedItemsMenu(view.items, overflow.clipped, begin, i);
                       if (!menu.empty()) shown.items.push_back(ClippedItemsIndicator(std::move(menu)));
                       begin = i, ++next;
                   }
                   if (i < view.items.size() && !overflow.clipped[i]) shown.items.push_back(view.items[i]);
               }
               return shown.Items(width);
           })
        .Frame(std::nullopt, Window::UnifiedToolbarMetrics()[5]);
}

// The platter: an NSGlassEffectView of variant 0 (_effectiveVariant 0x18af26250), interactive, its radius half its height (_glassCornerRadius);
// its corner curve is not read (continuous as the glass's other capsules). The items are in its content view (-[NSToolbarView
// _layoutItems:withAttributes:supportsGlass:] places them from its frame), so a press on one of them is the glass's too, and they go with its flex.
//@re D AppKit _NSToolbarConfigurePlattersOnItems
Runtime::Element WindowToolbarView::Items(double width) const {
    std::vector<Window::ToolbarItemSpec> specs = SpecsOf(items);
    Measure(specs, sidebarDivider, leadingSpace);
    const Window::ToolbarLayout layout = LayoutIn(specs, 0.0, sidebarDivider, leadingSpace);
    std::vector<Runtime::Element> children;
    std::shared_ptr<const GlassButtonDrawing> glass;   // the platter's of the item
    for (std::size_t i = 0; i < items.size(); ++i) {
        const GlassGroupContext group = GroupOf(layout, i);
        const std::optional<int> platter = layout.items[i].platter;
        Runtime::Element content = items[i].content;
        if (specs[i].kind == Window::ToolbarItemSpec::Kind::Icon) content = std::move(content).Environment<GlassGroupContextKey>(group);
        const bool customised = items[i].editing && !items[i].gap;
        if (customised) content = Customised(std::move(content), items[i]);
        if (!platter) {
            children.push_back(std::move(content));
            continue;
        }
        GlassPress& press = (**presses)[*platter];
        if (group.first) children.push_back(GlassPressLeaf(glass = GlassPressDrawing(press, Glass::Regular().Interactive(), ButtonBorderShape::Capsule())));
        const Rect& at = layout.items[i].content;
        const Rect& under = layout.platters[static_cast<std::size_t>(*platter)];
        children.push_back(std::move(content).SimultaneousGesture(customised && items[i].editing->open ? Runtime::TapGesture() : GlassPressGesture(press.motion, glass, {at.x - under.x, at.y - under.y})));
        if (group.last) children.push_back(GlassPressEnd(press));
    }
    Runtime::Element bar = Runtime::CustomLayout(std::make_shared<UnifiedToolbarLayout>(std::move(specs), sidebarDivider, leadingSpace), std::move(children)).Accessibility({.role = Runtime::AccessibilityRole::Toolbar});
    const auto edited = std::ranges::find_if(items, [](const WindowToolbarItem& item) { return item.editing != nullptr; });
    if (edited == items.end()) return bar;
    const std::shared_ptr<const ToolbarEditing> editing = edited->editing;
    const bool mirrored = Runtime::Env<Runtime::LayoutDirectionKey>() == Runtime::LayoutDirection::RightToLeft;
    const auto slot = [slots = SlotsOf(items, editing, width, sidebarDivider, leadingSpace), width, mirrored](Point at) { return ToolbarSlotAt(slots, mirrored ? width - at.x : at.x); };
    Runtime::DropDelegate drops;
    drops.accepts = editing->accepts;
    drops.updated = [editing, slot](const Runtime::Transfer& transfer, Point at) { return editing->over(transfer, slot(at)); };
    drops.dropped = [editing, slot](const Runtime::Transfer& transfer, Point at) { return editing->dropped(transfer, slot(at)); };
    drops.targeted = [editing](bool over) {
        if (!over) editing->left();
    };
    return std::move(bar).OnDrop(std::move(drops));
}

} // namespace Glassier::Components
