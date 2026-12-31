#pragma once

#include <Glassier/Runtime/KeyBindings.h>
#include <Glassier/Runtime/View.h>

#include <functional>
#include <optional>
#include <string>

// A field that shows a shortcut and records another, and the view of every shortcut of a program, where the person changes them. Neither is a
// control of Apple's: macOS keeps its own in System Settings' Keyboard Shortcuts, whose look they do not claim.
namespace Glassier::Components {

struct ShortcutFieldOptions {
    std::string name = {};   // what the shortcut is of, for a screen reader
    double width = 120.0;
};

// A press on the field waits for the keys: any key with Control, Alt or the system's held, or a function key. Escape leaves the shortcut as it
// was, and Backspace takes it away.
Runtime::Element ShortcutField(std::optional<Runtime::KeyboardShortcut> shortcut, std::function<void(std::optional<Runtime::KeyboardShortcut>)> action, ShortcutFieldOptions options = {});
//@own: the binding's value and its write
inline Runtime::Element ShortcutField(Runtime::Binding<std::optional<Runtime::KeyboardShortcut>> shortcut, ShortcutFieldOptions options = {}) {
    return ShortcutField(*shortcut, shortcut.Setter(), std::move(options));
}

struct KeyBindingsOptions {
    bool keyboard = true;   // the section of the keyboard's own settings: which key is Command, and how shortcuts are written
};
// The program's commands (Runtime::UseKeyCommands) by group, each with its shortcut in a field, what else uses it, and a button that gives it
// back the one it came with.
Runtime::Element KeyBindingsForm(KeyBindingsOptions options = {});

} // namespace Glassier::Components
