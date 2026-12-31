// The glow's state: SwiftUICore's FlexCoreInteractionModifier.FlexValue.updateGlow (0x190c24650) and the part of updateFlexEffect
// (0x190c21748) that feeds it (26B131). Glassier-Evidence Notes/SwiftUICore/FlexGlow26B131.md.
#include <Glassier/Material/Glow.h>

#include <algorithm>
#include <cmath>

namespace Glassier::Material::Glow {
namespace {

// The little glow's diameter: min(width, height) * 1.5 (FMUL by 1.5 in updateGlow, 0x3FF8000000000000), at most 160.
//@re D SwiftUICore FlexCoreInteractionModifier.FlexValue.updateGlow
constexpr double kRadiusFactor = 1.5;

//@re D SwiftUICore FlexCoreInteractionModifier.FlexValue.updateGlow
constexpr double kRadiusCap = 160.0;

// The scale target at rest and after a release (v16 = 4.0, the initial value of the scale spring set in _makeView), within the
// dissipation distance (1.0) and beyond it (2.0).
//@re D SwiftUICore FlexCoreInteractionModifier.FlexValue.updateGlow
constexpr double kScaleIdle = 4.0;

//@re D SwiftUICore FlexCoreInteractionModifier.FlexValue.updateGlow
constexpr double kScaleNear = 1.0;

//@re D SwiftUICore FlexCoreInteractionModifier.FlexValue.updateGlow
constexpr double kScaleFar = 2.0;

// The response of the little glow's opacity and scale springs: 0.1 within the dissipation distance of a gesture with the glow
// behavior, else 0.5; the big glow's: 0.1 while the gesture is active, else 0.5. The damping is 1.0 (0x3FF0000000000000 into
// self[47]) for all five springs.
//@re D SwiftUICore FlexCoreInteractionModifier.FlexValue.updateGlow
constexpr double kResponseFast = 0.1;

//@re D SwiftUICore FlexCoreInteractionModifier.FlexValue.updateGlow
constexpr double kResponseSlow = 0.5;

//@re D SwiftUICore FlexCoreInteractionModifier.FlexValue.updateGlow
constexpr double kDamping = 1.0;

// A spring still moves when its velocity passes 0.0001, and the glow is unstable only while an opacity (its value or its target)
// is positive.
//@re D SwiftUICore FlexCoreInteractionModifier.FlexValue.updateGlow
constexpr double kRest = 0.0001;

} // namespace

//@re D SwiftUICore FlexCoreInteractionModifier.FlexValue.updateGlow
GlowTargets GlowTargetsOf(const GlowInput& input) {
    GlowTargets targets;
    targets.radius = std::min(std::min(input.size.width, input.size.height) * kRadiusFactor, kRadiusCap);
    // The big glow's response is 0.1 while the gesture is active (phase bit 7 clear), whatever its behaviors.
    targets.bigResponse = input.gestureActive ? kResponseFast : kResponseSlow;
    targets.littleResponse = kResponseSlow;
    targets.scale = kScaleIdle;
    if (input.gestureActive && input.glowBehavior) {
        const double dx = input.location.x - input.start.x;
        const double dy = input.location.y - input.start.y;
        const double distance = std::sqrt(dx * dx + dy * dy);
        targets.bigOpacity = input.bigGlowOpacity;
        targets.littleOpacity = input.littleGlowOpacity;
        if (input.littleGlowDissipationDistance < distance) {
            targets.littleOpacity *= 0.5;
            targets.scale = kScaleFar;
        } else {
            targets.scale = kScaleNear;
            targets.littleResponse = kResponseFast;
        }
    }
    return targets;
}

// _makeView (0x190c1bb98) gives the five glow states: zero for the two opacities and the position, 4.0 for the scale
// (0x4010000000000000); the springs' parameters are set each frame.
//@re D SwiftUICore FlexCoreInteractionModifier.FlexValue._makeView
GlowState::GlowState()
    : big_({kResponseSlow, kDamping}, 0.0),
      little_({kResponseSlow, kDamping}, 0.0),
      x_({kGlowPositionResponse, kDamping}, 0.0),
      y_({kGlowPositionResponse, kDamping}, 0.0),
      scale_({kResponseSlow, kDamping}, kScaleIdle) {}

// updateFlexEffect (the resets, before updateGlow) and updateGlow's spring part.
//@re D SwiftUICore FlexCoreInteractionModifier.FlexValue.updateGlow
void GlowState::Update(const GlowInput& input) {
    // At the start of a gesture (phase active and the previous-active flag, self+170, clear) resetSpringState(to:at:) puts the
    // scale spring on 1.0 and the two position springs on the location, at rest (x = value, u = 0, a = 0).
    if (input.gestureActive && !wasActive_) {
        scale_.Jump(kScaleNear);
        x_.Jump(input.location.x);
        y_.Jump(input.location.y);
    }
    wasActive_ = input.gestureActive;
    last_ = input;
    gated_ = input.reduceHighlightingEffects;
    if (gated_) return;
    targets_ = GlowTargetsOf(input);
    big_.SetParameters({targets_.bigResponse, kDamping});
    little_.SetParameters({targets_.littleResponse, kDamping});
    scale_.SetParameters({targets_.littleResponse, kDamping});
    x_.SetParameters({kGlowPositionResponse, kDamping});
    y_.SetParameters({kGlowPositionResponse, kDamping});
    big_.SetTarget(targets_.bigOpacity);
    little_.SetTarget(targets_.littleOpacity);
    scale_.SetTarget(targets_.scale);
    x_.SetTarget(input.location.x);
    y_.SetTarget(input.location.y);
}

//@re D SwiftUICore FlexCoreInteractionModifier.FlexValue.updateGlow
void GlowState::Advance(double seconds) {
    big_.Advance(seconds);
    little_.Advance(seconds);
    x_.Advance(seconds);
    y_.Advance(seconds);
    scale_.Advance(seconds);
}

//@re D SwiftUICore FlexCoreInteractionModifier.FlexValue.updateGlow
GlowValues GlowState::Values() const {
    GlowValues values;
    if (gated_) return values; // the opacities 0, the diameter 0, the position (0, 0), the scale 1.0, stable
    values.bigOpacity = big_.Value();
    values.littleOpacity = little_.Value();
    values.radius = targets_.radius;
    values.x = x_.Value();
    values.y = y_.Value();
    values.scale = scale_.Value();
    const bool visible = values.bigOpacity > kRest || targets_.bigOpacity > 0.0 || values.littleOpacity > kRest ||
                         targets_.littleOpacity > 0.0;
    values.unstable = visible && (std::abs(big_.Velocity()) > kRest || std::abs(little_.Velocity()) > kRest ||
                                  std::abs(x_.Velocity()) > kRest || std::abs(y_.Velocity()) > kRest ||
                                  std::abs(scale_.Velocity()) > kRest);
    return values;
}

} // namespace Glassier::Material::Glow
