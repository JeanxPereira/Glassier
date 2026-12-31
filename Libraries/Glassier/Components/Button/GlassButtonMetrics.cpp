#include <Glassier/Components/GlassButtonMetrics.h>

#include <cstddef>

namespace Glassier::Components {

namespace {

//@own: a size class as the tables' index
std::size_t IndexOf(MacSizeClass sizeClass) {
    return static_cast<std::size_t>(sizeClass);
}

} // namespace

//@re D DesignLibrary sub_195F86A88
MacSizeClass MacSizeClassOf(ControlSize controlSize, bool wantsPreSolariumMetrics) {
    switch (controlSize) {
    case ControlSize::Mini: return wantsPreSolariumMetrics ? MacSizeClass::MiniCompatibility : MacSizeClass::Mini;
    case ControlSize::Small: return wantsPreSolariumMetrics ? MacSizeClass::SmallCompatibility : MacSizeClass::Small;
    case ControlSize::Regular: return wantsPreSolariumMetrics ? MacSizeClass::MediumCompatibility : MacSizeClass::Medium;
    case ControlSize::Large: return MacSizeClass::Large;
    case ControlSize::ExtraLarge: return MacSizeClass::XLarge;
    }
    return MacSizeClass::Medium; // an unknown case: 2
}

//@re D DesignLibrary DesignLibrary.MacGlassButton.body_getter
double GlassButtonFontSize(MacSizeClass sizeClass) {
    return GlassButtonFontSizes[IndexOf(sizeClass)];
}

//@re D DesignLibrary DesignLibrary.MacGlassButton.body_getter
double GlassButtonVerticalPadding(MacSizeClass sizeClass) {
    return GlassButtonVerticalPaddings[IndexOf(sizeClass)];
}

//@re D SwiftUI static Font._system(controlSize:)
int NSControlSizeOf(ControlSize controlSize) {
    switch (controlSize) {
    case ControlSize::Mini: return 2;
    case ControlSize::Small: return 1;
    case ControlSize::Regular: return 0;
    case ControlSize::Large: return 3;
    case ControlSize::ExtraLarge: return 4;
    }
    return 0;
}

//@re D UIFoundation +[NSFont systemFontSizeForControlSize:]
double GlassButtonLabelFontSize(ControlSize controlSize) {
    // Judged (SystemFontSize.txt): NSControlSize 0 13, 1 11, 2 9, 3 13, 4 13.
    switch (NSControlSizeOf(controlSize)) {
    case 1: return 11.0;
    case 2: return 9.0;
    default: return 13.0;
    }
}

//@re D DesignLibrary sub_195E03460
double GlassButtonMinLength(MacSizeClass sizeClass, BorderShape shape) {
    return (shape == BorderShape::Circle ? GlassButtonCircleLengths : GlassButtonMinLengths)[IndexOf(sizeClass)];
}

//@re D DesignLibrary sub_195E035A8
double GlassButtonIdealLength(MacSizeClass sizeClass, BorderShape shape) {
    return (shape == BorderShape::Circle ? GlassButtonCircleLengths : GlassButtonIdealLengths)[IndexOf(sizeClass)];
}

} // namespace Glassier::Components
