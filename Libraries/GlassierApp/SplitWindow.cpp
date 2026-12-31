#include <GlassierApp/SplitWindow.h>

#include <Glassier/Components/GlassLayers.h>
#include <Glassier/Components/LayerParts.h>
#include <Glassier/Components/TitlebarAccessory.h>
#include <Glassier/Material/RegularRecipe.h>
#include <Glassier/Material/RoundedCorners.h>
#include <Glassier/Window/ToolbarLayout.h>

#include <algorithm>
#include <utility>

namespace Glassier::App {

//@own: the toolbar's height as the columns' top
double UnifiedToolbarHeight() { return Window::UnifiedToolbarMetrics()[5]; }

namespace {

//@own: a bar under the toolbar asks for the hard pocket, or for the soft one
Components::ScrollPocketStyle PocketStyle(double bars, bool soft) {
    return bars <= 0.0 ? Components::ScrollPocketStyle::Automatic : soft ? Components::ScrollPocketStyle::Soft : Components::ScrollPocketStyle::Hard;
}

} // namespace

// A window that sets no windowToolbarStyle: automatic resolves to unified (3) under Solarium for the SDK 26 program, and the title is inline
// (the detail column's navigationTitle; the sidebar's removal is dropped by NavigationPaneModifier, Settings note section 38). The display mode
// SwiftUI gives the toolbar is not read; the default is kept, and display mode 1 would put the lights on the same place
// (Notes\AppKit\TrafficLights.md: inset 19 and offset +2 give y 19 as the centred 52 does).
//@own: the readings above as the traffic lights take them
Window::TitlebarToolbar UnifiedToolbar() {
    Window::TitlebarToolbar toolbar;
    toolbar.shown = true, toolbar.effectiveStyle = 3, toolbar.titleHiddenOrInline = true, toolbar.height = UnifiedToolbarHeight();
    return toolbar;
}

//@own: the sidebar, if there is one that can collapse
void SplitWindow::ToggleSidebar() {
    const std::optional<std::size_t> sidebar = columns_.Find(Components::SplitBehavior::Sidebar);
    if (sidebar && columns_.CanCollapse(*sidebar)) Toggle(*sidebar);
}

//@own: a column shown or hidden, the window made wider for it where it has to be
void SplitWindow::Toggle(std::size_t column) {
    std::optional<Components::SplitScreen> screen;
    if (host_ != nullptr) {
        const Rect area = host_->PopupArea();
        screen = Components::SplitScreen{area.x, area.x + area.width};
    }
    if (const std::optional<Components::SplitGrowth> growth = columns_.Toggle(column, screen, direction_)) host_->GrowBody(growth->width, growth->keepsRight);
}

//@own: see the header
std::size_t SplitWindow::ColumnAt(double at) const {
    const double x = Across(at);
    for (std::size_t i = 0; i + 1 < columns_.Count(); ++i)
        if (const Rect frame = columns_.Frame(i, 0.0); frame.width > 0.0 && x < frame.x + frame.width) return i;
    std::size_t last = columns_.Count() - 1;
    while (last > 0 && columns_.Frame(last, 0.0).width <= 0.0) --last;
    return last;
}

// A pointer that leaves the window is told so too when the full-screen title bar goes up under it, and is back at once: it counts by the next
// frame alone.
//@own: see the header
bool SplitWindow::PointAtEdge(const Platform::PointerEvent& event) {
    if (host_ == nullptr) return false;
    columns_.SetFullScreen(host_->IsFullScreen());
    pointerLeft_ = event.type == Platform::PointerEvent::Type::Leave;
    if (!pointerLeft_) columns_.PointAt(event.position.x, direction_);
    return columns_.Moving() || (pointerLeft_ && columns_.Transient());
}

//@own: see the header
bool SplitWindow::Typed(Runtime::KeyModifiers modifiers) {
    if (!columns_.Transient() || modifiers.control) return false;
    columns_.Typed();
    return true;
}

// A press on the divider is the split view's until it is let go of; a double click sends it to the column's preferred width.
//@own: the host's events to the model, which has the readings
bool SplitWindow::PointDivider(const Platform::PointerEvent& event) {
    using Type = Platform::PointerEvent::Type;
    if (dragged_) {
        if (event.type == Type::Move) columns_.DragTo(Across(event.position.x));
        else if (event.type == Type::Up || event.type == Type::Cancel) columns_.EndDrag(), dragged_.reset();
        return true;
    }
    if (event.type != Type::Down || !ResizeAt(event.position)) return false;
    const std::size_t divider = *columns_.DividerAt(Across(event.position.x));
    if (event.clicks == 2) return columns_.DoubleClick(divider), true;
    dragged_ = divider;
    columns_.BeginDrag(divider, Across(event.position.x));
    return true;
}

//@own: the divider under a point, below the toolbar; none in full screen, where the sidebar has none
std::optional<Platform::ColumnResize> SplitWindow::ResizeAt(Point point) const {
    const std::optional<std::size_t> divider = dragged_ ? dragged_ : FullScreen() || point.y < UnifiedToolbarHeight() ? std::nullopt : columns_.DividerAt(Across(point.x));
    if (!divider) return std::nullopt;
    const bool mirrored = direction_ == Runtime::LayoutDirection::RightToLeft;
    switch (columns_.CursorOf(*divider)) {
    case Components::SplitCursor::OnlyLeft: return mirrored ? Platform::ColumnResize::OnlyRight : Platform::ColumnResize::OnlyLeft;
    case Components::SplitCursor::OnlyRight: return mirrored ? Platform::ColumnResize::OnlyLeft : Platform::ColumnResize::OnlyRight;
    default: return Platform::ColumnResize::Both;
    }
}

//@own: see the header
void SplitWindow::Step(double width, double now) {
    columns_.SetFullScreen(FullScreen());
    columns_.SetWidth(width), width_ = width;
    if (std::exchange(pointerLeft_, false)) columns_.PointAt(std::nullopt);
    if (columns_.Moving()) columns_.Advance(advanced_ ? now - *advanced_ : 0.0);
    advanced_ = columns_.Moving() ? std::optional(now) : std::nullopt;
}

// mac-materials kind 7 under Solarium: ContentAreaFill, white in light and 0.1176 grey in dark (its chameleon layer at 0.10 in dark is not
// drawn, as in the title bar's material).
//@own: the fill by the appearance
Color SplitWindow::ContentBackground(Appearance appearance) {
    const float grey = appearance == Appearance::Dark ? 0.1176f : 1.0f;
    return {grey, grey, grey, 1.0f};
}

//@own: a divider's line at its place
Render::Layer& SplitWindow::Line(Render::Layer& layer, const Rect& frame, Appearance appearance) {
    const Color color = Components::SplitGlassDividerColor(appearance);
    Components::SetLayerFrame(layer, frame);
    Components::SetLayerFill(layer, {color.r, color.g, color.b, 1.0f}, color.a, 0.0);
    return layer;
}

// An abutted sidebar's glass (NSGlassEffectView variant 18, the SidebarRecipe) or an inspector's (19), its corners 0 (wrapView, section 19), over
// what the window holds under it. The column keeps its width while it opens and collapses; nothing of it is drawn once it is gone.
//@own: the layers in their order
void SplitWindow::AddGlass(std::vector<Render::Layer*>& order, Platform::WindowRenderer& renderer, std::size_t column, const Column& content, Size body, double scale, Appearance appearance, double now) {
    if (columns_.Frame(column, 0.0).width <= 0.0) return;
    const Rect frame = ContentFrame(column, body.height);
    const bool sidebar = columns_.Behavior(column) == Components::SplitBehavior::Sidebar;
    Glass& own = glass_[column];
    Components::GlassShape shape;
    shape.configuration.Variant = sidebar ? Material::Recipe::GlassVariant::Sidebar : Material::Recipe::GlassVariant::Inspector;
    shape.configuration.Appearance = appearance == Appearance::Dark ? Material::Recipe::GlassAppearance::Dark : Material::Recipe::GlassAppearance::Light;
    shape.configuration.Width = frame.width, shape.configuration.Height = body.height;
    Material::SdfEffect::FixedRoundedRect rounded;
    rounded.width = frame.width, rounded.height = body.height;
    rounded.cornerWidth = 0.0, rounded.cornerHeight = 0.0;
    rounded.kind = 0, rounded.style = 1;
    const auto corners = Material::SdfEffect::CopyRenderLayerCorners(Material::SdfEffect::SetRoundedCorners(rounded));
    shape.configuration.CornerRadius = corners.cornerRadius, shape.configuration.CornerCurve = corners.cornerCurve;
    shape.scale = scale;
    const Components::ControlGlass glass{shape, std::nullopt, {}};
    own.layers.Update(renderer.Layers(), {}, std::span(&glass, 1), body, scale);
    Components::SetLayerFrame(own.layers.Root(), {frame.x, 0.0, body.width, body.height});
    // The list's edge effect, under the window's buttons and over no background of its own: what is behind the list comes back over it. That the
    // inspector's is the sidebar's, without the buttons, is an inference.
    if (!own.pocket) own.pocket = std::make_unique<Components::ScrollPocket>(renderer.Context());
    own.pocket->SetShown(std::ranges::any_of(content.scrolls, &Scrolled::away), true);
    own.pocket->Advance(now);
    double bars = 0.0;
    bool soft = true;
    for (const Scrolled& scroll : content.scrolls)
        if (scroll.bars > 0.0) bars = std::max(bars, scroll.bars), soft = soft && scroll.soft;
    own.pocket->Update({frame.x, 0.0, frame.width, std::max(UnifiedToolbarHeight(), bars)}, {.style = PocketStyle(bars, soft), .elements = {.controls = !sidebar, .widgets = sidebar, .sticky = !sidebar}}, appearance, scale);
    order.insert(order.end(), {&own.layers.Root(), &own.pocket->Capture()});
    order.insert(order.end(), content.layers.begin(), content.layers.end());
    if (!content.edge) order.push_back(&own.pocket->Root());
}

//@own: the column's pocket where a bar of the view's lies over what scrolls
Render::Layer* SplitWindow::EdgeEffect(std::size_t column, const Components::HostingView& view, double height) {
    const auto glass = glass_.find(column);
    if (glass == glass_.end() || !glass->second.pocket) return nullptr;
    return Components::TitlebarAccessoryEdge(view.List(), view.Origin(), ContentFrame(column, height)).edge > 0.0 ? &glass->second.pocket->Root() : nullptr;
}

// Under the columns the theme frame's backdrop view over the whole window (material 18, Material.contentBackground under Solarium), one opaque
// fill, white in light and 30/255 in dark; its chameleon (0.05 in dark, its tint unread) is not drawn. It is a layer of its own drawn into the
// window's surface before the glass, which captures it as what lies behind.
//@own: the layers in their order
std::vector<Render::Layer*> SplitWindow::Update(Platform::WindowRenderer& renderer, const Contents& contents, Size body, double scale, Appearance appearance, double now) {
    const std::size_t count = std::min(columns_.Count(), contents.columns.size());
    const auto isGlass = [&](std::size_t i) { return columns_.Behavior(i) == Components::SplitBehavior::Sidebar || columns_.Behavior(i) == Components::SplitBehavior::Inspector; };
    std::vector<Render::Layer*> order, lines;
    const bool colour = contents.ground == Ground::Content || contents.ground == Ground::Window;
    if (colour) {
        const float level = appearance == Appearance::Dark ? 30.0f / 255.0f : 1.0f;
        // Set only where it differs: a layer told its own colour again is damage, and the glass over it is captured and drawn again.
        Components::SetLayerFill(backdrop_, Color{level, level, level, 1.0f}, 1.0, 0.0);
        Components::SetLayerFrame(backdrop_, {0.0, 0.0, body.width, body.height});
        order.push_back(&backdrop_);
    }
    const Color ground = contents.ground == Ground::Window ? Window::WindowBackground(appearance) : ContentBackground(appearance);
    std::vector<Scrolled> scrolls;
    // What the backdrop's pockets bring back over the content is captured under it.
    if (contents.ground == Ground::Backdrop)
        for (const auto& pocket : pockets_) order.push_back(&pocket->Capture());
    for (std::size_t i = 0; i < count; ++i) {
        if (isGlass(i)) continue;
        if (contents.ground == Ground::Content) {
            Render::Layer& fill = plain_[i].fill;
            Components::SetLayerFill(fill, ground, 1.0, 0.0);
            Components::SetLayerFrame(fill, Frame(i, body.height));
            order.push_back(&fill);
        }
        order.insert(order.end(), contents.columns[i].layers.begin(), contents.columns[i].layers.end());
        scrolls.insert(scrolls.end(), contents.columns[i].scrolls.begin(), contents.columns[i].scrolls.end());
        if (i + 1 == columns_.Count()) continue;
        if (const std::optional<Rect> line = columns_.ThinDivider(i, body.height, direction_)) lines.push_back(&Line(plain_[i].divider, *line, appearance));
    }
    // What scrolls under the toolbar, softened while it is away from its top.
    if (contents.ground != Ground::Stage) {
        pockets_.resize(std::min(pockets_.size(), scrolls.size()));
        for (std::size_t i = 0; i < scrolls.size(); ++i) {
            if (i == pockets_.size()) pockets_.push_back(std::make_unique<Components::ScrollPocket>(renderer.Context()));
            const Scrolled& scroll = scrolls[i];
            pockets_[i]->SetShown(scroll.away, true);
            pockets_[i]->Advance(now);
            pockets_[i]->Update({scroll.x, 0.0, scroll.width, std::max(UnifiedToolbarHeight(), scroll.bars)}, {.style = PocketStyle(scroll.bars, scroll.soft), .elements = {.controls = true, .title = true, .sticky = true}, .background = colour ? std::optional(ground) : std::nullopt}, appearance, scale);
            order.push_back(&pockets_[i]->Root());
        }
    }
    // The glass is over the columns beside it, which go on under it.
    for (std::size_t i = 0; i < count; ++i) {
        if (!isGlass(i)) continue;
        AddGlass(order, renderer, i, contents.columns[i], body, scale, appearance, now);
        if (columns_.Frame(i, 0.0).width <= 0.0) continue;
        // The sidebar's line is over its own edge; the inspector's over the column before it.
        const bool sidebar = columns_.Behavior(i) == Components::SplitBehavior::Sidebar;
        if (sidebar ? i + 1 == columns_.Count() : i == 0) continue;
        if (const std::optional<Rect> line = columns_.GlassDivider(sidebar ? i : i - 1, body.height, direction_)) (sidebar ? order : lines).push_back(&Line(glass_[i].divider, *line, appearance));
    }
    order.insert(order.end(), lines.begin(), lines.end());
    order.push_back(contents.toolbar);
    return order;
}

//@own: a column, or an edge effect
bool SplitWindow::Moving() const {
    return columns_.Moving() || std::ranges::any_of(glass_, [](const auto& column) { return column.second.pocket && column.second.pocket->Moving(); }) ||
           std::ranges::any_of(pockets_, [](const auto& pocket) { return pocket->Moving(); });
}

//@own: what was made on the renderer's context, given back
void SplitWindow::Release() {
    pockets_.clear();
    for (auto& [column, glass] : glass_) glass.pocket.reset(), glass.layers.Release();
}

} // namespace Glassier::App
