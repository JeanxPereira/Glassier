#pragma once

// What a scroll view is told by the modifiers around it, and what it tells back: where a gesture's momentum ends (scrollTargetBehavior), the view it
// is at (scrollPosition), its geometry and its phase. Notes: SwiftUI\ScrollTargets26B131.md.
//
// Open seams: ScrollRetarget (a content that changes while a momentum runs is not asked for its target again), ScrollLimit (ViewAligned's limitBehavior
// acts nowhere in what was read, and is not here).
#include <Glassier/Runtime/Animation.h>
#include <Glassier/Runtime/Layout.h>
#include <Glassier/Types.h>

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace Glassier::Runtime {

// A child of the views marked by scrollTargetLayout(), in its scroll view's content: x counts from the leading edge. `id` is empty for one without.
struct ScrollTargetView {
    std::string id;
    Rect frame;
};

// What a behaviour goes by, along the content from its leading top corner.
struct ScrollTargetContext {
    Point original;    // where what shows was when the gesture began
    Point velocity;    // points a second
    Size content;
    Size container;    // the scroll view, what lies under its margins included
    EdgeInsets insets; // those margins
    bool horizontal = false, vertical = true;
    std::vector<ScrollTargetView> targets;
};

// scrollTargetBehavior(_:): where a lifted gesture's momentum ends. A wheel's notches do not ask it.
class ScrollTargetBehavior {
public:
    enum class Kind : std::uint8_t { Automatic, Paging, SinglePage, ViewAligned, Custom };
    using Update = std::function<Point(Point proposed, const ScrollTargetContext& context)>;
    ScrollTargetBehavior() = default;
    static ScrollTargetBehavior Automatic() { return {}; }
    // By what the scroll view shows, a page on at the least with a flick.
    static ScrollTargetBehavior Paging() { return ScrollTargetBehavior(Kind::Paging); }
    // UIScrollView.isPagingEnabled: to the page on either side and no further, however fast it is let go.
    static ScrollTargetBehavior SinglePage() { return ScrollTargetBehavior(Kind::SinglePage); }
    // At the start of one of the views of a ScrollTargetLayout, or with an anchor that point of it over the same point of what shows.
    static ScrollTargetBehavior ViewAligned(std::optional<UnitPoint> anchor = {}) { return ScrollTargetBehavior(Kind::ViewAligned, anchor); }
    static ScrollTargetBehavior Custom(Update update) { return ScrollTargetBehavior(Kind::Custom, {}, std::make_shared<const Update>(std::move(update))); }

    Kind GetKind() const { return kind_; }
    // The origin the scroll goes to in place of the proposed one, not yet held to the content.
    Point Target(Point proposed, const ScrollTargetContext& context) const;
    bool operator==(const ScrollTargetBehavior&) const = default;

private:
    explicit ScrollTargetBehavior(Kind kind, std::optional<UnitPoint> anchor = {}, std::shared_ptr<const Update> update = {}) : kind_(kind), anchor_(anchor), update_(std::move(update)) {}
    Kind kind_ = Kind::Automatic;
    std::optional<UnitPoint> anchor_;
    std::shared_ptr<const Update> update_;
};

// ScrollIndicatorVisibility. With overlay scrollers, the only ones here, Hidden and Never are the same.
enum class ScrollIndicatorVisibility : std::uint8_t { Automatic, Visible, Hidden, Never };
// ScrollBounceBehavior: BasedOnSize does not stretch past the ends.
enum class ScrollBounceBehavior : std::uint8_t { Automatic, Always, BasedOnSize };

// ScrollPhase: the fingers move it, it goes on by itself, or the program moves it.
enum class ScrollMotion : std::uint8_t { Idle, Tracking, Interacting, Decelerating, Animating };

// ScrollGeometry.
struct ScrollGeometry {
    Point offset;        // of the content, 0 where it begins
    Size content;
    Size container;      // the scroll view's whole size
    EdgeInsets insets;   // the margins in it
    // The part of the content that is in the container.
    Rect VisibleRect() const { return {offset.x - insets.leading, offset.y - insets.top, container.width, container.height}; }
    bool operator==(const ScrollGeometry& other) const {
        return offset.x == other.offset.x && offset.y == other.offset.y && content.width == other.content.width && content.height == other.content.height && container.width == other.container.width
               && container.height == other.container.height && insets.top == other.insets.top && insets.leading == other.insets.leading && insets.bottom == other.insets.bottom && insets.trailing == other.insets.trailing;
    }
};

// ContentMarginPlacement: what contentMargins(_:_:for:) moves.
enum class ContentMarginPlacement : std::uint8_t { Automatic, ScrollContent, ScrollIndicators };

// VisualEffect: how a view is drawn without another layout. The filters are the innermost, then the opacity, the scale, the turn and the offset.
struct VisualEffect {
    double opacity = 1.0;
    double scaleX = 1.0, scaleY = 1.0;
    UnitPoint scaleAnchor = {};
    double rotation = 0.0;   // degrees
    UnitPoint rotationAnchor = {};
    double offsetX = 0.0, offsetY = 0.0;
    double blur = 0.0;
    double saturation = 1.0, brightness = 0.0, contrast = 1.0, grayscale = 0.0, hueRotation = 0.0;   // the last in degrees
    bool operator==(const VisualEffect&) const = default;
};
// Between two, each number by itself.
VisualEffect Mix(const VisualEffect& from, const VisualEffect& to, double amount);

// ScrollTransitionPhase: past the leading or top edge of what shows, in it, or past the other edge.
enum class ScrollTransitionPhase : std::int8_t { TopLeading = -1, Identity = 0, BottomTrailing = 1 };

// ScrollTransitionConfiguration.Threshold: how much of the view is to show before it is whole.
class ScrollThreshold {
public:
    // visible(_:): that part of it, 0 to 1.
    static ScrollThreshold Visible(double amount = 1.0) { return ScrollThreshold(amount, false); }
    static ScrollThreshold Hidden() { return Visible(0.0); }
    static ScrollThreshold Centered() { return ScrollThreshold(0.0, true); }
    ScrollThreshold Interpolated(const ScrollThreshold& to, double amount) const;
    ScrollThreshold Inset(double by) const;
    // How far the view's middle may be from the container's, for their lengths.
    double Distance(double view, double container) const;
    bool operator==(const ScrollThreshold&) const = default;

private:
    ScrollThreshold(double amount, bool centered) : amount_(amount), centered_(centered) {}
    double amount_ = 1.0;
    bool centered_ = false;
    double inset_ = 0.0;
    std::shared_ptr<const ScrollThreshold> to_;
    double along_ = 0.0;
};

// ScrollTransitionConfiguration: a change at the threshold with an animation, one that goes with the scroll by a curve, or none.
class ScrollTransitionConfiguration {
public:
    enum class Mode : std::uint8_t { Animated, Interactive, Identity };
    static ScrollTransitionConfiguration Animated(std::optional<Runtime::Animation> animation = {});
    static ScrollTransitionConfiguration Interactive(TimingCubic curve = {});
    static ScrollTransitionConfiguration None() { return ScrollTransitionConfiguration(Mode::Identity, ScrollThreshold::Visible(1.0)); }
    ScrollTransitionConfiguration Threshold(ScrollThreshold threshold) const;

    Mode GetMode() const { return mode_; }
    const std::optional<Runtime::Animation>& GetAnimation() const { return animation_; }
    // 0 past the edge, 1 for a view that is whole: of a view `view` long, what shows of its scroll view beginning at `origin` in the view's own space
    // and `container` long. `trailing`: of the bottom or trailing edge.
    double Progress(double view, double origin, double container, bool trailing) const;

private:
    ScrollTransitionConfiguration(Mode mode, ScrollThreshold threshold) : mode_(mode), threshold_(threshold) {}
    Mode mode_;
    ScrollThreshold threshold_;
    std::optional<Runtime::Animation> animation_;
    TimingCubic curve_;
};

// scrollTransition(topLeading:bottomTrailing:axis:transition:)'s; without an axis, the scroll view's.
struct ScrollTransitionOptions {
    ScrollTransitionConfiguration topLeading = ScrollTransitionConfiguration::Interactive(), bottomTrailing = ScrollTransitionConfiguration::Interactive();
    std::optional<Axis> axis = {};
};

} // namespace Glassier::Runtime
