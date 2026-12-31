#pragma once

#include <Glassier/Components/Button.h>
#include <Glassier/Components/ControlParts.h>
#include <Glassier/Components/PressInput.h>
#include <Glassier/Runtime/View.h>

#include <functional>
#include <optional>
#include <string>
#include <vector>

// SwiftUI's bordered button on macOS 27.2.1 (26B131), DesignLibrary's MacPushButton (body 0x195df0010): the label in the glass button's
// paddings and border shape (the tables at 0x195F980F8, 0x195F98138 and 0x195F981F8 are MacGlassButton's) over PushButtonFill. Notes:
// DesignLibrary\PushButton.md, AppKit\AccessoryBarButton26B131.md. In the style `.accessoryBar` the border shows only under the pointer, while it
// is pressed and while the button is on; it comes and goes at once.
// Open seams: ToggleGlass (a toggle in a glass style is drawn bordered; the glass's fill when on is not read).
namespace Glassier::Components {

struct PushButtonDrawing {
    std::string title;
    std::optional<std::string> symbol;   // before the title, or alone
    Size label, titleSize, symbolSize;   // the whole label's, and its two parts'
    std::optional<bool> on;              // a toggle's value
    bool bordered = true;                // whether the fill shows
    TintProminence prominence = TintProminence::None;
    InteractionState interaction = InteractionState::Idle;
    ControlSize controlSize = ControlSize::Regular;
    BorderShape shape = BorderShape::RoundedRectangle;
    Appearance appearance = Appearance::Light;
    bool appearsActive = true;
    std::optional<Color> caution = {};   // the red of a button that destroys, where it is told by its look
};

struct PushButtonView {
    std::string title;
    std::function<void()> action;
    bool prominent = false;   // .borderedProminent, the default button's look
    bool fills = false;       // as wide as it is proposed when that is more than its padding takes (an NSButton held by its sides)
    Runtime::State<bool> highlighted = false;
    std::optional<std::string> symbol = {};
    std::optional<bool> on = {};         // a toggle's value: Toggle in the `.button` style
    Runtime::State<bool> hovered = false;
    bool cautions = false;               // MacButtonDestructive's look: an alert's button that destroys
    Runtime::Element body();
};

Runtime::Element PushButton(std::string title, std::function<void()> action = {}, bool prominent = false);
// Button(_:systemImage:action:); without a title the symbol alone.
Runtime::Element PushButton(std::string title, std::string systemImage, std::function<void()> action, bool prominent = false);

// Toggle(_:isOn:) with toggleStyle(.button): a push button that stays filled while the value is on.
Runtime::Element ToggleButton(std::string title, Runtime::Binding<bool> on);
Runtime::Element ToggleButton(std::string title, std::string systemImage, Runtime::Binding<bool> on);

inline constexpr const char* PushButtonKind = "PushButton";

void AppendPushButtons(Runtime::DrawSpan list, Point origin, std::vector<ControlOverlay>& parts);

} // namespace Glassier::Components
