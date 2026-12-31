// Shortcuts: their texts, the program's commands and what the person chose for them, and who is asked first when keys are pressed.
#include <Glassier/Components/Menu.h>
#include <Glassier/Components/PopUpButton.h>
#include <Glassier/Components/PushButton.h>
#include <Glassier/Components/ShortcutField.h>
#include <Glassier/Components/Text.h>
#include <Glassier/Components/TextField.h>
#include <Glassier/Runtime/KeyBindings.h>
#include <Glassier/Runtime/Shortcut.h>
#include <GlassierApp/MainMenu.h>

#include <doctest/doctest.h>

#include <memory>
#include <optional>
#include <string>
#include <vector>
#include "../Support.h"

using namespace Glassier;
using namespace Glassier::Runtime;
using Components::MenuItem;

namespace {

struct Rig {
    Graph graph;
    InputRouter router;
    explicit Rig(Element view) : graph(std::move(view).Environment<Components::LabelMeasureKey>(std::make_shared<FixedMeasure>())) { Frame(); }
    void Frame() {
        graph.Update();
        graph.Layout({400, 100});
        router.SetList(graph.Draw(), {});
    }
    bool Press(Key key, KeyModifiers modifiers = Command) {
        const bool taken = router.KeyEvent(key, KeyPhase::Down, modifiers);
        Frame();
        return taken;
    }
};

const std::vector<KeyCommand> kCommands = {{"new", "New", "File", {{Key::N}}}, {"save", "Save", "File", {{Key::S}}}, {"plain", "Plain", "Other"}};

} // namespace

TEST_CASE("ShortcutText: marks in the Mac's order, words as the keys that are pressed") {
    const KeyboardShortcut all{Key::S, Command | Shift | Option | System};
    CHECK(ShortcutText(all, {}) == "\u2303\u2325\u21E7\u2318S");
    const KeyboardShortcut save{Key::S, Command | Shift};
    CHECK(ShortcutText(save, {ModifierKey::Control, ShortcutStyle::Words}) == "Ctrl+Shift+S");
    CHECK(ShortcutText(save, {ModifierKey::Option, ShortcutStyle::Words}) == "Alt+Shift+S");
    // The key Command was taken from does what that one did.
    CHECK(ShortcutText({Key::Left, Option}, {ModifierKey::Option, ShortcutStyle::Words}) == "Ctrl+Left");
    CHECK(ShortcutText({Key::F5, {}}, {}) == "F5");
    CHECK(ModifiersFor({.option = true}, ModifierKey::Option) == Command);
    CHECK(ModifiersFor({.control = true}, ModifierKey::System) == System);
}

TEST_CASE("WriteShortcut: every key reads back as itself, and what is no shortcut is refused") {
    for (int key = 0; key <= static_cast<int>(Key::F20); ++key)
        for (const KeyModifiers modifiers : {KeyModifiers{}, Command, Command | Shift, Option | System}) {
            const KeyboardShortcut shortcut{static_cast<Key>(key), modifiers};
            CAPTURE(WriteShortcut(shortcut));
            CHECK(ReadShortcut(WriteShortcut(shortcut)) == shortcut);
        }
    for (const char* const text : {"", "command+", "+s", "ctrl+s", "command+ss"}) CHECK_FALSE(ReadShortcut(text));
}

TEST_CASE("KeyBindings: what the person chose, taken away, given back, and who else has it") {
    KeyBindings keys(kCommands);
    CHECK(keys.Of("new") == KeyboardShortcut{Key::N});
    CHECK_FALSE(keys.Of("plain"));
    CHECK_FALSE(keys.Of("unknown"));
    keys.Set("new", KeyboardShortcut{Key::S});
    CHECK(keys.Changed("new"));
    REQUIRE(keys.TakenBy({Key::S}, "new") != nullptr);
    CHECK(keys.TakenBy({Key::S}, "new")->id == "save");
    keys.Set("save", std::nullopt);
    CHECK_FALSE(keys.Of("save"));
    CHECK(keys.TakenBy({Key::S}, "new") == nullptr);
    keys.Set("new", KeyboardShortcut{Key::N});   // its own again is no choice
    CHECK_FALSE(keys.Changed("new"));
    keys.ResetAll();
    CHECK(keys == KeyBindings(kCommands));
}

