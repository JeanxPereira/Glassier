#include <Glassier/Components/ScrollContainer.h>

#include <algorithm>
#include <cmath>
#include <utility>

namespace Glassier::Components {

namespace {

struct AreaPayload {
    std::shared_ptr<ScrollModel> model;
};

constexpr std::array kAxes{Axis::Horizontal, Axis::Vertical};
} // namespace

//@own: what the last layout gave, to the physics
void ScrollModel::SetGeometry(Size viewport, Size content, Point start) {
    viewport_ = viewport, start_ = start;
    const auto set = [](Way& way, double viewport, double content) { way.viewport = viewport, way.content = content, way.physics.SetGeometry(viewport, content); };
    set(Of(Axis::Horizontal), viewport.width, content.width), set(Of(Axis::Vertical), viewport.height, content.height);
}

//@own: the offsets and the stretches at whole pixels
Point ScrollModel::Position() const {
    const auto at = [&](Axis axis) { return std::round(Of(axis).physics.Position() / pointsPerPixel_) * pointsPerPixel_; };
    return {at(Axis::Horizontal), at(Axis::Vertical)};
}

//@own: see Scroller
Point ScrollModel::MoveTo(Point offset) {
    personal_ = false;
    if (Of(Axis::Horizontal).scrolls) SetOffset(offset.x, Axis::Horizontal);
    if (Of(Axis::Vertical).scrolls) SetOffset(offset.y, Axis::Vertical);
    return Position();
}

// Animation.default is AppKit's own scroll: a second for each 1000 points, 0.2 at most (NSScrollAnimationMaxDuration). Another animation moves it by
// its own curve (caBasicAnimation on boundsOrigin).
//@re D AppKit -[NSScrollAnimationHelper scrollToPoint:]
void ScrollModel::ComeFrom(Point from, const Runtime::Animation& animation, std::function<void()> arrived) {
    const double seconds = ScrollPhysics::SecondsFor(std::hypot(Offset(Axis::Horizontal) - from.x, Offset(Axis::Vertical) - from.y));
    for (const Axis axis : kAxes)
        if (Of(axis).scrolls) Of(axis).physics.ComeFrom(axis == Axis::Vertical ? from.y : from.x, seconds, animation.IsDefault() ? std::nullopt : std::optional(animation.Value()));
    arrived_ = std::move(arrived);
}

// The rule goes by what the gesture has moved since it began or since a pause, and by the event alone until that is long enough.
//@re D AppKit _NSScrollingPredominantAxisFilter
Point ScrollModel::Locked(Point delta, double now) {
    constexpr double kDistance = 10.0, kPause = 0.6;   // NSScrollingBehaviorPredominantAxisHysteresisDistance, ...HysteresisPause
    if (now - filter_.last >= kPause) filter_ = {};
    filter_.last = now;
    // A scroll that goes one way has room or its stretching.
    const auto along = [&](Point by) -> std::optional<Axis> {
        const Axis axis = std::abs(by.x) > std::abs(by.y) ? Axis::Horizontal : Axis::Vertical;
        return Of(axis).scrolls ? std::optional(axis) : std::nullopt;
    };
    std::optional<Axis> axis = filter_.axis;
    if (!filter_.decided) {
        filter_.moved.x += delta.x, filter_.moved.y += delta.y;
        filter_.decided = std::hypot(filter_.moved.x, filter_.moved.y) >= kDistance;
        axis = along(filter_.decided ? filter_.moved : delta);
        if (filter_.decided) filter_.axis = axis;
    }
    if (axis) (*axis == Axis::Horizontal ? delta.y : delta.x) = 0.0;
    return delta;
}

// A touchpad's gesture by its phases, a wheel's notches as lines, a precise wheel's fraction as points.
//@own: the host's scroll events to ScrollPhysics' entry points
void ScrollModel::OnScroll(const Runtime::ScrollEvent& event, double now, const Targets& targets) {
    using Phase = Runtime::ScrollPhase;
    if (scrolled_) scrolled_();
    personal_ = true;
    if (event.phase == Phase::Began) filter_ = {}, filter_.last = now, began_ = {Offset(Axis::Horizontal), Offset(Axis::Vertical)};
    const bool moves = event.phase == Phase::Began || event.phase == Phase::Changed;
    const bool both = Of(Axis::Horizontal).scrolls && Of(Axis::Vertical).scrolls;
    const Point gesture = moves && both && !event.touch ? Locked({event.pointsX, event.points}, now) : Point{event.pointsX, event.points};
    const double across = mirrored_ ? -1.0 : 1.0;
    const auto speed = [&](Axis axis) { return Of(axis).scrolls ? Of(axis).physics.TouchSpeed(now) : 0.0; };
    const bool goesOn = event.touch && TouchGoesOn(speed(Axis::Horizontal), speed(Axis::Vertical));
    for (const Axis axis : kAxes) {
        Way& way = Of(axis);
        if (!way.scrolls) continue;
        const double points = axis == Axis::Vertical ? gesture.y : across * gesture.x, lines = axis == Axis::Vertical ? event.lines : across * event.linesX;
        const bool other = Of(axis == Axis::Vertical ? Axis::Horizontal : Axis::Vertical).scrolls;
        if (event.touch) {
            if (event.phase == Phase::Began) way.physics.BeginTouch(now), way.fade.SetGesture(true, now);
            if (event.phase == Phase::Changed) way.physics.ScrollTouch(-points, now);
            if (!moves) way.physics.EndTouch(goesOn && event.phase == Phase::Ended, now), way.fade.SetGesture(false, now);
            way.fade.Scrolled(now);
            continue;
        }
        switch (event.phase) {
        case Phase::Began: way.physics.BeginGesture(now), way.physics.ScrollGesture(-points, now), way.fade.SetGesture(true, now); break;
        case Phase::Changed: way.physics.ScrollGesture(-points, now); break;
        case Phase::Ended:
        case Phase::Cancelled: way.physics.EndGesture(now), way.fade.SetGesture(false, now); break;
        case Phase::None:
            if (other && lines == 0.0) continue;   // the other way's
            if (event.precise) way.physics.ScrollSmooth(DiscreteScrollDelta(lines));
            else way.physics.GlideLines(lines);
            break;
        }
        way.fade.Scrolled(now);
    }
    if (event.phase == Phase::Ended || event.phase == Phase::Cancelled) Settle(now, targets);
}

// The behaviour is asked with where the momentum of the lift ends, which is held to the content after it.
//@re D SwiftUI ScrollViewHelper.updateTargetContentOffset(_:velocity:geometry:originalOffset:)
void ScrollModel::Settle(double now, const Targets& targets) {
    if (settings_.behavior.GetKind() == Runtime::ScrollTargetBehavior::Kind::Automatic) return;
    if (settings_.behavior.GetKind() == Runtime::ScrollTargetBehavior::Kind::SinglePage) {
        for (Way& way : ways_)
            if (way.scrolls) way.physics.Page(viewport_.width, now);
        return;
    }
    const Way &across = Of(Axis::Horizontal), &down = Of(Axis::Vertical);
    const Point proposed{across.physics.Destination(), down.physics.Destination()};
    const Runtime::ScrollGeometry geometry = Geometry();
    Runtime::ScrollTargetContext context{began_, {across.physics.LiftVelocity(), down.physics.LiftVelocity()}, geometry.content, geometry.container, margins_, across.scrolls, down.scrolls, {}};
    if (targets) context.targets = targets(*this, proposed);
    const Point to = settings_.behavior.Target(proposed, context);
    for (const Axis axis : kAxes) {
        Way& way = Of(axis);
        const double at = axis == Axis::Vertical ? to.y : to.x, was = axis == Axis::Vertical ? proposed.y : proposed.x;
        if (way.scrolls && at != was) way.physics.Retarget(std::clamp(at, -way.physics.Top(), way.physics.MaxOffset()), now);
    }
}

//@own: the settings, and what the physics goes by of them
void ScrollModel::SetSettings(const ScrollSettings& settings) {
    settings_ = settings;
    Of(Axis::Horizontal).physics.SetElastic(settings.bounceAcross != Runtime::ScrollBounceBehavior::BasedOnSize);
    Of(Axis::Vertical).physics.SetElastic(settings.bounceDown != Runtime::ScrollBounceBehavior::BasedOnSize);
}

//@own: what the last layout gave and where it is
Runtime::ScrollGeometry ScrollModel::Geometry() const {
    const Way &across = Of(Axis::Horizontal), &down = Of(Axis::Vertical);
    return {Position(), {across.content, down.content}, {viewport_.width + margins_.leading + margins_.trailing, viewport_.height + margins_.top + margins_.bottom}, margins_};
}

//@own: the phase by what moves it
Runtime::ScrollMotion ScrollModel::Motion() const {
    using Runtime::ScrollMotion;
    const auto any = [&](auto test) { return std::ranges::any_of(ways_, [&](const Way& way) { return way.scrolls && test(way.physics); }); };
    if (any([](const ScrollPhysics& p) { return p.Gesturing(); })) return ScrollMotion::Interacting;
    if (any([](const ScrollPhysics& p) { return p.Approaching(); })) return ScrollMotion::Animating;
    return any([](const ScrollPhysics& p) { return p.Coasting(); }) ? ScrollMotion::Decelerating : ScrollMotion::Idle;
}

// The view whose point is nearest to the same point of what shows.
//@re D SwiftUICore ScrollStateRequestTransform.findClosestSubview
void ScrollModel::Tell(const Targets& targets) {
    const Runtime::ScrollGeometry geometry = Geometry();
    // One may take itself away as it is told.
    for (const std::shared_ptr<ScrollObserver>& observer : std::vector(nearest_.observers)) observer->Scrolls(*this), observer->Tell(geometry, Motion());
    if (!nearest_.position || !personal_ || !targets) return;
    const Runtime::UnitPoint anchor = nearest_.anchor.value_or(Runtime::UnitPoint::TopLeading());
    const Rect shows{geometry.offset.x, geometry.offset.y, viewport_.width, viewport_.height};
    const auto point = [&](const Rect& r) { return Point{r.x + anchor.x * r.width, r.y + anchor.y * r.height}; };
    const std::vector<Runtime::ScrollTargetView> views = targets(*this, geometry.offset);
    const Runtime::ScrollTargetView* found = nullptr;
    double least = 0.0;
    for (const Runtime::ScrollTargetView& view : views) {
        const Rect& f = view.frame;
        if (view.id.empty() || f.x >= shows.x + shows.width || f.y >= shows.y + shows.height || f.x + f.width <= shows.x || f.y + f.height <= shows.y) continue;
        if (const double far = std::hypot(point(f).x - point(shows).x, point(f).y - point(shows).y); found == nullptr || far < least) found = &view, least = far;
    }
    if (Motion() == Runtime::ScrollMotion::Idle) personal_ = false;
    if (found == nullptr || told_ == found->id) return;
    told_ = found->id;
    nearest_.position->Set(found->id);
}

// A momentum and a snap back keep the knob on show.
//@own: see the header
bool ScrollModel::Step(double now, double pointsPerPixel) {
    pointsPerPixel_ = pointsPerPixel;
    const auto coming = [&] { return std::ranges::any_of(ways_, [](const Way& way) { return way.physics.Approaching(); }); };
    if (arrived_ && !coming()) arrived_ = nullptr;   // something else moved it
    for (const Axis axis : kAxes) {
        Way& way = Of(axis);
        const double before = way.physics.Position();
        way.physics.SetPointsPerPixel(pointsPerPixel), way.physics.Advance(now);
        if (way.physics.Position() != before) way.fade.Scrolled(now);
    }
    if (arrived_ && !coming()) std::exchange(arrived_, nullptr)();
    const Point was = std::exchange(shown_, Position());
    return was.x != shown_.x || was.y != shown_.y;
}

//@own: see the header
void ScrollModel::GoTo(double offset, bool smooth, Axis axis) {
    if (smooth) Of(axis).physics.GoTo(offset);
    else SetOffset(offset, axis);
}

//@own: see the header
void ScrollModel::Reveal(double start, double end, Axis axis, bool smooth) {
    const double at = Of(axis).physics.Heading(), shows = Of(axis).viewport;
    if (start < at) GoTo(start, smooth, axis);
    else if (end > at + shows) GoTo(end - shows, smooth, axis);
}

//@own: see the header
bool ScrollModel::MoveBy(double points, double now, Axis axis) {
    const double before = Offset(axis);
    SetOffset(before + points, axis);
    if (Offset(axis) == before) return false;
    Of(axis).fade.Scrolled(now);
    return true;
}

// verticalPageScroll is 10 (-[NSScrollView initWithFrame:]).
//@re D AppKit -[NSScrollView _scrollPageInDirection:]
void ScrollModel::Page(bool onward, Axis axis, bool smooth) {
    constexpr double kKept = 10.0;
    const double shows = Of(axis).viewport, by = shows >= kKept ? shows - kKept : shows * 0.5;
    GoTo(Of(axis).physics.Heading() + (onward ? by : -by), smooth, axis);
}

//@own: a motion, or a knob whose alpha changes
bool ScrollModel::Moving(double now) const {
    const Point at = Position();
    return shown_.x != at.x || shown_.y != at.y || std::ranges::any_of(ways_, [&](const Way& way) { return way.physics.Animating() || (way.Longer() && way.fade.Fading(now)); });
}

//@own: see the header
std::optional<double> ScrollModel::HideIn(double now) const {
    std::optional<double> soonest;
    for (const Way& way : ways_)
        if (const std::optional<double> hide = way.Longer() ? way.fade.HideIn(now) : std::nullopt; hide && (!soonest || *hide < *soonest)) soonest = hide;
    return soonest;
}

//@own: see the header
ScrollIndicatorKnob ScrollModel::Indicator(double marginStart, double marginEnd, Axis axis) const {
    const Way& way = Of(axis);
    return ScrollIndicatorOf({way.viewport, way.content, way.physics.Offset(), marginStart, marginEnd});
}

//@own: the overlay scroller's knob as a part
std::optional<ControlOverlay> ScrollModel::Knob(Point origin, double now, Appearance appearance, Axis axis) const {
    using enum Runtime::ScrollIndicatorVisibility;
    if (const auto shown = axis == Axis::Vertical ? settings_.indicatorsDown : settings_.indicatorsAcross; shown == Hidden || shown == Never) return std::nullopt;
    const ScrollIndicatorFade& fade = Of(axis).fade;
    const double alpha = fade.Animating(now) ? fade.Alpha(now) : 0.0;
    const Runtime::EdgeInsets& m = nearest_.indicators;
    const ScrollIndicatorKnob knob = axis == Axis::Vertical ? Indicator(m.top, m.bottom, axis) : Indicator(m.leading, m.trailing, axis);
    if (!knob.visible || alpha <= 0.0) return std::nullopt;
    ControlOverlay part;
    if (axis == Axis::Vertical) part.frame = {origin.x + viewport_.width - knob.rightInset - knob.width, origin.y + knob.y, knob.width, knob.length};
    else part.frame = {origin.x + knob.y, origin.y + viewport_.height - knob.rightInset - knob.width, knob.length, knob.width};
    if (mirrored_) part.frame.x = 2.0 * origin.x + viewport_.width - part.frame.x - part.frame.width;
    part.cornerRadius = knob.width * 0.5, part.continuous = true;
    part.color = ScrollIndicatorKnobColor(appearance), part.opacity = alpha;
    return part;
}

// The content is given no safe area of its own: the margins have taken it.
//@re D AppKit -[NSScrollView _automaticContentInsets]
Runtime::Element ScrollContainer::body() const {
    const std::shared_ptr<ScrollModel> model = options.model ? options.model : own.Get();
    model->SetAxes(options.horizontal, options.vertical), model->SetTurns(options.turns && !options.vertical), model->SetDirection(Runtime::Env<Runtime::LayoutDirectionKey>());
    if (options.scrolled || !options.model) model->SetScrolled(options.scrolled);
    const Runtime::EdgeInsets safe = Runtime::Env<Runtime::SafeAreaInsetsKey>(), &m = options.margins;
    const NearestScroll nearest = Runtime::Env<NearestScrollKey>();
    const Runtime::EdgeInsets& more = nearest.content;
    const Runtime::EdgeInsets margins{m.top + safe.top + more.top, m.leading + safe.leading + more.leading, m.bottom + safe.bottom + more.bottom, m.trailing + safe.trailing + more.trailing};
    model->SetSettings(Runtime::Env<ScrollSettingsKey>()), model->SetNearest(nearest);
    const double under = Runtime::Env<Runtime::UnderTopBarKey>();
    Runtime::LeafOptions area;
    area.kind = ScrollAreaKind;
    area.sizing = [](const Runtime::ProposedSize& p) { return Size{p.width.value_or(0.0), p.height.value_or(0.0)}; };
    area.payload = std::make_shared<const AreaPayload>(model);
    Runtime::Element inside = Runtime::Element(content).Environment<Runtime::SafeAreaInsetsKey>({}).Environment<Runtime::UnderTopBarKey>(0.0).Environment<NearestScrollKey>({});
    Runtime::Element scrolls = Runtime::ScrollView({.horizontal = options.horizontal, .vertical = options.vertical, .margins = margins, .scroller = model, .underTop = under}, std::move(inside)).Overlay(Runtime::Leaf(std::move(area)));
    Runtime::Element view = Runtime::ReachSafeArea(under, std::move(scrolls));
    if (!nearest.position) return view;
    // The binding's own view is where the person took it; another one is asked for.
    return Runtime::ScrollViewReader([view = std::move(view), wanted = nearest.position->Get(), anchor = nearest.anchor, model](const Runtime::ScrollViewProxy& proxy) {
        return Runtime::Element(view).OnChange(wanted, [proxy, anchor, model](const std::optional<std::string>&, const std::optional<std::string>& now) {
            if (now && now != model->Told()) proxy.ScrollTo(*now, anchor);
            model->Take(now);
        }, true);
    });
}

//@own: see the header
std::vector<ScrollArea> ScrollAreasOf(Runtime::DrawSpan list, Point origin) {
    std::vector<ScrollArea> out;
    for (const Runtime::DrawItem& item : list) {
        if (item.kind != ScrollAreaKind || item.leaving) continue;
        const AreaPayload& d = *static_cast<const AreaPayload*>(item.payload.get());
        const Rect f{origin.x + item.frame.x, origin.y + item.frame.y, item.frame.width, item.frame.height};
        const Point start = d.model->Start();
        const Size room = d.model->Viewport();
        Rect seen = f;
        if (item.clip) {
            const Rect& c = item.clip->frame;
            const double left = std::max(f.x, origin.x + c.x), top = std::max(f.y, origin.y + c.y);
            seen = {left, top, std::max(std::min(f.x + f.width, origin.x + c.x + c.width) - left, 0.0), std::max(std::min(f.y + f.height, origin.y + c.y + c.height) - top, 0.0)};
        }
        out.push_back({d.model, {f.x + start.x, f.y + start.y, room.width, room.height}, f, seen});
    }
    return out;
}

//@own: see the header
std::shared_ptr<ScrollModel> ScrolledAt(std::span<const ScrollArea> areas, Point at, double across, double down) {
    constexpr double kEven = 0.5;
    const Axis axis = std::abs(across) > std::abs(down) ? Axis::Horizontal : Axis::Vertical;
    const bool anyway = across == 0.0 && down == 0.0;
    const ScrollArea* found = nullptr;
    for (std::size_t i = areas.size(); i-- > 0;) {
        const ScrollArea& area = areas[i];
        const Rect& s = area.seen;
        if (at.x < s.x || at.y < s.y || at.x >= s.x + s.width || at.y >= s.y + s.height || (!anyway && !area.model->Scrolls(axis))) continue;
        if (found != nullptr) {
            const Rect& around = found->frame;
            // One in it may be partly out of sight, the way it scrolls.
            const bool inAcross = s.x >= around.x - kEven && s.x + s.width <= around.x + around.width + kEven, inDown = s.y >= around.y - kEven && s.y + s.height <= around.y + around.height + kEven;
            if ((!inAcross && !found->model->Scrolls(Axis::Horizontal)) || (!inDown && !found->model->Scrolls(Axis::Vertical))) continue;
            if (!anyway && !area.model->Takes(axis)) continue;
        }
        found = &area;
    }
    return found != nullptr ? found->model : nullptr;
}

//@own: whether the same is asked of the scroll view
bool NearestScroll::operator==(const NearestScroll& other) const {
    const auto same = [](const Runtime::EdgeInsets& a, const Runtime::EdgeInsets& b) { return a.top == b.top && a.leading == b.leading && a.bottom == b.bottom && a.trailing == b.trailing; };
    return same(content, other.content) && same(indicators, other.indicators) && position == other.position && anchor == other.anchor && observers == other.observers;
}

namespace {

constexpr double kLineScroll = kScrollLineScroll;

// How deep a point is in the zones by the edges, 0 to 1, and which way they scroll; the leading zone is twice as deep down a flipped view.
struct EdgeDepth {
    double depth = 0.0;
    int way = 0;
};
//@re D AppKit __getAutoscrollRects
EdgeDepth DepthAt(double at, double start, double end, double startZone, double endZone) {
    if (at < start || at > end) return {};
    if (at < start + startZone) return {1.0 - (at - start) / startZone, -1};
    if (at > end - endZone) return {1.0 - (end - at) / endZone, 1};
    return {};
}

} // namespace

// The delay is NSDraggingAutoscrollDelay; the step grows with the time as a held scroller button's does (_repeatMultiplier:).
//@re D AppKit -[NSDragDestination _doAutoscroll:]
bool DragAutoscroll::Step(std::span<const ScrollArea> areas, std::optional<Point> over, double now) {
    constexpr double kDelay = 0.4, kTick = 0.05, kZone = std::max(20.0, kLineScroll), kLongest = 8.0, kRows = 4.0;
    struct Way {
        const ScrollArea* area;
        Axis axis;
        EdgeDepth edge;
    };
    std::vector<Way> ways;
    if (over)
        for (const Axis axis : kAxes) {
            const bool down = axis == Axis::Vertical;
            const std::shared_ptr<ScrollModel> model = ScrolledAt(areas, *over, down ? 0.0 : 1.0, down ? 1.0 : 0.0);
            const auto area = std::ranges::find(areas, model, &ScrollArea::model);
            if (!model || area == areas.end()) continue;
            const Rect& r = area->room;
            const EdgeDepth edge = down ? DepthAt(over->y, r.y, r.y + r.height, 2.0 * kZone, kZone) : DepthAt(over->x, r.x, r.x + r.width, kZone, kZone);
            if (edge.way != 0) ways.push_back({&*area, axis, edge});
        }
    if (ways.empty()) return since_.reset(), due_.reset(), false;
    if (!since_) return since_ = now, due_ = now + kDelay, false;
    if (due_ && now < *due_) return false;
    bool moved = false;
    for (const Way& way : ways) {
        const double held = std::max(now - *since_ - kDelay, 0.0), times = held < kLongest ? held * 7.0 / 8.0 + 1.0 : kLongest, depth = way.edge.depth;
        double line = kLineScroll * times;
        if (depth <= 0.25 || (depth < 0.5 && times <= 1.5)) line = kLineScroll, since_ = now - kDelay;
        const bool down = way.axis == Axis::Vertical;
        const double shows = down ? way.area->room.height : way.area->room.width;
        const double by = std::max(1.0, std::round(std::max(depth, 0.1) * std::min(line, shows / kRows)));
        moved = way.area->model->MoveBy(by * (down || !way.area->model->Mirrored() ? way.edge.way : -way.edge.way), now, way.axis) || moved;
    }
    // At the end of what it scrolls nothing is left to do until the drag moves.
    due_ = moved ? std::optional(now + kTick) : std::nullopt;
    return moved;
}

} // namespace Glassier::Components

