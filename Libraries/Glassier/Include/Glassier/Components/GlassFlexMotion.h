#pragma once

#include <Glassier/Components/GlassFlex.h>
#include <Glassier/Runtime/Spring.h>
#include <Glassier/Types.h>

#include <array>
#include <cstdint>
#include <optional>
#include <vector>

// The interactive flex of a glass over time: SwiftUICore's FlexCoreInteractionModifier.FlexValue (26B131) for any parameter set,
// where Window\Flex.h ports it for the window control's fixed one. Notes: SwiftUICore\FlexInteraction.md (the windowControl
// reading, whose formulas are the same functions read here), DesignLibrary\GlassButton.md, DesignLibrary\GlassSlider.md.
//
// Every frame `FlexValue.updateFlexEffect` (0x190c21748) builds the target (scaleX, scaleY, translateX, translateY) from the
// identity: while the gesture is active and the interaction source is on, `applyInteraction` (0x190c225cc) lifts by the set's
// liftScalePoints and stretches a drag by its scaleDistanceThreshold; outside the menu variant, a non-zero movement adds
// `applyMovement` (0x190c22a70): the view's origin, sampled by a VelocityIntegrator (`ResolvedMovement`, 0x190c2128c, set up by
// `setupIntegrator`, 0x190c21010), stretches the axis it accelerates along within `movementFlexRange` (0x1908b1ec0), soft clamped
// (`CGFloat.softClamp(in:)`, 0x190c24b74). The four fluid springs follow with the set's scaleSpringResponse and
// scaleSpringDamping; a view with no positive size or reduce motion keeps the identity with 0.5 / 0.5.
//
// Not ported (seams): the menu variant's interaction pulse and tracking springs (`applyInteractionPulse`), the glow
// (`updateGlow`, 0x190c24650), FlexiGlassSettingsOverrideObserver's overrides, the four `resetSpringState` calls at the start of a
// gesture (their slots are not confirmed; FlexInteraction.md, Open). Which pointer events reach the flex's long press, and when the
// movement is sampled, are FlexPointerRouting.h's (FlexPointerRouter, FlexApplyStep, FlexMovementSampler): what stays unread there
// is the Gestures framework's recogniser, the default of the pointer feature flag, the other three GestureRelations and the graph's
// update interval.
namespace Glassier::Components {

// FlexInteraction.Activation's raw values (SwiftUICore getters 0x190c16f64..0x190c16f84).
enum class FlexActivation : std::uint8_t { Automatic = 0, Inactive = 1, UponInteraction = 2, AlwaysActive = 3 };

// The input the long press sees: a mouse sets the event mask's mouse bit, which picks the cursor set.
enum class FlexPointer : std::uint8_t { Touch, Mouse };

// FlexInteraction.Configuration as the rules read it: behaviors (flex 1, lift 2, glow 4), activation, sources (interaction 1,
// movement 2). The defaults are what ResolvedCoreInteraction.value gives a glass made interactive: .all, .automatic, .all.
struct GlassFlexConfiguration {
    bool flex = true;
    bool lift = true;
    bool glow = true;
    FlexActivation activation = FlexActivation::Automatic;
    bool interactionSource = true;
    bool movementSource = true;
};

// The four numbers of FlexEffectModifier (+8..+32): the scale and translation about the view's centre.
struct GlassFlexTransform {
    double scaleX = 1.0;
    double scaleY = 1.0;
    double translateX = 0.0;
    double translateY = 0.0;
};

// FlexValue.Movement: the view origin's acceleration (+0, +8) and velocity (+16, +24), points per second.
struct GlassFlexMovement {
    Point acceleration{};
    Point velocity{};
};

// A closed range of scales.
struct GlassFlexRange {
    double lower;
    double upper;
};

// The set for the pointer: the cursor set when the event mask has the mouse bit, else the touch set.
GlassFlexParameterSet GlassFlexResolvedSet(const GlassFlexSettings& settings, FlexPointer pointer);

// Whether the movement is observed: the movement source and the flex behaviour, and by activation (.automatic as
// .uponInteraction) the gesture being active, always, or never.
bool GlassFlexObserving(const GlassFlexConfiguration& configuration, bool gestureActive);

// applyInteraction for a gesture with drag `translation` of which `inView` stays inside a view of `size`: the lift assigns both
// scales, the stretch of each axis adds to its scale, takes from the other and moves the view.
GlassFlexTransform GlassFlexApplyInteraction(const GlassFlexParameterSet& set, const GlassFlexConfiguration& configuration,
                                             Point translation, Point inView, Size size);

// movementFlexRange(in:of:): the scales one axis may take from movement (the vertical axis when `vertical`).
GlassFlexRange GlassFlexMovementRange(const GlassFlexParameterSet& set, bool vertical, Size size);

// CGFloat.softClamp(in:): inside the range the value; beyond an end it approaches a third of the range past it by tanh.
double GlassFlexSoftClamp(double value, double lower, double upper);

// applyMovement: adds the movement's stretch to `target`.
void GlassFlexApplyMovement(GlassFlexTransform& target, const GlassFlexParameterSet& set, const GlassFlexMovement& movement, Size size);

// SwiftUI's VelocityIntegrator<AnimatablePair<Double, Double>> as ResolvedMovement sets it up: samples closer than 0.005 s to the
// last are dropped, the velocity is the filtered position's step over the time step, the acceleration the change of the
// velocity's magnitude over it, each through an EMA filter of 0.3.
class FlexVelocityIntegrator {
public:
    void AddSample(Point position, double time);
    Point Velocity() const;
    Point Acceleration() const;
    void Reset();

private:
    struct Sample {
        double time;
        Point position;
        Point delta;
        Point velocity;
        Point acceleration;
    };
    struct Ema {
        std::optional<Point> value;
        Point Update(Point input);
    };
    std::vector<Sample> samples_;
    Ema position_;
    Ema velocity_;
    Ema acceleration_;
};

// The flex of one glass over time: the gesture (Begin, Drag, End) and the view's origin in, the transform out.
class GlassFlexState {
public:
    GlassFlexState(const GlassFlexSettings& settings, Size size, const GlassFlexConfiguration& configuration, FlexPointer pointer);

