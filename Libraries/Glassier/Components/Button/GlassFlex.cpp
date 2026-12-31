#include <Glassier/Components/GlassFlex.h>

#include <algorithm>

namespace Glassier::Components {

namespace {

// The movement and pulse fields every variant here shares (+48..+104): normalization 10000, scale points 0, scale 0.9 to 1.1,
// pulse normalization 1, pulse points and drift 0.
//@re D SwiftUICore SwiftUI.FlexInteraction.Settings.init(_:size:)
GlassFlexParameterSet Set(double dimension, double bigGlow, double littleGlow, double dissipation, double lift, double threshold,
                          double response, double damping, double trackingResponse, double trackingDamping) {
    return GlassFlexParameterSet{dimension, bigGlow, littleGlow, dissipation, lift, threshold, 10000.0, 0.0, 0.9, 1.1, 1.0,
                                 0.0,       0.0,     0.0,        response,    damping, trackingResponse, trackingDamping};
}

// Settings.small, as the judged init returns it for variant 2.
//@re D SwiftUICore SwiftUI.FlexInteraction.Settings.init(_:size:)
GlassFlexSettings Small() {
    return {Set(44.0, 1.0, 1.0, 50.0, 16.0, 6000.0, 0.4, 0.375, 0.262, 0.625),
            Set(80.0, 0.75, 0.75, 50.0, 2.25, 60000.0, 0.25, 0.375, 0.262, 0.625)};
}

// Settings.large, as the judged init returns it for variant 3.
//@re D SwiftUICore SwiftUI.FlexInteraction.Settings.init(_:size:)
GlassFlexSettings Large() {
    return {Set(160.0, 0.0, 0.2, 50.0, 4.0, 24000.0, 0.36, 0.6, 0.314, 0.625),
            Set(160.0, 0.0, 0.0375, 25.0, 2.0, 70000.0, 0.25, 0.6, 0.314, 0.625)};
}

// ultraSmall: small with touch +40 2000, cursor +16 0.2625, cursor +32/+40 (2.5, 60000) from 0x191393F90 and cursor +112/+120
// (0.25, 0.629) from 0x191393FA0.
//@re D SwiftUICore SwiftUI.FlexInteraction.Settings.init(_:size:)
GlassFlexSettings UltraSmall() {
    GlassFlexSettings settings = Small();
    settings.touch.scaleDistanceThreshold = 2000.0;
    settings.cursor.littleGlowOpacity = 0.2625;
    settings.cursor.liftScalePoints = 2.5;
    settings.cursor.scaleDistanceThreshold = 60000.0;
    settings.cursor.scaleSpringResponse = 0.25;
    settings.cursor.scaleSpringDamping = 0.629;
    return settings;
}

// (value - from) / (to - from), 1 above 1, 0 below 0 (and for NaN): FCSEL GT then GE.
//@re D SwiftUICore SwiftUI.FlexInteraction.Settings.init(_:size:)
double Fraction(double value, double from, double to) {
    const double t = (value - from) / (to - from);
    const double upper = t > 1.0 ? 1.0 : t;
    return t >= 0.0 ? upper : 0.0;
}

// small + (large - small) * t.
//@re D SwiftUICore SwiftUI.FlexInteraction.Settings.init(_:size:)
double Blend(double small, double large, double t) {
    return small + (large - small) * t;
}

// One set between small and large: the longer side drives the glows, the dissipation and the springs, the shorter side the lift,
// the threshold and the movement normalization; the dimension and +56..+104 stay small's.
//@re D SwiftUICore SwiftUI.FlexInteraction.Settings.init(_:size:)
GlassFlexParameterSet Between(const GlassFlexParameterSet& s, const GlassFlexParameterSet& l, double longer, double shorter) {
    const double tMax = Fraction(longer, s.associatedDimension, l.associatedDimension);
    const double tMin = Fraction(shorter, s.associatedDimension, l.associatedDimension);
    GlassFlexParameterSet set = s;
    set.bigGlowOpacity = Blend(s.bigGlowOpacity, l.bigGlowOpacity, tMax);
    set.littleGlowOpacity = Blend(s.littleGlowOpacity, l.littleGlowOpacity, tMax);
    set.littleGlowDissipationDistance = Blend(s.littleGlowDissipationDistance, l.littleGlowDissipationDistance, tMax);
    set.liftScalePoints = Blend(s.liftScalePoints, l.liftScalePoints, tMin);
    set.scaleDistanceThreshold = Blend(s.scaleDistanceThreshold, l.scaleDistanceThreshold, tMin);
    set.movementNormalizationFactor = Blend(s.movementNormalizationFactor, l.movementNormalizationFactor, tMin);
    set.scaleSpringResponse = Blend(s.scaleSpringResponse, l.scaleSpringResponse, tMax);
    set.scaleSpringDamping = Blend(s.scaleSpringDamping, l.scaleSpringDamping, tMax);
    set.scaleSpringTrackingResponse = Blend(s.scaleSpringTrackingResponse, l.scaleSpringTrackingResponse, tMax);
    set.scaleSpringTrackingDamping = Blend(s.scaleSpringTrackingDamping, l.scaleSpringTrackingDamping, tMax);
    return set;
}

// liquidLens (case 6): t = clamp((shorter - 37) / 33, 0, 1) (FCSEL: 1 above 1, 0 below 0, 1 for NaN); every field 0 but the
// movement and pulse ones and the springs, each set from t with a multiply then an add (xmmword_191393F50..F80).
//@re D SwiftUICore SwiftUI.FlexInteraction.Settings.init(_:size:)
GlassFlexSettings LiquidLens(Size size) {
    const double shorter = size.height < size.width ? size.height : size.width;
    const double fraction = (shorter + -37.0) / 33.0;
    const double upper = fraction <= 1.0 ? fraction : 1.0;
    const double t = fraction < 0.0 ? 0.0 : upper;
    const double normalizationStep = t * 500.0;
    const double normalization = normalizationStep + 2000.0;
    const double touchPointsStep = t * 90.0;
    const double touchPoints = touchPointsStep + 10.0;
    const double minStep = t * -0.15000000000000002;
    const double minScale = minStep + 0.9;
    const double maxStep = t * 0.04999999999999982;
    const double maxScale = maxStep + 1.1;
    const double responseStep = t * 0.055999999999999994;
    const double response = responseStep + 0.44400000000000001;
    const double dampingStep = t * 0.43999999999999995;
    const double damping = dampingStep + 0.56000000000000005;
    const double trackingDampingStep = t * 0.33999999999999997;
    const double trackingDamping = trackingDampingStep + 0.56;
    const double cursorPointsStep = t * 22.5;
    const double cursorPoints = cursorPointsStep + 2.5;
    const GlassFlexParameterSet touch{0.0, 0.0, 0.0, 0.0, 0.0, 0.0, normalization, touchPoints, minScale, maxScale, 1.0, 0.0, 0.0,
                                      0.0, response, damping, response, trackingDamping};
    GlassFlexParameterSet cursor = touch;
    cursor.movementScalePoints = cursorPoints;
    return {touch, cursor};
}

} // namespace

//@re D SwiftUICore SwiftUI.FlexInteraction.Settings.init(_:size:)
GlassFlexSettings GlassFlexSettingsOf(GlassFlexVariant variant, Size size) {
    switch (variant) {
    case GlassFlexVariant::UltraSmall: return UltraSmall();
    case GlassFlexVariant::Small: return Small();
    case GlassFlexVariant::Large: return Large();
    case GlassFlexVariant::LiquidLens: return LiquidLens(size);
    case GlassFlexVariant::Automatic: break;
    }
    // .automatic: FCMP D15, #120.0 on the longer side; below it ultraSmall, from it small blended into large.
    const double longer = std::max(size.width, size.height);
    const double shorter = std::min(size.width, size.height);
    if (longer < 120.0) return UltraSmall();
    const GlassFlexSettings small = Small();
    const GlassFlexSettings large = Large();
    return {Between(small.touch, large.touch, longer, shorter), Between(small.cursor, large.cursor, longer, shorter)};
}

} // namespace Glassier::Components
