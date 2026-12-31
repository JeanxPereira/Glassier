// The slider knob's motion over time (Components/SliderKnobMotion): the growth animation BaseSlider puts on its pressed value
// (Animation.spring(response: 0.25, dampingFraction: 0.75)) and the liquid lens flex MacLinearSliderKnob.body gives the knob, and
// how both reach the knob's glass shape (SliderPainter's scene and painter).
#include <Glassier/Components/GlassFlexMotion.h>
#include <Glassier/Components/GlassLayers.h>
#include <Glassier/Components/SliderKnobMotion.h>
#include <Glassier/Components/SliderScene.h>
#include <Glassier/Render/GpuDevice.h>
#include <Glassier/Runtime/Spring.h>

#include <doctest/doctest.h>

#include <bit>
#include <cmath>
#include <cstdint>
#include <string>
#include "../Support.h"

using namespace Glassier;
using namespace Glassier::Components;
using namespace Glassier::Runtime;

namespace {

// MacLinearSliderKnob's flexInteraction for a regular knob (20 x 16) while it is pressed, or not.
SliderKnobFlex KnobFlex(bool pressed) {
    SliderKnobFlex flex;
    flex.settings = GlassFlexSettingsOf(GlassFlexVariant::LiquidLens, {20.0, 16.0});
    flex.activation = pressed ? FlexActivation::AlwaysActive : FlexActivation::Inactive;
    flex.movementSource = pressed;
    return flex;
}

SliderKnobInput Input(bool pressed, double x) {
    SliderKnobInput input;
    input.pressed = pressed;
    input.view = {x, 10.0, 20.0, 16.0};
    input.flex = KnobFlex(pressed);
    return input;
}

} // namespace

TEST_CASE("SliderKnobMotion: the growth is Animation.spring(response 0.25, damping 0.75) started by the press, from 0 to 1") {
    SliderKnobMotion motion;
    CHECK(motion.Step(Input(false, 100.0), 1.0).growth == 0.0);
    // The press frame: the animation starts with this frame's value change, so it has not run yet.
    CHECK(motion.Step(Input(true, 100.0), 1.05).growth == 0.0);
    Spring reference({0.25, 0.75}, 0.0);
    reference.Advance(1.05 - 1.0);
    reference.SetTarget(1.0);
    double time = 1.05;
    for (int frame = 0; frame < 30; ++frame) {
        const double next = time + 1.0 / 75.0;
        reference.Advance(next - time);
        time = next;
        // The same calls the motion makes, so the same bits.
        CHECK(Bits(motion.Step(Input(true, 100.0), time).growth) == Bits(reference.Value()));
    }
    // It overshoots (0.75 is underdamped) and settles on 1.
    SliderKnobMotion again;
    again.Step(Input(false, 100.0), 0.0);
    again.Step(Input(true, 100.0), 0.0);
    double peak = 0.0;
    for (int frame = 1; frame <= 150; ++frame) peak = std::max(peak, again.Step(Input(true, 100.0), frame / 75.0).growth);
    CHECK(peak > 1.0);
    CHECK(again.Step(Input(true, 100.0), 4.0).growth == 1.0);
}

TEST_CASE("SliderKnobMotion: the release runs the growth back to 0") {
    SliderKnobMotion motion;
    motion.Step(Input(false, 100.0), 0.0);
    motion.Step(Input(true, 100.0), 0.0);
    double time = 0.0;
    for (int frame = 0; frame < 150; ++frame) motion.Step(Input(true, 100.0), time += 1.0 / 75.0);
    CHECK(motion.Step(Input(true, 100.0), time + 1.0 / 75.0).growth == 1.0);
    time += 1.0 / 75.0;
    // The release frame: the target changes with it, the value has not moved yet.
    CHECK(motion.Step(Input(false, 100.0), time).growth == 1.0);
    CHECK(motion.NeedsFrame());
    time += 1.0 / 75.0;
    CHECK(motion.Step(Input(false, 100.0), time).growth < 1.0);
    for (int frame = 0; frame < 150; ++frame) motion.Step(Input(false, 100.0), time += 1.0 / 75.0);
    CHECK(motion.Step(Input(false, 100.0), time + 1.0 / 75.0).growth == 0.0);
    CHECK_FALSE(motion.NeedsFrame());
}

