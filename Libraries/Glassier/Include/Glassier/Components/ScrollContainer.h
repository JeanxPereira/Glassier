#pragma once

#include <Glassier/Components/ControlParts.h>
#include <Glassier/Components/ScrollIndicator.h>
#include <Glassier/Runtime/ScrollPhysics.h>
#include <Glassier/Runtime/Input.h>
#include <Glassier/Runtime/View.h>
#include <Glassier/Types.h>

#include <array>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <utility>
#include <vector>

// A ScrollView that scrolls: SwiftUI's ScrollView over NSScrollView on the Mac. The tree lays the content out (Runtime::ScrollView) and the
// container holds its position, its stretch and momentum (ScrollPhysics.h) and its overlay knob (ScrollIndicator.h); the host hands it the
// wheel, moves it on its clock and draws the knob. The safe area around it is added to its margins, as NSScrollView's automatic content insets
// are its safe area (ScrollPocket26B131.md, section 6): the content starts below a toolbar and goes under it.
//
// Each axis has its physics and its knob. A view that scrolls one way only leaves the other's events to the scroll view around it. One that
// scrolls both ways holds a touchpad's gesture to the axis it mostly goes along (HorizontalScroll26B131.md); a wheel moves each on its own.
//
// What the modifiers around it say (Element::ScrollTargetBehavior, ScrollIndicators, ScrollDisabled, ScrollBounceBehavior, ContentMargins, ScrollPosition,
// OnScrollGeometryChange, OnScrollPhaseChange) is taken by the container; the last four by the nearest one only.
//
// Open seams: ScrollerUnderToolbar (where the knob's track begins under a toolbar; here below it).
namespace Glassier::Components {

using Runtime::Axis;

// What the scroll views in a view are told by scrollTargetBehavior and its like.
struct ScrollSettings {
    Runtime::ScrollTargetBehavior behavior;
    Runtime::ScrollIndicatorVisibility indicatorsAcross = {}, indicatorsDown = {};
    Runtime::ScrollBounceBehavior bounceAcross = {}, bounceDown = {};
    bool disabled = false;
    bool operator==(const ScrollSettings&) const = default;
};
struct ScrollSettingsKey {
    using Value = ScrollSettings;
    static Value DefaultValue() { return {}; }
};
// Told of a scroll view at each frame it may have moved in.
class ScrollModel;
class ScrollObserver {
public:
    virtual ~ScrollObserver() = default;
    // Before it: the scroll view itself, for one that holds it somewhere.
    virtual void Scrolls(ScrollModel&) {}
    virtual void Tell(const Runtime::ScrollGeometry& geometry, Runtime::ScrollMotion motion) = 0;
};
// What the nearest scroll view is told.
struct NearestScroll {
    Runtime::EdgeInsets content, indicators;   // contentMargins
    bool ownIndicators = false;
    std::shared_ptr<const Runtime::Binding<std::optional<std::string>>> position;
    std::optional<Runtime::UnitPoint> anchor;
    std::vector<std::shared_ptr<ScrollObserver>> observers;
    bool operator==(const NearestScroll& other) const;
};
struct NearestScrollKey {
    using Value = NearestScroll;
    static Value DefaultValue() { return {}; }
};

class ScrollModel final : public Runtime::Scroller, public std::enable_shared_from_this<ScrollModel> {
public:
    // The views it may stop at near a point of its content (Graph::ScrollTargets).
    using Targets = std::function<std::vector<Runtime::ScrollTargetView>(const ScrollModel& model, Point about)>;
    ScrollModel() { SetAxes(false, true); }
    void SetGeometry(Size viewport, Size content, Point start = {}) override;
    Point Position() const override;
    void Adjust(Point by) override { Of(Axis::Horizontal).physics.Adjust(by.x), Of(Axis::Vertical).physics.Adjust(by.y); }

    Point MoveTo(Point offset) override;
    void ComeFrom(Point from, const Runtime::Animation& animation, std::function<void()> arrived) override;

