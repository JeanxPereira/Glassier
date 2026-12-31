#include <Glassier/Components/SliderKnobMotion.h>

#include <algorithm>

namespace Glassier::Components {

namespace {

// BaseSlider.body's `.animation(.spring(response: 0.25, dampingFraction: 0.75, blendDuration: 0), value: pressed)`: the
// arguments of the call at 0x195e14890 (FMOV D0, #0.25 at 0x195e14884; FMOV D1, #0.75 at 0x195e14888; MOVI V2.2D, #0 at 0x195e1488c).
//@re D DesignLibrary DesignLibrary.<anon>.BaseSlider.body_getter
constexpr Runtime::SpringParameters kGrowthSpring{0.25, 0.75};

} // namespace

//@own: a knob at rest, its growth at 0
SliderKnobMotion::SliderKnobMotion() : growth_(kGrowthSpring, 0.0) {}

// The frame's order: the clock moves the springs and the flex on, then the frame's changes take
// effect: the pressed value sets the growth's target (a changed target restarts the spring from where it is, as
// FluidSpringAnimation's merge does) and the knob's origin is sampled by the movement source.
//@own: the host's glue, one frame of the knob's two animations in that order
SliderKnobPose SliderKnobMotion::Step(const SliderKnobInput& input, double time) {
    const double step = time_ ? std::max(0.0, time - *time_) : 0.0;
    time_ = time;
    const Size size{input.view.width, input.view.height};
    GlassFlexConfiguration configuration;
    configuration.activation = input.flex.activation;
    configuration.interactionSource = false; // sources are .movement or none: no lift, no stretch
    configuration.movementSource = input.flex.movementSource;
    if (!flex_) flex_.emplace(input.flex.settings, size, configuration, FlexPointer::Mouse);
    flex_->SetSettings(input.flex.settings, size);
    flex_->SetConfiguration(configuration);
    // The flexInteraction's isEnabled is Solarium.FlexiGlassMacOS.isEnabled && !_CFMZEnabled(), feature flags not read: taken on
    // (seam FlexiGlassMacOS, Slider.cpp).
    flex_->SetEnabled(true);
    growth_.Advance(step);
    flex_->Advance(step);
    flex_->Update({input.view.x, input.view.y});
    growth_.SetTarget(input.pressed ? 1.0 : 0.0);
    return {growth_.Value(), flex_->Transform()};
}

//@own: whether the growth or the flex still moves
bool SliderKnobMotion::NeedsFrame() const {
    return !growth_.Settled() || (flex_ && flex_->NeedsFrame());
}

} // namespace Glassier::Components
