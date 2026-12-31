#pragma once

#include <Glassier/Components/ControlParts.h>
#include <Glassier/Components/GlassLayers.h>
#include <Glassier/Components/SliderKnobMotion.h>
#include <Glassier/Components/Slider.h>
#include <Glassier/Runtime/View.h>
#include <Glassier/Types.h>

#include <cstddef>
#include <list>
#include <memory>
#include <optional>
#include <string>
#include <vector>

// The bridge from a Runtime slider to pixels (M3 Stage 8), Glassier's own: a Graph's draw list of sliders turned into what the
// window draws (SliderParts, read in Slider.h): the track's and the fill's MacControlFill layers and the knob at rest (white,
// with its two drop shadows) painted source-over, and the knob pressed (its glass) composed by GlassLayers over what lies under
// it. What the bridge decides that SwiftUI's rendering would decide is named in `seams`:
//   HostingRootPlacement  the root's placement in the body is the caller's `origin` (the Runtime's own seam).
//   PixelSnapping         frames are taken in points times the scale, unrounded.
//   CapsuleCorner         a continuous capsule's corners are filled as circular arcs (the continuous curve of SwiftUI's path is
//                         not read for a fill; GlassButtonScene's FillCorner).
//   SliderShadowRadius    how SwiftUI renders ShadowStyle.drop's radius is not read: the painter blurs the knob's coverage with
//                         a Gaussian whose standard deviation is the radius in points, as QuartzCore's shadowRadius and the
//                         window server's shadow are (Notes AppKit\WindowAnimations.md, SkyLight\WindowShadowRendering.md).
//   SliderKnobGlass       a draw of the knob's glass that reaches a path the host does not read (the tree throws, naming it)
//                         is not drawn, the body left as it was, and the seam carries what stopped it. The pressed knob (25 x
//                         20) draws its highlight through emit_one_part_rect and is composed.
//   SliderKnobFlexGeometry  the flex's matrix (FlexStateModifier, a GeometryEffect: scale about the view's centre, then the
//                         translation) reaches the knob's SDF element as the layer's transform, which QuartzCore draws as an affine
//                         image of the glass (emit_one_part_rect's rect state carries the gstate's transform and the field is
//                         evaluated in the element's own space: OnePartRect26B131.md). Glassier's host draws no transform: the knob
//                         is a capsule of the scaled size at the translated place, its corners circular (the affine image's are
//                         elliptical, by the flex's 10 percent at most), and its highlight and refraction are those of that capsule.
//   SliderKnobClock       a scene with no clock (`time`) draws the glass at rest: grown, the flex not driven.
//   SliderKnobGrowthFrame the growth animation is taken to interpolate the knob's frame size linearly (SliderKnobMotion.h).
//   KnobGlassOpacity      between its two looks the opaque knob fades over the whole glass (ControlGlass).
//   GlassDiffusionRecipe  the environment's GlassDiffusionKey reaches the knob's drawing but not the recipe.
namespace Glassier::Components {

// A part painted source-over, in body points: a continuous capsule filled with a colour at an opacity, with drop shadows.
struct SliderOverlay {
    SliderPart::Kind kind = SliderPart::Kind::Track;
    Rect frame;
    double cornerRadius = 0.0;
    Color color;
    double opacity = 1.0;
    std::vector<SliderShadow> shadows;
    std::optional<ContainerBounds> container = {};   // what cuts it
};

// One slider of the scene, for the host's pointer: its frame in body points and its knob's length.
struct SliderHit {
    std::size_t index = 0;
    Rect frame;
    double knobLength = 0.0;
    double value = 0.0;
};

// One slider's knob in a scene: its input to the motion (SliderKnobMotion.h) and the glass shape it moves. The shape in `glass`
// is at the animation's end (grown by 1.25, the flex at rest); the painter draws the motion's pose of it.
struct SliderKnob {
    std::size_t slider = 0;              // the slider's index in `hits`
    std::optional<std::size_t> glass;    // the knob's shape in `glass`: only while it is pressed
    SliderKnobInput input;
    Size rest;                           // the knob's unscaled size (along, across), the frame of the flex's view
    ControlSize controlSize = ControlSize::Regular;
    Appearance appearance = Appearance::Light;
    std::optional<ContainerBounds> container = {};   // what cuts it
};

// What a scene draws, in order: `under` (track, fill, the knob at rest), then `glass` (the pressed knob) composed over it.
struct SliderScene {
    std::vector<SliderOverlay> under;
    std::vector<GlassShape> glass;
    std::vector<SliderHit> hits;
    std::vector<SliderKnob> knobs;
    // The host's clock in seconds, any origin, when the knob's motion is to run (SliderKnobMotion::Step); none draws the glass at rest.
    std::optional<double> time;
    bool valueMoving = false; // a value's press spring still runs
    std::vector<std::string> seams;
};

// The scene of `list`'s sliders, the root placed at `origin` (body points) in a body of `scale` device pixels per point. At `time`
// (the host's clock) each slider's value is drawn through its SliderValueMotion; without one, at the value described.
SliderScene SliderSceneOf(Runtime::DrawSpan list, Point origin, double scale, std::optional<double> time = std::nullopt);

// The knob in a pose, its two looks at the opacities the growth's animation gives them: the glass while it is at all pressed, the opaque
// knob over it until it is wholly so, or alone at rest.
struct SliderKnobLook {
    std::optional<ControlGlass> glass;
    std::optional<ControlOverlay> opaque;
};
SliderKnobLook SliderKnobLookOf(const SliderKnob& knob, const SliderKnobPose& pose, double scale);

} // namespace Glassier::Components
