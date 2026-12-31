#include <Glassier/Components/ShortcutField.h>

#include <Glassier/Components/ActionButton.h>
#include <Glassier/Components/GroupedForm.h>
#include <Glassier/Components/PopUpButton.h>
#include <Glassier/Components/Primitives.h>
#include <Glassier/Components/PushButton.h>
#include <Glassier/Components/Text.h>
#include <Glassier/Components/TextField.h>
#include <Glassier/Symbol/Name.h>

#include <GlassierWords/Strings.h>

#include <algorithm>
#include <memory>
#include <utility>
#include <vector>

namespace Glassier::Components {

using namespace GlassierWords;
using Runtime::Element;
using Runtime::KeyboardShortcut;

namespace {

using Recorded = std::function<void(std::optional<KeyboardShortcut>)>;

// The field's: a press has it record, and the next keys are the shortcut.
class ShortcutInput final : public Runtime::InputHandler {
public:
    //@own: see the class
    ShortcutInput(Recorded action, Runtime::State<bool> recording, bool enabled) : action_(std::move(action)), recording_(std::move(recording)), enabled_(enabled) {}
    //@own: a press starts it
    bool FocusOnPress() const override { return enabled_; }
    //@own: Tab stops here with full keyboard access, as at a button
    bool Focusable() const override { return enabled_; }
    //@own: the window's shortcuts are recorded, not done
    bool TakesShortcuts() const override { return enabled_ && *recording_; }
    //@own: the focus is the recording
    void OnFocus(bool focused) override { recording_ = focused; }

    //@own: Escape leaves it as it was, Backspace and Delete empty it, a key that may be a shortcut is it
    bool OnKey(Runtime::Key key, Runtime::KeyPhase phase, Runtime::KeyModifiers modifiers) override {
        if (!enabled_ || !*recording_ || phase != Runtime::KeyPhase::Down) return false;
        const bool alone = !modifiers.control && !modifiers.option && !modifiers.system;
        if (alone && key == Runtime::Key::Tab) return false;
        if (alone && (key == Runtime::Key::Backspace || key == Runtime::Key::Delete)) return Record(std::nullopt);
        if (alone && key == Runtime::Key::Escape) return recording_ = false, true;
        if (alone && (key == Runtime::Key::Return || !Runtime::StandsAlone(key))) return true;
        return Record(KeyboardShortcut{key, modifiers});
    }

private:
    //@own: told, and over
    bool Record(std::optional<KeyboardShortcut> shortcut) {
        recording_ = false;
        if (action_) action_(shortcut);
        return true;
    }

    Recorded action_;
    Runtime::State<bool> recording_;
    bool enabled_;
};

struct ShortcutFieldView {
    std::optional<KeyboardShortcut> shortcut;
    Recorded action;
    ShortcutFieldOptions options;
    Runtime::State<bool> recording = false;

    //@own: the bezel, the shortcut in its middle
    Element body() {
        const bool enabled = Runtime::Env<IsEnabledKey>();
        std::string shown = shortcut ? Runtime::ShortcutText(*shortcut, Runtime::CurrentKeyboardSettings()) : std::string("None"_localized);
        const std::string spoken = shown;
        if (*recording) shown = "Type Shortcut"_localized;
        Runtime::LeafOptions leaf;
        SetFieldBezel(leaf);
        leaf.sizing = [width = options.width](const Runtime::ProposedSize&) { return Size{width, 24.0}; };
        leaf.input = std::make_shared<ShortcutInput>(action, recording, enabled);
        const HierarchicalLevel level = !enabled ? HierarchicalLevel::Tertiary : *recording || !shortcut ? HierarchicalLevel::Secondary : HierarchicalLevel::Primary;
        return Runtime::Leaf(std::move(leaf))
            .Focused(recording)
            .Overlay(Text(std::move(shown), 13.0, level).AllowsHitTesting(false))
            .Accessibility({.value = spoken, .name = options.name, .press = [recording = recording] { recording = true; }});
    }
};

struct KeyBindingsFormView {
    KeyBindingsOptions options;

