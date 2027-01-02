#pragma once

#include <Glassier/Runtime/Animation.h>
#include <Glassier/Runtime/DrawTransform.h>
#include <Glassier/Runtime/Transfer.h>
#include <Glassier/Types.h>

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

// The Runtime's input: a leaf may carry a handler (LeafOptions::input), and an InputRouter takes the host's pointer and key events to
// the handlers of the draw list laid out last, as an NSWindow takes them to its views (Glassier-Evidence Notes/AppKit/
// EventDispatch26B131.md): a press goes to the front view under the pointer (the last in the list, as the hit test walks subviews
// from the last), which has every event until the release; the second click of a double click is the first one's view's; a single
// click makes its view the first responder before the view is told; a key goes to the first responder, and Tab it leaves moves the
// first responder to the next stop.
//
// Not as AppKit has it: the list is flat, so a view's frame does not cut its subviews' hits, and Tab's order has a scroll view's controls
// together as the only views with subviews (seam KeyLoopOrder: which other nodes stand for views is not settled). Tab with no first responder goes to the first stop where AppKit asks the window's initialFirstResponder (seam InitialFirstResponder),
// and a control's hover is the front one's alone where AppKit has tracking areas. The gestures of the views around a leaf (Gesture.h) are
// recognized here too. The wheel does not pass here: a scroll view's Scroller has it.
namespace Glassier::Runtime {

struct EdgeInsets;   // Layout.h

struct DrawItem;
struct DragValue;
struct Responder;
class VelocitySampler;
struct ResponderLink;
using DrawList = std::vector<DrawItem>;
using DrawSpan = std::span<const DrawItem>;   // a part of one

// A move is a Drag for the control whose press lasts.
enum class PointerPhase : std::uint8_t { Move, Down, Drag, Up, Leave, Cancel };
enum class KeyPhase : std::uint8_t { Down, Repeat, Up };
enum class Key : std::uint8_t { Space, Return, Escape, Tab, Left, Right, Up, Down, Home, End, PageUp, PageDown, Backspace, Delete, A, C, V, X, Z,
                                Digit1, Digit2, Digit3, Digit4, Digit5, Digit6, Digit7, Digit8, Digit9, Comma, F, Digit0, Plus, Minus, LeftBracket, RightBracket, S, O,
                                B, D, E, G, H, I, J, K, L, M, N, P, Q, R, T, U, W, Y,
                                Period, Slash, Semicolon, Quote, Backslash, Grave,
                                F1, F2, F3, F4, F5, F6, F7, F8, F9, F10, F11, F12, F13, F14, F15, F16, F17, F18, F19, F20 };

// The keys held with another. `control` is the key of the commands, macOS's Command: Control unless the person chose another (Shortcut.h);
// `system` is the one with the system's mark.
struct KeyModifiers {
    bool shift = false, control = false, option = false, system = false;
    bool operator==(const KeyModifiers&) const = default;
};

// A key as OnKeyPress is told it: pressed, or repeated while it is held.
struct KeyPress {
    Key key = Key::Space;
    KeyPhase phase = KeyPhase::Down;
    KeyModifiers modifiers = {};
};

enum class ScrollPhase { None, Began, Changed, Ended, Cancelled };

// A wheel's turn or a touchpad's pan at a point of the body.
struct ScrollEvent {
    Point position;
    double lines = 0.0;     // a wheel's turn (positive: away from the user, the content moves down)
    bool precise = false;   // a wheel's turn that is not a whole number of notches
    ScrollPhase phase = ScrollPhase::None;   // a gesture's phase, and the content's move in points (positive: down)
    double points = 0.0;
    KeyModifiers modifiers = {};
    double linesX = 0.0, pointsX = 0.0;   // the same across (positive: the content moves right)
    bool touch = false;                   // a finger's on the screen: the content goes on as an iPhone's does (TouchDeceleration.h)
    bool scrolls = false;                 // of a pan told to InputHandler::OnPan: something under it scrolls that way
};

// Two fingers: the middle between them, and how far they have come since they began.
enum class TouchPhase : std::uint8_t { Began, Moved, Ended, Cancelled };
struct TransformEvent {
    TouchPhase phase = TouchPhase::Moved;
    Point center{};
    double magnification = 1.0;   // their distance over the first one
    double rotation = 0.0;        // radians, clockwise on the screen
};

// Who holds a scroll view's position: told what it scrolls after each layout, asked where it is when the tree is drawn.
class Scroller {
public:
    virtual ~Scroller() = default;
    // The room between the margins, the content's size, and where the room begins in the scroll view's frame.
    virtual void SetGeometry(Size viewport, Size content, Point start) = 0;
    // The margins around that room, told before it (leading: the left).
    virtual void SetMargins(const EdgeInsets&) {}
    // How far the content has moved up, and from its leading edge.
    virtual Point Position() const = 0;
    // The content above what shows has another length: the position goes with it, so that what shows stays where it is.
    virtual void Adjust(Point) {}
    // To an offset at once, held to the content; where it went.
    virtual Point MoveTo(Point) { return Position(); }
    // It is at an offset it is to come to from another one, with an animation: `arrived` is told unless something else moves it on the way.
    virtual void ComeFrom(Point, const Animation&, std::function<void()>) {}
};

// The cursor over an edge that is dragged: the ways it can go, sideways or up and down.
enum class ResizeCursor : std::uint8_t { Both, OnlyLeft, OnlyRight, UpDown, OnlyUp, OnlyDown };

// What a control does with input. Points and sizes are in the leaf's own coordinates.
class InputHandler {
public:
    virtual ~InputHandler() = default;
    // Whether the point, inside the leaf's frame, hits the control.
    virtual bool Contains(Point point, Size size) const;
    // `clicks`: 1 for a press, 2 for the second of a double click, and so on; as the press that is held had it on other phases.
    virtual void OnPointer(PointerPhase phase, Point point, Size size, int clicks, KeyModifiers modifiers);
    // True when the key was taken.
    virtual bool OnKey(Key key, KeyPhase phase, KeyModifiers modifiers);
    // Text typed (UTF-8), and the text an input method is composing with its caret in bytes (empty: the composition ended).
    virtual bool OnText(const std::string& utf8);
    virtual void OnComposition(const std::string& utf8, std::size_t caret);
    // Whether Tab may stop here (with full keyboard access, AppleKeyboardUIMode), and whether it always may and a press focuses it
    // (a text field).
    virtual bool Focusable() const;
    virtual bool TakesText() const;
    // Whether the pointer over it is the one for text: a text to edit, or one to select.
    virtual bool SelectsText() const { return TakesText(); }
    // Whether Tab stops here whatever the keyboard access (NSView's needsPanelToBecomeKey): a text field, a list.
    virtual bool AlwaysKeyView() const;
    // Whether a press makes it the first responder (an NSView whose acceptsFirstResponder is YES whatever the keyboard access: NSWindow
    // gives the clicked view the focus).
    virtual bool FocusOnPress() const;
    // Whether a press over it that no control has, a gesture's or nobody's, makes it the first responder: a view that is no control and takes
    // the focus (Element::Focusable).
    virtual bool FocusUnderPress() const;
    // Whether a press at `point` (the leaf's coordinates) starts editing a field that takes text (a cell's shouldEdit:); every point does by
    // default.
    virtual bool PressEdits(Point point, Size size) const;
    // Whether, with the focus, it is told every key before the shortcuts are asked: a field that records one.
    virtual bool TakesShortcuts() const;
    virtual void OnFocus(bool focused);
    // Whether a press at `point` drags an edge, for the pointer's shape there.
    virtual std::optional<ResizeCursor> Resizes(Point point, Size size) const;
    // The shape the focus ring goes around, in the leaf's coordinates, and its corner radius; none for the whole leaf with square corners.
    // An empty frame draws no ring.
    struct FocusShape {
        Rect frame;
        double cornerRadius = 0.0;
        bool scrollView = false;   // the leaf is a scroll view's document: the ring goes around what the scroll view shows
        std::optional<Rect> viewport = {};   // what the scroll views around the leaf show, which cuts the ring (InputRouter::FocusRing)
        std::optional<DrawTransform> transform = {};   // the scales and turns around the leaf
    };
    virtual FocusShape Focus(Size size) const;
    // The host's clock at a frame (seconds): the handler acts on what fell due by `now` (a held stepper's next step, a tab picked after a
    // key) and returns the time it next wants to be told; none when it waits on nothing.
    virtual std::optional<double> Wake(double now);
    // Fingers going across over the leaf (a touchpad's two), which no scroll view is then told of: true to Began for a pan it takes, whose
    // rest it is told wherever it goes. Asked wherever the pan begins over the leaf's frame, whatever Contains says.
    virtual bool OnPan(const ScrollEvent& event, double now);
    // Whether it may take one, for a finger that has not moved yet.
    virtual bool TakesPan() const { return false; }
    // Whether fingers going up and down are offered to it too, at each of their moves until it takes them; no to one of the rest gives them to what scrolls.
    virtual bool PansDown() const { return false; }
    // Whether a finger that presses it is its until it lifts, though it goes along a scroll view: what UIKit has as a UIControl that is dragged.
    virtual bool KeepsTouch() const { return false; }
    // The caret of a text being edited, in the leaf's coordinates: an input method's window goes there.
    virtual std::optional<Rect> Caret(Size size) const;
};

class InputRouter {
public:
    InputRouter();
    ~InputRouter();
    InputRouter(InputRouter&&) noexcept;
    InputRouter& operator=(InputRouter&&) noexcept;
    // The leaves' places and handlers after a layout, the list's root at `origin`. A control that left the list loses its press and focus.
    void SetList(const DrawList& list, Point origin);

