#include <GlassierApp/App.h>
#include <GlassierApp/Application.h>
#include <GlassierApp/Dragging.h>
#include <GlassierApp/SplitWindow.h>
#include <GlassierApp/ToolTips.h>
#include <GlassierApp/ViewPresenter.h>
#include <GlassierApp/ViewWindow.h>

#include <Glassier/Asset/Locations.h>
#include <Glassier/Components/HostingView.h>
#include <Glassier/Components/LabelMeasure.h>
#include <Glassier/Components/LayerParts.h>
#include <Glassier/Components/MenuOverlay.h>
#include <Glassier/Components/NavigationSplitView.h>
#include <Glassier/Components/NavigationStack.h>
#include <Glassier/Components/ScrollContainer.h>
#include <Glassier/Components/TitlebarAccessory.h>
#include <Glassier/Window/Metrics.h>

#include "Inspector.h"

#include <algorithm>
#include <chrono>
#include <iterator>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace Glassier::App {

namespace {

//@own: seconds on the steady clock
double Now() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

//@own: a window's view that is no split view, under the unified toolbar its stack or its items ask for: one column, its tree the window's own
std::shared_ptr<const Components::NavigationSplit> OneColumn(const Runtime::Element& root) {
    auto split = std::make_shared<Components::NavigationSplit>();
    split->panes.push_back({Components::NavigationColumn(Components::SplitBehavior::Plain), root});
    return split;
}

// The columns of a NavigationSplitView in the window: a tree each, and the toolbar's.
class SplitColumns {
public:
    using Behavior = Components::SplitBehavior;

    //@own: the trees over the first description; `whole` is the one column's when that is the window's view
    explicit SplitColumns(std::shared_ptr<const Components::NavigationSplit> split, Components::HostingView* whole = nullptr)
        : split_(std::move(split)), window_(split_->Columns()), whole_(whole), toolbar_(Runtime::Spacer(), [](Size body) { return Rect{0.0, 0.0, body.width, UnifiedToolbarHeight()}; }) {
        Open();
    }

    //@own: the columns described again; their widths stay unless they are asked for others
    void Show(std::shared_ptr<const Components::NavigationSplit> split) {
        if (split == split_ || whole_ != nullptr) return;
        const std::vector<Components::SplitColumn> before = split_->Columns(), now = split->Columns();
        split_ = std::move(split);
        if (!std::ranges::equal(before, now, {}, &Components::SplitColumn::behavior, &Components::SplitColumn::behavior)) {
            for (Components::HostingView* view : Columns()) view->ReleaseLayers();
            window_.SetColumns(now);
            Open();
            return;
        }
        window_.Columns().SetColumns(now);
        for (std::size_t i = 0; i < own_.size(); ++i) own_[i]->Show(split_->panes[i].root);
        toolbar_.Show(Toolbar());
    }

    //@own: a frame of the window, its layers from the back; none and *error when what they draw with cannot be read
    std::optional<std::vector<Render::Layer*>> Layers(Platform::WindowRenderer& renderer, Size body, double scale, double now, const Components::HostingEnvironment& environment, const std::filesystem::path& font,
                                                      const std::filesystem::path& resources, bool backdrop, std::string* error) {
        for (Components::HostingView* view : Views())
            if (!view->PrepareLayers(renderer.Context(), font, resources, error)) return std::nullopt;
        FollowBindings();
        window_.SetDirection(environment.rightToLeft ? Runtime::LayoutDirection::RightToLeft : Runtime::LayoutDirection::LeftToRight);
        window_.Step(body.width, now);
        TellBindings();
        const std::vector<Components::HostingView*> columns = Columns();
        for (std::size_t i = 0; i < columns.size(); ++i) columns[i]->Layout(body, Around(i, environment));
        // A window that opens focuses its first key view, the sidebar's list, whose selection then shows it.
        if (const std::size_t sidebar = split_->Find(Behavior::Sidebar); !std::exchange(opened_, true) && sidebar < columns.size() && columns[sidebar]->Input().FocusList()) columns[sidebar]->Layout(body, Around(sidebar, environment));
        TellToolbar();
        toolbar_.Layout(body, environment);
        std::vector<Render::Layer*> edges;
        for (std::size_t i = 0; i < columns.size(); ++i) columns[i]->SetEdgeEffect(edges.emplace_back(window_.EdgeEffect(i, *columns[i], body.height)));
        for (Components::HostingView* view : Views()) view->UpdateLayers(renderer.Layers(), body, scale, now);

        SplitWindow::Contents contents;
        contents.toolbar = &toolbar_.Root();
        if (backdrop) contents.ground = SplitWindow::Ground::Backdrop;
        else if (whole_ != nullptr) contents.ground = SplitWindow::Ground::Window;
        for (Components::HostingView* view : columns) {
            SplitWindow::Column& column = contents.columns.emplace_back();
            column.layers = {&view->Root()}, column.edge = edges[contents.columns.size() - 1] != nullptr;
            for (const Components::ScrollArea& area : UnderToolbar(*view)) {
                const Components::TitlebarBars bars = Components::TitlebarAccessoryEdge(view->List(), view->Origin(), area.frame);
                column.scrolls.push_back({area.frame.x, area.frame.width, area.model->Offset() > Components::ScrollPocketThreshold, bars.edge, bars.soft});
            }
        }
        return window_.Update(renderer, contents, body, scale, environment.appearance, now);
    }

    std::optional<Components::MenuRequest> TakeMenu() {
        for (Components::HostingView* view : Views())
            if (std::optional<Components::MenuRequest> menu = view->TakeMenu()) return menu;
        return std::nullopt;
    }

