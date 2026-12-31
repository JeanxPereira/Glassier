#pragma once

#include <Glassier/Components/Button.h>
#include <Glassier/Components/ControlParts.h>
#include <Glassier/Runtime/Input.h>
#include <Glassier/Runtime/View.h>

#include <array>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

// Picker with the segmented style on macOS 27.2.1 (26B131): an NSSegmentedControl whose Solarium provider hosts DesignLibrary's
// MacSegmentedControlComposer. Inside content (SegmentedControlMorphology.content) a plain button's fill is behind every segment and the
// selected one is under a prominent button's. In navigation (what NSTabView's header asks for, the bezel role 1) the control is a regular
// glass under a quinary fill and the selection a "tab" glass that follows the tracked segment on a spring.
// Notes: DesignLibrary\SegmentedControl.md.
namespace Glassier::Components {

// A segment's height (dbl_195F9BFA0), its label's ideal padding on each side (unk_195F9BF60) and the separator's height
// (unk_195F9C020), by MacSizeClass.
//@re D DesignLibrary sub_195E1F3C0
inline constexpr std::array<double, 8> SegmentHeights{16.0, 20.0, 24.0, 28.0, 36.0, 13.0, 16.0, 20.0};
//@re D DesignLibrary sub_195E1F3C0
inline constexpr std::array<double, 8> SegmentPaddings{8.0, 10.0, 12.0, 14.0, 18.0, 5.0, 6.0, 8.0};
// And a symbol's that stands alone (unk_195F9BF20).
//@re D DesignLibrary sub_195E1F3C0
inline constexpr std::array<double, 8> SegmentSymbolPaddings{4.0, 5.0, 5.0, 5.0, 10.0, 3.0, 4.0, 5.0};
//@re D DesignLibrary sub_195E21040
inline constexpr std::array<double, 8> SegmentSeparatorHeights{10.0, 12.0, 14.0, 18.0, 20.0, 9.0, 10.0, 12.0};

// SegmentedControlMorphology: automatic is content outside a bar.
enum class SegmentedControlMorphology : std::uint8_t { Automatic = 0, Navigation = 1, Content = 2 };

// The two springs of the composer, both critically damped: the selection follows its index on 0.35, the lift on 0.25 (sub_195E2B1FC,
// sub_195E2B2AC).
//@re D DesignLibrary sub_195E2B1FC
inline constexpr double SegmentSelectionResponse = 0.35;
//@re D DesignLibrary sub_195E2B2AC
inline constexpr double SegmentLiftResponse = 0.25;

// The navigation selection's place, kept across descriptions.
struct SegmentedMotion;
std::shared_ptr<SegmentedMotion> MakeSegmentedMotion();

struct SegmentedDrawing {
    std::vector<std::string> titles;
    std::vector<Size> labels;
    std::vector<double> widths;   // each segment's at its ideal
    int selected = -1, pressed = -1;
    bool enabled = true;
    ControlSize controlSize = ControlSize::Regular;
    BorderShape shape = BorderShape::RoundedRectangle;
    MacSizeClass sizeClass = MacSizeClass::Medium;
    Appearance appearance = Appearance::Light;
    bool appearsActive = true;
    bool navigation = false;
    std::shared_ptr<SegmentedMotion> motion;
};

// The segment the keys are at, and the selection they moved from: another selection takes the key segment to it.
struct SegmentKey {
    int selected = -1, segment = -1;
    bool operator==(const SegmentKey&) const = default;
};

struct SegmentedControlView {
    std::vector<std::string> titles;
    int selected = -1;
    std::function<void(int)> action;
    SegmentedControlMorphology morphology = SegmentedControlMorphology::Automatic;
    // Whether the control takes the focus and the arrows itself; a tab view's header leaves both to the tab view.
    bool focusable = true;
    // Where a holder (the tab view) is told each segment's width at the description.
    std::shared_ptr<std::vector<double>> widthsOut = nullptr;
    Runtime::State<int> pressed = -1;
    Runtime::State<SegmentKey> key = SegmentKey{};
    Runtime::State<std::shared_ptr<SegmentedMotion>> motion = MakeSegmentedMotion();
    Runtime::Element body();
};

Runtime::Element SegmentedControl(std::vector<std::string> titles, int selected, std::function<void(int)> action = {},
                                  SegmentedControlMorphology morphology = SegmentedControlMorphology::Automatic);
//@own: the binding's value and its write
inline Runtime::Element SegmentedControl(std::vector<std::string> titles, Runtime::Binding<int> selection,
                                         SegmentedControlMorphology morphology = SegmentedControlMorphology::Automatic) {
    return SegmentedControl(std::move(titles), *selection, selection.Setter(), morphology);
}

// The index the navigation selection is drawn at (sub_195E2560C): the tracked segment while one is under the press, else the selection.
int SegmentShownIndex(int selected, int pressed);

// The key segment's focus ring radius with all four corners rounded (a key segment not selected): a capsule's half the shorter side, else
// the control size's base (4, 5, 6, 7, 9) less the navigation inset of the size class (0, 2, 2, 2, 4, 0, 1.5, 2), not below 0.
double SegmentFocusRadius(BorderShape shape, ControlSize controlSize, MacSizeClass sizeClass, bool navigation, Rect segment);

inline constexpr const char* SegmentedControlKind = "SegmentedControl";

// The segment at an x of the control, -1 beyond its ends.
int SegmentAt(const std::vector<double>& widths, double x);
// The content morphology's parts, and the navigation's glasses with their labels over them; true while a selection still moves.
// `layers` are the layers the glasses were last drawn on: a navigation control's track glass adapts, and the fill inside it takes the
// scheme that glass adapted to (ControlLayers::Adapted at the glass's place in `glasses`).
bool AppendSegmentedControls(Runtime::DrawSpan list, Point origin, double scale, std::optional<double> time,
                             std::vector<ControlOverlay>& parts, std::vector<ControlGlass>& glasses, const ControlLayers* layers = nullptr);

} // namespace Glassier::Components
