#pragma once

// The glow of an interactive glass (`FlexInteraction` behavior `.glow`, bit 4 of the behaviors): the light that follows the
// pointer. Read on 26B131 in Glassier-Evidence Notes/SwiftUICore/FlexGlow26B131.md.
//
// The chain. Every frame `FlexValue.updateFlexEffect` (SwiftUICore 0x190c21748) calls `updateGlow` (0x190c24650), which gives
// five springs' values (the big and the little glow's opacity, the little glow's scale and its position) and the little glow's
// diameter; `FlexEffectModifier.body` overlays `GlowContainer` (0x190c1f0c4), clipped to the glass's shape, when either opacity is
// positive. GlowContainer is two CALayers of one ZStack, each carrying a backdrop-aware `vibrantColorMatrix` filter:
//   FlexInteraction.BigGlow     a white layer over the whole view, its opacity the big glow's;
//   FlexInteraction.LittleGlow  a pill layer (frame diameter x diameter, scaled about its centre, positioned at the glow's
//                               position) with no content but a white shadow of radius diameter / 2, its opacity the little
//                               glow's.
// QuartzCore reduces each lone backdrop-aware vibrantColorMatrix to compositing filter 61 (blend 42): the matrix applied to the
// backdrop, in the source's alpha, over what is beneath.
//
// Seams (unread; each is a function the caller gives, never a value here):
//   GlowShadowCoverage  the alpha of a CALayer's shadow of a pill (QuartzCore's ShadowNode::apply, emit_shadow_round_rect and
//                       the shadow cache's rasterized path for a pill of this size) is the caller's.
//   GlowClipCoverage    the coverage of the clip the overlay takes (the glass's shape: ClipEffect over an AnyShape) is the
//                       caller's.
//   GlowLayerOpacity    the layers' opacity is folded into the source alpha; the group QuartzCore may make of a filtered layer
//                       of opacity below 1 is not read (blend 42 is linear in the source alpha, so the two agree).
//   GlowStoredBit       phase bit 0 of a released gesture (the meaning of `storedBit0`) selects a zero location in
//                       updateFlexEffect; what it stands for is not read.
//   GlowSpringBlend     the glow's spring tuple (response, damping, blendDuration, delay) is self[46..49]; blendDuration and
//                       delay are taken as the flex pair's zeros (the struct's tail is not mapped field by field).
#include <Glassier/Material/GlassRecipe.h>
#include <Glassier/Material/HighlightGroup.h>
#include <Glassier/Runtime/Spring.h>
#include <Glassier/Types.h>

#include <array>
#include <functional>

namespace Glassier::Material::Glow {

// What updateGlow reads: the gate (accessibilityReduceHighlightingEffects, self[9]), the gesture (phase bit 7 clear while it is
// active; Interaction +68, the glow behavior), the pointer's location and the press's start in the view's space, the view's
// size and the three numbers of the settings' parameter set the pointer's kind picked (FlexInteraction.Settings.ParameterSet
// +8, +16, +24).
struct GlowInput {
    bool reduceHighlightingEffects = false;
    bool gestureActive = false;
    bool glowBehavior = true;
    Point location;
    Point start;
    Size size;
    double bigGlowOpacity = 0.0;
    double littleGlowOpacity = 0.0;
    double littleGlowDissipationDistance = 0.0;
};

// The targets updateGlow gives its five springs and the little glow's diameter.
struct GlowTargets {
    double radius = 0.0;
    double bigOpacity = 0.0;
    double littleOpacity = 0.0;
    double scale = 4.0;
    // The spring responses (damping 1 for all): the big glow's, and the little glow's opacity and scale's; the position's is
    // GlowPositionResponse.
    double bigResponse = 0.5;
    double littleResponse = 0.5;
};
GlowTargets GlowTargetsOf(const GlowInput& input);

inline constexpr double kGlowPositionResponse = 0.15;

// updateGlow's output (FlexEffectModifier +64..+112): the two opacities, the little glow's diameter, its position and scale, and
// whether a spring is still moving.
struct GlowValues {
    double bigOpacity = 0.0;
    double littleOpacity = 0.0;
    double radius = 0.0;
    double x = 0.0;
    double y = 0.0;
    double scale = 1.0;
    bool unstable = false;
};

// The glow's five springs as `FlexValue` keeps them (self+22, +26, +30, +34, +38), at rest at (0, 0, 0, 0, 4).
class GlowState {
public:
    GlowState();
    // The frame's update at the current time: at the start of a gesture the scale spring is put on 1 and the position springs on
    // the location (resetSpringState), then the targets are set (updateGlow). `location` and `start` as updateGlow takes them.
    void Update(const GlowInput& input);
    // The host clock moves on by `seconds`.
    void Advance(double seconds);
    GlowValues Values() const;

private:
    Runtime::Spring big_, little_, x_, y_, scale_;
    GlowInput last_;
    GlowTargets targets_;
    bool wasActive_ = false;
    bool gated_ = false;
};

// The color matrices of the two layers' filters (`_ColorMatrix.YCC.colorMatrix.getter` and `_ColorMatrix.apply(fills:)`).
Recipe::RecipeColorMatrix GlowBigMatrix();
// The little glow's gray: powf(0.43127963, 2.4) in the light scheme, powf(0.7630332, 2.4) in the dark one.
float GlowLittleGray(bool dark);
Recipe::RecipeColorMatrix GlowLittleMatrix(bool dark);

// The 24 floats of the compositing record of a layer's filter (SdfEffect::PrepareCompositingVibrantColorMatrix: the matrix by
// columns, the clamp's root, preserve-hue, two zeros) for `matrix`, backdrop-aware, no clamp (unset).
std::array<float, 24> GlowRecordOf(const Recipe::RecipeColorMatrix& matrix);

// One layer's draw: the source alpha (the layer's opacity), the filter's record.
struct GlowBigLayer {
    double opacity = 0.0;
    std::array<float, 24> record{};
};
struct GlowLittleLayer {
    double opacity = 0.0;
    // The layer's frame (diameter x diameter) centred on `center` in the view's space, scaled about the centre by `scale`; its
    // shadow's radius, in the layer's own space; the layer's corner radius is kCALayerCornerRadiusAutomaticPill.
    Point center;
    double diameter = 0.0;
    double scale = 1.0;
    double shadowRadius = 0.0;
    std::array<float, 24> record{};
};
struct GlowLayers {
    GlowBigLayer big;
    GlowLittleLayer little;
};
GlowLayers GlowLayersOf(const GlowValues& values, bool dark);

} // namespace Glassier::Material::Glow
