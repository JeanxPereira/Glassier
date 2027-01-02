#pragma once

#include <Glassier/Runtime/Accessibility.h>
#include <Glassier/Runtime/DrawTransform.h>
#include <Glassier/Runtime/Effects.h>
#include <Glassier/Runtime/Input.h>
#include <Glassier/Runtime/Layout.h>
#include <Glassier/Runtime/Shortcut.h>
#include <Glassier/Runtime/Transfer.h>
#include <Glassier/Types.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>

// SwiftUI's gestures, and what else a view does with the pointer over it and all it holds (Notes\SwiftUICore\Gestures26B131.md). The modifiers are
// Element's; each leaf of a DrawList carries those around it, and an InputRouter recognizes them.
//
// Open seams: TapReleaseOutside (the binary leaves to the source of the events whether a press released off its view is a tap; here it is
// not), GestureDefaults (the least time and distances are compiled into the programs that call; here the documented ones), LeafHitShape (a leaf is
// hit over its frame, not its outline), HoverOcclusion (the front leaf's views alone have the hover), GestureTies (once a gesture is recognized
// all others of the press fail but the simultaneous ones; SwiftUI lets a parent's drag and a child's tap both go on), DropOcclusion (a
// view in front of a drop destination does not hide it), RowDrag (List's and Table's rows are one control, and lift nothing).
namespace Glassier::Runtime {

// DragGesture.Value: the points are in the coordinates of the view that has the gesture.
struct DragValue {
    double time = 0.0;
    Point location{}, start{};
    Point velocity{};   // points a second
    KeyModifiers modifiers = {};   // the keys held as the pointer came there
    Point Translation() const { return {location.x - start.x, location.y - start.y}; }
    // Where it would come to rest: a quarter of a second on.
    Point PredictedEnd() const { return {location.x + 0.25 * velocity.x, location.y + 0.25 * velocity.y}; }
    Point PredictedEndTranslation() const { return {PredictedEnd().x - start.x, PredictedEnd().y - start.y}; }
};

template <class T>
class State;

// A gesture and what is told of it.
struct Gesture {
    enum class Kind : std::uint8_t { Tap, LongPress, Drag };
    Kind kind = Kind::Tap;
    int count = 1;                                                     // a tap's
    double minimumDuration = 0.5, maximumDistance = 10.0;              // a long press's
    double minimumDistance = 10.0;                                     // a drag's; 0 begins it on the press
    std::function<void(const DragValue&)> changed, ended;              // a tap and a long press have where they were pressed as their value
    std::function<void(bool)> pressing;                                // a long press's: held, and no longer
    std::function<void(const DragValue*)> updating;                    // null once it is over, however it ended
    KeyModifiers modifiers = {};                                       // begins only with these held
    std::function<Transfer()> lift;                                    // draggable(_:)'s: the drag leaves the view with what this gives
    const void* owner = nullptr;                                       // the view's place in a DragGroup
    std::size_t item = 0;
    std::function<bool(Point, Size)> lifts;                            // whether a press there, in the view, may become that drag; anywhere without one
    // A row's: its press is the list's behind it too until the drag leaves, which is 5 points across or more than 3 up or down, and a control in
    // the row keeps its own.
    bool row = false;
    double rowAcross = 5.0;   // an item's of a grid is 3, and it leaves past them as up or down
    bool pointerOnly = false;   // a mouse's: what a finger does there is a pan's, which InputHandler::OnPan is told

    // onChanged(_:) and onEnded(_:).
    Gesture OnChanged(std::function<void(const DragValue&)> action) && { return changed = std::move(action), std::move(*this); }
    Gesture OnEnded(std::function<void(const DragValue&)> action) && { return ended = std::move(action), std::move(*this); }
    // updating(_:body:): the state follows the gesture and is `rest` again once it is over, or when another one took the press.
    template <class T>
    Gesture Updating(State<T> state, std::function<void(const DragValue&, T&)> body, T rest = {}) && {
        updating = [state, body = std::move(body), rest](const DragValue* value) mutable {
            T next = rest;
            if (value) body(*value, next);
            state = next;
        };
        return std::move(*this);
    }
};

struct LongPressOptions {
    double minimumDuration = 0.5, maximumDistance = 10.0;
};
//@own: TapGesture(count:)
inline Gesture TapGesture(int count = 1) {
    Gesture g;
    g.count = count;
    return g;
}
//@own: LongPressGesture(minimumDuration:maximumDistance:)
inline Gesture LongPressGesture(LongPressOptions options = {}) {
    Gesture g;
    g.kind = Gesture::Kind::LongPress, g.minimumDuration = options.minimumDuration, g.maximumDistance = options.maximumDistance;
    return g;
}
//@own: DragGesture(minimumDistance:)
inline Gesture DragGesture(double minimumDistance = 10.0) {
    Gesture g;
    g.kind = Gesture::Kind::Drag, g.minimumDistance = minimumDistance;
    return g;
}

// MagnifyGesture.Value and RotateGesture.Value: how far the two fingers have come since they began.
struct TransformValue {
    double time = 0.0;
    double magnification = 1.0;          // of their distance
    double rotation = 0.0;               // degrees, clockwise on the screen
    double velocity = 0.0;               // of the one the gesture is for, a second
    Point startLocation{};               // the middle between the fingers as they began, in the view
    UnitPoint startAnchor{};             // the same, in parts of the view
};

// A gesture of two fingers: MagnifyGesture or RotateGesture.
struct TransformGesture {
    enum class Kind : std::uint8_t { Magnify, Rotate };
    Kind kind = Kind::Magnify;
    double minimumDelta = 0.01;          // it begins past this change of the scale, or of the angle in degrees
    std::function<void(const TransformValue&)> changed, ended;

