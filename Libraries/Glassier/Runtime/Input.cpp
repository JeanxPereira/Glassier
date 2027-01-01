#include "Recognizer.h"

#include <Glassier/Runtime/Input.h>

#include <Glassier/Runtime/View.h>

#include <algorithm>
#include <unordered_map>
#include <utility>
#include <vector>

namespace Glassier::Runtime {

//@own: a control is hit over its whole frame
bool InputHandler::Contains(Point, Size) const { return true; }
//@own: a control that takes no pointer
void InputHandler::OnPointer(PointerPhase, Point, Size, int, KeyModifiers) {}
//@own: a control that takes no key
bool InputHandler::OnKey(Key, KeyPhase, KeyModifiers) { return false; }
//@own: a control that takes no text
bool InputHandler::OnText(const std::string&) { return false; }
//@own: a control that shows no composition
void InputHandler::OnComposition(const std::string&, std::size_t) {}
//@own: a control Tab does not stop at
bool InputHandler::Focusable() const { return false; }
//@own: a control that edits no text
bool InputHandler::TakesText() const { return false; }
//@re D AppKit -[NSControl needsPanelToBecomeKey]
bool InputHandler::AlwaysKeyView() const { return TakesText(); }
//@own: a control a press leaves without the focus
bool InputHandler::FocusOnPress() const { return false; }
//@own: a press anywhere in a field edits it
bool InputHandler::PressEdits(Point, Size) const { return true; }
//@own: a control with no edge to drag
std::optional<ResizeCursor> InputHandler::Resizes(Point, Size) const { return std::nullopt; }
//@own: a control has the focus by its own press or not at all
bool InputHandler::FocusUnderPress() const { return false; }
//@own: a control that shows no focus
void InputHandler::OnFocus(bool) {}
//@own: a control leaves the shortcuts to the window
bool InputHandler::TakesShortcuts() const { return false; }

//@own: the whole leaf
InputHandler::FocusShape InputHandler::Focus(Size size) const { return {{0.0, 0.0, size.width, size.height}, 0.0}; }
//@own: a control with nothing timed
std::optional<double> InputHandler::Wake(double) { return std::nullopt; }
//@own: a handler that takes no pan
bool InputHandler::OnPan(const ScrollEvent&, double) { return false; }
//@own: no text, no caret
std::optional<Rect> InputHandler::Caret(Size) const { return std::nullopt; }

//@own: no list yet
InputRouter::InputRouter() = default;
//@own: with what it follows
InputRouter::~InputRouter() = default;
//@own: with what it follows
InputRouter::InputRouter(InputRouter&&) noexcept = default;
//@own: with what it follows
InputRouter& InputRouter::operator=(InputRouter&&) noexcept = default;

//@own: a control's press, or a gesture's
bool InputRouter::Pressing() const {
    return pressed_.has_value() || std::ranges::any_of(recognizers_, [](const Recognizer& r) { return r.down; });
}

//@own: the handlers of the list and where their leaves are
void InputRouter::SetList(const DrawList& list, Point origin) {
    targets_.clear(), spots_.clear(), drops_.clear(), equivalents_.clear();
    const auto moved = [&](const Rect& r) { return Rect{origin.x + r.x, origin.y + r.y, r.width, r.height}; };
    for (const DrawItem& item : list) {
        if (item.leaving) continue;
        std::shared_ptr<const DrawItem> leaf;
        for (std::shared_ptr<const ResponderLink> link = item.responders; link; link = link->around)
            if (link->responder->shortcut || link->responder->equivalents) equivalents_.push_back({link, leaf ? leaf : leaf = std::make_shared<const DrawItem>(item)});
        const std::optional<Rect> viewport = item.viewport ? std::optional(moved(*item.viewport)) : std::nullopt;
        const std::optional<DrawTransform> transform = item.transform ? std::optional(item.transform->About(origin)) : std::nullopt;
        const std::optional<Rect> outer = item.outerClip ? std::optional(moved(item.outerClip->frame)) : std::nullopt;
        if (item.input) targets_.push_back({item.node, moved(item.frame), viewport, item.input, item.hits, transform, outer, item.mirrored, item.rightToLeft, item.responders});
        if (item.hits && (item.input || item.responders)) (item.drops ? drops_ : spots_).push_back({item.node, moved(item.frame), viewport, item.input, item.responders, transform, outer});
    }
    // Leaves under one modifier have the same link: each is moved once.
    if (origin.x != 0.0 || origin.y != 0.0) {
        std::unordered_map<const ResponderLink*, std::shared_ptr<const ResponderLink>> made;
        const auto placed = [&](auto& self, const std::shared_ptr<const ResponderLink>& link) -> std::shared_ptr<const ResponderLink> {
            if (!link) return nullptr;
            if (const auto known = made.find(link.get()); known != made.end()) return known->second;
            ResponderLink out = *link;
            if (out.transform) out.transform = out.transform->About(origin);
            out.frame = moved(link->frame), out.around = self(self, link->around);
            return made[link.get()] = std::make_shared<const ResponderLink>(std::move(out));
        };
        for (std::vector<Spot>* spots : {&spots_, &drops_})
            for (Spot& spot : *spots) spot.responders = placed(placed, spot.responders);
    }
    FollowResponders();
    if (targeted_ && std::ranges::none_of(drops_, [&](const Spot& s) { return s.node == *targeted_; })) targeted_.reset();
    for (std::optional<std::uint64_t>* held : {&hovered_, &pressed_, &focused_, &lastHit_})
        if (Find(*held) == nullptr) held->reset();
    FollowFocus();
}

namespace {

//@own: whether a modifier is among those around a leaf
bool Around(const ResponderLink* link, std::uint64_t node) {
    for (; link; link = link->around.get())
        if (link->node == node) return true;
    return false;
}

} // namespace

//@own: the focus where the bindings say; one that asks for it has it before one that gives it up
void InputRouter::FollowFocus() {
    const Target* held = Find(focused_);
    std::optional<std::uint64_t> next = focused_;
    for (const Target& target : targets_) {
        if (!target.handler->FocusUnderPress() && !target.handler->FocusOnPress() && !target.handler->TakesText() && !target.handler->Focusable()) continue;
        for (const ResponderLink* link = target.responders.get(); link; link = link->around.get()) {
            if (!link->responder->wantsFocus || !link->enabled) continue;
            const bool wants = link->responder->wantsFocus(), has = held && Around(held->responders.get(), link->node);
            if (wants && !has) return Focus(target.node);
            if (!wants && has) next.reset();
        }
    }
    if (next != focused_) Focus(next);
}

//@own: a node's target
const InputRouter::Target* InputRouter::Find(std::optional<std::uint64_t> node) const {
    if (!node) return nullptr;
    const auto it = std::find_if(targets_.begin(), targets_.end(), [&](const Target& t) { return t.node == *node; });
    return it == targets_.end() ? nullptr : &*it;
}

//@own: the front target under a point: the last in tree order
const InputRouter::Target* InputRouter::At(Point body) const {
    for (auto it = targets_.rbegin(); it != targets_.rend(); ++it) {
        const Rect& f = it->frame;
        Point p = body;
        const auto within = [&](const Rect& r) { return p.x >= r.x && p.y >= r.y && p.x < r.x + r.width && p.y < r.y + r.height; };
        if (!it->hits || (it->outer && !within(*it->outer))) continue;
        p = it->Into(body);
        if (!within(f) || (it->viewport && !within(*it->viewport))) continue;
        if (it->handler->Contains(it->Local(p), {f.width, f.height})) return &*it;
    }
    return nullptr;
}

//@own: the front view under a point that takes the focus of a press no control has
const InputRouter::Target* InputRouter::Under(Point body) const {
    for (auto it = targets_.rbegin(); it != targets_.rend(); ++it) {
        if (!it->hits || !it->handler->FocusUnderPress()) continue;
        Point p = body;
        const auto within = [&](const Rect& r) { return p.x >= r.x && p.y >= r.y && p.x < r.x + r.width && p.y < r.y + r.height; };
        if (it->outer && !within(*it->outer)) continue;
        p = it->Into(body);
        if (within(it->frame) && (!it->viewport || within(*it->viewport))) return &*it;
    }
    return nullptr;
}

//@own: an event in the target's coordinates; the handler is held while it runs, as it may replace the list
void InputRouter::Tell(const Target& target, PointerPhase phase, Point body, int clicks, KeyModifiers modifiers) const {
    const Point local = target.Local(target.Into(body));
    const std::shared_ptr<InputHandler> handler = target.handler;
    const Size size{target.frame.width, target.frame.height};
    handler->OnPointer(phase, local, size, clicks, modifiers);
}

//@own: the pointer over another target: the one it left is told
void InputRouter::Hover(const Target* target, Point point, KeyModifiers modifiers) {
    const std::optional<std::uint64_t> now = target ? std::optional<std::uint64_t>(target->node) : std::nullopt;
    if (now == hovered_) return;
    const Target* left = Find(hovered_);
    hovered_ = now;
    if (left) Tell(*left, PointerPhase::Leave, point, clicks_, modifiers);
}

// A press is its hit view's until the release (_lastLeftHit, +272), with no hit test in between. The second click of a double click
// is the first one's view's without a hit test (_hitTestForLeftMouseDownEvent:, a click count of exactly 2); the view is made the
// first responder before it is told, at a click count of 1 only (the block at 0x18adf48e0).
//@re D AppKit _handleLeftMouseDownEvent:isDelayedEvent:
bool InputRouter::Route(PointerPhase phase, Point point, int clicks, KeyModifiers modifiers) {
    if (phase == PointerPhase::Leave || phase == PointerPhase::Cancel) {
        // A press goes on outside the window (the host holds the capture); a cancel ends it.
        if (pressed_ && phase == PointerPhase::Leave) return false;
        const Target* pressed = Find(pressed_);
        pressed_.reset();
        if (pressed) Tell(*pressed, PointerPhase::Cancel, point, clicks_, modifiers);
        const bool had = pressed || hovered_;
        Hover(nullptr, point, modifiers);
        return had;
    }
    if (const Target* pressed = Find(pressed_)) {
        if (phase == PointerPhase::Up) pressed_.reset();
        Tell(*pressed, phase == PointerPhase::Move ? PointerPhase::Drag : phase, point, clicks_, modifiers);
        if (phase == PointerPhase::Up) Hover(At(point), point, modifiers);
        return true;
    }
    const Target* target = At(point);
    const bool had = hovered_.has_value();
    Hover(target, point, modifiers);
    if (phase == PointerPhase::Down) {
        if (const Target* last = clicks == 2 ? Find(lastHit_) : nullptr) target = last;
        lastHit_ = target ? std::optional<std::uint64_t>(target->node) : std::nullopt;
    }
    if (target == nullptr) return had;
    if (phase == PointerPhase::Down) {
        clicks_ = clicks;
        pressed_ = target->node;
        const Point local = target->Local(target->Into(point));
        const bool takes = (target->handler->TakesText() && target->handler->PressEdits(local, {target->frame.width, target->frame.height})) || target->handler->FocusOnPress();
        if (clicks == 1 && takes) Focus(target->node);
    }
    Tell(*target, phase, point, clicks_, modifiers);
    return true;
}

// The gestures see an event before the control does: one of high priority takes the press from it.
//@own: an event to the gestures of the views around, the hover, and the control
bool InputRouter::Pointer(PointerPhase phase, Point point, int clicks, KeyModifiers modifiers) {
    std::vector<Call> calls;
    held_ = modifiers;
    const bool held = Pressing();
    bool controls = true;   // whether the event is the controls' too
    if (phase == PointerPhase::Down) {
        const Spot* spot = PressedSpot(point);
        const bool control = spot && ControlHit(*spot, point);
        BeginGestures(spot, control || (clicks == 2 && Find(lastHit_) != nullptr), point, modifiers, calls);
        // A gesture in front of a control has the press, but for one that goes along with the others and for a drag out of a view, which takes it from the control when it begins.
        controls = !spot || control || (clicks == 2 && lastHit_) || (!recognizers_.empty() && std::ranges::all_of(recognizers_, [](const Recognizer& r) { return r.responder->gesture->row || r.responder->gesture->lift || r.responder->priority == GesturePriority::Simultaneous; }));
        if (!controls) lastHit_.reset();
        if (const Target* under = clicks == 1 && !control ? Under(point) : nullptr) Focus(under->node);
    } else if (phase == PointerPhase::Move || phase == PointerPhase::Drag) {
        MoveGestures(point, calls);
    } else if (phase == PointerPhase::Up) {
        EndGestures(point, calls);
    } else if (phase == PointerPhase::Cancel) {
        FailAll(calls);
    }
    if (phase == PointerPhase::Leave || phase == PointerPhase::Cancel) {
        if (!held || phase == PointerPhase::Cancel) HoverResponders(std::nullopt, calls);
    } else if (!held || phase == PointerPhase::Up) {
        HoverResponders(point, calls);
    }
    const bool told = Run(calls);
    if (!controls) return true;
    // A press that is a gesture's goes to no control, not even its release; what is under the pointer then is only hovered.
    if (held && !pressed_ && (phase == PointerPhase::Move || phase == PointerPhase::Drag)) return true;
    if (held && !pressed_ && phase == PointerPhase::Up) phase = PointerPhase::Move;
    return Route(phase, point, clicks, modifiers) || told || held;
}

//@own: the first responder changed, both told
void InputRouter::Focus(std::optional<std::uint64_t> node) {
    if (node == focused_ || (node && Find(node) == nullptr)) return;
    const Target* left = Find(focused_);
    const Target* taken = Find(node);
    const std::shared_ptr<InputHandler> from = left ? left->handler : nullptr, to = taken ? taken->handler : nullptr;
    // The bindings around the one it leaves and the one it comes to, but for those around both.
    const std::shared_ptr<const ResponderLink> before = left ? left->responders : nullptr, after = taken ? taken->responders : nullptr;
    focused_ = node;
    if (from) from->OnFocus(false);
    for (const ResponderLink* link = before.get(); link; link = link->around.get())
        if (link->responder->focused && !Around(after.get(), link->node)) link->responder->focused(false);
    if (to) to->OnFocus(true);
    for (const ResponderLink* link = after.get(); link; link = link->around.get())
        if (link->responder->focused && !Around(before.get(), link->node)) link->responder->focused(true);
}

//@own: a command's focus to the first text leaf
bool InputRouter::FocusText() {
    for (const Target& target : targets_)
        if (target.handler && target.handler->TakesText()) {
            Focus(target.node);
            return true;
        }
    return false;
}

//@own: a new window's focus to its list
bool InputRouter::FocusList() {
    for (const Target& target : targets_)
        if (target.handler && target.handler->FocusOnPress() && !target.handler->TakesText()) {
            Focus(target.node);
            return true;
        }
    return false;
}

// A key down is the first responder's keyDown: first; what it leaves comes to the window's keyDown:, whose keyboard-UI table
// (KeyboardUIActions, 0x1e0709e98) makes Tab selectNextKeyView: and Shift-Tab selectPreviousKeyView: with no test of the other
// modifiers. With Control down the table is asked before the responder. The table's other entries (the arrows, the page keys, Escape,
// Space) are actions sent up the responder chain: the handlers' own here.
//@re D AppKit _routeKeyDownEvent
bool InputRouter::KeyEvent(Key key, KeyPhase phase, KeyModifiers modifiers) {
    const bool tab = key == Key::Tab && phase != KeyPhase::Up;
    // A command's keys are the window's before the first responder's; Return and Escape are the first responder's before a button's.
    const bool command = modifiers.control || modifiers.option || modifiers.system || (key >= Key::F1 && key <= Key::F20);
    if (command && KeyEquivalent(key, phase, modifiers)) return true;
    if (tab && modifiers.control) return SelectKeyView(modifiers.shift);
    if (const Target* target = Find(focused_)) {
        const std::shared_ptr<InputHandler> handler = target->handler;
        const std::shared_ptr<const ResponderLink> around = target->responders;
        // A control's own right is its left there; a text's arrows follow its letters.
        Key own = key;
        if (target->mirrored && !handler->TakesText() && (key == Key::Left || key == Key::Right)) own = key == Key::Left ? Key::Right : Key::Left;
        if (handler->OnKey(own, phase, modifiers)) return true;
        for (const ResponderLink* link = phase == KeyPhase::Up ? nullptr : around.get(); link; link = link->around.get())
            if (link->enabled && link->responder->keys && link->responder->keys({key, phase, modifiers})) return true;
    }
    if (!command && KeyEquivalent(key, phase, modifiers)) return true;
    return tab && SelectKeyView(modifiers.shift);
}

//@own: the views in the list's order; of those with the keys the first that has something to do does it
bool InputRouter::KeyEquivalent(Key key, KeyPhase phase, KeyModifiers modifiers) {
    if (phase != KeyPhase::Down) return false;
    if (const Target* const target = Find(focused_); target != nullptr && target->handler->TakesShortcuts()) {
        const std::shared_ptr<InputHandler> handler = target->handler;
        return handler->OnKey(key, phase, modifiers);
    }
    const KeyboardShortcut pressed{key, modifiers};
    for (const Equivalent& each : std::vector(equivalents_)) {
        if (!each.link->enabled) continue;
        if (each.link->responder->equivalents && each.link->responder->equivalents(pressed)) return true;
        if (!each.link->responder->shortcut || each.link->responder->shortcut() != pressed) continue;
        if (each.link->responder->shortcutAction) return each.link->responder->shortcutAction(), true;
        if (each.leaf->describe == nullptr) continue;
        AccessibilityNode control;
        each.leaf->describe(*each.leaf, control);
        if (control.enabled && control.press) return control.press(), true;
    }
    return false;
}

namespace {

// One of two sibling views before the other: the upper when it is wholly above, else the one that begins first (from right to left the one
// whose right edge is farther right), else the upper.
//@re D AppKit -[NSView compareGeometry:]
bool ComesBefore(const Rect& a, const Rect& b, bool rightToLeft) {
    if (a.y + a.height <= b.y) return true;
    if (b.y + b.height <= a.y) return false;
    const double from = rightToLeft ? b.x + b.width : a.x, to = rightToLeft ? a.x + a.width : b.x;
    return from != to ? from < to : a.y < b.y;
}

} // namespace

// What accepts the focus with full keyboard access, a text field or a list without it.
//@re D AppKit -[NSView canBecomeKeyView]
bool InputRouter::Stops(const Target& target) const { return target.handler->AlwaysKeyView() || (fullKeyboardAccess_ && target.handler->Focusable()); }

// The controls Tab stops at, and the first responder, in the order of their places; a scroll view's are together at its place. The comparison is no strict order (three views may go around), so each is put in by hand from the end.
//@re D AppKit -[NSView _recursiveSetDefaultKeyViewLoop]
std::vector<const InputRouter::Target*> InputRouter::KeyLoop() const {
    struct Place {
        Rect frame;
        bool rightToLeft;
        const Target* view;
    };
    struct Group {
        Rect frame;
        bool rightToLeft, scrolls;
        std::vector<Place> views;
    };
    const auto put = [](auto& into, auto one) {
        auto at = into.end();
        while (at != into.begin() && ComesBefore(one.frame, std::prev(at)->frame, one.rightToLeft && std::prev(at)->rightToLeft)) --at;
        into.insert(at, std::move(one));
    };
    std::vector<Group> found;
    for (const Target& target : targets_) {
        if (target.node != focused_ && !Stops(target)) continue;
        const Place place{target.transform ? target.transform->Around(target.frame) : target.frame, target.rightToLeft, &target};
        const auto same = std::ranges::find_if(found, [&](const Group& group) { return group.scrolls && target.viewport && group.frame == *target.viewport; });
        if (same != found.end()) put(same->views, place);
        else found.push_back({target.viewport.value_or(place.frame), target.rightToLeft, target.viewport.has_value(), {place}});
    }
    std::vector<Group> groups;
    for (Group& group : found) put(groups, std::move(group));
    std::vector<const Target*> loop;
    for (const Group& group : groups)
        for (const Place& place : group.views) loop.push_back(place.view);
    return loop;
}

//@own: see the header
bool InputRouter::EnterKeyLoop(bool previous) {
    std::vector<const Target*> loop = KeyLoop();
    std::erase_if(loop, [&](const Target* target) { return !Stops(*target); });
    if (loop.empty()) return false;
    Focus((previous ? loop.back() : loop.front())->node);
    return true;
}

// The next stop after the first responder, or the one before it, around the ends.
//@re D AppKit selectNextKeyView:
bool InputRouter::SelectKeyView(bool previous) {
    const std::vector<const Target*> loop = KeyLoop();
    const auto at = std::ranges::find_if(loop, [&](const Target* t) { return focused_ && t->node == *focused_; });
    const auto stays = at == loop.end() ? at : previous ? loop.begin() : std::prev(loop.end());
    if (at == loop.end() || at == stays) return (at == loop.end() || keyLoopCloses_) && EnterKeyLoop(previous);
    Focus((*(previous ? std::prev(at) : std::next(at)))->node);
    return true;
}

//@own: typed text to the first responder
bool InputRouter::Text(const std::string& utf8) {
    const Target* target = Find(focused_);
    if (target == nullptr) return false;
    const std::shared_ptr<InputHandler> handler = target->handler;
    return handler->OnText(utf8);
}

//@own: a composition to the first responder when it edits text
bool InputRouter::Composition(const std::string& utf8, std::size_t caret) {
    const Target* target = Find(focused_);
    if (target == nullptr || !target->handler->TakesText()) return false;
    const std::shared_ptr<InputHandler> handler = target->handler;
    handler->OnComposition(utf8, caret);
    return true;
}

//@own: whether typed text has somewhere to go
bool InputRouter::FocusTakesText() const {
    const Target* target = Find(focused_);
    return target != nullptr && target->handler->TakesText();
}

//@own: the first responder's caret, moved to the body
std::optional<Rect> InputRouter::Caret() const {
    const Target* target = Find(focused_);
    if (target == nullptr || !target->handler->TakesText()) return std::nullopt;
    std::optional<Rect> caret = target->handler->Caret({target->frame.width, target->frame.height});
    if (caret) caret = target->Out(*caret);
    if (caret && target->transform) caret = target->transform->Around(*caret);
    return caret;
}

//@own: where the first responder is
std::optional<Rect> InputRouter::FocusedFrame() const {
    const Target* target = Find(focused_);
    if (!target) return std::nullopt;
    return target->transform ? target->transform->Around(target->frame) : target->frame;
}

//@own: the first responder's ring in the body
std::optional<InputHandler::FocusShape> InputRouter::FocusRing() const {
    const Target* target = Find(focused_);
    if (target == nullptr) return std::nullopt;
    for (const ResponderLink* link = target->responders.get(); link; link = link->around.get())
        if (link->responder->noFocusEffect) return std::nullopt;
    InputHandler::FocusShape shape = target->handler->Focus({target->frame.width, target->frame.height});
    if (shape.frame.width <= 0.0 || shape.frame.height <= 0.0) return std::nullopt;
    shape.frame = target->Out(shape.frame);
    if (shape.scrollView && target->viewport) shape.frame = *target->viewport;
    else shape.viewport = target->viewport;
    shape.transform = target->transform;
    return shape;
}

//@own: whether the front target there edits text or has it selected
bool InputRouter::OverText(Point point) const {
    const Target* target = At(point);
    return target != nullptr && target->handler->SelectsText();
}

//@own: see the header
std::optional<ResizeCursor> InputRouter::Resizes(Point point) const {
    const Target* target = pressed_ ? Find(pressed_) : At(point);
    if (target == nullptr) return std::nullopt;
    const Rect& f = target->frame;
    std::optional<ResizeCursor> cursor = target->handler->Resizes(target->Local(target->Into(point)), {f.width, f.height});
    if (target->mirrored && cursor == ResizeCursor::OnlyLeft) return ResizeCursor::OnlyRight;
    if (target->mirrored && cursor == ResizeCursor::OnlyRight) return ResizeCursor::OnlyLeft;
    return cursor;
}

} // namespace Glassier::Runtime