TEST_CASE("SliderKnobMotion: the flex is the liquid lens state fed by the knob's origin, movement source only") {
    SliderKnobMotion motion;
    GlassFlexConfiguration configuration;
    configuration.activation = FlexActivation::AlwaysActive;
    configuration.interactionSource = false;
    configuration.movementSource = true;
    GlassFlexState reference(GlassFlexSettingsOf(GlassFlexVariant::LiquidLens, {20.0, 16.0}), {20.0, 16.0}, configuration, FlexPointer::Mouse);
    reference.SetEnabled(true);
    // A knob dragged to the right with an acceleration, then at a constant speed, then slowing.
    double x = 100.0, speed = 0.0, time = 0.0;
    bool differs = false;
    for (int frame = 0; frame < 60; ++frame) {
        const double next = time + (frame == 0 ? 0.0 : 1.0 / 75.0);
        const double dt = next - time; // the clock's step as the motion takes it from two times
        time = next;
        speed += frame < 20 ? 40.0 : frame < 40 ? 0.0 : -40.0;
        x += speed * (1.0 / 75.0);
        reference.Advance(dt);
        reference.Update({x, 10.0});
        const SliderKnobPose pose = motion.Step(Input(true, x), time);
        const GlassFlexTransform want = reference.Transform();
        CHECK(Bits(pose.flex.scaleX) == Bits(want.scaleX));
        CHECK(Bits(pose.flex.scaleY) == Bits(want.scaleY));
        CHECK(Bits(pose.flex.translateX) == Bits(want.translateX));
        CHECK(Bits(pose.flex.translateY) == Bits(want.translateY));
        if (pose.flex.scaleX != 1.0) differs = true;
        // The lens range of a 20 x 16 knob under the cursor set: 0.9 to 1.1.
        CHECK(pose.flex.scaleX >= 0.85);
        CHECK(pose.flex.scaleX <= 1.15);
    }
    CHECK(differs);
}

TEST_CASE("SliderKnobMotion: not pressed, the knob's own motion does not flex it") {
    SliderKnobMotion motion;
    double x = 100.0;
    for (int frame = 0; frame < 30; ++frame) {
        x += frame * 0.5;
        const SliderKnobPose pose = motion.Step(Input(false, x), frame / 75.0);
        CHECK(pose.flex.scaleX == 1.0);
        CHECK(pose.flex.scaleY == 1.0);
        CHECK(pose.flex.translateX == 0.0);
        CHECK(pose.flex.translateY == 0.0);
    }
}

TEST_CASE("SliderKnobLookOf: the growth's animation crosses the white knob and the glass, both at the pose's size") {
    SliderKnob knob;
    knob.input.view = {100.0, 20.0, 20.0, 16.0}, knob.rest = {20.0, 16.0};
    SliderKnobPose pose;
    const SliderKnobLook rest = SliderKnobLookOf(knob, pose, 2.0);
    CHECK_FALSE(rest.glass.has_value());
    REQUIRE(rest.opaque.has_value());
    CHECK(rest.opaque->opacity == 1.0);
    CHECK(rest.opaque->frame.x == 100.0);
    pose.growth = 0.4;
    const SliderKnobLook between = SliderKnobLookOf(knob, pose, 2.0);
    CHECK_FALSE(between.opaque.has_value());
    REQUIRE(between.glass.has_value());
    REQUIRE(between.glass->over.has_value());
    CHECK(between.glass->over->opacity == doctest::Approx(0.6));
    CHECK(between.glass->over->frame.width == doctest::Approx(22.0));
    CHECK(between.glass->shape.configuration.Width == doctest::Approx(22.0));
    pose.growth = 1.05;   // the spring's overshoot
    const SliderKnobLook pressed = SliderKnobLookOf(knob, pose, 2.0);
    REQUIRE(pressed.glass.has_value());
    CHECK_FALSE(pressed.glass->over.has_value());
    CHECK(pressed.glass->shape.configuration.Width == doctest::Approx(25.25));
}
