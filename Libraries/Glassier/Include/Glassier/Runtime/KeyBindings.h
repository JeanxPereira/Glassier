#pragma once

#include <Glassier/Runtime/Shared.h>
#include <Glassier/Runtime/Shortcut.h>

#include <map>
#include <optional>
#include <string>
#include <vector>

// A program's commands by name, each with the shortcut it comes with and the one the person gave it. A view, a menu item and an action ask for
// a command's shortcut by its name, so that a change of it reaches them all: Element::KeyCommand and MenuItem::command.
//
//     UseKeyCommands("Notes", {{"note.new", "New Note", "Notes", {{Key::N}}}, {"note.find", "Find", "Notes", {{Key::F}}}});
//     PushButton("New", make).KeyCommand("note.new")
//
// What the person chose is kept in the program's preferences, and the keyboard's own settings in those of every program over Glassier.
namespace Glassier::Runtime {

struct KeyCommand {
    std::string id;
    std::string title;
    std::string group = {};
    std::optional<KeyboardShortcut> shortcut = {};
    bool operator==(const KeyCommand&) const = default;
};

class KeyBindings {
public:
    KeyBindings() = default;
    explicit KeyBindings(std::vector<KeyCommand> commands) : commands_(std::move(commands)) {}

    const std::vector<KeyCommand>& Commands() const { return commands_; }
    const KeyCommand* Find(std::string_view id) const;
    // The person's, else the one the command comes with; none for a command without one, and for a name that is no command.
    std::optional<KeyboardShortcut> Of(std::string_view id) const;
    // None takes the shortcut from the command.
    void Set(const std::string& id, std::optional<KeyboardShortcut> shortcut);
    void Reset(const std::string& id) { chosen_.erase(id); }
    void ResetAll() { chosen_.clear(); }
    bool Changed(const std::string& id) const { return chosen_.contains(id); }
    // Another command that has the shortcut now; null when it is free.
    const KeyCommand* TakenBy(const KeyboardShortcut& shortcut, std::string_view but = {}) const;
    // What the person chose, by command.
    const std::map<std::string, std::optional<KeyboardShortcut>, std::less<>>& Chosen() const { return chosen_; }
    bool operator==(const KeyBindings&) const = default;

private:
    std::vector<KeyCommand> commands_;
    std::map<std::string, std::optional<KeyboardShortcut>, std::less<>> chosen_;
};

// The program's: read in a view's body, the body runs again when one changes.
const Shared<KeyBindings>& ProgramKeyBindings();
// Its commands, with what the person chose for them in the domain's preferences; before its first window.
void UseKeyCommands(const std::string& domain, std::vector<KeyCommand> commands);
// The program's commands changed, and written to its preferences.
void ChangeKeyBindings(const std::function<void(KeyBindings&)>& change);

// Which key is Command and how shortcuts are written, for every program over Glassier; one that changes them reaches those that run.
KeyboardSettings CurrentKeyboardSettings();
void SetKeyboardSettings(KeyboardSettings settings);

} // namespace Glassier::Runtime
