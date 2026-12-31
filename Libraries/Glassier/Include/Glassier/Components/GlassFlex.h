#pragma once

#include <Glassier/Types.h>

#include <cstdint>

// The flex settings of an interactive glass (SwiftUICore 26B131, FlexInteraction.Settings). A glass button's
// `._glassEffect(glass.interactive(state != .disabled))` sets only the Glass's interactive bit (`_Glass.interactive(_:)`,
// 0x190e81bac), so `_GlassEntryView.body` (0x1911c9778) leaves the flex configuration nil and `ResolvedCoreInteraction.value`
// (0x190c1b370) takes the defaults: behaviors .all (flex, lift, glow), variant .automatic, activation .automatic, sources .all.
// `.automatic` picks its settings by the view's size (Settings.init(_:size:), 0x1908b1100). Notes: DesignLibrary\GlassButton.md,
// SwiftUICore\FlexInteraction.md (the windowControl variant, the formulas Window\Flex.h ports for the traffic lights).
//
// Not covered: FlexiGlassSettingsOverrideObserver.applyOverrides (a runtime override), the glow's drawing, the movement source,
// and which of the touch or cursor set a button gets (the event mask follows the flexiGlass feature flags).
namespace Glassier::Components {

// FlexInteraction.Variant (raw values of Settings.init(_:size:)); the button uses Automatic, the slider's knob LiquidLens
// (FlexInteraction.Variant.liquidLens, 0x190c16a68, stores 6). The others are not ported.
enum class GlassFlexVariant : std::uint8_t { Automatic = 0, UltraSmall = 1, Small = 2, Large = 3, LiquidLens = 6 };

// FlexInteraction.Settings.ParameterSet: 18 doubles, in their order.
struct GlassFlexParameterSet {
    double associatedDimension;
    double bigGlowOpacity;
    double littleGlowOpacity;
    double littleGlowDissipationDistance;
    double liftScalePoints;
    double scaleDistanceThreshold;
    double movementNormalizationFactor;
    double movementScalePoints;
    double movementMinScale;
    double movementMaxScale;
    double interactionPulseNormalizationFactor;
    double interactionPulseScalePointsX;
    double interactionPulseScalePointsY;
    double interactionPulseDriftRatio;
    double scaleSpringResponse;
    double scaleSpringDamping;
    double scaleSpringTrackingResponse;
    double scaleSpringTrackingDamping;
};

// FlexInteraction.Settings: 288 bytes, the touch set then the cursor set (picked when the input mask has the mouse bit).
struct GlassFlexSettings {
    GlassFlexParameterSet touch;
    GlassFlexParameterSet cursor;
};

// Settings.init(variant, size:) for the variants above.
GlassFlexSettings GlassFlexSettingsOf(GlassFlexVariant variant, Size size);

} // namespace Glassier::Components