    TransformGesture OnChanged(std::function<void(const TransformValue&)> action) && { return changed = std::move(action), std::move(*this); }
    TransformGesture OnEnded(std::function<void(const TransformValue&)> action) && { return ended = std::move(action), std::move(*this); }
};

//@own: MagnifyGesture(minimumScaleDelta:)
inline TransformGesture MagnifyGesture(double minimumScaleDelta = 0.01) { return {TransformGesture::Kind::Magnify, minimumScaleDelta, {}, {}}; }
//@own: RotateGesture(minimumAngleDelta:), in degrees
inline TransformGesture RotateGesture(double minimumAngleDelta = 1.0) { return {TransformGesture::Kind::Rotate, minimumAngleDelta, {}, {}}; }

// gesture(_:), highPriorityGesture(_:) and simultaneousGesture(_:): after those of the views inside, before them, or along with them.
enum class GesturePriority : std::uint8_t { Default, High, Simultaneous };

// What a modifier has the pointer do over the view.
struct Responder {
    std::optional<Gesture> gesture;
    std::optional<TransformGesture> transform;
    GesturePriority priority = GesturePriority::Default;
    std::function<void(bool)> hover;                          // onHover(perform:)
    std::function<void(std::optional<Point>)> hovering;       // onContinuousHover(perform:): none once it has left
    std::function<void(Point at, Point in, Size size)> secondary;   // a press of the other button, in the coordinates of the body and of the view, and the view's size
    std::string help;                                         // help(_:)
    std::function<bool(const Transfer&)> accepts;             // dropDestination(for:): whether a drag may be let go over the view
    std::function<bool(const Transfer&, Point)> dropped;      // what was, and where in it; false when it was of no use
    std::function<void(bool)> targeted;                       // whether one that may is over it
    std::function<DropOperation(const Transfer&, Point)> dropUpdated;   // what letting go there would do; a copy without one
    std::function<bool(const KeyPress&)> keys;                // onKeyPress: true when the key was taken
    std::function<std::optional<KeyboardShortcut>()> shortcut;   // keyboardShortcut(_:): the keys that press the control inside, as they are now
    std::function<void()> shortcutAction;                     // or what they do, in its place
    std::function<bool(const KeyboardShortcut&)> equivalents;   // the keys of what the view has and does not show (a closed menu's items)
    std::function<bool()> wantsFocus;                         // focused(_:): what the binding says, and what it is told
    std::function<void(bool)> focused;
    bool noFocusEffect = false;                               // focusEffectDisabled(_:)
    std::optional<bool> hits;                                 // allowsHitTesting(_:)
    std::optional<bool> enabled;                              // whether the gestures and the hover of what is inside are asked
    bool shape = false;                                       // contentShape(_:) with a rectangle: the view is hit over its whole frame
    std::shared_ptr<const AccessibilityProperties> accessibility;   // what a screen reader is told; such a modifier has nothing for the pointer
};

// A modifier around a leaf, and the ones around it.
struct ResponderLink {
    std::uint64_t node = 0;
    Rect frame{};
    std::shared_ptr<const Responder> responder;
    bool enabled = true;
    std::shared_ptr<const ResponderLink> around;
    std::optional<DrawTransform> transform = {};   // the scales and turns around it, which its frame is without
    std::shared_ptr<const DrawEffect> effect = {};   // the effects around it, and what is inside the innermost
    DrawSpace within = {};
};

// Its last three samples; the older pair counts for three quarters.
class VelocitySampler {
public:
    void Add(Point at, double time);
    Point Velocity() const;

private:
    struct Sample {
        Point at;
        double time;
    };
    std::array<Sample, 3> samples_{};
    std::size_t count_ = 0;
};

} // namespace Glassier::Runtime