    //@own: what else has the command's shortcut, its field, and the way back
    static Element Value(const Runtime::KeyBindings& all, const Runtime::KeyCommand& command) {
        const std::optional<KeyboardShortcut> now = all.Of(command.id);
        const Runtime::KeyCommand* const other = now ? all.TakenBy(*now, command.id) : nullptr;
        Element taken = Runtime::Spacer(0.0).Frame({.width = 16.0, .height = 16.0});
        if (other != nullptr) taken = SymbolImage("exclamationmark.triangle.fill"_symbol, 13.0, Color{1.0f, 0.8f, 0.0f, 1.0f}).Help("Also used by %@"_localized(other->title));
        const auto change = [id = command.id](std::optional<KeyboardShortcut> shortcut) {
            Runtime::ChangeKeyBindings([&](Runtime::KeyBindings& bindings) { bindings.Set(id, shortcut); });
        };
        Element back = ActionButton("", "arrow.uturn.backward"_symbol, [id = command.id] { Runtime::ChangeKeyBindings([&](Runtime::KeyBindings& bindings) { bindings.Reset(id); }); })
                           .ButtonStyle(ButtonStyle::Plain())
                           .Help("Restore the default shortcut"_localized)
                           .Accessibility({.name = "Restore the default shortcut"_localized});
        const bool changed = all.Changed(command.id);
        return Runtime::HStack(Runtime::VerticalAlignment::Center, 8.0, std::move(taken), ShortcutField(now, change, {.name = command.title}),
                               std::move(back).Opacity(changed ? 1.0 : 0.0).AllowsHitTesting(changed).Disabled(!changed));
    }

    //@own: which key is Command, and how shortcuts are written
    static FormSectionSpec Keyboard() {
        const Runtime::KeyboardSettings now = Runtime::CurrentKeyboardSettings();
#ifdef _WIN32
        const std::vector<std::string> keys = {"Ctrl", "Alt", "Windows"};
#else
        const std::vector<std::string> keys = {"Ctrl", "Alt", "Super"};
#endif
        // The same shortcut in either way.
        const KeyboardShortcut sample{Runtime::Key::S, Runtime::Command | Runtime::Shift};
        const std::vector<std::string> styles = {Runtime::ShortcutText(sample, {now.command, Runtime::ShortcutStyle::Symbols}), Runtime::ShortcutText(sample, {now.command, Runtime::ShortcutStyle::Words})};
        return FormSection("Keyboard"_localized, {FormRow("Command Key"_localized, PopUpButton(keys, static_cast<int>(now.command), [now](int chosen) {
                                                              Runtime::SetKeyboardSettings({static_cast<Runtime::ModifierKey>(chosen), now.style});
                                                          })),
                                                  FormRow("Shortcuts Shown As"_localized, PopUpButton(styles, static_cast<int>(now.style), [now](int chosen) {
                                                              Runtime::SetKeyboardSettings({now.command, static_cast<Runtime::ShortcutStyle>(chosen)});
                                                          }))});
    }

    //@own: a section for each group, in the order the commands name them
    Element body() {
        const Runtime::KeyBindings all = Runtime::ProgramKeyBindings().Get();
        std::vector<FormSectionSpec> sections;
        if (options.keyboard) sections.push_back(Keyboard());
        std::vector<std::string> groups;
        for (const Runtime::KeyCommand& command : all.Commands())
            if (std::ranges::find(groups, command.group) == groups.end()) groups.push_back(command.group);
        for (const std::string& group : groups) {
            std::vector<FormRowSpec> rows;
            for (const Runtime::KeyCommand& command : all.Commands())
                if (command.group == group) rows.push_back(FormRow(command.title, Value(all, command)));
            sections.push_back(FormSection(group.empty() ? std::nullopt : std::optional(group), std::move(rows)));
        }
        Element restore = PushButton("Restore Defaults"_localized, [] { Runtime::ChangeKeyBindings([](Runtime::KeyBindings& bindings) { bindings.ResetAll(); }); }).Disabled(all.Chosen().empty());
        return Runtime::VStack(Runtime::HorizontalAlignment::Trailing, 0.0, GroupedFormView(std::move(sections)), std::move(restore).Padding({0.0, 20.0, 20.0, 20.0}));
    }
};

} // namespace

//@own: see the header
Element ShortcutField(std::optional<KeyboardShortcut> shortcut, Recorded action, ShortcutFieldOptions options) { return ShortcutFieldView{shortcut, std::move(action), std::move(options)}; }

//@own: see the header
Element KeyBindingsForm(KeyBindingsOptions options) { return KeyBindingsFormView{options}; }

} // namespace Glassier::Components