    // The ways it scrolls, up and down unless told.
    // From right to left the offset across counts from the right, and what moves it goes the other way.
    void SetDirection(Runtime::LayoutDirection direction) { mirrored_ = direction == Runtime::LayoutDirection::RightToLeft; }
    bool Mirrored() const { return mirrored_; }
    void SetAxes(bool horizontal, bool vertical) { Of(Axis::Horizontal).scrolls = horizontal, Of(Axis::Vertical).scrolls = vertical; }
    // Whether the person's scrolls along an axis are its own.
    bool Scrolls(Axis axis) const { return Of(axis).scrolls && !settings_.disabled; }
    void SetSettings(const ScrollSettings& settings);
    void SetNearest(NearestScroll nearest) { nearest_ = std::move(nearest); }
    void SetMargins(const Runtime::EdgeInsets& margins) override { margins_ = margins; }
    Runtime::ScrollGeometry Geometry() const;
    Runtime::ScrollMotion Motion() const;
    // The observers of what it is now, and the position's binding of the view it is at.
    void Tell(const Targets& targets);
    // The id the binding has by this model or by a scroll that was asked for.
    const std::optional<std::string>& Told() const { return told_; }
    void Take(std::optional<std::string> id) { told_ = std::move(id); }
    void SetTurns(bool turns) { turns_ = turns; }
    bool Turns() const { return turns_ && Scrolls(Axis::Horizontal) && Longer(Axis::Horizontal); }
    bool Longer(Axis axis) const { return Of(axis).Longer(); }   // than what shows of it
    // Inside of another that scrolls: whether a scroll is this one's, which it is where its ends always give way too.
    bool Takes(Axis axis) const { return Longer(axis) || (axis == Axis::Vertical ? settings_.bounceDown : settings_.bounceAcross) == Runtime::ScrollBounceBehavior::Always; }
    void OnScroll(const Runtime::ScrollEvent& event, double now, const Targets& targets = {});
    // Called at each of them: the person scrolls, not the program.
    void SetScrolled(std::function<void()> scrolled) { scrolled_ = std::move(scrolled); }
    // The motions at `now`; true when the content is elsewhere than at the last step.
    bool Step(double now, double pointsPerPixel);
    // To an offset at once, held to the content.
    void SetOffset(double offset, Axis axis = Axis::Vertical) { Of(axis).physics.SetOffset(offset); }
    // Room over the content that it rests under (ScrollPhysics::SetTop), and the way back once it is gone.
    void HoldTop(double room) { Of(Axis::Vertical).physics.SetTop(room); }
    void ReleaseTop(double seconds, const Runtime::ValueAnimation& animation) { Of(Axis::Vertical).physics.ReleaseTop(seconds, animation); }
    double Offset(Axis axis = Axis::Vertical) const { return Of(axis).physics.Offset(); }
    Size Viewport() const { return viewport_; }
    // Where the room between the margins begins in the view's frame.
    Point Start() const { return start_; }
    // Moved at once by what is dragged near an edge, its knob on show; true when it could go there.
    bool MoveBy(double points, double now, Axis axis);
    // To an offset, at once or, for a key that moves about, as AppKit's own scroll goes (Animation::Default).
    void GoTo(double offset, bool smooth, Axis axis = Axis::Vertical);
    // Page Up and Page Down: what shows less 10 points, or half of it when it is not that long, from where it is going.
    void Page(bool onward, Axis axis = Axis::Vertical, bool smooth = false);
    // The least move that shows the content from `start` to `end` (scrollRowToVisible:).
    void Reveal(double start, double end, Axis axis = Axis::Vertical, bool smooth = false);
    bool Moving(double now) const;
    // Whether a wheel's notches are still taking it somewhere.
    bool Gliding() const { return ways_[0].physics.Gliding() || ways_[1].physics.Gliding(); }
    // The seconds until a knob on show begins to fade; none when none waits.
    std::optional<double> HideIn(double now) const;
    // The knob in the room between the margins, which begins at `origin`, while it shows; a horizontal one lies along the bottom.
    std::optional<ControlOverlay> Knob(Point origin, double now, Appearance appearance, Axis axis = Axis::Vertical) const;
    // The knob's place in that room less its own margins (contentMargins(_:for: .scrollIndicators)), and its fade.
    ScrollIndicatorKnob Indicator(double marginStart = 0.0, double marginEnd = 0.0, Axis axis = Axis::Vertical) const;
    const ScrollIndicatorFade& Fade(Axis axis = Axis::Vertical) const { return Of(axis).fade; }

private:
    struct Way {
        ScrollPhysics physics;
        ScrollIndicatorFade fade;
        double viewport = 0.0, content = 0.0;
        bool scrolls = false;
        bool Longer() const { return content > viewport; }
    };
    Way& Of(Axis axis) { return ways_[axis == Axis::Vertical]; }
    const Way& Of(Axis axis) const { return ways_[axis == Axis::Vertical]; }
    // A gesture's move with the other axis's part taken away, where it is held to one.
    Point Locked(Point delta, double now);
    void Settle(double now, const Targets& targets);
    ScrollSettings settings_;
    NearestScroll nearest_;
    Runtime::EdgeInsets margins_;
    Point began_{};             // where a gesture began
    bool personal_ = false;     // the person moved it last
    bool turns_ = false;
    std::optional<std::string> told_;
    struct AxisFilter {
        Point moved{};
        double last = 0.0;
        bool decided = false;
        std::optional<Axis> axis;   // none once decided: both are free
    };
    AxisFilter filter_;
    std::array<Way, 2> ways_;   // across, down
    Size viewport_{};
    Point start_{};
    double pointsPerPixel_ = 1.0;
    bool mirrored_ = false;
    Point shown_{};
    std::function<void()> scrolled_;
    std::function<void()> arrived_;   // what waits for the end of an animated scroll
};

struct ScrollContainerOptions {
    Runtime::EdgeInsets margins = {};
    // The owner's model, where the position outlives the view or its owner moves it; none: the view's own.
    std::shared_ptr<ScrollModel> model = {};
    bool horizontal = false, vertical = true;
    bool turns = false;                    // a wheel turned up or down scrolls it across, when it scrolls only that way (a bar of tabs)
    std::function<void()> scrolled = {};   // called while the person scrolls it, not for what a ScrollViewReader does
};
struct ScrollContainer {
    ScrollContainerOptions options;
    Runtime::Element content;
    Runtime::State<std::shared_ptr<ScrollModel>> own = std::make_shared<ScrollModel>();
    Runtime::Element body() const;
};

// The leaf over a container's visible room, which carries its model.
inline constexpr const char* ScrollAreaKind = "ScrollArea";

// The containers of a list, the front one last and one around another after it: its model, its room between the margins in body points.
struct ScrollArea {
    std::shared_ptr<ScrollModel> model;
    Rect room;
    Rect frame;   // the container's whole frame
    Rect seen;    // what the containers around it leave of that
};
std::vector<ScrollArea> ScrollAreasOf(Runtime::DrawSpan list, Point origin);

// The container that a scroll at a point goes to: the front one there that scrolls that way, and the innermost of those in it whose content is
// longer than what shows. A scroll that goes nowhere is any's.
std::shared_ptr<ScrollModel> ScrolledAt(std::span<const ScrollArea> areas, Point at, double across, double down);

// The scroll of what a drag is held near an edge of (NSDragDestination's autoscroll, TableReorder26B131.md, section 9): it waits 0.4 s, then goes
// a step each 0.05 s, longer the nearer the edge and the longer it lasts.
// Open seam: ListLineScroll (what a SwiftUI List sets its line to; here NSScrollView's own 10).
class DragAutoscroll {
public:
    // With the drag at `over` (none: no drag over a destination); true when something scrolled.
    bool Step(std::span<const ScrollArea> areas, std::optional<Point> over, double now);
    // When it next wants to be told; none when nothing is to scroll.
    std::optional<double> Due() const { return due_; }

private:
    std::optional<double> since_;   // the drag has been near an edge
    std::optional<double> due_;
};

} // namespace Glassier::Components

