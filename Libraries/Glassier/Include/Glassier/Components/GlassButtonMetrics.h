#pragma once

#include <array>
#include <cstdint>

// The numbers of DesignLibrary's macOS glass button (MacGlassButton, 26B131), the view SwiftUI's `.glass`, `.glass(Glass)` and
// `.glassProminent` button styles build on macOS. Its body (DesignLibrary.MacGlassButton.body_getter, 0x195e03b4c) is
//
//   label.font(.system(size: LabelFontSize, weight: .regular))
//        .foregroundStyle(MacButtonGlassForegroundStyle(interactionState, tintProminence, toggle .off))
//        .<FlexiblePaddingLayout, horizontal, minLength, idealLength>
//        .padding(.vertical, VerticalPadding)
//        .background { the border shape filled and stroked }
//        ._glassEffect(glass.interactive(interactionState != .disabled), in: borderShape)
//        .contentShape(borderShape)
//
// Every table is indexed by the button's MacSizeClass. Notes: DesignLibrary\GlassButton.md.
namespace Glassier::Components {

// SwiftUI.ControlSize.
enum class ControlSize : std::uint8_t { Mini = 0, Small = 1, Regular = 2, Large = 3, ExtraLarge = 4 };

// DesignLibrary.MacSizeClass: the five sizes and the three compatibility sizes.
enum class MacSizeClass : std::uint8_t {
    Mini = 0,
    Small = 1,
    Medium = 2,
    Large = 3,
    XLarge = 4,
    MiniCompatibility = 5,
    SmallCompatibility = 6,
    MediumCompatibility = 7,
};

// DesignLibrary.InteractionState.
enum class InteractionState : std::uint8_t { Idle = 0, Disabled = 1, Rollover = 2, Pressed = 3, DeeplyPressed = 4 };

// DesignLibrary.ButtonTintProminence.Kind.
enum class TintProminence : std::uint8_t { None = 0, Standard = 1, Increased = 2 };

// The label font's point size: dbl_195F99BB0, indexed in the body.
//@re D DesignLibrary DesignLibrary.MacGlassButton.body_getter
inline constexpr std::array<double, 8> GlassButtonFontSizes{11.0, 11.0, 13.0, 13.0, 13.0, 10.0, 11.0, 13.0};

// The vertical padding: qword_195F99BF0, indexed in the body.
//@re D DesignLibrary DesignLibrary.MacGlassButton.body_getter
inline constexpr std::array<double, 8> GlassButtonVerticalPaddings{1.0, 3.0, 4.0, 6.0, 10.0, 1.0, 2.0, 4.0};

// The horizontal flexible padding's minimum length (unk_195F99AF0).
//@re D DesignLibrary sub_195E03460
inline constexpr std::array<double, 8> GlassButtonMinLengths{4.0, 5.0, 5.0, 5.0, 10.0, 3.0, 4.0, 5.0};

// The horizontal flexible padding's ideal length (unk_195F99B30).
//@re D DesignLibrary sub_195E035A8
inline constexpr std::array<double, 8> GlassButtonIdealLengths{8.0, 10.0, 12.0, 14.0, 18.0, 5.0, 6.0, 8.0};

// Both lengths when the border shape is the circle (unk_195F99B70, taken by both functions).
//@re D DesignLibrary sub_195E03460
inline constexpr std::array<double, 8> GlassButtonCircleLengths{1.0, 3.0, 4.0, 6.0, 10.0, 1.0, 2.0, 4.0};

// DesignLibrary.ResolvedControlBorderShape: a rounded rectangle (its payload a ControlSize) or one of the two empty cases, the
// capsule and the circle (bytes 5 and 6, the extra inhabitants of ControlSize).
enum class BorderShape : std::uint8_t { RoundedRectangle, Capsule, Circle };

// The size class a control size gives a glass button.
// The size class a control size gives a glass button; the compatibility classes when the environment wants the pre-Solarium
// metrics (EnvironmentValues.wantsPreSolariumMetrics, false by default; no writer of it is found).
MacSizeClass MacSizeClassOf(ControlSize controlSize, bool wantsPreSolariumMetrics = false);

// MacGlassButton's own label font (the table above). Outside a toolbar the label closure of DesignLibraryBorderedButtonStyle
// writes Font._system(controlSize:) inside it, so that font reaches the title and the symbol (GlassButtonLabelFontSize); this
// one is the toolbar's, which is not ported.
double GlassButtonFontSize(MacSizeClass sizeClass);

// The NSControlSize Font._system(controlSize:) passes for a ControlSize: mini 2, small 1, regular 0, large 3, extraLarge 4.
int NSControlSizeOf(ControlSize controlSize);

// The label's font size outside a toolbar: +[NSFont systemFontSizeForControlSize:] of NSControlSizeOf, regular weight.
double GlassButtonLabelFontSize(ControlSize controlSize);

// The space between a Label's symbol and its title: TitleAndIconLabelStyle's HStack spacing is labelIconToTitleSpacing ??
// defaultLabelIconToTitleSpacing, both nil by default and written by nothing on the glass button's path, so the HStack takes
// ViewSpacing.distance between the image and the text, which has no shared category and falls to Spacing.defaultValue (8).
//@re D SwiftUI TitleAndIconLabelStyle.makeBody(configuration:)
inline constexpr double GlassButtonLabelIconSpacing = 8.0;
double GlassButtonVerticalPadding(MacSizeClass sizeClass);
// The horizontal FlexiblePaddingLayout's minimum and ideal length: the circle table for a circle, else the size's own.
double GlassButtonMinLength(MacSizeClass sizeClass, BorderShape shape);
double GlassButtonIdealLength(MacSizeClass sizeClass, BorderShape shape);

} // namespace Glassier::Components