    // The toolbar is over everything, then the dividers; a press gives its column the keys and takes the others' focus away.
    //@own: see the comment
    bool Pointer(const Platform::PointerEvent& event) {
        const Runtime::PointerPhase phase = Platform::PhaseOf(event.type);
        const bool edge = window_.PointAtEdge(event), down = event.type == Platform::PointerEvent::Type::Down;
        const bool held = toolbar_.Input().Pressing(), over = toolbar_.Input().Takes(event.position);
        bool wanted = toolbar_.OnPointer(phase, event.position, event.clicks, event.modifiers, Now()) || edge;
        if (down && over) FocusOnly(toolbar_);
        if (held || (down && over)) return true;
        if (down) toolbar_.Input().Focus(std::nullopt);
        if (window_.PointDivider(event)) return true;
        Components::HostingView* const under = &At(event.position);
        for (Components::HostingView* view : Columns()) {
            if (down && view != under) {
                view->Input().Focus(std::nullopt);
                continue;
            }
            // Over another column a move has left this one, unless its press goes on.
            const bool left = view != under && phase == Runtime::PointerPhase::Move && !view->Input().Pressing();
            wanted = view->OnPointer(left ? Runtime::PointerPhase::Leave : phase, event.position, event.clicks, event.modifiers, Now()) || wanted;
        }
        return wanted || down;
    }

    //@own: a drag that a column's view began
    bool Lifted(Dragging& dragging) {
        return std::ranges::any_of(Views(), [&](Components::HostingView* view) { return dragging.Take(*view); });
    }
    // Under a sheet that leaves it to the pointer, the toolbar alone.
    //@own: whether its press goes on
    bool ToolbarHeld() const { return toolbar_.Input().Pressing(); }
    //@own: an event to it
    bool ToolbarPointer(const Platform::PointerEvent& event) { return toolbar_.OnPointer(Platform::PhaseOf(event.type), event.position, event.clicks, event.modifiers, Now()); }
    //@own: a drag over it
    Runtime::DropOperation DropOnToolbar(Runtime::DropPhase phase, Point point, const Runtime::Transfer& transfer) {
        return toolbar_.Input().Drop(point.y < UnifiedToolbarHeight() ? phase : Runtime::DropPhase::Leave, point, transfer);
    }
    //@own: a drag to the front column there; it has left the others
    Runtime::DropOperation Drop(Runtime::DropPhase phase, Point point, const Runtime::Transfer& transfer) {
        // The toolbar's own first: a customised one takes its items over all of it.
        if (const Runtime::DropOperation bar = DropOnToolbar(phase, point, transfer); bar != Runtime::DropOperation::None) {
            for (Components::HostingView* view : Columns()) view->Input().Drop(Runtime::DropPhase::Leave, point, transfer);
            return bar;
        }
        Components::HostingView* const under = &Front(point);
        if (under == &toolbar_) return Runtime::DropOperation::None;
        Runtime::DropOperation answer = Runtime::DropOperation::None;
        for (Components::HostingView* view : Columns())
            if (const Runtime::DropOperation one = view->Input().Drop(view == under ? phase : Runtime::DropPhase::Leave, point, transfer); view == under) answer = one;
        return answer;
    }

    //@own: the help text of the front column there
    std::optional<Runtime::InputRouter::HelpAt> Help(Point point) { return Front(point).Input().Help(point); }

    //@own: a press of the other button, to the view that has a menu for it there
    bool SecondaryPress(Point point) { return toolbar_.OnSecondaryPress(point) || (!toolbar_.Input().Takes(point) && At(point).OnSecondaryPress(point)); }

    // Toggle Sidebar (SwiftUI's menu item, Option-Command-S 0x19a952340; Control here), else the column with the focus, the detail without one.
    //@own: see the comment
    bool Key(Runtime::Key key, Runtime::KeyPhase phase, Runtime::KeyModifiers modifiers) {
        const bool down = phase == Runtime::KeyPhase::Down;
        const std::size_t sidebar = split_->Find(Behavior::Sidebar);
        if (key == Runtime::Key::S && modifiers.control && modifiers.option && sidebar < split_->panes.size() && split_->panes[sidebar].column.canCollapse) {
            if (down) window_.ToggleSidebar();
            return true;
        }
        if ((modifiers.control || modifiers.option || modifiers.system) && std::ranges::any_of(Views(), [&](Components::HostingView* view) { return view->Input().KeyEquivalent(key, phase, modifiers); })) return true;
        const bool went = down && !InSidebar() && window_.Typed(modifiers);
        if (key == Runtime::Key::Tab && phase != Runtime::KeyPhase::Up) return Tab(phase, modifiers) || went;
        for (Components::HostingView* view : KeyOrder())
            if (view->OnKey(key, phase, modifiers)) return FocusOnly(*view), true;
        return went;
    }

    //@own: whether what is typed goes to a text
    bool Types() const {
        return std::ranges::any_of(KeyOrder(), [](Components::HostingView* view) { return view->Input().FocusTakesText(); });
    }
    void Text(const std::string& utf8) {
        if (!InSidebar()) window_.Typed({});
        (void)std::ranges::any_of(KeyOrder(), [&](Components::HostingView* view) { return view->Input().Text(utf8); });
    }
    void Compose(const std::string& utf8, std::size_t caret) {
        (void)std::ranges::any_of(KeyOrder(), [&](Components::HostingView* view) { return view->Input().Composition(utf8, caret); });
    }
    std::optional<Rect> Caret() {
        for (Components::HostingView* view : Views())
            if (const std::optional<Rect> caret = view->Input().Caret()) return caret;
        return std::nullopt;
    }
    void Scroll(const Platform::ScrollEvent& event, double now) { At(event.position).OnScroll(event, now); }
    //@own: the toolbar's and the dividers' presses are theirs at once
    Runtime::TouchTarget Touched(Point point) {
        if (toolbar_.Input().Takes(point) || window_.ResizeAt(point)) return {};
        return At(point).Touched(point);
    }
    //@own: two fingers are the column's they began over
    void Transform(const Runtime::TransformEvent& event, double now) {
        if (event.phase == Runtime::TouchPhase::Began) transformed_ = &At(event.center);
        for (Components::HostingView* view : Columns())
            if (view == transformed_) view->OnTransform(event, now);
    }