    // True when a handler was told. Points are the body's.
    bool Pointer(PointerPhase phase, Point point, int clicks = 1, KeyModifiers modifiers = {});
    bool KeyEvent(Key key, KeyPhase phase, KeyModifiers modifiers = {});
    // Two fingers over the body: true when a view has a gesture for them. They are its from the beginning to the end.
    bool Transform(const TransformEvent& event);
    // What there is for a finger at a point of the body, but for what scrolls there: whether the press keeps it, whether the leaf there takes a
    // pan across, and whether a view has a gesture for two.
    struct TouchedAt {
        bool keeps = false, pans = false, pansDown = false, transforms = false, menu = false;   // and whether it has something for the other button
    };
    TouchedAt Touched(Point point) const;
    // The views' own shortcuts (Element::KeyboardShortcut), whoever has the focus: true when the first enabled one with these keys was done.
    // KeyEvent asks them itself; a window of several routers asks them all before it.
    bool KeyEquivalent(Key key, KeyPhase phase, KeyModifiers modifiers);
    bool Text(const std::string& utf8);
    bool Composition(const std::string& utf8, std::size_t caret);

    // Full keyboard access (macOS's Keyboard navigation setting, off by default): Tab stops at every control, not at text alone.
    void SetFullKeyboardAccess(bool on) { fullKeyboardAccess_ = on; }
    // Whether Tab goes around the ends of this router's controls (the default) or is left there to who holds several of them.
    void SetKeyLoopCloses(bool on) { keyLoopCloses_ = on; }
    // The first stop of Tab, or the last, is focused; false when there is none.
    bool EnterKeyLoop(bool previous);
    void Focus(std::optional<std::uint64_t> node);
    // The first leaf that takes text is focused (a command that brings a search field forward); false when there is none.
    bool FocusText();
    // The first leaf a press focuses that edits no text (a list) is focused, as a window that opens focuses its first key view.
    bool FocusList();
    std::optional<std::uint64_t> Focused() const { return focused_; }
    bool FocusTakesText() const;
    // The first responder's caret in the body; none while no text is edited.
    std::optional<Rect> Caret() const;
    // The focused leaf's frame in the body, and the shape of its ring there.
    std::optional<Rect> FocusedFrame() const;
    std::optional<InputHandler::FocusShape> FocusRing() const;
    // Whether the pointer there is over text to edit (the I-beam's place).
    bool OverText(Point point) const;
    // The pointer's shape over an edge to drag; while a press lasts its control's, wherever the pointer is.
    std::optional<ResizeCursor> Resizes(Point point) const;
    // Whether a control is hit there, or a view with a gesture.
    bool Takes(Point point) const;
    // The host's clock at the events that follow (seconds).
    void SetTime(double now) { time_ = now > time_ ? now : time_; }
    // What fell due by `now` (a long press, a tap that no other followed), and the time it next wants to be told; none when nothing waits.
    std::optional<double> Step(double now);
    // A press of the other button at a point of the body: true when a view has something for it (a context menu).
    bool SecondaryPress(Point point);
    // The innermost help text under a point, and the view it is of.
    struct HelpAt {
        std::uint64_t node;
        std::string text;
    };
    std::optional<HelpAt> Help(Point point) const;
    bool Pressing() const;
    // The drag that the last event began, once. What takes it cancels the press (Pointer with Cancel).
    std::optional<DragLift> TakeLift() { return std::exchange(lifted_, std::nullopt); }
    // A drag over the body: what would come of it there, and at the drop what did.
    DropOperation Drop(DropPhase phase, Point point, const Transfer& transfer);
    // Where a drag is over a destination that takes it; none when none is.
    std::optional<Point> DragOver() const { return dragging_ ? std::optional(dragging_->at) : std::nullopt; }
    // What is under the drag has moved: its destination is asked again.
    void RepeatDrag();

private:
    struct Target {
        std::uint64_t node;
        Rect frame;
        std::optional<Rect> viewport;   // what the scroll views around it show
        std::shared_ptr<InputHandler> handler;
        bool hits = true;
        std::optional<DrawTransform> transform = {};   // of what is drawn; the frame and the viewport are without it
        std::optional<Rect> outer = {};                // the clip around the transform
        bool mirrored = false;                         // its input's points are counted from its right edge
        bool rightToLeft = false;                      // the direction it is laid out in
        std::shared_ptr<const ResponderLink> responders = {};   // the modifiers around it, where the list has them
        Point Into(Point body) const { return transform ? transform->Inverse()(body) : body; }
        // A point the transform is off, in its input's coordinates, and a rectangle of those in the body, still without the transform.
        Point Local(Point in) const { return {mirrored ? frame.x + frame.width - in.x : in.x - frame.x, in.y - frame.y}; }
        Rect Out(const Rect& r) const { return {mirrored ? frame.x + frame.width - r.x - r.width : frame.x + r.x, frame.y + r.y, r.width, r.height}; }
    };
    // Every leaf that has a handler or modifiers around it, in the list's order.
    struct Spot {
        std::uint64_t node;
        Rect frame;
        std::optional<Rect> viewport;
        std::shared_ptr<InputHandler> handler;   // none, or one that is hit
        std::shared_ptr<const ResponderLink> responders;
        std::optional<DrawTransform> transform = {};
        std::optional<Rect> outer = {};
        Point Into(Point body) const { return transform ? transform->Inverse()(body) : body; }
    };
    struct Recognizer;
    using Call = std::function<void()>;
    template <class Asks>
    const Spot* SpotAt(Point point, const Asks& asks) const;
    static bool ControlHit(const Spot& spot, Point point);
    const Spot* PressedSpot(Point point) const;
    const ResponderLink* LinkOf(std::uint64_t node) const;
    void FollowResponders();
    DragValue ValueOf(const Recognizer& recognizer, Point point) const;
    void BeginGestures(const Spot* spot, bool control, Point point, KeyModifiers modifiers, std::vector<Call>& calls);
    void MoveGestures(Point point, std::vector<Call>& calls);
    void EndGestures(Point point, std::vector<Call>& calls);
    void FailAll(std::vector<Call>& calls);
    void Fail(Recognizer& recognizer, std::vector<Call>& calls);
    void Recognize(std::size_t at, std::optional<Point> point, std::vector<Call>& calls);
    void Settle(std::optional<Point> point, std::vector<Call>& calls);
    void AimDrag(const ResponderLink* link);
    void HoverResponders(std::optional<Point> point, std::vector<Call>& calls);
    static bool Run(const std::vector<Call>& calls);
    bool Route(PointerPhase phase, Point point, int clicks, KeyModifiers modifiers);
    const Target* Find(std::optional<std::uint64_t> node) const;
    const Target* At(Point point) const;
    const Target* Under(Point point) const;
    void FollowFocus();
    void Tell(const Target& target, PointerPhase phase, Point point, int clicks, KeyModifiers modifiers) const;
    void Hover(const Target* target, Point point, KeyModifiers modifiers);
    bool Stops(const Target& target) const;
    std::vector<const Target*> KeyLoop() const;
    bool SelectKeyView(bool previous);

