#pragma once

#include <Glassier/Components/Font.h>

#include <cstdint>

// Which of Apple's systems a view is drawn after, and how large the person reads: two words of the environment that the texts and the controls
// under them take their measures from. A Mac's view is `.Environment<InterfaceIdiomKey>(InterfaceIdiom::Phone)` away from an iPhone's.
//
// The texts, the switch, the slider, the stepper, the segmented control, the buttons and the list have an iPhone's form (Notes: UIKit\Controls24B156.md, List24B156.md); the other
// controls are the Mac's in both.
namespace Glassier::Components {

enum class InterfaceIdiom : std::uint8_t { Mac, Phone };
struct InterfaceIdiomKey {
    using Value = InterfaceIdiom;
    static Value DefaultValue() { return InterfaceIdiom::Mac; }
};

// EnvironmentValues.dynamicTypeSize: the size the person chose for what they read; Large is the one a system comes with.
enum class DynamicTypeSize : std::uint8_t { XSmall, Small, Medium, Large, XLarge, XXLarge, XXXLarge, Accessibility1, Accessibility2, Accessibility3, Accessibility4, Accessibility5 };
struct DynamicTypeSizeKey {
    using Value = DynamicTypeSize;
    static Value DefaultValue() { return DynamicTypeSize::Large; }
};

// A style's point size in an idiom at a size of the person's.
double TextStyleSize(TextStyle style, InterfaceIdiom idiom, DynamicTypeSize size = DynamicTypeSize::Large);

} // namespace Glassier::Components