    //@own: the columns whose states were written laid out again; whether one was
    bool Describe(Size body, const Components::HostingEnvironment& environment) {
        bool any = false;
        const std::vector<Components::HostingView*> columns = Columns();
        for (std::size_t i = 0; i < columns.size(); ++i)
            if (columns[i]->Stale()) columns[i]->Layout(body, Around(i, environment)), any = true;
        if (any) TellToolbar();
        if (toolbar_.Stale()) toolbar_.Layout(body, environment), any = true;
        return any;
    }

    //@own: the columns' trees, then the toolbar's
    std::vector<ViewInspector::Tree> Trees() const {
        std::vector<ViewInspector::Tree> trees;
        for (Components::HostingView* view : Views()) trees.push_back({view});
        return trees;
    }

    //@own: what the columns' views present, the toolbar's too
    std::vector<Components::PresentationAt> Presentations() {
        std::vector<Components::PresentationAt> out;
        for (Components::HostingView* view : Views()) std::ranges::move(Components::PresentationsOf(view->List(), view->Origin()), std::back_inserter(out));
        return out;
    }

    //@own: the toolbar's elements, then the columns'
    std::vector<Runtime::AccessibilityNode> Accessibility() {
        std::vector<Runtime::AccessibilityNode> out = toolbar_.Accessibility(1);
        std::uint64_t space = 1;
        for (Components::HostingView* view : Columns()) std::ranges::move(view->Accessibility(++space), std::back_inserter(out));
        return out;
    }
    //@own: an action of one of them; the view it gives the keys to is then the only one with them
    void Act(const std::function<void()>& run) {
        const std::vector<Components::HostingView*> views = Views();
        std::vector<std::optional<std::uint64_t>> before;
        for (Components::HostingView* view : views) before.push_back(view->Input().Focused());
        run();
        const std::vector<Components::HostingView*> now = Views();
        if (now != views) return;
        for (std::size_t i = 0; i < now.size(); ++i)
            if (now[i]->Input().Focused() && now[i]->Input().Focused() != before[i]) return FocusOnly(*now[i]);
    }

    void SetHost(Platform::WindowHost* host) { window_.SetHost(host); }
    void SetWake(const std::function<void()>& wake) {
        wake_ = wake;
        for (Components::HostingView* view : Views()) view->SetWake(wake);
    }
    bool Moving() const { return window_.Moving() || std::ranges::any_of(Views(), &Components::HostingView::NeedsFrame); }
    std::optional<double> Wake() const {
        std::optional<double> next;
        for (const Components::HostingView* view : Views())
            if (const std::optional<double> at = view->NextBlink(); at && (!next || *at < *next)) next = at;
        return next;
    }
    bool OverText(Point point) {
        if (toolbar_.Input().Takes(point)) return toolbar_.Input().OverText(point);
        return std::ranges::any_of(Columns(), [&](Components::HostingView* view) { return view->Input().OverText(point); });
    }
    std::optional<Platform::ColumnResize> ResizeAt(Point point) {
        if (const std::optional<Platform::ColumnResize> divider = window_.ResizeAt(point)) return divider;
        if (toolbar_.Input().Takes(point)) return std::nullopt;
        for (Components::HostingView* view : Columns())
            if (const std::optional<Platform::ColumnResize> inside = view->Input().Resizes(point)) return inside;
        return std::nullopt;
    }
    // What scrolls under the title bar leaves the pointer to the window.
    bool TakesPointer(Point point) {
        if (point.y < UnifiedToolbarHeight()) return toolbar_.Input().Takes(point);
        return window_.ResizeAt(point) || std::ranges::any_of(Columns(), [&](Components::HostingView* view) { return view->Input().Takes(point); });
    }

    void Release() {
        for (Components::HostingView* view : Views()) view->ReleaseLayers();
        window_.Release();
    }

private:
    //@own: a tree for each pane of the description, a column that is away from the start without a motion
    void Open() {
        own_.clear(), asked_.assign(split_->panes.size(), std::nullopt), bars_.clear();
        for (std::size_t i = 0; i < split_->panes.size(); ++i) {
            const Components::NavigationPane& pane = split_->panes[i];
            if (pane.shown) asked_[i] = pane.shown->Get(), window_.Columns().SetCollapsed(i, !*asked_[i], false);
            if (whole_ != nullptr) continue;
            // A glass column keeps its width while it comes and goes.
            const bool glass = pane.column.behavior == Behavior::Sidebar || pane.column.behavior == Behavior::Inspector;
            own_.push_back(std::make_unique<Components::HostingView>(pane.root, [this, i, glass](Size body) { return glass ? window_.ContentFrame(i, body.height) : window_.Frame(i, body.height); }));
            if (wake_) own_.back()->SetWake(wake_);
        }
        toolbar_.Show(Toolbar());
    }
    //@own: a column's environment: how far it goes under the glass beside it
    Components::HostingEnvironment Around(std::size_t column, const Components::HostingEnvironment& environment) const {
        Components::HostingEnvironment out = environment;
        if (whole_ != nullptr) return out;
        const Runtime::EdgeInsets under = window_.Columns().SafeArea(column);
        out.covered = environment.rightToLeft ? Runtime::EdgeInsets{0.0, under.trailing, 0.0, under.leading} : under;
        return out;
    }
    std::vector<Components::HostingView*> Columns() const {
        if (whole_ != nullptr) return {whole_};
        std::vector<Components::HostingView*> columns;
        for (const std::unique_ptr<Components::HostingView>& view : own_) columns.push_back(view.get());
        return columns;
    }
    std::vector<Components::HostingView*> Views() const {
        std::vector<Components::HostingView*> views = Columns();
        views.push_back(&toolbar_);
        return views;
    }
    Components::HostingView& At(Point point) const { return *Columns()[window_.ColumnAt(point.x)]; }
    Components::HostingView& Front(Point point) const { return toolbar_.Input().Takes(point) ? toolbar_ : At(point); }
    bool InSidebar() const {
        const std::size_t sidebar = split_->Find(Behavior::Sidebar);
        return sidebar < split_->panes.size() && Columns()[sidebar]->Input().Focused();
    }
    //@own: who a key is offered to in turn: the one with the focus, the detail, the other columns, the toolbar
    std::vector<Components::HostingView*> KeyOrder() const {
        std::vector<Components::HostingView*> order = Columns();
        const std::size_t detail = split_->Find(Behavior::Plain);
        if (detail < order.size()) std::rotate(order.begin(), order.begin() + static_cast<std::ptrdiff_t>(detail), order.begin() + static_cast<std::ptrdiff_t>(detail) + 1);
        order.push_back(&toolbar_);
        std::ranges::stable_partition(order, [](Components::HostingView* view) { return view->Input().Focused().has_value(); });
        return order;
    }

