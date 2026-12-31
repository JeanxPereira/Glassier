#pragma once

#include <Glassier/Components/Button.h>
#include <Glassier/Components/ControlParts.h>
#include <Glassier/Components/GlassFlex.h>
#include <Glassier/Components/GlassFlexMotion.h>
#include <Glassier/Components/GlassPreference.h>
#include <Glassier/Runtime/AnimatedValue.h>
#include <Glassier/Runtime/Input.h>
#include <Glassier/Runtime/View.h>
#include <Glassier/Types.h>

#include <array>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

// SwiftUI's Toggle with the switch style on macOS 27.2.1 (26B131): an NSSwitch whose Solarium provider hosts DesignLibrary's
// MacSolariumSwitch. Notes: DesignLibrary\GlassSwitch.md.
//
//   ZStack { ZStack(alignment: off ? .leading : .trailing) {
//       MacControlFill(kind: off || !appearsActive ? 3 : 1, interaction, filled: !off).frame(track)
//       MacSwitchSliderKnob(interaction, isPressed).frame(knob x (pressed ? 1.55 : 1)).frame(knob).flexInteraction(.liquidLens)
//           .padding(.horizontal, padding) } }
//   .animation(.spring(response: 0.47, dampingFraction: 0.7), value: value).animation(.easeInOut(duration: 0.2), value: interaction)
//
// Seams: SwitchUpdateMerge, a release that also changes the value is
// taken as one update (the knob shrinks on the value's spring). The knob's own isPressed is cleared in the transaction that sets it.
namespace Glassier::Components {

// The track (qword_195F9D1F8, qword_195F9D238), by MacSizeClass.
//@re D DesignLibrary sub_195E353A0
inline constexpr std::array<Size, 8> SwitchTrackSizes{Size{36.0, 16.0}, Size{44.0, 20.0}, Size{54.0, 24.0}, Size{64.0, 28.0},
                                                      Size{80.0, 36.0}, Size{26.0, 15.0}, Size{32.0, 18.0}, Size{38.0, 20.0}};

// The pressed knob's frame times this, framed back to its size.
//@re D DesignLibrary sub_195E353A0
inline constexpr double SwitchKnobPressedScale = 1.55;

Size SwitchTrackSize(MacSizeClass sizeClass);
Size SwitchKnobSize(MacSizeClass sizeClass, double displayScale);
double SwitchKnobPadding(MacSizeClass sizeClass, double displayScale);

// NSSwitch's mouse tracking, in the track's coordinates (left to right).
class SwitchTracker {
public:
    enum class Event { Move, Down, Up, Cancel };
    // Feeds one event on a switch that is `on`; the new state when the event sets one.
    std::optional<bool> Handle(Event event, Point point, Size track, bool on);
    bool Highlighted() const { return highlighted_; }
    // The state shown while the press lasts and the drag has carried the knob over, NSSwitch's _presentationStateOverride.
    std::optional<bool> Presented() const { return presented_; }

private:
    bool StateForDrag(double x, double width) const;
    bool tracking_ = false, highlighted_ = false;
    bool startState_ = false, everDragged_ = false, mustToggleByDistance_ = false;
    double startX_ = 0.0;
    std::optional<bool> presented_;
};

// What a switch draws, resolved when its body runs.
struct SwitchDrawing {
    bool on = false;
    InteractionState interaction = InteractionState::Idle;
    ControlSize controlSize = ControlSize::Regular;
    MacSizeClass sizeClass = MacSizeClass::Medium;
    Appearance appearance = Appearance::Light;
    bool appearsActive = true;
    double displayScale = 1.0;
    GlassDiffusion diffusion = GlassDiffusionKey::DefaultValue();
    std::vector<std::string> seams;
};

// The animated values: the place and the track's fill (0 off, 1 on), the press (0 to 1, the growth and the opacities), the flex.
struct SwitchPose {
    double on = 0.0;
    double pressed = 0.0;
    GlassFlexTransform flex{};
};
SwitchPose SwitchRestPose(const SwitchDrawing& drawing);

// The knob's unscaled frame in the switch's, at a place.
Rect SwitchKnobFrame(const SwitchDrawing& drawing, double on);

// The switch in a pose, at `origin` in the body: the track's fills and the opaque knob, and the glass knob while it shows.
struct SwitchLook {
    std::vector<ControlOverlay> parts;
    std::optional<ControlGlass> glass;
};
SwitchLook SwitchLookOf(const SwitchDrawing& drawing, const SwitchPose& pose, Point origin, double scale);

// One switch's motion on the host's clock.
class SwitchMotion {
public:
    // The frame at `time`: the clock moves the animations on, then the drawing's changes start theirs.
    SwitchPose Step(const SwitchDrawing& drawing, double time);
    bool NeedsFrame() const;

private:
    std::optional<Runtime::AnimatedValue> on_, pressed_;
    std::optional<GlassFlexState> flex_;
    std::optional<double> time_;
    bool wasOn_ = false, wasPressed_ = false;
};

// A switch on the Runtime: `on` is the caller's, `action` is told what a click, a drag, space or an arrow asks for.
struct SwitchView {
    bool on = false;
    std::function<void(bool)> action;
    Runtime::State<bool> highlighted = false;
    Runtime::State<int> presented = -1;   // the drag's state: -1 none, 0 off, 1 on
    Runtime::State<std::shared_ptr<SwitchTracker>> tracker = std::make_shared<SwitchTracker>();
    Runtime::Element body();
};

Runtime::Element Switch(bool on, std::function<void(bool)> action = {});
// Toggle(isOn: $on).
//@own: the binding's value and its write
inline Runtime::Element Switch(Runtime::Binding<bool> on) { return Switch(*on, on.Setter()); }

inline constexpr const char* SwitchKind = "Switch";

// The switches of a draw list in their motion, each one's kept by its node.
class SwitchScene {
public:
    // Their motions to `time` on the host's clock, in seconds.
    void Step(const Runtime::DrawList& list, double time);
    // Every switch's parts appended to `parts` and `glasses`, as the last Step left it; at rest without one.
    void Append(Runtime::DrawSpan list, Point origin, double scale, std::vector<ControlOverlay>& parts, std::vector<ControlGlass>& glasses) const;
    bool NeedsFrame() const;

private:
    struct Moving {
        SwitchMotion motion;
        SwitchPose pose;
    };
    std::map<std::uint64_t, Moving> motions_;
};

} // namespace Glassier::Components