    std::vector<Target> targets_;
    std::vector<Spot> spots_;
    // The leaves in a view with a shortcut, by that view.
    struct Equivalent {
        std::shared_ptr<const ResponderLink> link;
        std::shared_ptr<const DrawItem> leaf;
    };
    std::vector<Equivalent> equivalents_;
    std::vector<Recognizer> recognizers_;       // the press's, the first that may be recognized first
    // A view's gesture of two fingers that goes on.
    struct Transforming {
        std::uint64_t node;
        Rect frame;
        std::shared_ptr<const Responder> responder;
        Point start;
        bool begun;
        std::shared_ptr<VelocitySampler> velocity;
    };
    std::vector<Transforming> transforming_;
    std::vector<Spot> drops_;                   // the drop destinations, whole, in the list's order
    std::optional<std::uint64_t> targeted_;     // the one a drag is over
    struct Dragging {
        Point at;
        Transfer transfer;
    };
    std::optional<Dragging> dragging_;          // that drag
    std::optional<DragLift> lifted_;
    std::vector<std::uint64_t> hoveredLinks_;   // the modifiers told the pointer is over them
    double time_ = 0.0;
    KeyModifiers held_ = {};                    // with the pointer's last event
    std::optional<std::uint64_t> hovered_, pressed_, focused_;
    std::optional<std::uint64_t> lastHit_;   // the last press's control, kept after its release for a double click
    bool fullKeyboardAccess_ = false;
    bool keyLoopCloses_ = true;
    int clicks_ = 1;
};

} // namespace Glassier::Runtime