    //@own: the toolbar as the columns stand
    Runtime::Element Toolbar() { return Components::NavigationSplitToolbar(*split_, bars_, [this] { window_.ToggleSidebar(); }, places_); }
    //@own: the toolbar again where the columns moved or say something else of it
    void TellToolbar() {
        std::vector<Components::NavigationBar> bars;
        for (const Components::HostingView* view : Columns()) bars.push_back(Components::NavigationBarOf(view->List()));
        Components::SplitToolbarPlaces places;
        // In full screen the window's buttons are away with their title bar, but for 2 points (_toolbarLeadingSpace, 0x18a43d998).
        places.leading = window_.FullScreen() ? 2.0 : Window::TitlebarButtonsWidth(UnifiedToolbar());
        places.sidebar = window_.SidebarEdge();
        const Components::SplitViewModel& columns = window_.Columns();
        if (const std::optional<std::size_t> list = columns.Find(Behavior::ContentList)) places.list = columns.Frame(*list, 0.0).x + columns.Frame(*list, 0.0).width;
        if (const std::optional<std::size_t> inspector = columns.Find(Behavior::Inspector)) places.inspector = columns.Frame(*inspector, 0.0).x, places.inspectorShown = columns.Frame(*inspector, 0.0).width > 0.0;
        if (bars == bars_ && places == places_) return;
        bars_ = std::move(bars), places_ = places;
        toolbar_.Show(Toolbar());
    }
    //@own: the scroll views of a column that begin at the window's top
    static std::vector<Components::ScrollArea> UnderToolbar(const Components::HostingView& view) {
        std::vector<Components::ScrollArea> areas = Components::ScrollAreasOf(view.List(), view.Origin());
        std::erase_if(areas, [](const Components::ScrollArea& area) { return area.frame.y >= UnifiedToolbarHeight() * 0.5; });
        return areas;
    }
    // Tab goes on from a column's last stop to the next column's first, the toolbar's after them, and around (seam KeyViewGroups: AppKit's
    // boundaries between a window's parts are not read).
    //@own: see the comment
    bool Tab(Runtime::KeyPhase phase, Runtime::KeyModifiers modifiers) {
        const std::vector<Components::HostingView*> views = Views();
        for (Components::HostingView* view : views) view->Input().SetKeyLoopCloses(false);
        const auto focused = std::ranges::find_if(views, [](Components::HostingView* view) { return view->Input().Focused().has_value(); });
        if (focused != views.end() && (*focused)->OnKey(Runtime::Key::Tab, phase, modifiers)) return true;
        const std::size_t count = views.size(), step = modifiers.shift ? count - 1 : 1;
        std::size_t at = focused != views.end() ? static_cast<std::size_t>(focused - views.begin()) : modifiers.shift ? 0 : count - 1;
        for (std::size_t tried = 0; tried < count; ++tried) {
            at = (at + step) % count;
            if (views[at]->Input().EnterKeyLoop(modifiers.shift)) return FocusOnly(*views[at]), true;
        }
        return false;
    }
    //@own: the keys are one column's
    void FocusOnly(Components::HostingView& view) {
        if (!view.Input().Focused()) return;
        for (Components::HostingView* other : Views())
            if (other != &view) other->Input().Focus(std::nullopt);
    }
    //@own: a program that asks for a column, or for it to go, by its binding
    void FollowBindings() {
        for (std::size_t i = 0; i < split_->panes.size(); ++i) {
            const std::optional<Runtime::Binding<bool>>& shown = split_->panes[i].shown;
            if (!shown) continue;
            const bool now = shown->Get();
            if (asked_[i] == now) continue;
            asked_[i] = now;
            if (window_.Columns().Collapsed(i) == now) window_.Toggle(i);
        }
    }
    //@own: the bindings told what the person did; the reveal at the screen's edge is not the sidebar shown
    void TellBindings() {
        for (std::size_t i = 0; i < split_->panes.size(); ++i) {
            const std::optional<Runtime::Binding<bool>>& shown = split_->panes[i].shown;
            const bool now = !window_.Columns().Collapsed(i);
            if (!shown || asked_[i] == now || (split_->panes[i].column.behavior == Behavior::Sidebar && window_.Columns().Transient())) continue;
            asked_[i] = now;
            shown->Set(now);
        }
    }