    // The settings and the size of the view (Settings.init(_:size:) runs again for a new size).
    void SetSettings(const GlassFlexSettings& settings, Size size);
    void SetConfiguration(const GlassFlexConfiguration& configuration);

    // A press at `pointer` on the view placed at `frame` begins the long press; Drag moves it; End releases or cancels it.
    void Begin(Point pointer, const Rect& frame);
    void Drag(Point pointer);
    void End();

    // isEnabled false: the modifier is the identity and a held gesture ends.
    void SetEnabled(bool enabled);
    void SetReduceMotion(bool reduceMotion);

    // The host clock moves on by `seconds`: the springs run towards their targets up to the new time.
    void Advance(double seconds);
    // The frame's update at the current time: the view's origin feeds the movement while it is observed, and the targets are
    // set again (a changed target takes effect from now on, as FluidSpringAnimation's merge restarts its clock).
    void Update(Point origin);

    GlassFlexTransform Transform() const;
    GlassFlexTransform Target() const;
    Runtime::SpringParameters Parameters() const;
    GlassFlexMovement Movement() const;
    bool Held() const { return held_; }
    // The press's start and the pointer's last location, in the space of the points Begin and Drag were given (the host's global
    // space): what updateFlexEffect hands updateGlow once the host takes them from the view's origin (Material\Glow). They stay as
    // the last gesture left them after End.
    Point Start() const { return start_; }
    Point Location() const { return location_; }
    bool Observing() const;
    bool NeedsFrame() const;

private:
    void Retarget();

    GlassFlexSettings settings_;
    Size size_;
    GlassFlexConfiguration configuration_;
    FlexPointer pointer_;
    std::array<Runtime::Spring, 4> springs_;
    FlexVelocityIntegrator integrator_;
    GlassFlexMovement movement_;
    bool observed_ = false;
    bool enabled_ = true;
    bool reduceMotion_ = false;
    bool held_ = false;
    double now_ = 0.0;
    Point start_{};
    Point location_{};
    Rect frame_{};
};

} // namespace Glassier::Components
