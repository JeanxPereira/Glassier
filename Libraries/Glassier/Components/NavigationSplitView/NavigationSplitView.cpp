#include <Glassier/Components/NavigationSplitView.h>

#include <Glassier/Components/GroupedForm.h>
#include <Glassier/Components/Menu.h>
#include <Glassier/Components/SidebarList.h>
#include <Glassier/Symbol/Name.h>
#include <Glassier/Window/ToolbarLayout.h>
#include <GlassierWords/Strings.h>

#include <algorithm>
#include <iterator>
#include <limits>
#include <utility>

namespace Glassier::Components {

using namespace GlassierWords;

namespace {

// The minimum given, else the behavior's; the maximum given is the automatic one too; the ideal is the first width. The inspector's are taken the
// same way (applyInspectorColumnWidthParameters, 0x19b0ce310).
//@re D SwiftUI SplitViewColumnLayoutTranslator
SplitColumn ColumnOf(SplitBehavior behavior, const SplitWidth& width) {
    if (!width.minimum && !width.ideal && !width.maximum) return NavigationColumn(behavior);
    const double least = width.minimum.value_or(NavigationColumn(behavior).minimum.value_or(0.0));
    return NavigationColumn(behavior, width.minimum, width.ideal.value_or(least), width.maximum);
}

} // namespace

// A column's tree has the environment of the place it was described in; who takes its menus is the tree's own.
//@own: see the header
Runtime::Element UnderToolbar(Runtime::Element content, double under, Runtime::Alignment alignment, std::optional<Runtime::EnvironmentValues> around) {
    Runtime::FlexFrameOptions whole;
    whole.maxWidth = whole.maxHeight = std::numeric_limits<double>::infinity(), whole.alignment = alignment;
    Runtime::Element placed = std::move(content).Frame(whole).Padding(Runtime::EdgeInsets{under, 0.0, 0.0, 0.0});
    return Runtime::Element(std::make_shared<Runtime::Detail::EnvironmentModel>(std::move(placed), [around = std::move(around), under](Runtime::EnvironmentValues& values) {
        if (around) {
            auto presenter = values.Get<MenuPresenterKey>();
            values = *around;
            values.Set<MenuPresenterKey>(std::move(presenter));
        }
        values.Set<Runtime::SafeAreaInsetsKey>({});
        values.Set<Runtime::UnderTopBarKey>(under);
    }));
}

//@own: see the header
std::size_t NavigationSplit::Find(SplitBehavior behavior) const {
    return static_cast<std::size_t>(std::ranges::find(panes, behavior, [](const NavigationPane& pane) { return pane.column.behavior; }) - panes.begin());
}

//@own: see the header
std::vector<SplitColumn> NavigationSplit::Columns() const {
    std::vector<SplitColumn> columns;
    for (const NavigationPane& pane : panes) columns.push_back(pane.column);
    return columns;
}

//@own: a leaf over the window that carries the description to it
Runtime::Element NavigationSplitView::body() const {
    const Runtime::EnvironmentValues& around = Runtime::Detail::CurrentEnvironment();
    const double under = Window::UnifiedToolbarMetrics()[5];
    auto split = std::make_shared<NavigationSplit>();
    const auto pane = [&](const Runtime::Element& root, SplitColumn column, std::optional<Runtime::Binding<bool>> shown = {}, Runtime::Alignment at = Runtime::Alignment::Center()) {
        split->panes.push_back({std::move(column), UnderToolbar(root, under, at, around), std::move(shown)});
    };
    if (sidebar) pane(Runtime::Element(*sidebar).Environment<SidebarColumnKey>(true), ColumnOf(SplitBehavior::Sidebar, sidebarWidth), sidebarShown, Runtime::Alignment::TopLeading());
    if (content) pane(*content, ColumnOf(SplitBehavior::ContentList, contentWidth));
    SplitColumn plain = NavigationColumn(SplitBehavior::Plain);
    if (detailMinimum) plain.minimum = detailMinimum;
    pane(detail, std::move(plain));
    if (inspector) pane(Runtime::Element(*inspector).Environment<CompactFormKey>(true), ColumnOf(SplitBehavior::Inspector, inspectorWidth), inspectorShown);
    split->title = title, split->navigation = navigation, split->actions = actions;
    Runtime::LeafOptions leaf;
    leaf.kind = NavigationSplitKind;
    leaf.sizing = [](const Runtime::ProposedSize& p) { return Size{p.width.value_or(0.0), p.height.value_or(0.0)}; };
    leaf.payload = std::move(split);
    return Runtime::Leaf(std::move(leaf));
}

//@own: see the header
std::shared_ptr<const NavigationSplit> NavigationSplitOf(const Runtime::DrawList& list) {
    for (const Runtime::DrawItem& item : list)
        if (item.kind == NavigationSplitKind && !item.leaving) return std::static_pointer_cast<const NavigationSplit>(item.payload);
    return nullptr;
}

// A separator stands before a column's items when that column has some and the one before it too (0x19b63f598); the titles of the other columns are
// dropped (0x19b0d5a24). Items of no column are the detail's here.
//@re D SwiftUI AppKitToolbarStrategy.insertSeparators
std::vector<WindowToolbarItem> NavigationSplitToolbarItems(const NavigationSplit& split, std::span<const NavigationBar> bars, std::function<void()> toggle, const SplitToolbarPlaces& places) {
    const std::size_t count = split.panes.size(), sidebar = split.Find(SplitBehavior::Sidebar), list = split.Find(SplitBehavior::ContentList),
                      detail = split.Find(SplitBehavior::Plain), inspector = split.Find(SplitBehavior::Inspector);
    std::vector<WindowToolbarItem> before, ofSidebar, ofList, ofDetail, ofInspector;
    const auto sort = [&](const std::vector<WindowToolbarItem>& items, std::vector<WindowToolbarItem>& own) {
        for (const WindowToolbarItem& item : items) (item.spec.navigational ? before : own).push_back(item);
    };
    for (std::size_t i = 0; i < count && i < bars.size(); ++i) {
        if (i == inspector && !places.inspectorShown) continue;
        // BackButton: chevron.backward, there while the stack is off its root.
        if (bars[i].back) {
            WindowToolbarItem back = ToolbarSymbolItem("chevron.backward"_symbol, *bars[i].back, true, "Back"_localized);
            before.push_back(std::move(back));
        }
        if (bars[i].items) sort(*bars[i].items, i == sidebar ? ofSidebar : i == list ? ofList : i == inspector ? ofInspector : ofDetail);
    }
    for (WindowToolbarItem item : split.navigation) item.spec.navigational = true, before.push_back(std::move(item));
    for (WindowToolbarItem item : split.actions) item.spec.navigational = false, ofDetail.push_back(std::move(item));

    std::vector<WindowToolbarItem> items;
    const auto add = [&](std::vector<WindowToolbarItem>& of) { std::ranges::move(of, std::back_inserter(items)); };
    if (sidebar != count) {
        if (split.panes[sidebar].column.canCollapse) ofSidebar.push_back(ToolbarToggleSidebar(std::move(toggle)));
        if (!ofSidebar.empty()) items.push_back(ToolbarFlexibleSpace()), add(ofSidebar);
        items.push_back(ToolbarSidebarTracking());
    }
    add(before);
    const std::size_t titled = list != count ? list : detail;
    items.push_back(ToolbarTitle(titled < bars.size() && bars[titled].title ? *bars[titled].title : split.title));
    if (!ofList.empty()) {
        items.push_back(ToolbarFlexibleSpace()), add(ofList);
        if (!ofDetail.empty()) items.push_back(ToolbarTracking(places.list));
    }
    if (!ofDetail.empty()) items.push_back(ToolbarFlexibleSpace()), add(ofDetail);
    if (!ofInspector.empty()) items.push_back(ToolbarTracking(places.inspector)), items.push_back(ToolbarFlexibleSpace()), add(ofInspector);
    return items;
}

//@own: see the header
Runtime::Element NavigationSplitToolbar(const NavigationSplit& split, std::span<const NavigationBar> bars, std::function<void()> toggle, const SplitToolbarPlaces& places) {
    return WindowToolbarView{NavigationSplitToolbarItems(split, bars, std::move(toggle), places), places.sidebar, places.leading};
}

} // namespace Glassier::Components