    std::shared_ptr<const Components::NavigationSplit> split_;
    SplitWindow window_;
    const Components::HostingView* transformed_ = nullptr;   // the column two fingers are over
    Components::HostingView* whole_ = nullptr;
    std::vector<std::unique_ptr<Components::HostingView>> own_;   // the panes', in their order
    std::vector<std::optional<bool>> asked_;                      // what each pane's binding last held
    std::vector<Components::NavigationBar> bars_;                 // what each pane said of the toolbar
    Components::SplitToolbarPlaces places_;
    std::function<void()> wake_;
    bool opened_ = false;
    mutable Components::HostingView toolbar_;
};

class ViewSurface {
public:
    //@own: the view under the title bar
    ViewSurface(std::filesystem::path resources, Runtime::Element root, const ViewOptions& options)
        : resources_(std::move(resources)), options_(options),
          root_(std::move(root)), view_(Components::UnderToolbar(root_, 0.0), [this](Size body) {
              const double top = whole_ ? 0.0 : options_.top;
              return Rect{0.0, top, body.width, std::max(0.0, body.height - top)};
          }) {
        presenter_.SetDescribe([this] { return Describe(); });
        presenter_.SetPopoverPointer([this](const Platform::PointerEvent& event) { OverPopover(event); });
    }
    ViewSurface(const ViewSurface&) = delete;
    ViewSurface& operator=(const ViewSurface&) = delete;

    //@own: what the view says of the traffic lights
    std::function<double()> TitleBar() const { return options_.titleBar; }

    // Whether the view has its window whole and brings the unified toolbar: a split view does, and one with a stack or items of its own. Laid out once
    // with nothing drawn; `title` is what the view calls itself.
    //@own: see the comment
    bool BringsToolbar(Size body, std::string* title, std::string* error) {
        if (!Measured(error)) return false;
        view_.Layout(body, Environment(Appearance::Light, 1.0));
        if (Components::NavigationSplitOf(view_.List()) != nullptr) return true;
        const Components::NavigationBar bar = Components::NavigationBarOf(view_.List());
        if (bar.title) *title = *bar.title;
        return bar.stack || bar.items != nullptr;
    }
    //@own: the view under the unified toolbar from now on; a split view is that by itself
    void TakeWhole() {
        if (Components::NavigationSplitOf(view_.List()) != nullptr) return;
        whole_ = true;
        view_.Show(Components::UnderToolbar(root_, UnifiedToolbarHeight()));
        columns_ = std::make_unique<SplitColumns>(OneColumn(root_), &view_);
        columns_->SetHost(host_), columns_->SetWake(wake_);
    }

    //@own: a frame: the menu asked for since the last one, the view laid out and drawn, the menus over it
    bool Layers(Platform::WindowRenderer& renderer, Render::Layer& parent, Size body, double scale, Appearance appearance, std::string* error) {
        const double now = Now();
        const std::filesystem::path font = Asset::SystemFont(resources_);
        if (!Measured(error) || !view_.PrepareLayers(renderer.Context(), font, resources_, error)) return false;
        if (!menusReady_ && !menus_.Prepare(renderer.Context(), font, resources_, error)) return false;
        menusReady_ = true;
        // Its place is its control's in the last layout, before this one makes the leaves again.
        std::optional<Components::MenuRequest> asked = columns_ ? columns_->TakeMenu() : view_.TakeMenu();
        const Components::HostingEnvironment environment = Environment(appearance, scale);
        if (!whole_) view_.Layout(body, environment);
        std::vector<Render::Layer*> order;
        if (std::shared_ptr<const Components::NavigationSplit> split = Components::NavigationSplitOf(view_.List()); split || whole_) {
            if (columns_) columns_->Show(std::move(split));
            else columns_ = std::make_unique<SplitColumns>(std::move(split)), columns_->SetHost(host_), columns_->SetWake(wake_);
            std::optional<std::vector<Render::Layer*>> layers = columns_->Layers(renderer, body, scale, now, environment, font, resources_, options_.overBackdrop, error);
            if (!layers) return false;
            order = std::move(*layers);
        } else {
            if (columns_) columns_->Release(), columns_.reset();
            view_.UpdateLayers(renderer.Layers(), body, scale, now);
            order = {&view_.Root()};
        }
        const ViewPresenter::Frame frame{renderer, body, scale, now, environment, font, resources_, options_.top};
        laid_ = {body, environment};
        if (!presenter_.Update(frame, Presentations(), error)) return false;
        std::ranges::copy(presenter_.Layers(), std::back_inserter(order));
        if (asked) menus_.Show(std::move(*asked), *measure_, {0.0, 0.0, body.width, body.height}, appearance, scale, now);
        menus_.Step(now);
        menus_.Update(renderer.Layers(), body, scale);
        order.push_back(&menus_.Root());
        std::ranges::copy(dragging_.Layers(renderer, body, scale), std::back_inserter(order));
        if (menus_.Open() || dragging_.Holds()) tips_.Abort(now);
        if (!tips_.Update(renderer, body, scale, now, appearance, measure_, font, resources_, error)) return false;
        std::ranges::copy(tips_.Layers(), std::back_inserter(order));
        if (ViewInspector::Enabled()) {
            if (!inspector_.Update(renderer, Trees(), body, scale, now, environment, font, resources_, error)) return false;
            if (inspector_.Shows()) order.push_back(&inspector_.Root());
        }
        Components::ArrangeSublayers(parent, order);
        return true;
    }

