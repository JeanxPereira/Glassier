#pragma once

#include <Glassier/Runtime/View.h>

#include <optional>
#include <vector>

// The buttons at the foot of a sheet, as SwiftUI puts the items of a sheet's toolbar (Notes: SwiftUI\SheetToolbar26B131.md): a line, and under it the
// other items from the leading side, then the destructive one, and at the trailing side the one that cancels and the one that confirms. Escape does
// what the first does and Return the second, which has the default button's look. The two are as wide as the wider of them, and at least 64.
//
//     Page().SheetToolbar({.confirmation = PushButton("Create", create), .cancellation = PushButton("Cancel", dismiss)})
//
// Open seams: SheetDestructiveLook (AppKit reddens a button that destroys only where it is asked to, as an alert does; whether a sheet asks is not read: it is drawn as the others), SheetToolbarSearch (a search field over the sheet).
namespace Glassier::Components {

struct SheetToolbarItems {
    std::optional<Runtime::Element> confirmation = {}, cancellation = {}, destructive = {};
    std::vector<Runtime::Element> items = {};
};

// What the push buttons of the foot of a sheet are told: to take the width they are given, and which is the default one.
enum class SheetButton : std::uint8_t { None, Ordinary, Default };
struct SheetButtonKey {
    using Value = SheetButton;
    static Value DefaultValue() { return SheetButton::None; }
};

} // namespace Glassier::Components
