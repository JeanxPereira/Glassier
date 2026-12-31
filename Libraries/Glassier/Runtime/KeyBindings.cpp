#include <Glassier/Runtime/KeyBindings.h>

#include <Glassier/Platform/Preferences.h>

#include <algorithm>
#include <cstdio>
#include <functional>
#include <mutex>
#include <utility>

namespace Glassier::Runtime {

namespace {

namespace Prefs = Platform::Preferences;

constexpr const char* kBindings = "GlassierKeyBindings";
constexpr const char* kCommandKey = "GlassierCommandKey";
constexpr const char* kStyle = "GlassierShortcutStyle";

struct Store {
    Shared<KeyBindings> bindings;
    Shared<KeyboardSettings> keyboard;
    std::mutex mutex;   // of the domain
    std::string domain;
};

//@own: a text of a domain, empty where there is none
std::string TextAt(std::string_view domain, const char* key) {
    const std::optional<Asset::Value> value = Prefs::CopyValue(domain, key);
    return value && value->kind == Asset::Value::Kind::String ? value->text : std::string();
}

//@own: the keyboard's settings as the file has them
KeyboardSettings ReadKeyboard() {
    KeyboardSettings out;
    const std::string command = TextAt(Prefs::kGlobalDomain, kCommandKey);
    if (command == "option") out.command = ModifierKey::Option;
    if (command == "system") out.command = ModifierKey::System;
    if (TextAt(Prefs::kGlobalDomain, kStyle) == "words") out.style = ShortcutStyle::Words;
    return out;
}

//@own: what the person chose for each command, as the file has it; a text that is no shortcut is passed over
void ReadChosen(std::string_view domain, KeyBindings& into) {
    const std::optional<Asset::Value> value = domain.empty() ? std::nullopt : Prefs::CopyValue(domain, kBindings);
    into.ResetAll();
    if (!value || value->kind != Asset::Value::Kind::Dictionary) return;
    for (const auto& [id, entry] : value->entries) {
        if (entry.kind != Asset::Value::Kind::String) continue;
        const std::optional<KeyboardShortcut> shortcut = ReadShortcut(entry.text);
        if (shortcut || entry.text.empty()) into.Set(id, shortcut);
    }
}

//@own: a value set where it is another
template <class T>
void SetNew(const Shared<T>& shared, T value) {
    if (!(shared.Get() == value)) shared.Set(std::move(value));
}

//@own: the process's, which follows the files
Store& Kept() {
    static Store* const store = [] {
        auto* const made = new Store;   // for the life of the process: the watch's thread may read it as the program ends
        made->keyboard.Set(ReadKeyboard());
        Prefs::Watch([made] {
            SetNew(made->keyboard, ReadKeyboard());
            std::string domain;
            {
                const std::lock_guard<std::mutex> lock(made->mutex);
                domain = made->domain;
            }
            KeyBindings now = made->bindings.Get();
            ReadChosen(domain, now);
            SetNew(made->bindings, std::move(now));
        });
        return made;
    }();
    return *store;
}

} // namespace

//@own: see the header
const KeyCommand* KeyBindings::Find(std::string_view id) const {
    const auto at = std::ranges::find(commands_, id, &KeyCommand::id);
    return at == commands_.end() ? nullptr : &*at;
}

//@own: see the header
std::optional<KeyboardShortcut> KeyBindings::Of(std::string_view id) const {
    if (const auto at = chosen_.find(id); at != chosen_.end()) return at->second;
    const KeyCommand* const command = Find(id);
    return command != nullptr ? command->shortcut : std::nullopt;
}

//@own: see the header; the command's own shortcut is no choice
void KeyBindings::Set(const std::string& id, std::optional<KeyboardShortcut> shortcut) {
    const KeyCommand* const command = Find(id);
    if (command != nullptr && command->shortcut == shortcut) chosen_.erase(id);
    else chosen_[id] = shortcut;
}

//@own: see the header
const KeyCommand* KeyBindings::TakenBy(const KeyboardShortcut& shortcut, std::string_view but) const {
    const auto at = std::ranges::find_if(commands_, [&](const KeyCommand& command) { return command.id != but && Of(command.id) == shortcut; });
    return at == commands_.end() ? nullptr : &*at;
}

//@own: see the header
const Shared<KeyBindings>& ProgramKeyBindings() { return Kept().bindings; }

//@own: see the header
void UseKeyCommands(const std::string& domain, std::vector<KeyCommand> commands) {
    Store& store = Kept();
    {
        const std::lock_guard<std::mutex> lock(store.mutex);
        store.domain = domain;
    }
    KeyBindings made(std::move(commands));
    ReadChosen(domain, made);
    store.bindings.Set(std::move(made));
}

//@own: see the header
void ChangeKeyBindings(const std::function<void(KeyBindings&)>& change) {
    Store& store = Kept();
    store.bindings.Update(change);
    std::string domain;
    {
        const std::lock_guard<std::mutex> lock(store.mutex);
        domain = store.domain;
    }
    if (domain.empty()) return;
    std::optional<Asset::Value> value;
    const KeyBindings now = store.bindings.Get();
    for (const auto& [id, shortcut] : now.Chosen()) {
        if (!value) value.emplace(), value->kind = Asset::Value::Kind::Dictionary;
        Asset::Value text;
        text.kind = Asset::Value::Kind::String, text.text = shortcut ? WriteShortcut(*shortcut) : std::string();
        value->entries[id] = std::move(text);
    }
    std::string error;
    if (!Prefs::SetValue(domain, kBindings, value, &error)) std::fprintf(stderr, "KeyBindings: %s\n", error.c_str());
}

//@own: see the header
KeyboardSettings CurrentKeyboardSettings() { return Kept().keyboard.Get(); }

//@own: see the header
void SetKeyboardSettings(KeyboardSettings settings) {
    Kept().keyboard.Set(settings);
    const auto text = [](const char* word) {
        std::optional<Asset::Value> value(std::in_place);
        value->kind = Asset::Value::Kind::String, value->text = word;
        return value;
    };
    std::string error;
    const char* const command = settings.command == ModifierKey::Option ? "option" : settings.command == ModifierKey::System ? "system" : "control";
    if (!Prefs::SetValues(Prefs::kGlobalDomain, {{kCommandKey, text(command)}, {kStyle, text(settings.style == ShortcutStyle::Words ? "words" : "symbols")}}, &error))
        std::fprintf(stderr, "KeyBindings: %s\n", error.c_str());
}

} // namespace Glassier::Runtime