    //@own: the tool tips', then the views'
    bool Pointer(const Platform::PointerEvent& event) {
        if (inspector_.Pointer(event)) return true;
        const bool told = Told(event) || inspector_.Shows();
        using Phase = Runtime::PointerPhase;
        const Phase phase = Platform::PhaseOf(event.type);
        if (phase == Phase::Down) return tips_.Abort(Now()), told;
        const bool over = active_ && !menus_.Open() && phase != Phase::Leave && phase != Phase::Cancel;
        const auto help = !over ? std::nullopt : presenter_.TakesPointer(event.position) ? presenter_.Help(event.position) : columns_ ? columns_->Help(event.position) : view_.Input().Help(event.position);
        return tips_.Over(help, event.position, Now()) || told;
    }

    //@own: a drag's within the window, else the views'
    bool Told(const Platform::PointerEvent& event) {
        if (dragging_.Holds()) return dragging_.Pointer(event), true;
        const bool told = Views(event);
        // A press that moved may have taken a view along.
        Point corner{};
        Components::HostingView* const modal = presenter_.ModalView(&corner);
        Point content{};
        Components::HostingView* const popover = presenter_.PopoverView(&content);
        const bool lifted = popover ? dragging_.Take(*popover, content) : modal ? dragging_.Take(*modal, corner) || (columns_ && presenter_.LeavesToolbar() && columns_->Lifted(dragging_)) : columns_ ? columns_->Lifted(dragging_) : dragging_.Take(view_);
        if (lifted) tips_.Abort(Now());
        return lifted || told;
    }

    //@own: a popover's own window had it: the drag it began, or the help of the view there
    void OverPopover(const Platform::PointerEvent& event) {
        using Phase = Runtime::PointerPhase;
        const Phase phase = Platform::PhaseOf(event.type);
        Point corner{};
        Components::HostingView* const view = presenter_.PopoverView(&corner);
        if (!view || phase == Phase::Down || dragging_.Take(*view, corner)) return tips_.Abort(Now());
        const bool over = active_ && phase != Phase::Leave && phase != Phase::Cancel;
        const auto help = over ? view->Input().Help({event.position.x - corner.x, event.position.y - corner.y}) : std::nullopt;
        if (tips_.Over(help, event.position, Now(), true) && wake_) wake_();
    }

    //@own: the elements of what is shown, what is over the rest having the keys
    std::vector<Runtime::AccessibilityNode> Accessibility() {
        constexpr std::uint64_t kMenus = 100, kPresented = 200;
        std::vector<Runtime::AccessibilityNode> tree = columns_ ? columns_->Accessibility() : view_.Accessibility(1);
        if (std::vector<Runtime::AccessibilityNode> menus = menus_.Accessibility(kMenus, Now()); !menus.empty()) {
            Runtime::Unfocus(tree);
            std::ranges::move(menus, std::back_inserter(tree));
        }
        presenter_.Accessibility(tree, kPresented);
        return tree;
    }
    //@own: an action of one of them
    void Act(const std::function<void()>& run) {
        tips_.Abort(Now());
        if (columns_) columns_->Act(run);
        else run();
        presenter_.Acted();
    }

    //@own: a drag over the views, of this window or from another
    Runtime::DropOperation Drop(Runtime::DropPhase phase, Point point, const Runtime::Transfer& transfer) {
        Point corner{};
        Components::HostingView* const modal = presenter_.ModalView(&corner);
        if (!modal && presenter_.TakesPointer(point)) return Runtime::DropOperation::None;
        const Runtime::DropOperation taken = DropOn(modal, corner, phase, point, transfer);
        // A drag that is told of its end has a use for being let go anywhere in the window.
        return taken == Runtime::DropOperation::None && transfer.ended && phase != Runtime::DropPhase::Leave ? Runtime::DropOperation::Move : taken;
    }
    //@own: the views under it, a sheet's when one is open
    Runtime::DropOperation DropOn(Components::HostingView* modal, Point corner, Runtime::DropPhase phase, Point point, const Runtime::Transfer& transfer) {
        if (modal && columns_ && presenter_.LeavesToolbar()) {
            const bool over = presenter_.LeavesToolbar(point, UnifiedToolbarHeight());
            const Runtime::DropOperation bar = columns_->DropOnToolbar(over ? phase : Runtime::DropPhase::Leave, point, transfer);
            if (over) return modal->Input().Drop(Runtime::DropPhase::Leave, {}, transfer), bar;
        }
        if (modal) return modal->Input().Drop(phase, {point.x - corner.x, point.y - corner.y}, transfer);
        return columns_ ? columns_->Drop(phase, point, transfer) : view_.Input().Drop(phase, point, transfer);
    }

    //@own: an open menu's, else the view's
    bool Views(const Platform::PointerEvent& event) {
        const Runtime::PointerPhase phase = Platform::PhaseOf(event.type);
        if (columns_ && presenter_.LeavesToolbar() && !Platform::OtherButton(event)) {
            if (columns_->ToolbarHeld() || presenter_.LeavesToolbar(event.position, UnifiedToolbarHeight())) return columns_->ToolbarPointer(event), true;
        }
        if (presenter_.Pointer(event)) return true;
        if (!menus_.Open()) {
            if (!Platform::OtherButton(event)) return columns_ ? columns_->Pointer(event) : view_.OnPointer(phase, event.position, event.clicks, event.modifiers, Now());
            // The menu it asks for is shown in the next frame.
            if (event.button != 1 || phase != Runtime::PointerPhase::Down) return false;
            return columns_ ? columns_->SecondaryPress(event.position) : view_.OnSecondaryPress(event.position);
        }
        menus_.OnPointer(phase, event.position, Now());
        return true;
    }

