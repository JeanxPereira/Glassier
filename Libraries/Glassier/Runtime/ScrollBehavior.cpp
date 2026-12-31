#include <Glassier/Runtime/ScrollBehavior.h>

#include <algorithm>
#include <cmath>
#include <span>

namespace Glassier::Runtime {

namespace {

//@own: a point's, a size's and a frame's part along an axis
double Along(Point p, bool across) { return across ? p.x : p.y; }
//@own: see above
double Along(Size s, bool across) { return across ? s.width : s.height; }
//@own: see above
double Length(const Rect& r, bool across) { return across ? r.width : r.height; }
//@own: see above
double Start(const Rect& r, bool across) { return across ? r.x : r.y; }

// Whether a target is neither at an end of the content nor past it, where it is left as it is.
//@re D SwiftUI ViewAlignedScrollTargetBehavior.updateTarget(_:context:)
bool Inside(Point target, const ScrollTargetContext& c, bool across) {
    const double at = Along(target, across);
    return at > 0.0 && at < Along(c.content, across) - Along(c.container, across);
}

// The next page of a flick that ends on the one it began on. Counted from the leading edge, so the ways of the flick are the same right to left.
//@re D SwiftUI PagingScrollTargetBehavior.updateTarget(_:context:)
double PageAt(Point proposed, const ScrollTargetContext& c, bool across) {
    const double pad = c.insets.leading == c.insets.trailing ? 0.5 * (across ? c.insets.trailing : c.insets.bottom) : 0.0;
    const double length = pad + Along(c.container, across), at = Along(proposed, across);
    if (length <= 0.0) return at;
    const double began = std::round(Along(c.original, across) / length);
    double page = std::round(at / length);
    if (page == began && Along(c.velocity, across) != 0.0) page += Along(c.velocity, across) > 0.0 ? 1.0 : -1.0;
    return page < 0.0 ? at : length * page;
}

//@own: the one whose origin is nearest, the first of two
const ScrollTargetView* ClosestTo(std::span<const ScrollTargetView> views, Point origin) {
    const ScrollTargetView* found = nullptr;
    double least = 0.0;
    for (const ScrollTargetView& view : views)
        if (const double far = std::hypot(view.frame.x - origin.x, view.frame.y - origin.y); found == nullptr || far < least) found = &view, least = far;
    return found;
}

// The view that begins nearest to where the momentum ends; for a flick that ends on the one it began on, the next one the way it goes. The first view's own
// distance from the content's edge is kept before the one it lands on.
//@re D SwiftUI ViewAlignedScrollTargetBehavior.makeTarget(context:)
std::optional<Rect> ViewAt(Point proposed, const ScrollTargetContext& c, bool across) {
    constexpr double kLongest = 1.1;   // times the container: a longer view is not stopped at
    const double longest = kLongest * Along(c.container, across);
    std::vector<ScrollTargetView> views;
    std::ranges::copy_if(c.targets, std::back_inserter(views), [&](const ScrollTargetView& view) { return Length(view.frame, across) <= longest; });
    if (views.empty()) return std::nullopt;
    std::ranges::stable_sort(views, {}, [&](const ScrollTargetView& view) { return Start(view.frame, across); });
    const Rect &first = views.front().frame, &last = views.back().frame;
    const double at = Along(proposed, across);
    if (at < Start(first, across) - Length(first, across) || at > Start(last, across) + 2.0 * Length(last, across)) return std::nullopt;
    std::ptrdiff_t found = ClosestTo(views, proposed) - views.data();
    if (const double velocity = Along(c.velocity, across); velocity != 0.0 && found == ClosestTo(views, c.original) - views.data()) {
        const std::ptrdiff_t step = velocity > 0.0 ? 1 : -1;
        for (std::ptrdiff_t i = found + step; i >= 0 && i < std::ssize(views); i += step)
            if (Start(views[static_cast<std::size_t>(i)].frame, across) != Start(views[static_cast<std::size_t>(found)].frame, across)) {
                found = i;
                break;
            }
    }
    Rect rect = views[static_cast<std::size_t>(found)].frame;
    if (const ScrollTargetView* const lead = ClosestTo(c.targets, {}); Length(lead->frame, across) <= longest) rect.x -= lead->frame.x, rect.y -= lead->frame.y;
    return rect;
}

} // namespace

// The binary adds an anchor's part of the room beside the view where its own scroll to a view takes it away; here both take it away.
//@re D SwiftUI ViewAlignedScrollTargetBehavior.updateTarget(_:context:)
Point ScrollTargetBehavior::Target(Point proposed, const ScrollTargetContext& c) const {
    if (kind_ == Kind::Custom) return (*update_)(proposed, c);
    Point target = proposed;
    if (kind_ == Kind::Paging) {
        if (c.vertical && Inside(proposed, c, false)) target.y = PageAt(proposed, c, false);
        if (c.horizontal && Inside(proposed, c, true)) target.x = PageAt(proposed, c, true);
    } else if (kind_ == Kind::ViewAligned && c.horizontal != c.vertical && Inside(proposed, c, c.horizontal)) {
        const std::optional<Rect> rect = ViewAt(proposed, c, c.horizontal);
        if (!rect) return target;
        const double anchor = !anchor_ ? 0.0 : c.horizontal ? anchor_->x : anchor_->y;
        (c.horizontal ? target.x : target.y) = Start(*rect, c.horizontal) - anchor * (Along(c.container, c.horizontal) - Length(*rect, c.horizontal));
    }
    return target;
}

//@own: each number by itself
VisualEffect Mix(const VisualEffect& from, const VisualEffect& to, double amount) {
    if (amount == 0.0) return from;
    if (amount == 1.0) return to;
    const auto mix = [amount](double a, double b) { return a + (b - a) * amount; };
    const auto point = [&](UnitPoint a, UnitPoint b) { return UnitPoint{mix(a.x, b.x), mix(a.y, b.y)}; };
    return {mix(from.opacity, to.opacity), mix(from.scaleX, to.scaleX), mix(from.scaleY, to.scaleY), point(from.scaleAnchor, to.scaleAnchor), mix(from.rotation, to.rotation),
            point(from.rotationAnchor, to.rotationAnchor), mix(from.offsetX, to.offsetX), mix(from.offsetY, to.offsetY), mix(from.blur, to.blur), mix(from.saturation, to.saturation),
            mix(from.brightness, to.brightness), mix(from.contrast, to.contrast), mix(from.grayscale, to.grayscale), mix(from.hueRotation, to.hueRotation)};
}

//@re D SwiftUI ScrollTransitionConfiguration.Threshold.interpolated(towards:amount:)
ScrollThreshold ScrollThreshold::Interpolated(const ScrollThreshold& to, double amount) const {
    ScrollThreshold out = *this;
    out.to_ = std::make_shared<const ScrollThreshold>(to), out.along_ = amount;
    return out;
}
//@re D SwiftUI ScrollTransitionConfiguration.Threshold.inset(by:)
ScrollThreshold ScrollThreshold::Inset(double by) const {
    ScrollThreshold out = *this;
    out.inset_ += by;
    return out;
}
//@re D SwiftUI sub_19AB388F8
double ScrollThreshold::Distance(double view, double container) const {
    double at = centered_ ? 0.0 : (view + container) * 0.5 - view * amount_;
    if (to_) at += along_ * (to_->Distance(view, container) - at);
    return inset_ != 0.0 ? std::max(at - inset_, 0.0) : at;
}

//@re D SwiftUI static ScrollTransitionConfiguration.animated(_:)
ScrollTransitionConfiguration ScrollTransitionConfiguration::Animated(std::optional<Runtime::Animation> animation) {
    ScrollTransitionConfiguration out(Mode::Animated, ScrollThreshold::Visible(0.5));
    out.animation_ = animation ? std::move(animation) : std::optional(Runtime::Animation::Default());
    return out;
}
//@re D SwiftUI static ScrollTransitionConfiguration.interactive(timingCurve:)
ScrollTransitionConfiguration ScrollTransitionConfiguration::Interactive(TimingCubic curve) {
    ScrollTransitionConfiguration out(Mode::Interactive, ScrollThreshold::Visible(1.0));
    out.curve_ = curve;
    return out;
}
//@re D SwiftUI ScrollTransitionConfiguration.threshold(_:)
ScrollTransitionConfiguration ScrollTransitionConfiguration::Threshold(ScrollThreshold threshold) const {
    ScrollTransitionConfiguration out = *this;
    out.threshold_ = std::move(threshold);
    return out;
}

// The view's middle is `middle - origin` from the container's.
//@re D SwiftUI sub_19AB3A9A0
double ScrollTransitionConfiguration::Progress(double view, double origin, double container, bool trailing) const {
    if (mode_ == Mode::Identity) return 1.0;
    const double middle = (view - container) * 0.5, distance = threshold_.Distance(view, container);
    if (mode_ == Mode::Animated) return (trailing ? middle - distance <= origin : origin <= middle + distance) ? 1.0 : 0.0;
    const double low = trailing ? -container : middle + distance, high = trailing ? middle - distance : view;
    if (low >= high) return 0.0;
    const double along = std::clamp((origin - low) / (high - low), 0.0, 1.0);
    return curve_.At(trailing ? along : 1.0 - along);
}

} // namespace Glassier::Runtime
