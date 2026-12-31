#pragma once

#include <Glassier/Components/Button.h>
#include <Glassier/Components/ControlParts.h>
#include <Glassier/Components/GlassFlex.h>
#include <Glassier/Components/GlassFlexMotion.h>
#include <Glassier/Components/GlassPreference.h>
#include <Glassier/Components/SliderMetrics.h>
#include <Glassier/Runtime/Spring.h>
#include <Glassier/Runtime/View.h>
#include <Glassier/Types.h>

#include <memory>
#include <optional>
#include <string>
#include <vector>

// SwiftUI's Slider on macOS 27.2.1 (26B131) under Solarium, on the Runtime (M3 Stage 8): DesignLibrary's MacLinearSlider, horizontal,
// read in SliderMetrics.h. Notes: DesignLibrary\GlassSlider.md.
//
// The slider is a Runtime leaf: its height is the breadth of its size class, its width the proposal's. Its draw item carries a
// SliderDrawing, which SliderParts turns into the track (MacControlFill's layers), the fill, and the knob: an opaque white capsule
// with two drop shadows at rest, and a glass capsule (GlassMaterialProvider's .slider configuration) while pressed, grown by 1.25.
// The value is normalized (0...1); SwiftUI's mapping from a value in bounds and its step are not read (seam "SliderBounds"). The
// interaction (hover, press, drag) is the host's to drive with SliderTracker.
namespace Glassier::Components {

using SliderShadow = DropShadow;

// DesignLibrary.GlassMaterialProvider.Configuration as the knob names it: .slider (0x195e5b97c, the once sub_195E5B968) when the
// GenericKnob's third field is set, which MacSwitchSliderKnob does for the slider.
enum class GlassMaterialConfiguration : std::uint8_t { Slider };

// The knob's glass: the material, the size it is resolved at (the knob's geometry), the appearance, and its flex.
struct SliderKnobGlass {
    GlassMaterialConfiguration configuration = GlassMaterialConfiguration::Slider;
    Size size;
    Appearance appearance = Appearance::Light;
    GlassDiffusion diffusion = GlassDiffusionKey::DefaultValue(); // the environment's glassDiffusion, an input of the recipe
};

// The knob's flexInteraction (MacLinearSliderKnob.body): variant liquidLens, behaviors .all, activation always active while
// pressed or deeply pressed and inactive otherwise, sources .movement while pressed and none otherwise; the settings of
// Settings.init(.liquidLens, size: the knob's size).
struct SliderKnobFlex {
    GlassFlexSettings settings;
    FlexActivation activation = FlexActivation::Inactive;
    bool movementSource = false;
};

// The value as the slider draws it. The gesture's update (sub_195E55DEC, 0x195e563ac..0x195e563c0) sets the value inside
// withAnimation(.spring(response: r, dampingFraction: 1.0, blendDuration: 0)): r is 0.3 on a press's first update (the jump to the
// pointer) and 0 once the drag has begun (at once). That the knob's place and the fill follow the value through that transaction is
// SwiftUI's animation of a state change (seam SliderPressSpringReach: the UnitPositionLayout's own animation is not read).
inline constexpr Runtime::SpringParameters SliderPressSpring{0.3, 1.0};
class SliderValueMotion {
public:
    // A press set `value`: the next value drawn that is it moves there on the press's spring.
    void Press(double value) { press_ = value; }
    // The drag began: any later value is drawn at once.
    void Drag() { press_.reset(); }
    // The value drawn at `time` (seconds, any origin) for the value described.
    double Step(double value, double time);
    bool NeedsFrame() const { return started_ && !spring_.Settled(); }

private:
    Runtime::Spring spring_{SliderPressSpring, 0.0};
    bool started_ = false;
    std::optional<double> last_, press_;
};

// What a slider draws, resolved when its body runs.
struct SliderDrawing {
    double value = 0.0;        // normalized
    double neutralValue = 0.0; // the fill runs from it to the value
    InteractionState interaction = InteractionState::Idle;
    ControlSize controlSize = ControlSize::Regular;
    MacSizeClass sizeClass = MacSizeClass::Medium;
    Appearance appearance = Appearance::Light;
    // MacLinearSliderTrack's @Environment appearsActive (the key path 0x195f9afe0, getter sub_195DB0CEC reading
    // EnvironmentValues.appearsActive): the fill's MacControlFill kind is 1, the tint, while it holds, else 3. The window is
    // taken as active (seam AppearsActive: the host does not hand the window's state to the Runtime).
    bool appearsActive = true;
    std::size_t tickMarks = 0; // their count; they narrow the knob and widen the breadth of the small sizes
    GlassDiffusion diffusion = GlassDiffusionKey::DefaultValue(); // the environment's glassDiffusion (GlassPreference.h)
    std::shared_ptr<SliderValueMotion> motion;                     // the value's animation, from the slider's tracker
    bool ownTrack = false;     // the track is the caller's, drawn behind it: the knob alone
    std::vector<std::string> seams;
};

// One piece of a drawn slider, in the slider's frame's coordinates. Every shape is a continuous capsule.
struct SliderPart {
    enum class Kind { Track, Fill, KnobFill, KnobStroke, KnobGlass };
    Kind kind;
    Rect frame;
    double cornerRadius = 0.0;          // half the shorter side
    std::optional<Color> color;         // nullopt is a seam
    double opacity = 1.0;               // the layer's own opacity times the view's
    std::vector<SliderShadow> shadows;  // the knob's fill
    std::optional<SliderKnobGlass> glass;
    std::optional<SliderKnobFlex> flex;
};

// Slider(value:) with a normalized value.
struct SliderView {
    double value = 0.0;
    double neutralValue = 0.0;
    InteractionState interaction = InteractionState::Idle;
    std::size_t tickMarks = 0;
    std::shared_ptr<SliderValueMotion> motion = nullptr; // the tracker's (SliderTracker::Motion), to animate the press
    bool ownTrack = false;
    Runtime::Element body() const;
    // The leaf the body is, for a view that gives it its input (SliderControl.h).
    Runtime::LeafOptions Leaf() const;
    bool operator==(const SliderView&) const = default;
};

Runtime::Element Slider(double value, InteractionState interaction = InteractionState::Idle);

// The draw item kind of a slider leaf.
inline constexpr const char* SliderKind = "Slider";

// The size a slider takes for a proposal.
Size SliderSize(const SliderDrawing& drawing, const Runtime::ProposedSize& proposal);

// The parts of a placed slider of size `size`; the seams they rest on (beyond drawing.seams) go to `seams` when given.
std::vector<SliderPart> SliderParts(const SliderDrawing& drawing, Size size, std::vector<std::string>* seams = nullptr);

// The host side of hover, press and drag: pointer events in (the slider's coordinates), the interaction state and the value out.
class SliderTracker {
public:
    enum class Event { Move, Down, Up, Leave };
    // Feeds one event; the new normalized value while the slider is pressed, else nullopt.
    std::optional<double> Handle(Event event, Point point, Size size, double knobLength, double value);
    InteractionState State() const;
    const std::shared_ptr<SliderValueMotion>& Motion() const { return motion_; }

private:
    std::shared_ptr<SliderValueMotion> motion_ = std::make_shared<SliderValueMotion>();
    bool inside_ = false;
    bool pressed_ = false;
    double offset_ = 0.0;
};

} // namespace Glassier::Components