    //@own: an open menu's, else the view's
    bool Key(Runtime::Key key, Runtime::KeyPhase phase, Runtime::KeyModifiers modifiers) {
        if (inspector_.Key(key, phase, modifiers)) return true;
        tips_.Abort(Now());
        if (dragging_.Holds()) {
            if (key == Runtime::Key::Escape && phase == Runtime::KeyPhase::Down) dragging_.Cancel();
            return true;
        }
        if (presenter_.TakesKeys()) return presenter_.Key(key, phase, modifiers), true;
        if (!menus_.Open()) {
            const auto own = [&] { return options_.key && !(columns_ ? columns_->Types() : view_.Input().FocusTakesText()) && options_.key(key, phase, modifiers); };
            if (modifiers.control && own()) return true;
            return (columns_ ? columns_->Key(key, phase, modifiers) : view_.OnKey(key, phase, modifiers)) || (!modifiers.control && own());
        }
        menus_.OnKey(key, phase, Now());
        return true;
    }

    //@own: an open menu's, else the view's
    void Scroll(const Platform::ScrollEvent& event) {
        if (presenter_.Scroll(event)) return;
        if (menus_.Open()) menus_.OnWheel(event.position, event.lines, Now());
        else if (columns_) columns_->Scroll(event, Now());
        else view_.OnScroll(event, Now());
    }

    //@own: what an open menu or a sheet leaves to it
    Runtime::TouchTarget Touched(Point point) {
        if (const std::optional<Runtime::TouchTarget> over = presenter_.Touched(point)) return *over;
        if (menus_.Open()) return {};
        return columns_ ? columns_->Touched(point) : view_.Touched(point);
    }
    void Transform(const Runtime::TransformEvent& event) {
        if (presenter_.Transform(event) || menus_.Open()) return;
        if (columns_) columns_->Transform(event, Now());
        else view_.OnTransform(event, Now());
    }

    void Text(const std::string& utf8) {
        if (presenter_.TakesKeys()) return presenter_.Text(utf8);
        if (menus_.Open()) return;
        if (columns_) columns_->Text(utf8);
        else view_.Input().Text(utf8);
    }
    void Compose(const std::string& utf8, std::size_t caret) {
        if (presenter_.TakesKeys()) presenter_.Compose(utf8, caret);
        else if (columns_) columns_->Compose(utf8, caret);
        else view_.Input().Composition(utf8, caret);
        if (wake_) wake_();
    }
    std::optional<Rect> Caret() const {
        if (presenter_.TakesKeys()) return presenter_.Caret();
        if (menus_.Open()) return std::nullopt;
        return columns_ ? columns_->Caret() : view_.Input().Caret();
    }
    void SetWake(std::function<void()> wake) {
        wake_ = std::move(wake);
        view_.SetWake(wake_);
        presenter_.SetWake(wake_), dragging_.SetWake(wake_);
        if (columns_) columns_->SetWake(wake_);
    }
    void SetHost(Platform::WindowHost* host) {
        host_ = host;
        presenter_.SetHost(host), tips_.SetHost(host), dragging_.SetHost(host);
        if (columns_) columns_->SetHost(host);
    }
    void SetActive(bool active) {
        active_ = active;
        if (!active) tips_.Abort(Now());
    }
    // A sheet or an alert is over the window.
    bool Blocked() const { return presenter_.Modal(); }
    // A split view's own tree draws nothing: it asks for a frame when it is to be described again.
    bool Moving() const { return view_.NeedsFrame() || menus_.NeedsFrame() || presenter_.Moving() || (columns_ && columns_->Moving()); }
    std::optional<double> Wake() const {
        const std::optional<double> view = columns_ ? columns_->Wake() : view_.NextBlink(), presented = presenter_.Wake();
        std::optional<double> next = tips_.Wake(Now());
        for (const std::optional<double>& one : {view, presented})
            if (one && (!next || *one < *next)) next = one;
        return next;
    }
    bool OverText(Point point) const { return presenter_.TakesPointer(point) ? presenter_.OverText(point) : !menus_.Open() && (columns_ ? columns_->OverText(point) : view_.Input().OverText(point)); }
    std::optional<Platform::ColumnResize> ResizeAt(Point point) const {
        if (presenter_.TakesPointer(point)) return (presenter_.Resizes(point));
        if (menus_.Open()) return std::nullopt;
        return columns_ ? columns_->ResizeAt(point) : (view_.Input().Resizes(point));
    }
    bool TakesPointer(Point point) const { return menus_.Open() || (columns_ && presenter_.LeavesToolbar(point, UnifiedToolbarHeight()) ? columns_->TakesPointer(point) : presenter_.TakesPointer(point) ? presenter_.Covers(point) : columns_ ? columns_->TakesPointer(point) : view_.Input().Takes(point)); }

    //@own: what was made on the renderer's context, given back
    void Release() {
        view_.ReleaseLayers();
        if (columns_) columns_->Release();
        menus_.Release();
        presenter_.Release(), tips_.Release(), dragging_.Release(), inspector_.Release();
        menusReady_ = false;
    }

private:
    //@own: what the window shows, a sheet over the rest. A popover's own window is not looked at
    std::vector<ViewInspector::Tree> Trees() {
        std::vector<ViewInspector::Tree> trees = columns_ ? columns_->Trees() : std::vector<ViewInspector::Tree>{{&view_}};
        Point corner{};
        if (Components::HostingView* const modal = presenter_.ModalView(&corner)) trees.push_back({modal, corner});
        return trees;
    }
    //@own: of the view, or of a split view's columns
    std::vector<Components::PresentationAt> Presentations() { return columns_ ? columns_->Presentations() : Components::PresentationsOf(view_.List(), view_.Origin()); }

    //@own: the views whose states were written laid out again as in the last frame, and what they present
    std::optional<std::vector<Components::PresentationAt>> Describe() {
        if (!laid_) return std::nullopt;
        bool any = !whole_ && view_.Stale();
        if (any) {
            view_.Layout(laid_->first, laid_->second);
            if (std::shared_ptr<const Components::NavigationSplit> split = columns_ ? Components::NavigationSplitOf(view_.List()) : nullptr) columns_->Show(std::move(split));
        }
        if (columns_ && columns_->Describe(laid_->first, laid_->second)) any = true;
        return any ? std::optional(Presentations()) : std::nullopt;
    }

