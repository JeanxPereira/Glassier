#include <Glassier/Runtime/Shortcut.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <utility>

namespace Glassier::Runtime {

namespace {

struct KeyName {
    Key key;
    const char* file;     // in a file, and in words after its first letter is made a capital
    const char* symbol;   // among the Mac's marks; null for the word in capitals
    const char* word;     // in words, where it is not the file's
};

//@own: the keys' names
constexpr KeyName kKeys[] = {
    {Key::Space, "space", "Space", nullptr},
    {Key::Return, "return", "\u21A9", "Enter"},
    {Key::Escape, "escape", "\u238B", "Esc"},
    {Key::Tab, "tab", "\u21E5", nullptr},
    {Key::Left, "left", "\u2190", nullptr},
    {Key::Right, "right", "\u2192", nullptr},
    {Key::Up, "up", "\u2191", nullptr},
    {Key::Down, "down", "\u2193", nullptr},
    {Key::Home, "home", "\u2196", nullptr},
    {Key::End, "end", "\u2198", nullptr},
    {Key::PageUp, "pageup", "\u21DE", "Page Up"},
    {Key::PageDown, "pagedown", "\u21DF", "Page Down"},
    {Key::Backspace, "backspace", "\u232B", nullptr},
    {Key::Delete, "delete", "\u2326", nullptr},
    {Key::Comma, "comma", ",", ","},
    {Key::Period, "period", ".", "."},
    {Key::Slash, "slash", "/", "/"},
    {Key::Semicolon, "semicolon", ";", ";"},
    {Key::Quote, "quote", "'", "'"},
    {Key::Backslash, "backslash", "\\", "\\"},
    {Key::Grave, "grave", "`", "`"},
    {Key::Plus, "plus", "+", "+"},
    {Key::Minus, "minus", "-", "-"},
    {Key::LeftBracket, "leftbracket", "[", "["},
    {Key::RightBracket, "rightbracket", "]", "]"},
};

//@own: the entry of a key that has one
const KeyName* NameOf(Key key) {
    const auto at = std::ranges::find(kKeys, key, &KeyName::key);
    return at == std::end(kKeys) ? nullptr : at;
}

//@own: a letter's, a digit's or a function key's name
std::string PlainName(Key key) {
    constexpr std::array<std::pair<Key, char>, 27> letters{{{Key::A, 'a'}, {Key::B, 'b'}, {Key::C, 'c'}, {Key::D, 'd'}, {Key::E, 'e'}, {Key::F, 'f'}, {Key::G, 'g'},
                                                            {Key::H, 'h'}, {Key::I, 'i'}, {Key::J, 'j'}, {Key::K, 'k'}, {Key::L, 'l'}, {Key::M, 'm'}, {Key::N, 'n'},
                                                            {Key::O, 'o'}, {Key::P, 'p'}, {Key::Q, 'q'}, {Key::R, 'r'}, {Key::S, 's'}, {Key::T, 't'}, {Key::U, 'u'},
                                                            {Key::V, 'v'}, {Key::W, 'w'}, {Key::X, 'x'}, {Key::Y, 'y'}, {Key::Z, 'z'}, {Key::Digit0, '0'}}};
    if (const auto at = std::ranges::find(letters, key, &std::pair<Key, char>::first); at != letters.end()) return {at->second};
    if (key >= Key::Digit1 && key <= Key::Digit9) return {static_cast<char>('1' + static_cast<int>(key) - static_cast<int>(Key::Digit1))};
    if (key >= Key::F1 && key <= Key::F20) return "f" + std::to_string(1 + static_cast<int>(key) - static_cast<int>(Key::F1));
    return {};
}

//@own: the keys the files name, each once
std::optional<Key> KeyNamed(std::string_view name) {
    for (const KeyName& each : kKeys)
        if (name == each.file) return each.key;
    for (int at = 0; at <= static_cast<int>(Key::F20); ++at)
        if (const std::string plain = PlainName(static_cast<Key>(at)); !plain.empty() && plain == name) return static_cast<Key>(at);
    return std::nullopt;
}

//@own: a word with a capital
std::string Capital(std::string word) {
    if (!word.empty()) word[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(word[0])));
    return word;
}

} // namespace

//@own: the two keys that changed places told as each other
KeyModifiers ModifiersFor(KeyModifiers held, ModifierKey command) {
    switch (command) {
    case ModifierKey::Control: break;
    case ModifierKey::Option: std::swap(held.control, held.option); break;
    case ModifierKey::System: std::swap(held.control, held.system); break;
    }
    return held;
}

// The marks in the order of the Mac's menus: Control, Option, Shift, Command. In words, the keys that are pressed.
//@own: a shortcut as the person reads it
std::string ShortcutText(const KeyboardShortcut& shortcut, const KeyboardSettings& settings) {
    const KeyName* const name = NameOf(shortcut.key);
    const std::string plain = Capital(name != nullptr ? name->file : PlainName(shortcut.key));
    std::string out;
    if (settings.style == ShortcutStyle::Symbols) {
        if (shortcut.modifiers.system) out += "\u2303";
        if (shortcut.modifiers.option) out += "\u2325";
        if (shortcut.modifiers.shift) out += "\u21E7";
        if (shortcut.modifiers.control) out += "\u2318";
        return out + (name != nullptr ? name->symbol : plain);
    }
    const KeyModifiers pressed = ModifiersFor(shortcut.modifiers, settings.command);
#ifdef _WIN32
    if (pressed.system) out += "Win+";
#else
    if (pressed.system) out += "Super+";
#endif
    if (pressed.control) out += "Ctrl+";
    if (pressed.option) out += "Alt+";
    if (pressed.shift) out += "Shift+";
    return out + (name != nullptr && name->word != nullptr ? name->word : plain);
}

//@own: see the header
std::string WriteShortcut(const KeyboardShortcut& shortcut) {
    std::string out;
    if (shortcut.modifiers.system) out += "system+";
    if (shortcut.modifiers.option) out += "option+";
    if (shortcut.modifiers.shift) out += "shift+";
    if (shortcut.modifiers.control) out += "command+";
    const KeyName* const name = NameOf(shortcut.key);
    return out + (name != nullptr ? name->file : PlainName(shortcut.key));
}

//@own: see the header
std::optional<KeyboardShortcut> ReadShortcut(std::string_view text) {
    KeyboardShortcut out{Key::Return, {}};
    while (true) {
        const std::size_t plus = text.find('+');
        const std::string_view word = text.substr(0, plus);
        if (plus == std::string_view::npos) {
            const std::optional<Key> key = KeyNamed(word);
            if (!key) return std::nullopt;
            out.key = *key;
            return out;
        }
        if (word == "system") out.modifiers.system = true;
        else if (word == "option") out.modifiers.option = true;
        else if (word == "shift") out.modifiers.shift = true;
        else if (word == "command") out.modifiers.control = true;
        else return std::nullopt;
        text.remove_prefix(plus + 1);
    }
}

//@own: see the header
bool StandsAlone(Key key) { return key == Key::Return || key == Key::Escape || (key >= Key::F1 && key <= Key::F20); }

} // namespace Glassier::Runtime
