#pragma once

#include <Glassier/Components/Button.h>
#include <Glassier/Components/ControlParts.h>
#include <Glassier/Components/PressInput.h>
#include <Glassier/Runtime/View.h>

#include <array>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

// The checkbox and the radio button of macOS 27.2.1 (26B131), DesignLibrary's MacCheckboxAndRadio (body 0x195ddfb14): a square box of
// MacControlFill with the mark in it, its title 3 points after. Notes: DesignLibrary\CheckboxAndRadio.md.
namespace Glassier::Components {

enum class CheckValue : std::uint8_t { Off = 0, On = 1, Mixed = 2 };

// The box's side (qword_195F96970) and a checkbox's corner radius (qword_195F969B0), by MacSizeClass; a radio's is past its half.
//@re D DesignLibrary DesignLibrary.MacCheckboxAndRadio.body_getter
inline constexpr std::array<double, 8> CheckboxSides{12.0, 14.0, 16.0, 18.0, 18.0, 10.0, 12.0, 14.0};
//@re D DesignLibrary DesignLibrary.MacCheckboxAndRadio.body_getter
inline constexpr std::array<double, 8> CheckboxRadii{3.5, 4.5, 5.5, 6.5, 6.5, 2.75, 3.5, 4.5};
// The mark's font size (sub_195DDF9C8), heavy but for large and extra large, which are bold.
//@re D DesignLibrary sub_195DDF9C8
inline constexpr std::array<double, 8> CheckmarkFontSizes{8.0, 9.5, 10.5, 13.0, 13.0, 6.0, 7.5, 8.5};
// The mixed dash (unk_195F969F0, unk_195F96A30).
//@re D DesignLibrary DesignLibrary.MacCheckBoxAndRadioMixedGlyph.body_getter
inline constexpr std::array<Size, 8> CheckMixedSizes{Size{5.5, 2.0}, Size{6.5, 2.0}, Size{6.5, 2.0}, Size{8.0, 2.0},
                                                     Size{8.0, 2.0}, Size{5.0, 1.5}, Size{5.5, 2.0}, Size{6.5, 2.0}};
// The space between the box and its title (the HStack's, 0x195dec4c0).
//@re D DesignLibrary DesignLibrary.MacLabeledCheckboxAndRadioTrailing.body_getter
inline constexpr double CheckboxTitleSpacing = 3.0;

double RadioDotSize(MacSizeClass sizeClass);

struct CheckboxDrawing {
    std::string title;
    Size label;
    CheckValue value = CheckValue::Off;
    bool radio = false;
    InteractionState interaction = InteractionState::Idle;
    ControlSize controlSize = ControlSize::Regular;
    MacSizeClass sizeClass = MacSizeClass::Medium;
    Appearance appearance = Appearance::Light;
    bool appearsActive = true;
};

struct CheckboxView {
    std::string title;
    CheckValue value = CheckValue::Off;
    std::function<void()> action;
    bool radio = false;
    Runtime::State<bool> highlighted = false;
    Runtime::Element body();
};

// Toggle with the checkbox style: `action` is told the value a click asks for.
Runtime::Element Checkbox(std::string title, bool on, std::function<void(bool)> action = {});
// One button of a radio group: `action` runs when it is picked.
Runtime::Element RadioButton(std::string title, bool on, std::function<void()> action = {});
// Toggle(_:isOn: $on) with the checkbox style.
//@own: the binding's value and its write
inline Runtime::Element Checkbox(std::string title, Runtime::Binding<bool> on) { return Checkbox(std::move(title), *on, on.Setter()); }
// The radio button of `tag` in a group whose selection is `selection`: on while the selection is the tag, picking writes it.
//@own: the binding compared with the tag, and the tag written on a pick
inline Runtime::Element RadioButton(std::string title, Runtime::Binding<int> selection, int tag) {
    return RadioButton(std::move(title), *selection == tag, [selection, tag] { selection = tag; });
}

inline constexpr const char* CheckboxKind = "Checkbox";

void AppendCheckboxes(Runtime::DrawSpan list, Point origin, std::vector<ControlOverlay>& parts);

} // namespace Glassier::Components