namespace Glassier::Runtime {

namespace Detail {

// What onScrollGeometryChange keeps between its descriptions.
template <class T>
struct GeometryObserver final : Components::ScrollObserver {
    std::function<T(const ScrollGeometry&)> of;
    std::function<void(const T&, const T&)> action;
    std::optional<T> last;
    void Tell(const ScrollGeometry& geometry, ScrollMotion) override {
        T now = of(geometry);
        if (const bool changed = last && !(*last == now); changed) {
            const T was = *std::exchange(last, now);
            action(was, now);
        } else if (!last) last = std::move(now);
    }
};
template <class T>
struct ScrollGeometryView {
    Element content;
    std::function<T(const ScrollGeometry&)> of;
    std::function<void(const T&, const T&)> action;
    State<std::shared_ptr<GeometryObserver<T>>> observer = std::make_shared<GeometryObserver<T>>();
    Element body() const {
        observer.Get()->of = of, observer.Get()->action = action;
        Components::NearestScroll nearest = Env<Components::NearestScrollKey>();
        nearest.observers.push_back(observer.Get());
        return Element(content).Environment<Components::NearestScrollKey>(std::move(nearest));
    }
};

} // namespace Detail

template <class F, class A>
Element Element::OnScrollGeometryChange(F of, A action) && {
    using T = std::invoke_result_t<F, const ScrollGeometry&>;
    Element own = std::move(*this);
    return Element(Detail::ScrollGeometryView<T>{own, std::move(of), std::move(action)}).Carrying(own);
}

} // namespace Glassier::Runtime
