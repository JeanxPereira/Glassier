#pragma once

#include <Glassier/Components/LabelMeasure.h>
#include <Glassier/Runtime/Input.h>
#include <Glassier/Runtime/View.h>
#include <Glassier/Types.h>

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

// NSAlert's panel on macOS 27.2.1 (26B131) in its narrow layout: the icon, the message, what is said of it, a bar of progress and the buttons.
// Notes: AppKit\Alert26B131.md. A taller one takes AppKit's wide layout, whose constraints are not read (seam AlertWideLayout): it stays narrow
// here. The help button and the suppression checkbox are not carried.
namespace Glassier::Components {

// _getCachedDefaultWindowCornerRadius (0x18aca6624), continuous.
inline constexpr double AlertCornerRadius = 26.0;

// ButtonRole: one that cancels has the Escape key, as one titled Cancel in English does, and is the default for nothing; one that destroys is not
// the default either, and is red.
enum class AlertButtonRole : std::uint8_t { None, Cancel, Destructive };

struct AlertButton {
    std::string title;
    std::function<void()> action = {};
    AlertButtonRole role = AlertButtonRole::None;
    bool disabled = false;
};

struct AlertContent {
    std::shared_ptr<const Image> icon = {};   // the program's; its place stays empty without one
    std::string iconKey = {};                 // the picture's among the others of its layers
    std::string message, informative = {};
    std::optional<double> progress = {};      // a bar as the accessory view, 0 to 1
    std::vector<AlertButton> buttons;         // in the order they are added: the first is the default one, unless it is titled Cancel
};

// What the buttons' and the texts' measures decide.
struct AlertLayout {
    double width = 0.0;
    bool centred = false;      // else at the leading edge
    bool sideBySide = false;   // two buttons, the default one at the right; else one over the other
    double textSpacing = 0.0;  // from the message to the informative text
};
AlertLayout LayOutAlert(const AlertContent& content, const LabelMeasure& measure, double scale);
// The order one over the other: the default one first, the last one that cancels at the end.
std::vector<std::size_t> StackedAlertButtons(const AlertContent& content);
// The buttons a view's actions become: three of them at the most, one that cancels after the other of two, and a Cancel added where none of them
// cancels and one destroys, or where `dialog` says that it is a confirmation dialog.
std::vector<AlertButton> AlertButtonsOf(std::vector<AlertButton> actions, bool dialog);
// The button a key presses: Return the first, Escape the one titled Cancel.
std::optional<std::size_t> AlertButtonFor(const AlertContent& content, Runtime::Key key, Runtime::KeyModifiers modifiers);

// The panel's content, as large as it is; the window and its glass are its host's.
Runtime::Element Alert(AlertContent content);

} // namespace Glassier::Components
