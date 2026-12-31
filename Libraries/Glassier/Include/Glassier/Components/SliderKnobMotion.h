#pragma once

#include <Glassier/Components/GlassFlexMotion.h>
#include <Glassier/Components/Slider.h>
#include <Glassier/Runtime/Spring.h>
#include <Glassier/Types.h>

#include <optional>

// The slider knob's motion over time, as MacLinearSliderKnob and BaseSlider (DesignLibrary 26B131) give it:
//
//   Growth   BaseSlider.body (0x195e13cf4) ends in `.animation(spring, value: pressed)`, spring = Animation.spring(response:
//            0.25, dampingFraction: 0.75, blendDuration: 0) (FMOV D0, #0.25; FMOV D1, #0.75; MOVI V2.2D, #0 at 0x195e14884..
//            0x195e1488c, the call at 0x195e14890), unless the environment flag of sub_195DB86FC is set (taken as unset), and
//            `pressed` is the interaction state's pressed or deeply pressed (the byte at +0xDF minus 3 below 2). The knob's
//            frame grows by 1.25 when pressed (MacLinearSliderKnob.body): the frame is what the animation interpolates, so the
//            knob is its size times 1 + 0.25 g with g the spring's value from 0 to 1 (it overshoots: 0.75 is underdamped).
//   Flex     MacLinearSliderKnob.body's flexInteraction (liquidLens, behaviors .all, activation alwaysActive while pressed,
//            sources .movement while pressed): the view is the knob's frame (20 x 16, before its growth) and the movement the
//            velocity of that view's origin (FlexMotion.md), so the knob stretches along the track while it speeds up and
//            squashes as it slows. Components/GlassFlexMotion.h is the state; this is its input per frame.
//
// Seams: SliderKnobGrowthFrame (the animation is taken to interpolate the frame's size linearly; how SwiftUI's frame layout
// animates is not read). The same animation crosses the opacities of the white knob and the glass (GenericKnob).
namespace Glassier::Components {

// The knob's input in a frame.
struct SliderKnobInput {
    bool pressed = false; // the interaction state is pressed or deeply pressed: the animation's value
    Rect view;            // the flex's view: the knob's unscaled frame, in body points
    SliderKnobFlex flex;  // its flexInteraction configuration
};

// The knob's pose in a frame.
struct SliderKnobPose {
    double growth = 0.0;       // the animation's value, 0 at rest and 1 grown (1.25 times)
    GlassFlexTransform flex{}; // the flex's scale and translation about the view's centre
};

// The motion of one knob on the host's clock.
class SliderKnobMotion {
public:
    SliderKnobMotion();

    // The frame at `time` (seconds, any origin; the first frame takes none to have passed): the clock moves the springs on, then
    // the frame's value change sets the growth's target and the knob's origin is sampled.
    SliderKnobPose Step(const SliderKnobInput& input, double time);

    // Whether the next frame still moves: the growth or a flex spring unsettled, or the movement still observed moving.
    bool NeedsFrame() const;

private:
    Runtime::Spring growth_;
    std::optional<GlassFlexState> flex_;
    std::optional<double> time_;
};

} // namespace Glassier::Components