namespace Glassier::Runtime {

namespace {

//@own: a change of one of the scroll view's values around the element
template <class K, class F>
Element Changed(Element&& element, F change) {
    const Element own = element;
    return Element(std::make_shared<Detail::EnvironmentModel>(std::move(element), [change = std::move(change)](EnvironmentValues& values) {
        typename K::Value value = values.Get<K>();
        change(value);
        values.Set<K>(std::move(value));
    })).Carrying(own);
}

// What onScrollPhaseChange keeps between its descriptions.
struct PhaseObserver final : Components::ScrollObserver {
    std::function<void(ScrollMotion, ScrollMotion)> action;
    ScrollMotion last = ScrollMotion::Idle;
    //@own: the action told of a change
    void Tell(const ScrollGeometry&, ScrollMotion motion) override {
        if (const ScrollMotion was = std::exchange(last, motion); was != motion) action(was, motion);
    }
};
struct PhaseView {
    Element content;
    std::function<void(ScrollMotion, ScrollMotion)> action;
    State<std::shared_ptr<PhaseObserver>> observer = std::make_shared<PhaseObserver>();
    //@own: the content with the observer for its scroll view
    Element body() const {
        observer.Get()->action = action;
        return Changed<Components::NearestScrollKey>(Element(content), [own = observer.Get()](Components::NearestScroll& nearest) { nearest.observers.push_back(own); });
    }
};

struct SafeAreaView {
    Element content;
    EdgeSet edges;
    //@own: what the content is over it has no more inset by
    Element body() const {
        const double under = Env<UnderTopBarKey>();
        const EdgeInsets in = Env<SafeAreaInsetsKey>();
        const EdgeInsets left{edges & EdgeSet::Top ? 0.0 : in.top, edges & EdgeSet::Leading ? 0.0 : in.leading, edges & EdgeSet::Bottom ? 0.0 : in.bottom, edges & EdgeSet::Trailing ? 0.0 : in.trailing};
        return CustomLayout(IgnoresSafeAreaLayout(edges, under), Element(content).Environment<UnderTopBarKey>(edges & EdgeSet::Top ? 0.0 : under).Environment<SafeAreaInsetsKey>(left));
    }
};

} // namespace

//@re D SwiftUI View.scrollTargetBehavior(_:)
Element Element::ScrollTargetBehavior(Runtime::ScrollTargetBehavior behavior) && {
    return Changed<Components::ScrollSettingsKey>(std::move(*this), [behavior = std::move(behavior)](Components::ScrollSettings& s) { s.behavior = behavior; });
}
//@re D SwiftUI View.scrollIndicators(_:axes:)
Element Element::ScrollIndicators(ScrollIndicatorVisibility visibility, bool horizontal, bool vertical) && {
    return Changed<Components::ScrollSettingsKey>(std::move(*this), [=](Components::ScrollSettings& s) {
        if (horizontal) s.indicatorsAcross = visibility;
        if (vertical) s.indicatorsDown = visibility;
    });
}
//@re D SwiftUI View.scrollDisabled(_:)
Element Element::ScrollDisabled(bool disabled) && {
    return Changed<Components::ScrollSettingsKey>(std::move(*this), [disabled](Components::ScrollSettings& s) { s.disabled = s.disabled || disabled; });
}
//@re D SwiftUI View.scrollBounceBehavior(_:axes:)
Element Element::ScrollBounceBehavior(Runtime::ScrollBounceBehavior behavior, bool horizontal, bool vertical) && {
    return Changed<Components::ScrollSettingsKey>(std::move(*this), [=](Components::ScrollSettings& s) {
        if (horizontal) s.bounceAcross = behavior;
        if (vertical) s.bounceDown = behavior;
    });
}
//@re D SwiftUI View.contentMargins(_:_:for:)
Element Element::ContentMargins(EdgeSet edges, double length, ContentMarginPlacement placement) && {
    return Changed<Components::NearestScrollKey>(std::move(*this), [=](Components::NearestScroll& nearest) {
        const auto set = [&](EdgeInsets& insets) {
            if (edges & EdgeSet::Top) insets.top = length;
            if (edges & EdgeSet::Leading) insets.leading = length;
            if (edges & EdgeSet::Bottom) insets.bottom = length;
            if (edges & EdgeSet::Trailing) insets.trailing = length;
        };
        if (placement != ContentMarginPlacement::ScrollIndicators) set(nearest.content);
        if (placement == ContentMarginPlacement::ScrollIndicators) set(nearest.indicators);
    });
}
//@re D SwiftUI View.scrollPosition(id:anchor:)
Element Element::ScrollPosition(Binding<std::optional<std::string>> id, std::optional<UnitPoint> anchor) && {
    return Changed<Components::NearestScrollKey>(std::move(*this), [held = std::make_shared<const Binding<std::optional<std::string>>>(std::move(id)), anchor](Components::NearestScroll& nearest) { nearest.position = held, nearest.anchor = anchor; });
}
//@re D SwiftUI View.onScrollPhaseChange(_:)
Element Element::OnScrollPhaseChange(std::function<void(ScrollMotion, ScrollMotion)> action) && {
    Element own = std::move(*this);
    return Element(PhaseView{own, std::move(action)}).Carrying(own);
}
//@re D SwiftUICore View.ignoresSafeArea(_:edges:)
Element Element::IgnoresSafeArea(EdgeSet edges) && {
    Element own = std::move(*this);
    return Element(SafeAreaView{own, edges}).Carrying(own);
}

} // namespace Glassier::Runtime
