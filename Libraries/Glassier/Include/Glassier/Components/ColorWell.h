#pragma once

#include <Glassier/Components/ControlParts.h>
#include <Glassier/Components/GlassButtonMetrics.h>
#include <Glassier/Runtime/View.h>
#include <Glassier/Types.h>

#include <array>
#include <functional>
#include <optional>
#include <vector>

// SwiftUI's ColorPicker on macOS 27.2.1 (26B131): a PlatformColorWell (NSColorWell, style default) whose Aquaduck provider hosts
// DesignLibrary's MacColorWellBasicEngineering: the colour inset 3 points in a rounded rectangle of MacControlFill, the inner shape
// stroked by ControlBorderShapeStyle; a click activates the well and orders the colour panel front, a second one deactivates it.
// Notes: AppKit\ColorWell26B131.md.
namespace Glassier::Components {

// The well's ideal size by MacSizeClass (qword_195F9A1D8, qword_195F9A218): mini, small, medium, large, extraLarge, then the three compat.
//@re D DesignLibrary DesignLibrary.MacColorWellBasicEngineering.body_getter
inline constexpr std::array<double, 8> ColorWellWidths{32.0, 40.0, 48.0, 56.0, 72.0, 26.0, 32.0, 40.0};
//@re D DesignLibrary DesignLibrary.MacColorWellBasicEngineering.body_getter
inline constexpr std::array<double, 8> ColorWellHeights{16.0, 20.0, 24.0, 28.0, 36.0, 13.0, 16.0, 20.0};
// The ZStack's padding: the swatch's inset on every side (sub_195E07040).
inline constexpr double ColorWellInset = 3.0;
// MacColorSwatchEngineering's opacity when the interaction is disabled.
inline constexpr double ColorWellDisabledOpacity = 0.5;

struct ColorWellDrawing {
    Color color;
    bool active = false;
    InteractionState interaction = InteractionState::Idle;
    ControlSize controlSize = ControlSize::Regular;
    MacSizeClass sizeClass = MacSizeClass::Medium;
    Appearance appearance = Appearance::Light;
    bool appearsActive = true;
    std::optional<double> radius = {};   // the outer corner's; the control size's own without one
    bool swatch = true;                  // the colour is drawn with it, not over it
};

// A colour well by itself, for a program with a panel of its own: `color` and `active` (its panel open for it) are the caller's; `action` runs
// on a click, which asks to activate the well when it is not active and to deactivate it when it is. ColorPicker (ColorPicker.h) is the well
// over the system's panel.
struct ColorWellView {
    Color color;
    bool active = false;
    std::function<void()> action = {};
    std::function<void(Runtime::KeyModifiers)> pressed = {};   // in the action's place, with the keys held at the click
    Runtime::State<bool> highlighted = false;
    Runtime::Element body();
};

inline constexpr const char* ColorWellKind = "ColorWell";

void AppendColorWells(Runtime::DrawSpan list, Point origin, std::vector<ControlOverlay>& parts);

} // namespace Glassier::Components
