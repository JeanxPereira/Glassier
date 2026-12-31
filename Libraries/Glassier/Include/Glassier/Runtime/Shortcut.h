#pragma once

#include <Glassier/Runtime/Input.h>

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

// A key with the modifiers held, as SwiftUI's KeyboardShortcut, and which of the keyboard's keys stands for each of macOS's modifiers.
//
// macOS's commands are on the Command key, which a PC's keyboard does not have: it is Control unless the person says otherwise. In
// KeyModifiers `control` is that key, whichever it is, so what is written for it needs no other word.
namespace Glassier::Runtime {

// `Command | Shift`, for a shortcut.
inline constexpr KeyModifiers Command{false, true, false, false}, Shift{true, false, false, false}, Option{false, false, true, false}, System{false, false, false, true};
//@own: both
constexpr KeyModifiers operator|(KeyModifiers a, KeyModifiers b) { return {a.shift || b.shift, a.control || b.control, a.option || b.option, a.system || b.system}; }

// How a shortcut is written: with the Mac's marks (⇧⌘S) or with the names of the keys to press (Ctrl+Shift+S).
enum class ShortcutStyle : std::uint8_t { Symbols, Words };

// A key of the keyboard that modifies the others: Ctrl, Alt, and the one with the system's mark (Windows, Super).
enum class ModifierKey : std::uint8_t { Control, Option, System };

// What the person chose for every program: the key that is Command, and how shortcuts are written. The key Command is taken from does what
// that one did, as in macOS's Modifier Keys settings.
struct KeyboardSettings {
    ModifierKey command = ModifierKey::Control;
    ShortcutStyle style = ShortcutStyle::Symbols;
    bool operator==(const KeyboardSettings&) const = default;
};
// The modifiers a program is told for the keys held.
KeyModifiers ModifiersFor(KeyModifiers held, ModifierKey command);

struct KeyboardShortcut {
    Key key = Key::Return;
    KeyModifiers modifiers = Command;
    // Return, and Escape: a window's default button's and its cancel button's.
    static constexpr KeyboardShortcut DefaultAction() { return {Key::Return, {}}; }
    static constexpr KeyboardShortcut CancelAction() { return {Key::Escape, {}}; }
    bool operator==(const KeyboardShortcut&) const = default;
};

// As the person reads it.
std::string ShortcutText(const KeyboardShortcut& shortcut, const KeyboardSettings& settings);
// As a file keeps it, `command+shift+s`, the same whatever the settings; none for a text that is not one.
std::string WriteShortcut(const KeyboardShortcut& shortcut);
std::optional<KeyboardShortcut> ReadShortcut(std::string_view text);
// Whether a key with no modifier but Shift may be a shortcut: a function key, Return, Escape. A letter alone types.
bool StandsAlone(Key key);

} // namespace Glassier::Runtime