    //@own: the font read once
    bool Measured(std::string* error) {
        if (!measure_) measure_ = Components::MakeSystemLabelMeasure(Asset::SystemFont(resources_), error, resources_);
        return measure_ != nullptr;
    }
    Components::HostingEnvironment Environment(Appearance appearance, double scale) const {
        Components::HostingEnvironment environment;
        environment.appearance = appearance, environment.appearsActive = active_, environment.displayScale = scale;
        environment.measure = measure_, environment.clipboard = SystemClipboard(), environment.accent = options_.accent;
        environment.openWindow = options_.openWindow, environment.dismiss = options_.dismiss;
        environment.fullKeyboardAccess = options_.fullKeyboardAccess, environment.reduceMotion = SystemReduceMotion();
        return environment;
    }

    std::filesystem::path resources_;
    ViewOptions options_;
    Runtime::Element root_;
    bool whole_ = false;   // the view goes under the unified toolbar as one column
    mutable Components::HostingView view_;
    std::unique_ptr<SplitColumns> columns_;   // the root is a split view
    Components::MenuOverlay menus_;
    ViewPresenter presenter_;   // what the views present over the window
    ToolTips tips_;
    ViewInspector inspector_;
    Dragging dragging_{[this](Runtime::DropPhase phase, Point point, const Runtime::Transfer& transfer) { return Drop(phase, point, transfer); }};
    std::shared_ptr<const Components::LabelMeasure> measure_;
    Platform::WindowHost* host_ = nullptr;
    std::function<void()> wake_;
    std::optional<std::pair<Size, Components::HostingEnvironment>> laid_;   // the last frame's
    bool active_ = true, menusReady_ = false;
};

//@own: a window's callbacks over the surface
WindowContent ContentOf(const std::shared_ptr<ViewSurface>& surface) {
    WindowContent content;
    content.layers = [surface](Platform::WindowRenderer& renderer, Render::Layer& parent, Size body, double scale, Appearance appearance, std::string* error) {
        return surface->Layers(renderer, parent, body, scale, appearance, error);
    };
    content.active = [surface](bool active) { surface->SetActive(active); };
    content.moving = [surface] { return surface->Moving(); };
    content.wake = [surface] { return surface->Wake(); };
    content.pointer = [surface](const Platform::PointerEvent& event) { return surface->Pointer(event); };
    content.key = [surface](Runtime::Key key, Runtime::KeyPhase phase, Runtime::KeyModifiers modifiers) { return surface->Key(key, phase, modifiers); };
    content.text = [surface](const std::string& utf8) { surface->Text(utf8); };
    content.composition = [surface](const std::string& utf8, std::size_t caret) { surface->Compose(utf8, caret); };
    content.caret = [surface] { return surface->Caret(); };
    content.scroll = [surface](const Platform::ScrollEvent& event) { surface->Scroll(event); };
    content.touch = [surface](Point point) { return surface->Touched(point); };
    content.transform = [surface](const Runtime::TransformEvent& event) { surface->Transform(event); };
    content.overText = [surface](Point point) { return surface->OverText(point); };
    content.columnResize = [surface](Point point) { return surface->ResizeAt(point); };
    content.takesPointer = [surface](Point point) { return surface->TakesPointer(point); };
    content.transfer = [surface](Platform::DropPhase phase, Point point, const Runtime::Transfer& transfer) { return surface->Drop(phase, point, transfer); };
    content.accessibility = [surface] { return surface->Accessibility(); };
    content.acts = [surface](const std::function<void()>& run) { surface->Act(run); };
    content.closes = [surface] { return !surface->Blocked(); };
    content.wakes = [surface](std::function<void()> request) { surface->SetWake(std::move(request)); };
    content.hosted = [surface](Platform::WindowHost* host) { surface->SetHost(host); };
    content.released = [surface] { surface->Release(); };
    content.titleBar = surface->TitleBar();
    return content;
}

} // namespace

//@own: a window's callbacks over the view
WindowContent ViewContent(std::filesystem::path resources, Runtime::Element root, ViewOptions view) {
    return ContentOf(std::make_shared<ViewSurface>(std::move(resources), std::move(root), view));
}

//@own: the view's surface, the window's toolbar its own when it is a split view
std::optional<WindowContent> PrepareView(const std::filesystem::path& resources, Runtime::Element root, ViewOptions view, WindowOptions& window, std::string* error) {
    window.pictureContent = view.overPicture;
    view.overBackdrop = window.backdrop != nullptr;
    view.top = Window::TitleBarHeightOf(window.toolbar);
    const auto surface = std::make_shared<ViewSurface>(resources, std::move(root), view);
    std::string why;
    // A split view or a stack brings the unified toolbar, which places the window's buttons; the program's own choice stands.
    if (surface->BringsToolbar(window.body, &window.title, &why) && !window.toolbar.shown) window.toolbar = UnifiedToolbar(), surface->TakeWhole();
    if (why.empty()) return ContentOf(surface);
    if (error != nullptr) *error = std::move(why);
    return std::nullopt;
}

//@own: a program of one scene
int RunView(int argc, char** argv, WindowOptions options, Runtime::Element root, ViewOptions view) {
    const std::string program = !options.program.empty() ? options.program : options.title;
    std::vector<Scene> scenes(1);
    scenes[0].id = "main", scenes[0].window = std::move(options), scenes[0].view = std::move(view);
    scenes[0].content = [root = std::move(root)] { return root; };
    return RunApp(argc, argv, {.program = program}, std::move(scenes));
}

} // namespace Glassier::App