TEST_CASE("KeyboardShortcut: a control's keys press it whoever has the focus, a disabled one's go on") {
    int first = 0, second = 0;
    Rig rig(HStack(VerticalAlignment::Center, 0.0, Components::PushButton("A", [&] { ++first; }).KeyboardShortcut(Key::D).Disabled(),
                   Components::PushButton("B", [&] { ++second; }).KeyboardShortcut(Key::D)));
    CHECK(rig.Press(Key::D));
    CHECK(first == 0);
    CHECK(second == 1);
    CHECK_FALSE(rig.Press(Key::D, Command | Shift));
    CHECK_FALSE(rig.Press(Key::D, {}));
}

TEST_CASE("KeyboardShortcut: a command's keys come before the field that is edited, Return after it") {
    int bold = 0, done = 0, submitted = 0;
    std::string text = "ab";
    Rig rig(HStack(VerticalAlignment::Center, 0.0, Components::TextField("Name", text, [&](std::string now) { text = std::move(now); }, {.submit = [&] { ++submitted; }}),
                   Components::PushButton("Done", [&] { ++done; }).KeyboardShortcut(KeyboardShortcut::DefaultAction()), Components::Text("Here").OnKeyboardShortcut({Key::A}, [&] { ++bold; })));
    rig.router.Pointer(PointerPhase::Down, {20.0, 12.0}), rig.router.Pointer(PointerPhase::Up, {20.0, 12.0});
    rig.Frame();
    REQUIRE(rig.router.Focused());
    CHECK(rig.Press(Key::A));
    CHECK(bold == 1);
    CHECK(rig.Press(Key::Return, {}));
    CHECK(submitted == 1);
    CHECK(done == 0);
    rig.router.Focus(std::nullopt);
    CHECK(rig.Press(Key::Return, {}));
    CHECK(done == 1);
}

TEST_CASE("MenuButton: an item's keys do what it does while the menu is closed") {
    int chosen = 0;
    MenuItem inner, off;
    inner.title = "Inner", inner.shortcut = {{Key::I}}, inner.action = [&] { ++chosen; };
    off.title = "Off", off.shortcut = {{Key::O}}, off.enabled = false, off.action = [&] { ++chosen; };
    MenuItem more;
    more.title = "More", more.submenu = {inner};
    Rig rig(Components::MenuButton("Edit", {off, more}));
    CHECK(rig.Press(Key::I));
    CHECK(chosen == 1);
    CHECK_FALSE(rig.Press(Key::O));
    CHECK(inner.KeyText() == "\u2318I");
}

TEST_CASE("ShortcutField: a press records the next keys, a window's shortcut among them; Escape and Backspace") {
    int saved = 0;
    std::vector<std::optional<KeyboardShortcut>> told;
    Rig rig(HStack(VerticalAlignment::Center, 0.0, Components::ShortcutField(KeyboardShortcut{Key::N}, [&](std::optional<KeyboardShortcut> now) { told.push_back(now); }),
                   Components::Text("Here").OnKeyboardShortcut({Key::S}, [&] { ++saved; })));
    const auto press = [&] {
        rig.router.Pointer(PointerPhase::Down, {20.0, 12.0}), rig.router.Pointer(PointerPhase::Up, {20.0, 12.0});
        rig.Frame();
        REQUIRE(rig.router.Focused());
    };
    press();
    CHECK(rig.Press(Key::S));
    CHECK(saved == 0);
    REQUIRE(told.size() == 1);
    CHECK(told[0] == KeyboardShortcut{Key::S});
    CHECK_FALSE(rig.router.Focused());
    CHECK(rig.Press(Key::S));   // over: the window's again
    CHECK(saved == 1);
    press();
    CHECK(rig.Press(Key::K, {}));   // a letter alone types: still waiting
    CHECK(rig.router.Focused());
    CHECK(rig.Press(Key::Escape, {}));
    CHECK(told.size() == 1);
    press();
    CHECK(rig.Press(Key::Backspace, {}));
    REQUIRE(told.size() == 2);
    CHECK_FALSE(told[1]);
}
