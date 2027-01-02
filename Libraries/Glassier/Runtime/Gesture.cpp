#include "Node.h"
#include "Recognizer.h"

#include <Glassier/Runtime/KeyBindings.h>

#include <Glassier/Runtime/Gesture.h>
#include <Glassier/Runtime/View.h>

#include <algorithm>
#include <cmath>
#include <iterator>
#include <limits>
#include <numbers>
#include <utility>

namespace Glassier::Runtime {

// A time before the last is left out; the same time replaces the newest sample.
//@re D SwiftUICore VelocitySampler.addSample(_:time:)
void VelocitySampler::Add(Point at, double time) {
    if (count_ != 0) {
        Sample& last = samples_[count_ - 1];
        if (time < last.time) return;
        if (time - last.time <= std::numeric_limits<double>::epsilon()) {
            last.at = at;
            return;
        }
    }
    if (count_ == samples_.size()) samples_[0] = samples_[1], samples_[1] = samples_[2], --count_;
    samples_[count_++] = {at, time};
}

//@re D SwiftUICore VelocitySampler.velocity.getter
Point VelocitySampler::Velocity() const {
    constexpr double kPreviousWeight = 0.75;
    const auto between = [](const Sample& a, const Sample& b) { return Point{(b.at.x - a.at.x) / (b.time - a.time), (b.at.y - a.at.y) / (b.time - a.time)}; };
    if (count_ < 2) return {};
    const Point older = between(samples_[0], samples_[1]);
    if (count_ == 2) return older;
    const Point newer = between(samples_[1], samples_[2]);
    return {newer.x + (older.x - newer.x) * kPreviousWeight, newer.y + (older.y - newer.y) * kPreviousWeight};
}

namespace {

constexpr double kBetweenTaps = 0.35;   // RepeatGesture.maximumDelay

//@own: whether a point is in a rectangle
bool Within(const Rect& r, Point p) { return p.x >= r.x && p.y >= r.y && p.x < r.x + r.width && p.y < r.y + r.height; }

//@own: a point of the body in a modifier's view
Point Local(const ResponderLink& link, Point body) {
    const Point p = link.transform ? link.transform->Inverse()(body) : body;
    return {p.x - link.frame.x, p.y - link.frame.y};
}

//@own: whether a chain holds a modifier that asks for something
template <class Asks>
const ResponderLink* FirstOf(const ResponderLink* link, const Asks& asks) {
    for (; link; link = link->around.get())
        if (asks(*link)) return link;
    return nullptr;
}

//@own: a modifier with a gesture that may be recognized
bool HasGesture(const ResponderLink& link) { return link.enabled && link.responder->gesture.has_value(); }

//@own: one with a gesture for two fingers
bool HasTransform(const ResponderLink& link) { return link.enabled && link.responder->transform.has_value(); }

} // namespace

//@own: the front place under a point that asks for something
template <class Asks>
const InputRouter::Spot* InputRouter::SpotAt(Point p, const Asks& asks) const {
    for (auto it = spots_.rbegin(); it != spots_.rend(); ++it) {
        if (it->outer && !Within(*it->outer, p)) continue;
        if (const Point in = it->Into(p); !Within(it->frame, in) || (it->viewport && !Within(*it->viewport, in))) continue;
        if (asks(*it)) return &*it;
    }
    return nullptr;
}

//@own: whether a place's control is hit there
bool InputRouter::ControlHit(const Spot& spot, Point body) {
    const Point p = spot.Into(body);
    return spot.handler && spot.handler->Contains({p.x - spot.frame.x, p.y - spot.frame.y}, {spot.frame.width, spot.frame.height});
}

//@own: a modifier around any of the places, by its node
const ResponderLink* InputRouter::LinkOf(std::uint64_t node) const {
    for (const Spot& spot : spots_)
        if (const ResponderLink* link = FirstOf(spot.responders.get(), [&](const ResponderLink& l) { return l.node == node; })) return link;
    return nullptr;
}

//@own: the gestures and the hover go on in the views as they were laid out last; those whose view has gone are over
void InputRouter::FollowResponders() {
    if (recognizers_.empty() && hoveredLinks_.empty()) return;
    std::erase_if(recognizers_, [&](Recognizer& r) {
        const ResponderLink* link = LinkOf(r.node);
        if (!link || !HasGesture(*link)) return true;
        r.frame = link->frame, r.responder = link->responder;
        r.back = link->transform ? std::optional(link->transform->Inverse()) : std::nullopt;
        return false;
    });
    std::erase_if(hoveredLinks_, [&](const std::uint64_t node) { return LinkOf(node) == nullptr; });
}

//@own: a point's value for a gesture
DragValue InputRouter::ValueOf(const Recognizer& r, Point point) const {
    return {time_, r.In(point), r.start, r.velocity.Velocity(), held_};
}

// The innermost view's first, a high priority one before all, the outermost first (AnyGestureResponder.isPrioritized(over:)). A control has its press
// before the views around it, but for those of high priority and the simultaneous ones.
//@re D SwiftUICore AnyGestureResponder.isPrioritized(over:)
void InputRouter::BeginGestures(const Spot* spot, bool control, Point point, KeyModifiers modifiers, std::vector<Call>& calls) {
    // A tap that waits for its next goes on where the next is in the same view.
    const ResponderLink* const chain = spot ? spot->responders.get() : nullptr;
    const bool goesOn = std::ranges::any_of(recognizers_, [&](const Recognizer& r) {
        return r.phase == Recognizer::Phase::Possible && r.taps > 0 && FirstOf(chain, [&](const ResponderLink& l) { return l.node == r.node; });
    });
    if (!goesOn) {
        FailAll(calls);
        std::vector<Recognizer> high, lifts, others;
        for (const ResponderLink* link = chain; link; link = link->around.get()) {
            if (!HasGesture(*link)) continue;
            const KeyModifiers& asked = link->responder->gesture->modifiers;
            if ((asked.shift && !modifiers.shift) || (asked.control && !modifiers.control) || (asked.option && !modifiers.option) || (asked.system && !modifiers.system)) continue;
            const GesturePriority priority = link->responder->priority;
            // A drag out of the view cancels the touches in it (DragLiftGestureRecognizer), a control's too.
            const bool lifts_ = static_cast<bool>(link->responder->gesture->lift);
            if (control && (!lifts_ || link->responder->gesture->row) && priority == GesturePriority::Default) continue;
            Recognizer r;
            r.node = link->node, r.frame = link->frame, r.responder = link->responder;
            if (link->transform) r.back = link->transform->Inverse();
            if (lifts_ && link->responder->gesture->lifts && !link->responder->gesture->lifts(r.In(point), {r.frame.width, r.frame.height})) continue;
            if (lifts_) lifts.push_back(std::move(r));
            else if (priority == GesturePriority::High) high.insert(high.begin(), std::move(r));
            else others.push_back(std::move(r));
        }
        recognizers_ = std::move(high);
        std::ranges::move(lifts, std::back_inserter(recognizers_));
        std::ranges::move(others, std::back_inserter(recognizers_));
    }
    for (Recognizer& r : recognizers_) {
        if (r.phase != Recognizer::Phase::Possible) continue;
        r.down = true, r.from = point, r.start = r.In(point), r.deadline.reset(), r.velocity = {};
        r.velocity.Add(r.start, time_);
        const Gesture& g = *r.responder->gesture;
        if (g.kind == Gesture::Kind::LongPress) {
            r.deadline = time_ + g.minimumDuration;
            if (g.pressing) calls.push_back([pressing = g.pressing] { pressing(true); });
        }
    }
    for (std::size_t i = 0; i < recognizers_.size(); ++i)
        if (const Recognizer& r = recognizers_[i]; r.responder->gesture->kind == Gesture::Kind::Drag && r.responder->gesture->minimumDistance <= 0.0) Recognize(i, point, calls);
}

// A drag begins at its least distance and never looks at it again; a long press fails at its greatest.
//@re D SwiftUI SpatialDragGesture.phase(state:event:)
void InputRouter::MoveGestures(Point point, std::vector<Call>& calls) {
    for (std::size_t i = 0; i < recognizers_.size(); ++i) {
        Recognizer& r = recognizers_[i];
        if (!r.down) continue;
        const Gesture& g = *r.responder->gesture;
        const Point in = r.In(point);
        r.velocity.Add(in, time_);
        const double moved = std::hypot(in.x - r.start.x, in.y - r.start.y);
        if (r.phase == Recognizer::Phase::Active) {
            const DragValue value = ValueOf(r, point);
            if (g.changed) calls.push_back([changed = g.changed, value] { changed(value); });
            if (g.updating) calls.push_back([updating = g.updating, value] { updating(&value); });
        } else if (r.phase == Recognizer::Phase::Possible) {
            const bool far = g.row ? std::fabs(in.x - r.start.x) >= g.rowAcross || std::fabs(in.y - r.start.y) > 3.0 : moved >= g.minimumDistance;
            if (g.kind == Gesture::Kind::Drag && far) Recognize(i, point, calls);
            else if (g.kind == Gesture::Kind::LongPress && moved >= g.maximumDistance) Fail(r, calls);
        }
    }
    Settle(point, calls);
}

//@re D SwiftUICore RepeatGesture
void InputRouter::EndGestures(Point point, std::vector<Call>& calls) {
    for (std::size_t i = 0; i < recognizers_.size(); ++i) {
        Recognizer& r = recognizers_[i];
        if (!std::exchange(r.down, false)) continue;
        const Gesture& g = *r.responder->gesture;
        if (r.phase == Recognizer::Phase::Active) {
            r.phase = Recognizer::Phase::Over;
            const DragValue value = ValueOf(r, point);
            if (g.ended) calls.push_back([ended = g.ended, value] { ended(value); });
            if (g.updating) calls.push_back([updating = g.updating] { updating(nullptr); });
        } else if (r.phase == Recognizer::Phase::Possible) {
            if (g.kind != Gesture::Kind::Tap || !Within({0.0, 0.0, r.frame.width, r.frame.height}, r.In(point))) {
                Fail(r, calls);
                continue;
            }
            if (++r.taps < g.count) r.deadline = time_ + kBetweenTaps;
            else r.phase = Recognizer::Phase::Waiting;
        }
    }
    Settle(point, calls);
}

//@own: the gestures of a press that something else has taken
void InputRouter::FailAll(std::vector<Call>& calls) {
    // A tap that only waited for another not to come has its time.
    for (Recognizer& r : recognizers_)
        if (r.phase == Recognizer::Phase::Possible) Fail(r, calls);
    Settle(std::nullopt, calls);
    for (Recognizer& r : recognizers_)
        if (r.phase != Recognizer::Phase::Over) Fail(r, calls);
    recognizers_.clear();
}

//@own: a gesture that is over with nothing recognized, or taken away
void InputRouter::Fail(Recognizer& r, std::vector<Call>& calls) {
    const Recognizer::Phase was = std::exchange(r.phase, Recognizer::Phase::Over);
    const Gesture& g = *r.responder->gesture;
    if (g.kind == Gesture::Kind::LongPress && was == Recognizer::Phase::Possible && g.pressing) calls.push_back([pressing = g.pressing] { pressing(false); });
    if (was == Recognizer::Phase::Active && g.updating) calls.push_back([updating = g.updating] { updating(nullptr); });
}

// The others of the press fail with it, but for the simultaneous ones (AnyGestureResponder.canPrevent(_:)).
//@re D SwiftUICore AnyGestureResponder.canPrevent(_:)
void InputRouter::Recognize(std::size_t at, std::optional<Point> point, std::vector<Call>& calls) {
    Recognizer& r = recognizers_[at];
    const Gesture& g = *r.responder->gesture;
    const bool simultaneous = r.responder->priority == GesturePriority::Simultaneous;
    if (!simultaneous) {
        for (std::size_t i = 0; i < recognizers_.size(); ++i)
            if (i != at && recognizers_[i].phase != Recognizer::Phase::Over && recognizers_[i].responder->priority != GesturePriority::Simultaneous) Fail(recognizers_[i], calls);
        // A press that a gesture of high priority has taken from its control.
        if (const Target* pressed = Find(pressed_)) {
            pressed_.reset();
            calls.push_back([handler = pressed->handler, frame = pressed->frame, where = pressed->Into(point.value_or(r.from)), clicks = clicks_] {
                handler->OnPointer(PointerPhase::Cancel, {where.x - frame.x, where.y - frame.y}, {frame.width, frame.height}, clicks, {});
            });
        }
    }
    if (g.lift) {
        r.phase = Recognizer::Phase::Over;
        lifted_ = DragLift{r.node, r.frame, r.back ? std::optional(r.back->Inverse()) : std::nullopt, r.from, g.lift};
        return;
    }
    const DragValue value = ValueOf(r, point.value_or(r.from));
    if (g.kind == Gesture::Kind::Drag) {
        r.phase = Recognizer::Phase::Active;
        if (g.changed) calls.push_back([changed = g.changed, value] { changed(value); });
        if (g.updating) calls.push_back([updating = g.updating, value] { updating(&value); });
        return;
    }
    r.phase = Recognizer::Phase::Over;
    if (g.kind == Gesture::Kind::LongPress && g.pressing) calls.push_back([pressing = g.pressing] { pressing(false); });
    if (g.ended) calls.push_back([ended = g.ended, value] { ended(value); });
}

// A tap waits for the ones of more taps to fail (AnyGestureResponder.shouldRequireFailure(of:)).
//@re D SwiftUICore AnyGestureResponder.shouldRequireFailure(of:)
void InputRouter::Settle(std::optional<Point> point, std::vector<Call>& calls) {
    for (std::size_t i = 0; i < recognizers_.size(); ++i) {
        const Recognizer& r = recognizers_[i];
        if (r.phase != Recognizer::Phase::Waiting) continue;
        const bool waits = r.responder->priority != GesturePriority::Simultaneous && std::ranges::any_of(recognizers_, [&](const Recognizer& other) {
            return other.phase == Recognizer::Phase::Possible && other.responder->priority != GesturePriority::Simultaneous && other.responder->gesture->kind == Gesture::Kind::Tap &&
                   other.responder->gesture->count > r.responder->gesture->count;
        });
        if (!waits) Recognize(i, point, calls);
    }
    if (std::ranges::none_of(recognizers_, [](const Recognizer& r) { return r.phase != Recognizer::Phase::Over; })) recognizers_.clear();
}

// The least change is looked at until it is passed, never again; the value is the whole way since the fingers began.
//@re D SwiftUI TouchBasedMagnifyGesture.update(state:childPhase:)
bool InputRouter::Transform(const TransformEvent& event) {
    std::vector<Call> calls;
    if (event.phase == TouchPhase::Began) {
        transforming_.clear();
        const Spot* spot = SpotAt(event.center, [](const Spot& s) { return FirstOf(s.responders.get(), HasTransform) != nullptr; });
        for (const ResponderLink* link = spot ? spot->responders.get() : nullptr; link; link = link->around.get()) {
            // The innermost of a kind has it.
            if (!link->enabled || !link->responder->transform ||
                std::ranges::any_of(transforming_, [&](const Transforming& t) { return t.responder->transform->kind == link->responder->transform->kind; }))
                continue;
            const Point in = link->transform ? link->transform->Inverse()(event.center) : event.center;
            transforming_.push_back({link->node, link->frame, link->responder, {in.x - link->frame.x, in.y - link->frame.y}, false, std::make_shared<VelocitySampler>()});
        }
    }
    for (Transforming& t : transforming_) {
        // The view as it was laid out last; one that has gone is told nothing more.
        const ResponderLink* link = LinkOf(t.node);
        if (!link || !link->responder->transform) continue;
        t.responder = link->responder, t.frame = link->frame;
        const TransformGesture& g = *t.responder->transform;
        const bool magnifies = g.kind == TransformGesture::Kind::Magnify;
        const double degrees = event.rotation * 180.0 / std::numbers::pi, amount = magnifies ? event.magnification : degrees;
        const bool over = event.phase == TouchPhase::Ended || event.phase == TouchPhase::Cancelled;
        if (!over) t.velocity->Add({amount, 0.0}, time_);
        if (!t.begun && std::abs(magnifies ? amount - 1.0 : amount) > g.minimumDelta) t.begun = true;
        if (!t.begun || event.phase == TouchPhase::Cancelled) continue;
        const TransformValue value{time_, event.magnification, degrees, t.velocity->Velocity().x, t.start,
                                   {t.frame.width > 0.0 ? t.start.x / t.frame.width : 0.0, t.frame.height > 0.0 ? t.start.y / t.frame.height : 0.0}};
        if (const auto& tell = over ? g.ended : g.changed) calls.push_back([tell, value] { tell(value); });
    }
    const bool takes = !transforming_.empty();
    if (event.phase == TouchPhase::Ended || event.phase == TouchPhase::Cancelled) transforming_.clear();
    Run(calls);
    return takes;
}

//@own: see the header
std::optional<double> InputRouter::Step(double now) {
    time_ = std::max(time_, now);
    std::vector<Call> calls;
    for (std::size_t i = 0; i < recognizers_.size(); ++i) {
        Recognizer& r = recognizers_[i];
        if (r.phase != Recognizer::Phase::Possible || !r.deadline || time_ < *r.deadline) continue;
        r.deadline.reset();
        if (r.responder->gesture->kind == Gesture::Kind::LongPress) Recognize(i, std::nullopt, calls);
        else Fail(r, calls);
    }
    if (!calls.empty() || std::ranges::any_of(recognizers_, [](const Recognizer& r) { return r.phase == Recognizer::Phase::Waiting; })) Settle(std::nullopt, calls);
    Run(calls);
    std::optional<double> next;
    for (const Recognizer& r : recognizers_)
        if (r.phase == Recognizer::Phase::Possible && r.deadline && (!next || *r.deadline < *next)) next = r.deadline;
    return next;
}

// Told only when it comes in or goes out; the continuous one at every move.
//@re D SwiftUI HoverResponder.updatePhase(_:)
void InputRouter::HoverResponders(std::optional<Point> point, std::vector<Call>& calls) {
    const auto hovers = [](const ResponderLink& l) { return l.enabled && (l.responder->hover || l.responder->hovering); };
    const Spot* spot = point ? SpotAt(*point, [&](const Spot& s) { return ControlHit(s, *point) || FirstOf(s.responders.get(), hovers); }) : nullptr;
    std::vector<std::uint64_t> now;
    for (const ResponderLink* link = spot ? spot->responders.get() : nullptr; link; link = link->around.get()) {
        if (!hovers(*link)) continue;
        now.push_back(link->node);
        if (link->responder->hover && std::ranges::find(hoveredLinks_, link->node) == hoveredLinks_.end()) calls.push_back([hover = link->responder->hover] { hover(true); });
        if (link->responder->hovering)
            calls.push_back([hovering = link->responder->hovering, at = Local(*link, *point)] { hovering(at); });
    }
    for (const std::uint64_t node : hoveredLinks_) {
        if (std::ranges::find(now, node) != now.end()) continue;
        const ResponderLink* left = LinkOf(node);
        if (!left) continue;
        if (left->responder->hover) calls.push_back([hover = left->responder->hover] { hover(false); });
        if (left->responder->hovering) calls.push_back([hovering = left->responder->hovering] { hovering(std::nullopt); });
    }
    hoveredLinks_ = std::move(now);
}

//@own: what was recognized, told once everything is known, as it may lay the views out again
bool InputRouter::Run(const std::vector<Call>& calls) {
    for (const Call& call : calls) call();
    return !calls.empty();
}

//@own: see the header
bool InputRouter::SecondaryPress(Point point) {
    const auto asks = [](const ResponderLink& l) { return l.enabled && l.responder->secondary; };
    const Spot* spot = SpotAt(point, [&](const Spot& s) { return FirstOf(s.responders.get(), asks) != nullptr; });
    if (!spot) return false;
    const ResponderLink& link = *FirstOf(spot->responders.get(), asks);
    const Point flat = link.transform ? link.transform->Inverse()(point) : point;
    const auto secondary = link.responder->secondary;
    secondary(point, {flat.x - link.frame.x, flat.y - link.frame.y}, {link.frame.width, link.frame.height});
    return true;
}

//@own: the destination a drag is over told, and the one it left
void InputRouter::AimDrag(const ResponderLink* link) {
    const std::optional<std::uint64_t> now = link ? std::optional(link->node) : std::nullopt;
    if (now == targeted_) return;
    std::vector<Call> calls;
    for (const Spot& spot : drops_)
        if (targeted_ == spot.node && spot.responders->responder->targeted) calls.push_back([targeted = spot.responders->responder->targeted] { targeted(false); });
    if (link && link->responder->targeted) calls.push_back([targeted = link->responder->targeted] { targeted(true); });
    targeted_ = now;
    Run(calls);
}

// Targeted from an entry it accepts until the drag leaves, ends or is let go there; a drop that is taken is a copy.
//@re D SwiftUI _PlatformDraggingDestinationView.draggingEntered(_:)
DropOperation InputRouter::Drop(DropPhase phase, Point point, const Transfer& transfer) {
    const Spot* over = nullptr;
    if (phase != DropPhase::Leave)
        for (auto it = drops_.rbegin(); it != drops_.rend() && !over; ++it) {
            if (it->outer && !Within(*it->outer, point)) continue;
            if (const Point in = it->Into(point); !Within(it->frame, in) || (it->viewport && !Within(*it->viewport, in))) continue;
            if (it->responders->enabled && it->responders->responder->accepts(transfer)) over = &*it;
        }
    dragging_.reset();
    if (!over) return AimDrag(nullptr), DropOperation::None;
    if (phase != DropPhase::Drop) dragging_ = Dragging{point, transfer};
    const std::shared_ptr<const ResponderLink> link = over->responders;
    const Point in = Local(*link, point);
    if (phase != DropPhase::Drop) AimDrag(link.get());
    const DropOperation would = link->responder->dropUpdated ? link->responder->dropUpdated(transfer, in) : DropOperation::Copy;
    if (phase != DropPhase::Drop) return would;
    AimDrag(nullptr);
    return would != DropOperation::None && link->responder->dropped && link->responder->dropped(transfer, in) ? would : DropOperation::None;
}

//@own: the drag's last place, told once more
void InputRouter::RepeatDrag() {
    if (const std::optional<Dragging> drag = dragging_) Drop(DropPhase::Over, drag->at, drag->transfer);
}

//@own: see the header
std::optional<InputRouter::HelpAt> InputRouter::Help(Point point) const {
    const auto asks = [](const ResponderLink& l) { return !l.responder->help.empty(); };
    const Spot* spot = SpotAt(point, [&](const Spot& s) { return ControlHit(s, point) || FirstOf(s.responders.get(), asks); });
    const ResponderLink* link = spot ? FirstOf(spot->responders.get(), asks) : nullptr;
    if (!link) return std::nullopt;
    return HelpAt{link->node, link->responder->help};
}

//@own: whether a press there is a control's or a gesture's
bool InputRouter::Takes(Point point) const {
    return SpotAt(point, [&](const Spot& s) { return ControlHit(s, point) || FirstOf(s.responders.get(), HasGesture); }) != nullptr;
}

// A drag of the content's own keeps its finger: here one around the press that is no row's and no drag out of the window.
//@re D UIKitCore -[UIScrollView touchesShouldCancelInContentView:]
InputRouter::TouchedAt InputRouter::Touched(Point point) const {
    const auto drags = [](const ResponderLink& l) { return HasGesture(l) && l.responder->gesture->kind == Gesture::Kind::Drag && !l.responder->gesture->row && !l.responder->gesture->lift && !l.responder->gesture->pointerOnly; };
    TouchedAt found;
    if (const Spot* spot = PressedSpot(point)) found.keeps = (ControlHit(*spot, point) && spot->handler->KeepsTouch()) || FirstOf(spot->responders.get(), drags) != nullptr;
    found.menu = SpotAt(point, [](const Spot& s) { return FirstOf(s.responders.get(), [](const ResponderLink& l) { return l.enabled && l.responder->secondary; }) != nullptr; }) != nullptr;
    found.pans = SpotAt(point, [](const Spot& s) { return s.handler && s.handler->TakesPan(); }) != nullptr;
    found.pansDown = SpotAt(point, [](const Spot& s) { return s.handler && s.handler->PansDown(); }) != nullptr;
    found.transforms = SpotAt(point, [](const Spot& s) { return FirstOf(s.responders.get(), HasTransform) != nullptr; }) != nullptr;
    return found;
}

//@own: the place of a press: the front one with a control or a gesture
const InputRouter::Spot* InputRouter::PressedSpot(Point point) const {
    return SpotAt(point, [&](const Spot& s) { return ControlHit(s, point) || FirstOf(s.responders.get(), HasGesture); });
}

namespace {

//@own: a responder of one gesture
Responder Of(Gesture gesture, GesturePriority priority) {
    Responder r;
    r.gesture = std::move(gesture), r.priority = priority;
    return r;
}

} // namespace

//@own: the modifier around the element, which answers for it
Element Element::Responds(Responder responder) && {
    const Element own = *this;
    return Element(std::make_shared<Detail::ResponderModel>(std::move(*this), std::make_shared<const Responder>(std::move(responder)))).Carrying(own);
}
//@re D SwiftUI View.gesture(_:)
Element Element::Gesture(Runtime::Gesture gesture) && { return std::move(*this).Responds(Of(std::move(gesture), GesturePriority::Default)); }
//@re D SwiftUI View.gesture(_:)
Element Element::Gesture(TransformGesture gesture) && {
    Responder r;
    r.transform = std::move(gesture);
    return std::move(*this).Responds(std::move(r));
}
//@re D SwiftUI View.highPriorityGesture(_:)
Element Element::HighPriorityGesture(Runtime::Gesture gesture) && { return std::move(*this).Responds(Of(std::move(gesture), GesturePriority::High)); }
//@re D SwiftUI View.simultaneousGesture(_:)
Element Element::SimultaneousGesture(Runtime::Gesture gesture) && { return std::move(*this).Responds(Of(std::move(gesture), GesturePriority::Simultaneous)); }
//@re D SwiftUI View.onTapGesture(count:perform:)
Element Element::OnTapGesture(std::function<void()> action, int count) && {
    return std::move(*this).Gesture(TapGesture(count).OnEnded([action = std::move(action)](const DragValue&) { action(); }));
}
//@re D SwiftUI View.onLongPressGesture(minimumDuration:maximumDistance:perform:onPressingChanged:)
Element Element::OnLongPressGesture(std::function<void()> action, LongPressOptions options, std::function<void(bool)> pressing) && {
    Runtime::Gesture gesture = LongPressGesture(options).OnEnded([action = std::move(action)](const DragValue&) { action(); });
    gesture.pressing = std::move(pressing);
    return std::move(*this).Gesture(std::move(gesture));
}
//@re D SwiftUI View.onHover(perform:)
Element Element::OnHover(std::function<void(bool)> action) && {
    Responder r;
    r.hover = std::move(action);
    return std::move(*this).Responds(std::move(r));
}
//@re D SwiftUI View.onContinuousHover(coordinateSpace:perform:)
Element Element::OnContinuousHover(std::function<void(std::optional<Point>)> action) && {
    Responder r;
    r.hovering = std::move(action);
    return std::move(*this).Responds(std::move(r));
}
namespace {

// What stands behind a view that takes the focus: it is never hit itself, so the view's own controls and gestures have their presses.
class FocusGround final : public InputHandler {
public:
    //@own: no press is its own
    bool Contains(Point, Size) const override { return false; }
    //@own: a stop of Tab with full keyboard access and without
    bool Focusable() const override { return true; }
    //@own: a stop of Tab with full keyboard access and without
    bool AlwaysKeyView() const override { return true; }
    //@own: the press over the view
    bool FocusUnderPress() const override { return true; }
};

struct FocusableView {
    Element content;
    //@own: the view over a leaf of its size, which has the focus for it
    Element body() const {
        LeafOptions ground;
        ground.kind = "FocusGround";
        ground.sizing = [](const ProposedSize& p) { return Size{p.width.value_or(0.0), p.height.value_or(0.0)}; };
        ground.input = std::make_shared<FocusGround>();
        return Element(content).Background(Leaf(std::move(ground)));
    }
};

} // namespace

//@own: see the header
Element Element::Focusable(bool focusable) && {
    if (!focusable) return std::move(*this);
    const Element own = *this;
    return Element(FocusableView{std::move(*this)}).Carrying(own);
}
//@own: see the header
Element Element::Focused(Binding<bool> focused) && {
    Responder r;
    r.wantsFocus = [focused] { return focused.Get(); }, r.focused = focused.Setter();
    return std::move(*this).Responds(std::move(r));
}
//@own: see the header
Element Element::FocusEffectDisabled(bool disabled) && {
    if (!disabled) return std::move(*this);
    Responder r;
    r.noFocusEffect = true;
    return std::move(*this).Responds(std::move(r));
}
//@own: see the header
Element Element::OnKeyPress(std::function<bool(const KeyPress&)> action) && {
    Responder r;
    r.keys = std::move(action);
    return std::move(*this).Responds(std::move(r));
}
//@own: see the header
Element Element::OnKeyPress(Key key, std::function<bool()> action) && {
    return std::move(*this).OnKeyPress([key, action = std::move(action)](const KeyPress& press) { return press.key == key && action(); });
}
//@own: a modifier whose keys are asked for when a key is pressed
Element Element::KeyboardShortcut(std::optional<Runtime::KeyboardShortcut> shortcut) && {
    Responder r;
    r.shortcut = [shortcut] { return shortcut; };
    return std::move(*this).Responds(std::move(r));
}
//@own: see the header
Element Element::KeyboardShortcut(Runtime::KeyboardShortcut shortcut) && { return std::move(*this).KeyboardShortcut(std::optional(shortcut)); }
//@own: see the header
Element Element::KeyboardShortcut(Key key, KeyModifiers modifiers) && { return std::move(*this).KeyboardShortcut(std::optional(Runtime::KeyboardShortcut{key, modifiers})); }
//@own: see the header
Element Element::KeyCommand(std::string id) && { return std::move(*this).OnKeyCommand(std::move(id), {}); }
//@own: see the header
Element Element::OnKeyboardShortcut(Runtime::KeyboardShortcut shortcut, std::function<void()> action) && {
    Responder r;
    r.shortcut = [shortcut] { return std::optional(shortcut); }, r.shortcutAction = std::move(action);
    return std::move(*this).Responds(std::move(r));
}
//@own: see the header
Element Element::OnKeyCommand(std::string id, std::function<void()> action) && {
    Responder r;
    r.shortcut = [id = std::move(id)] { return ProgramKeyBindings().Get().Of(id); }, r.shortcutAction = std::move(action);
    return std::move(*this).Responds(std::move(r));
}
//@re D SwiftUI View.help(_:)
Element Element::Help(std::string text) && {
    Responder r;
    r.help = std::move(text);
    return std::move(*this).Responds(std::move(r));
}
// The mouse's least distance is one point, with no time to wait (DragLiftGestureRecognizer's init, 0x19a902d9c; a finger's 0.325 seconds are not
// taken up, as touches come as the mouse here: seam TouchLift).
//@re D SwiftUI View.draggable(_:)
Element Element::Draggable(std::function<Transfer()> carries) && {
    Runtime::Gesture lift = DragGesture(1.0);
    lift.lift = std::move(carries);
    return std::move(*this).Gesture(std::move(lift));
}
//@re D SwiftUI View.dropDestination(for:action:isTargeted:)
Element Element::DropsOf(std::function<bool(const Transfer&)> accepts, std::function<bool(const Transfer&, Point)> dropped, std::function<void(bool)> targeted) && {
    Responder r;
    r.accepts = std::move(accepts), r.dropped = std::move(dropped), r.targeted = std::move(targeted);
    return std::move(*this).Responds(std::move(r));
}
//@re D SwiftUI View.onDrop(of:delegate:)
Element Element::OnDrop(DropDelegate delegate) && {
    Responder r;
    r.accepts = std::move(delegate.accepts), r.dropped = std::move(delegate.dropped), r.targeted = std::move(delegate.targeted), r.dropUpdated = std::move(delegate.updated);
    return std::move(*this).Responds(std::move(r));
}
//@re D SwiftUICore View.allowsHitTesting(_:)
Element Element::AllowsHitTesting(bool hits) && {
    Responder r;
    r.hits = hits;
    return std::move(*this).Responds(std::move(r));
}
//@re D SwiftUICore View.contentShape(_:eoFill:)
Element Element::ContentShape() && {
    Responder r;
    r.shape = true;
    return std::move(*this).Responds(std::move(r));
}

} // namespace Glassier::Runtime
