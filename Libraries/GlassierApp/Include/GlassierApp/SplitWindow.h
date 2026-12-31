#pragma once

#include <Glassier/Components/ControlParts.h>
#include <Glassier/Components/HostingView.h>
#include <Glassier/Components/ScrollPocket.h>
#include <Glassier/Components/SplitView.h>
#include <Glassier/Window/WindowHost.h>
#include <Glassier/Window/WindowRenderer.h>
#include <Glassier/Render/Layer.h>
#include <Glassier/Types.h>
#include <Glassier/Window/Metrics.h>

#include <map>
#include <memory>
#include <optional>
#include <span>
#include <vector>

// What a window of columns has besides their contents: the columns' widths and motions, the sidebar's and the inspector's glass, the dividers, the
// scroll edge effects under the toolbar and the order of it all (Notes\AppKit\SplitView26B131.md, Settings\SettingsWindow26B131.md). The
// contents are their owner's: SettingsSurface's panes, or the columns of a view's NavigationSplitView (ViewWindow.h).
namespace Glassier::App {

// The window's toolbar as the traffic lights see it: shown, effective style 3 (unified, 52 high), the title inline in it.
Window::TitlebarToolbar UnifiedToolbar();
double UnifiedToolbarHeight();

class SplitWindow {
public:
    explicit SplitWindow(std::vector<Components::SplitColumn> columns) : columns_(std::move(columns)) {}

    Components::SplitViewModel& Columns() { return columns_; }
    const Components::SplitViewModel& Columns() const { return columns_; }
    void SetColumns(std::vector<Components::SplitColumn> columns) { columns_ = Components::SplitViewModel(std::move(columns)); }
    // The columns from right to left; what is told in points across the window is then so too.
    void SetDirection(Runtime::LayoutDirection direction) { direction_ = direction; }
    // The column's place in the window, and its content's.
    Rect Frame(std::size_t column, double height) const { return columns_.Frame(column, height, direction_); }
    Rect ContentFrame(std::size_t column, double height) const { return columns_.ContentFrame(column, height, direction_); }
    // The window it is in, for a sidebar that needs a wider one and for full screen; null as it goes.
    void SetHost(Platform::WindowHost* host) { host_ = host; }
    bool FullScreen() const { return host_ != nullptr && host_->IsFullScreen(); }

    // toggleSidebar:, the window made wider for it where it has to be.
    void ToggleSidebar();
    // The same of any column that can collapse.
    void Toggle(std::size_t column);
    // The pointer to the reveal at the screen's edge in full screen; whether a frame is wanted.
    bool PointAtEdge(const Platform::PointerEvent& event);
    // A key typed elsewhere than in the sidebar, for one that came out at the edge; whether it goes.
    bool Typed(Runtime::KeyModifiers modifiers);
    // The divider: true for an event that is its own.
    bool PointDivider(const Platform::PointerEvent& event);
    std::optional<Platform::ColumnResize> ResizeAt(Point point) const;

    // A frame's start: the columns in a window this wide at `now`.
    void Step(double width, double now);
    // How far the sidebar reaches from the edge it is at, 0 once it is hidden or without one.
    double SidebarEdge() const {
        const std::optional<std::size_t> sidebar = columns_.Find(Components::SplitBehavior::Sidebar);
        return sidebar ? columns_.Frame(*sidebar, 0.0).width : 0.0;
    }
    // The column at an x; the last one past them all.
    std::size_t ColumnAt(double x) const;

    // A scroll view that goes under the toolbar: its place across the window, whether it is away from its top, and how far down the bars under
    // the toolbar reach over it (0 for none), softly or not.
    struct Scrolled {
        double x = 0.0, width = 0.0;
        bool away = false;
        double bars = 0.0;
        bool soft = false;
    };
    struct Column {
        std::vector<Render::Layer*> layers;   // from the back
        std::vector<Scrolled> scrolls;
        bool edge = false;   // its own layers have the column's EdgeEffect
    };
    // The edge effect of a column of glass, for a view whose bar under the toolbar goes over it (HostingView::SetEdgeEffect); none before the first
    // Update, or without a bar.
    Render::Layer* EdgeEffect(std::size_t column, const Components::HostingView& view, double height);
    // What the columns stand on: the content's fill; the window's own background, for a window of one column; what its stage shows; a program's
    // backdrop, whose content is softened under the toolbar as over a fill.
    enum class Ground { Content, Window, Stage, Backdrop };
    struct Contents {
        std::vector<Column> columns;   // one for each of the model's
        Render::Layer* toolbar = nullptr;
        Ground ground = Ground::Content;
    };
    // The window's layers from the back, but what its owner puts over them all.
    std::vector<Render::Layer*> Update(Platform::WindowRenderer& renderer, const Contents& contents, Size body, double scale, Appearance appearance, double now);
    // The detail's background, its scroll views' too.
    static Color ContentBackground(Appearance appearance);
    bool Moving() const;
    void Release();

private:
    // A sidebar's or an inspector's.
    struct Glass {
        Components::ControlLayers layers;
        std::unique_ptr<Components::ScrollPocket> pocket;
        Render::Layer divider;   // the line between the columns, over the edge of the one before it
    };
    // Another column's.
    struct Plain {
        Render::Layer fill, divider;   // its background, and the line after it
    };
    void AddGlass(std::vector<Render::Layer*>& order, Platform::WindowRenderer& renderer, std::size_t column, const Column& content, Size body, double scale, Appearance appearance, double now);
    Render::Layer& Line(Render::Layer& layer, const Rect& frame, Appearance appearance);
    // An x of the window's as the columns have it, from the leading edge.
    double Across(double x) const { return direction_ == Runtime::LayoutDirection::RightToLeft ? width_ - x : x; }
    Components::SplitViewModel columns_;
    Runtime::LayoutDirection direction_ = Runtime::LayoutDirection::LeftToRight;
    double width_ = 0.0;
    Platform::WindowHost* host_ = nullptr;
    std::optional<double> advanced_;      // when the columns were last moved on
    bool pointerLeft_ = false;            // the pointer left the window, unless it is back by the next frame
    std::optional<std::size_t> dragged_;  // the divider held
    Render::Layer backdrop_;              // the theme frame's backdrop view, a layer of the window's own under the columns' glass
    std::map<std::size_t, Glass> glass_;
    std::map<std::size_t, Plain> plain_;
    std::vector<std::unique_ptr<Components::ScrollPocket>> pockets_;
};

} // namespace Glassier::App
