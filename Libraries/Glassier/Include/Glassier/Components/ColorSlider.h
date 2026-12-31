#pragma once

#include <Glassier/Components/ControlParts.h>
#include <Glassier/Components/GlassFlexMotion.h>
#include <Glassier/Components/Slider.h>
#include <Glassier/Runtime/Spring.h>
#include <Glassier/Runtime/View.h>
#include <Glassier/Types.h>

#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <vector>

// The colour panel's slider as macOS 27.2.1 (26B131) draws it (Notes: AppKit\ColorPickerSliders26B131.md sections 11 and 13): NSColorSlider
// hosting DesignLibrary.ColorSlider, a continuous capsule track of the slider's gradient over a checkerboard, flat ends of its first and last
// colours, a 1 pt stroke of the gradient and one of black 0.1 centred on its edge; a round knob of the current colour inside a black ring and a
// white one.
namespace Glassier::Components {

struct ColorStop {
    Color color;
    double location = 0.0;
};

// MacSizeClass at regular (the sizes the panel's nibs ask for): the knob's diameter A, the track's height B.
inline constexpr double ColorSliderKnob = 21.0;
inline constexpr double ColorSliderHeight = 22.0;

// The knob's centre along a track of width `width` at value `value` (UnitPositionLayout with .padding(.horizontal, A / 2)).
double ColorSliderKnobCentre(double value, double width);
// The black ring's opacity for a knob colour: 0.3 * Rec. 709 luma + 0.1.
double ColorSliderRingOpacity(const Color& color);
// The colour of a gradient at a location 0 to 1, its stops interpolated in straight sRGB.
Color ColorSliderGradientAt(const std::vector<ColorStop>& stops, double location);

// The knob's motion (Notes\DesignLibrary\ColorSliderPress26B131.md), kept across the slider's bodies and stepped on the host's clock:
//   position  the gesture's: the press's first value on spring(0.3, 1.0), later values at once (SliderValueMotion); a value set
//             otherwise (the keyboard) at once (whether it animates is not read).
//   press     the interaction state 0 <-> 3 inside withAnimation(spring(0.25, 0.75)) and under ColorSlider.body's
//             .animation(spring(0.25, 0.75), value: state): the glass and the rings part framed A to 2A, the rings' colours to clear,
//             the interior's opacity 0 to 1. The frame is taken to grow with the spring's value and the colours to clear as an opacity
//             (seam ColorSliderPressInterpolation); the glass identity to explicit is drawn as the explicit glass while the spring is
//             away from rest (seam ColorSliderGlassIdentity).
inline constexpr Runtime::SpringParameters ColorSliderPressSpring{0.25, 0.75};
// The pressed knob's glass flexes as the knob's interactiveGlass gives it (Notes\AppKit\ColorPickerSliders26B131.md): FlexInteraction
// variant .large over the glass's 2A circle, activation .automatic, sources .interaction, behaviors .all. The glow it lights is not drawn
// (ControlGlass carries none): seam ColorSliderGlow.
struct ColorSliderPointer {
    enum class Phase { Down, Drag, Up } phase;
    Point point; // in the slider's frame
};
struct ColorSliderMotion {
    SliderValueMotion position;
    Runtime::Spring press{ColorSliderPressSpring, 0.0};
    std::optional<double> last;
    std::optional<GlassFlexState> flex;
    std::mutex mutex;                        // the pointer's events come from the input, the frames step them
    std::vector<ColorSliderPointer> pointer; // since the last frame
};
struct ColorSliderDrawing {
    std::vector<ColorStop> stops;   // by location
    Color current;
    double value = 0.0;
    bool checkerThroughKnob = false;
    Appearance appearance = Appearance::Light;
    bool pressed = false;   // the interaction state 3: the knob turns to glass
    std::shared_ptr<ColorSliderMotion> motion;
};

// `value` 0 to 1 is the knob's place; `changed` is told the value a press or a drag asks for (x over the width), with `tracking` while it
// holds.
struct ColorSliderView {
    std::vector<ColorStop> stops;
    Color current;
    double value = 0.0;
    bool checkerThroughKnob = false;
    double step = 0.1;   // accessibilityStep: what an arrow key adds or takes, a fraction of the 0..1 value
    std::function<void(double value, bool tracking)> changed;
    Runtime::State<bool> pressedState = false;
    Runtime::State<std::shared_ptr<ColorSliderMotion>> motion = std::make_shared<ColorSliderMotion>();
    Runtime::Element body();
};

inline constexpr const char* ColorSliderKind = "ColorSlider";

// The sliders' parts at `time` on the host's clock (none: at rest at their values); true while a knob is still moving.
bool AppendColorSliders(Runtime::DrawSpan list, Point origin, double scale, std::optional<double> time, std::vector<ControlOverlay>& parts,
                        std::vector<ControlGlass>& glasses);

} // namespace Glassier::Components
