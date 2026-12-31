#include "TextSelecting.h"

#include <Glassier/Components/HierarchicalColors.h>

#include "../TextField/EditMenu.h"

#include <utility>

namespace Glassier::Components {

namespace {

// A tint colours the selection at this opacity.
constexpr float SelectionTintOpacity = 0.5f;

// Its presses are a text view's that is not edited: one places the selection's end, two take a word, three the paragraph, and a drag goes on. One on a
// link that is not selected opens it when it is let go of with nothing selected.
class SelectionInput final : public Runtime::InputHandler {
public:
    //@own: the input of one description of a text
    SelectionInput(const TextSelecting& selecting, SelectedText text)
        : model_(*selecting.model), text_(std::move(text)), clipboard_(Runtime::Env<ClipboardKey>()), open_(Runtime::Env<OpenURLKey>()), revision_(selecting.revision), focused_(selecting.focused) {}
    bool FocusOnPress() const override { return true; }
    bool SelectsText() const override { return true; }
    FocusShape Focus(Size) const override { return {}; }

    //@re D AppKit -[NSTextView mouseDown:]
    void OnPointer(Runtime::PointerPhase phase, Point point, Size size, int clicks, Runtime::KeyModifiers modifiers) override {
        using Phase = Runtime::PointerPhase;
        Runtime::TextEditor& editor = model_->editor;
        if (phase == Phase::Up || phase == Phase::Cancel) {
            model_->selecting = false;
            const std::string link = std::exchange(model_->link, {});
            if (phase == Phase::Up && !link.empty() && !editor.HasSelection() && text_.link(point, size) == link) open_(link);
        }
        if (!text_.at || (phase != Phase::Down && (phase != Phase::Drag || !model_->selecting))) return;
        const std::size_t at = text_.at(point, size);
        if (phase == Phase::Down) {
            model_->selecting = true;
            const bool selected = editor.HasSelection() && at >= editor.SelectionStart() && at < editor.SelectionEnd();
            model_->link = clicks == 1 && !modifiers.shift && !selected && text_.link ? text_.link(point, size) : std::string();
            if (clicks >= 3) editor.SelectParagraphAt(at);
            else if (clicks == 2) editor.SelectWordAt(at);
            else editor.PlaceCaret(at, modifiers.shift);
        } else if (clicks == 1) {
            editor.PlaceCaret(at, true);
        } else {
            return;
        }
        revision_ = *revision_ + 1;
    }

    // Copy, Select All, and the arrows with Shift; the others are the window's.
    //@own: the keys of EditLine that change no text
    bool OnKey(Runtime::Key key, Runtime::KeyPhase phase, Runtime::KeyModifiers modifiers) override {
        using Runtime::Key;
        if (phase == Runtime::KeyPhase::Up) return false;
        const bool command = modifiers.control && !modifiers.option, moves = key == Key::Left || key == Key::Right || key == Key::Up || key == Key::Down || key == Key::Home || key == Key::End;
        if (!(command && (key == Key::A || key == Key::C)) && !(moves && modifiers.shift)) return false;
        EditLine(model_->editor, key, modifiers, clipboard_.get());
        revision_ = *revision_ + 1;
        return true;
    }

    //@own: the selection does not outlive the focus
    void OnFocus(bool focused) override {
        if (!focused) model_->editor.PlaceCaret(0, false);
        if (*focused_ != focused) focused_ = focused;
    }

private:
    std::shared_ptr<SelectionModel> model_;
    SelectedText text_;
    std::shared_ptr<const Clipboard> clipboard_;
    OpenURLAction open_;
    Runtime::State<std::uint64_t> revision_;
    Runtime::State<bool> focused_;
};

} // namespace

//@own: the selection in the colour of a text that has the focus, in the window that has it or not
std::optional<TextMark> TextSelecting::Mark(const std::string& text) {
    (void)*revision;
    SelectionModel& kept = **model;
    kept.editor.SetMultiline(true);
    if (kept.given != text) kept.given = text, kept.editor.SetText(text), kept.editor.PlaceCaret(0, false);
    if (!*focused || !kept.editor.HasSelection()) return std::nullopt;
    const Appearance appearance = Runtime::Env<AppearanceKey>();
    Color color = Runtime::Env<AppearsActiveKey>() ? SelectedTextBackground(appearance) : HierarchicalColor(HierarchicalLevel::Quaternary, appearance);
    if (const auto tint = Runtime::Env<Runtime::TintKey>(); tint && Runtime::Env<AppearsActiveKey>()) color = *tint, color.a = SelectionTintOpacity;
    return TextMark{kept.editor.SelectionStart(), kept.editor.SelectionEnd(), color};
}

//@own: see the header
Runtime::Element TextSelecting::Shown(Runtime::LeafOptions leaf, SelectedText text) const {
    const auto input = std::make_shared<SelectionInput>(*this, std::move(text));
    leaf.input = input;
    return Runtime::Leaf(std::move(leaf)).ContextMenu(EditMenu(EditMenuKind::Shown, input, [model = *model] { return model->editor.HasSelection(); }));
}

} // namespace Glassier::Components
