#include <Glassier/Components/TextField.h>

#include "EditMenu.h"

#include <Glassier/Components/GroupedForm.h>
#include <Glassier/Components/HierarchicalColors.h>
#include <Glassier/Components/Presentation.h>
#include <Glassier/Components/Text.h>

#include <algorithm>
#include <cmath>
#include <utility>

namespace Glassier::Components {

namespace {

// getCaretBlinkPeriods: 0.65 and 0.35 without the two defaults; the steps of NSCaretBlinkOnAnimation and its pair: a quarter of
// 0.15 seconds each.
//@re D AppKit ___getCaretBlinkPeriods_block_invoke
constexpr double kBlinkOn = 0.65;
//@re D AppKit ___getCaretBlinkPeriods_block_invoke
constexpr double kBlinkOff = 0.35;
//@re D AppKit ___NSCaretBlinkOnAnimation_block_invoke
constexpr double kBlinkStep = 0.15 * 0.25;

// The search field's input: its line's, its suggestions', the cancel button and Escape, which empty it.
class Input final : public LineInput {
public:
    //@own: a field's input
    Input(const EditedSearchFieldView& view, TextFieldLook look, double cancel, std::shared_ptr<const Clipboard> clipboard, bool enabled)
        : LineInput(std::move(look), std::move(clipboard), enabled, view.revision, view.focused), action_(view.action), cancel_(cancel), suggestions_(Runtime::Env<SearchSuggestionsKey>()),
          offering_(view.offering), chosen_(view.chosen), reached_(view.reached), escapes_(view.escapes) {}

    FocusShape Focus(Size size) const override { return {{0.0, 0.0, size.width, size.height}, size.height * 0.5}; }

    //@own: the text a suggestion's, and the suggestions gone
    void Take(std::size_t row) {
        if (!suggestions_ || row >= suggestions_->size()) return Hide();
        const SearchSuggestion taken = (*suggestions_)[row];
        Editor().SelectAll();
        Editor().Insert(taken.completion);
        Changed();
        Hide();
        if (taken.action) taken.action();
    }
    //@own: the focus's end is the suggestions' too
    void OnFocus(bool focused) override {
        if (!focused) Hide();
        LineInput::OnFocus(focused);
    }

    //@own: the line's, but over the cancel button, whose click empties the field
    void OnPointer(Runtime::PointerPhase phase, Point point, Size size, int clicks, Runtime::KeyModifiers modifiers) override {
        using Phase = Runtime::PointerPhase;
        const bool onCancel = enabled_ && cancel_ > 0.0 && point.x >= size.width - cancel_ && point.x < size.width && point.y >= 0.0 && point.y < size.height;
        if (onCancel && phase == Phase::Down) return;
        if (onCancel && phase == Phase::Up && !look_.model->selecting) Empty();
        LineInput::OnPointer(phase, point, size, clicks, modifiers);
    }

    //@own: the line's keys, and Escape, which empties it
    bool OnKey(Runtime::Key key, Runtime::KeyPhase phase, Runtime::KeyModifiers modifiers) override {
        if (!enabled_ || phase == Runtime::KeyPhase::Up || modifiers.option) return false;
        if (!modifiers.shift && !modifiers.control && Offers(key)) return true;
        return key == Runtime::Key::Escape ? !escapes_ && Empty() : LineInput::OnKey(key, phase, modifiers);
    }

private:
    // The arrows, Return and Escape while the suggestions show, and the down arrow that asks for them.
    //@re D SwiftUI AppKitTextInputSuggestionsBridge.textView(_:doCommandBy:)
    bool Offers(Runtime::Key key) {
        using Runtime::Key;
        if (!suggestions_ || suggestions_->empty()) return false;
        if (!*offering_) {
            if (key != Key::Down) return false;
            chosen_ = std::optional<std::size_t>(), offering_ = true;
            return true;
        }
        if (key == Key::Down || key == Key::Up) {
            const std::optional<std::size_t> next = NextSuggestion(*chosen_, suggestions_->size(), key == Key::Down);
            chosen_ = next;
            if (next) reached_ = std::optional<std::string>(std::to_string(*next));
            return true;
        }
        if (key == Key::Escape) return Hide(), true;
        if (key != Key::Return) return false;
        // Without a row chosen Return is the field's.
        if (const std::optional<std::size_t> row = *chosen_) return Take(*row), true;
        return Hide(), false;
    }
    //@own: no suggestions until they are asked for again
    void Hide() {
        if (*offering_) offering_ = false;
        if (chosen_->has_value()) chosen_ = std::optional<std::size_t>();
        if (reached_->has_value()) reached_ = std::optional<std::string>();
    }
    //@own: the text gone, the caller told; false when there was none
    bool Empty() {
        Editor().SelectAll();
        return Editor().Delete(Runtime::TextEditor::Step::Character, true) && Changed();
    }
    // The suggestions come with a character more, and those that show stay for another text.
    //@re D SwiftUI AppKitSearchFieldCoordinator.textDidChange
    bool Changed() override {
        const bool longer = Editor().Text().size() > look_.model->given.size();
        look_.model->given = Editor().Text();
        if (longer && !*offering_) offering_ = true;
        if (chosen_->has_value()) chosen_ = std::optional<std::size_t>();
        Moved();
        if (action_) action_(Editor().Text());
        return true;
    }

    std::function<void(std::string)> action_;
    double cancel_;
    std::shared_ptr<const std::vector<SearchSuggestion>> suggestions_;
    Runtime::State<bool> offering_;
    Runtime::State<std::optional<std::size_t>> chosen_;
    Runtime::State<std::optional<std::string>> reached_;
    bool escapes_;
};

// What a bordered field's leaf carries: its bezel.
struct BezelDrawing {
    BorderShape shape = BorderShape::RoundedRectangle;
    ControlSize controlSize = ControlSize::Regular;
    Appearance appearance = Appearance::Light;
    bool enabled = true;
};

// TextField's: its line's, the caller told of each new text and of Return.
class FieldInput : public LineInput {
public:
    //@own: a field's input
    FieldInput(const TextFieldView& view, TextFieldLook look, std::shared_ptr<const BezelDrawing> bezel, std::shared_ptr<const Clipboard> clipboard, bool enabled)
        : LineInput(std::move(look), std::move(clipboard), enabled, view.revision, view.focused), action_(view.action), submit_(view.options.submit), keys_(view.options.keys),
          bezel_(std::move(bezel)) {}

    // focusRingType is the default around a bezel, whose shape is the focus effect's, and none for the border style 0.
    //@re D SwiftUI SwiftUI.PlatformTextFieldCoordinator.update
    FocusShape Focus(Size size) const override {
        if (!bezel_) return {};
        const Rect frame{0.0, 0.0, size.width, size.height};
        return {frame, BorderShapeCornerRadius(bezel_->shape, bezel_->controlSize, frame)};
    }

    // Return with nobody to tell goes on to the window, as performKeyEquivalent: takes it to the default button.
    //@re D SwiftUI SwiftUI.PlatformTextFieldCoordinator.controlAction
    bool OnKey(Runtime::Key key, Runtime::KeyPhase phase, Runtime::KeyModifiers modifiers) override {
        if (!enabled_ || phase == Runtime::KeyPhase::Up) return false;
        if (keys_ && keys_({key, phase, modifiers})) return true;
        if (key != Runtime::Key::Return) return LineInput::OnKey(key, phase, modifiers);
        if (!submit_) return false;
        submit_();
        return true;
    }

    //@own: the focus entering selects the text as NSTextField's selectText:
    void OnFocus(bool focused) override {
        if (focused) Editor().SelectAll();
        LineInput::OnFocus(focused);
    }

private:
    //@re D SwiftUI SwiftUI.PlatformTextFieldCoordinator.controlTextDidChange
    bool Changed() override {
        look_.model->given = Editor().Text();
        Moved();
        if (action_) action_(Editor().Text());
        return true;
    }

    std::function<void(std::string)> action_;
    std::function<void()> submit_;
    std::function<bool(const Runtime::KeyPress&)> keys_;
    std::shared_ptr<const BezelDrawing> bezel_;
};

// The bullet of a font that has it, as the system's does.
//@re D AppKit sub_18A6D19EC
constexpr std::string_view kBullet = "\xEF\x9E\x9A";
// The one a screen reader can say: the font's is of no script.
constexpr std::string_view kSpokenBullet = "\xE2\x80\xA2";

//@own: how many UTF-16 units are before a byte of a text
std::size_t UnitsBefore(const std::string& text, std::size_t at) {
    std::size_t units = 0;
    for (std::size_t i = 0; i < at && i < text.size(); ++i) {
        const auto byte = static_cast<unsigned char>(text[i]);
        units += (byte & 0xC0) == 0x80 ? 0 : byte >= 0xF0 ? 2 : 1;
    }
    return units;
}

//@own: the character of a text that has a UTF-16 unit
std::size_t CharacterOfUnit(const std::string& text, std::size_t unit) {
    std::size_t at = 0;
    while (at < text.size() && UnitsBefore(text, Runtime::NextCharacter(text, at)) <= unit) at = Runtime::NextCharacter(text, at);
    return at;
}

// SecureField's: what would show or give away the text is refused, and the words in it are not told apart.
class SecureInput final : public FieldInput {
public:
    using FieldInput::FieldInput;

    //@re D AppKit -[NSSecureTextView doubleClickAtIndex:]
    void OnPointer(Runtime::PointerPhase phase, Point point, Size size, int clicks, Runtime::KeyModifiers modifiers) override {
        FieldInput::OnPointer(phase, point, size, clicks == 2 ? 3 : clicks, modifiers);
    }

    // Copy and Cut do nothing, and a word is one composed character (nextWordFromIndex:forward:).
    //@re D AppKit -[NSSecureTextView nextWordFromIndex:forward:]
    bool OnKey(Runtime::Key key, Runtime::KeyPhase phase, Runtime::KeyModifiers modifiers) override {
        using Runtime::Key;
        if (enabled_ && modifiers.control && !modifiers.option) {
            if (key == Key::C || key == Key::X) return true;
            if (key == Key::Left || key == Key::Right || key == Key::Backspace || key == Key::Delete) modifiers.control = false;
        }
        return FieldInput::OnKey(key, phase, modifiers);
    }

    //@own: what is being composed is not shown
    void OnComposition(const std::string&, std::size_t) override {}
};

//@own: the bullets and where each of the text's bytes is among them
void HideLine(TextFieldLook& look, const LabelMeasure* measure, const std::string& line, double scale) {
    look.bullets = SecureBullets(line, kBullet);
    const std::vector<double> one = measure ? measure->CaretOffsets(std::string(kBullet), look.pointSize, scale) : std::vector<double>{};
    const double advance = one.empty() ? 0.0 : one.back();
    look.offsets.clear();
    for (std::size_t at = 0; at <= line.size(); ++at) look.offsets.push_back(static_cast<double>(UnitsBefore(line, at)) * advance);
}

// The value is bullets, and a place in it is one of theirs.
//@re D AppKit sub_18AB3EEF0
void DescribeSecureInput(const Runtime::DrawItem& item, Runtime::AccessibilityNode& node) {
    DescribeTextInput(item, node);
    const std::string text = node.value;
    const auto shown = [&](std::size_t at) { return UnitsBefore(text, at) * kSpokenBullet.size(); };
    node.secret = true, node.value = SecureBullets(text, kSpokenBullet);
    if (node.selection) node.selection = {shown(node.selection->anchor), shown(node.selection->head)};
    if (!node.selectText) return;
    node.selectText = [input = std::static_pointer_cast<TextFieldInput>(item.input)](Runtime::AccessibilityNode::Selection to) {
        const std::string& kept = input->Look().model->editor.Text();
        input->Select(CharacterOfUnit(kept, to.anchor / kSpokenBullet.size()), CharacterOfUnit(kept, to.head / kSpokenBullet.size()));
    };
}

} // namespace

//@re D AppKit sub_18A6D1710
std::string SecureBullets(const std::string& text, std::string_view bullet) {
    std::string bullets;
    for (std::size_t left = UnitsBefore(text, text.size()); left > 0; --left) bullets += bullet;
    return bullets;
}

namespace {

//@own: the inset at a field's left edge
double LeftInset(const TextFieldLook& look) { return look.rightToLeft ? look.trailing : look.leading; }
//@re D SwiftUICore NSTextAlignment.init(_:layoutDirection:)
bool RightAligned(const TextFieldLook& look) { return look.trailingAligned != look.rightToLeft; }

// From a field's left edge to its line's, before the line has moved: NSTextField's alignment, set from the environment's
// multilineTextAlignment. A line that does not fit starts at the left inset.
//@re D SwiftUI SwiftUI.FallbackAlignmentProvider.update
double LineStart(const TextFieldLook& look, double fieldWidth) {
    if (!RightAligned(look) || look.offsets.empty()) return LeftInset(look);
    return LeftInset(look) + std::max(fieldWidth - look.leading - look.trailing - look.offsets.back(), 0.0);
}

//@own: the caret's x before a byte of the line
double CaretX(const TextFieldLook& look, std::size_t at) {
    return look.places.characters.empty() ? look.offsets[std::min(at, look.offsets.size() - 1)] : CaretPlace(look.places, at);
}

} // namespace

//@own: a line's parts
void TextFieldInput::Append(const Rect& frame, const std::optional<Rect>&, double caretOpacity, std::vector<ControlOverlay>& parts) const { AppendTextField(Look(), frame, caretOpacity, parts); }
//@own: a line's caret
Rect TextFieldInput::CaretIn(const Rect& frame) const { return TextFieldCaret(Look(), frame); }

//@own: see the header
void MeasureLine(TextFieldLook& look, const LabelMeasure& measure, const std::string& line, double scale) {
    look.offsets = measure.CaretOffsets(line, look.pointSize, scale);
    look.places = measure.Places(line, look.pointSize);
}

//@own: the input of one description of a field, its two States the view's
LineInput::LineInput(TextFieldLook look, std::shared_ptr<const Clipboard> clipboard, bool enabled, Runtime::State<std::uint64_t> revision, Runtime::State<bool> focused)
    : look_(std::move(look)), enabled_(enabled), clipboard_(std::move(clipboard)), revision_(std::move(revision)), focused_(std::move(focused)) {}

//@own: the line has moved left by its scroll
double LineInput::LineX(Point point, Size size) const {
    return (look_.rightToLeft ? size.width - point.x : point.x) - LineStart(look_, size.width) + look_.model->scroll;
}

//@own: a click places the caret, two take a word, three the line, a drag extends
void LineInput::OnPointer(Runtime::PointerPhase phase, Point point, Size size, int clicks, Runtime::KeyModifiers modifiers) {
    using Phase = Runtime::PointerPhase;
    if (phase == Phase::Up || phase == Phase::Cancel) look_.model->selecting = false;
    if (!enabled_ || (phase != Phase::Down && phase != Phase::Drag)) return;
    if (phase == Phase::Drag && !look_.model->selecting) return;
    const std::size_t at = LineIndexAt(look_, LineX(point, size));
    if (phase == Phase::Down) {
        look_.model->selecting = true;
        if (clicks >= 3) Editor().SelectAll();
        else if (clicks == 2) Editor().SelectWordAt(at);
        else Editor().PlaceCaret(at, modifiers.shift);
    } else if (clicks == 1) {
        Editor().PlaceCaret(at, true);
    }
    Moved();
}

//@own: the keys of EditLine
bool LineInput::OnKey(Runtime::Key key, Runtime::KeyPhase phase, Runtime::KeyModifiers modifiers) {
    if (!enabled_ || phase == Runtime::KeyPhase::Up) return false;
    Changing();
    // The arrows go the way they point: in a line written from right to left, the left one goes on.
    if (look_.places.rightToLeft && key == Runtime::Key::Left) key = Runtime::Key::Right;
    else if (look_.places.rightToLeft && key == Runtime::Key::Right) key = Runtime::Key::Left;
    switch (EditLine(Editor(), key, modifiers, clipboard_.get())) {
    case LineEdit::None: return false;
    case LineEdit::Taken: return true;
    case LineEdit::Moved: return Moved();
    case LineEdit::Changed: return Changed();
    }
    return false;
}

//@own: typed text in place of the selection
bool LineInput::OnText(const std::string& utf8) {
    if (!enabled_) return false;
    Changing();
    return Editor().Insert(utf8) && Changed();
}

// Another text is typed over the whole.
//@re D AppKit -[NSTextFieldCell accessibilityRoleAttribute]
void DescribeTextInput(const Runtime::DrawItem& item, Runtime::AccessibilityNode& node) {
    const auto input = std::static_pointer_cast<TextFieldInput>(item.input);
    const TextFieldLook& look = input->Look();
    node.role = Runtime::AccessibilityRole::TextField, node.value = look.model->editor.Text();
    node.label = look.name, node.enabled = node.editable = input->TakesText();
    if (look.placeholder != look.name) node.placeholder = look.placeholder;
    node.setText = [input](const std::string& text) {
        input->OnKey(Runtime::Key::A, Runtime::KeyPhase::Down, {.control = true});
        if (text.empty()) input->OnKey(Runtime::Key::Backspace, Runtime::KeyPhase::Down, {});
        else input->OnText(text);
    };
    const Runtime::TextEditor& editor = look.model->editor;
    node.selection = {editor.Caret() == editor.SelectionStart() ? editor.SelectionEnd() : editor.SelectionStart(), editor.Caret()};
    if (node.editable) node.selectText = [input](Runtime::AccessibilityNode::Selection to) { input->Select(to.anchor, to.head); };
}

//@own: an input method's composition in the line, which the caller does not see until it is committed
void LineInput::OnComposition(const std::string& utf8, std::size_t caret) {
    Editor().Compose(utf8, caret);
    Moved();
}

//@own: see the header
void LineInput::OnFocus(bool focused) {
    if (!focused) Editor().Compose({}, 0);
    if (*focused_ != focused) focused_ = focused;
    Moved();
}

//@own: where the caret is drawn, before the line has scrolled for a caret that has just moved
std::optional<Rect> LineInput::Caret(Size size) const {
    const std::size_t at = look_.model->editor.Caret();
    if (at >= look_.offsets.size()) return std::nullopt;
    const double x = LineStart(look_, size.width) + CaretX(look_, at) - look_.model->scroll;
    return Rect{look_.rightToLeft ? size.width - x - 1.0 : x, (size.height - look_.lineHeight) * 0.5, 1.0, look_.lineHeight};
}

//@own: see the header
void LineInput::Select(std::size_t anchor, std::size_t head) {
    Editor().PlaceCaret(anchor, false), Editor().PlaceCaret(head, true);
    Moved();
}

//@own: see the header
bool LineInput::Moved() {
    revision_ = ++look_.model->moves;
    return true;
}

//@own: the character boundary whose offset is nearest an x of the line
std::size_t LineIndexAt(const TextFieldLook& look, double x) {
    if (!look.places.characters.empty()) return IndexAtPlace(look.places, x);
    const std::string& text = look.model->editor.Text();
    std::size_t best = 0;
    for (std::size_t i = 0;; i = Runtime::NextCharacter(text, i)) {
        if (i < look.offsets.size() && std::fabs(look.offsets[i] - x) < std::fabs(look.offsets[best] - x)) best = i;
        if (i >= text.size()) return best;
    }
}

//@own: the keys that move, select, delete and use the clipboard (see the header)
LineEdit EditLine(Runtime::TextEditor& editor, Runtime::Key key, Runtime::KeyModifiers modifiers, const Clipboard* clipboard) {
    using Runtime::Key;
    using Step = Runtime::TextEditor::Step;
    const auto edited = [](bool changed) { return changed ? LineEdit::Changed : LineEdit::Taken; };
    // Control with Option is a keyboard's AltGr: its keys type.
    const bool command = modifiers.control && !modifiers.option;
    const Step step = command ? Step::Word : Step::Character;
    switch (key) {
    case Key::Left:
    case Key::Right: editor.Move(step, key == Key::Right, modifiers.shift); return LineEdit::Moved;
    case Key::Up:
    case Key::Home: editor.Move(Step::Line, false, modifiers.shift); return LineEdit::Moved;
    case Key::Down:
    case Key::End: editor.Move(Step::Line, true, modifiers.shift); return LineEdit::Moved;
    case Key::Backspace:
    case Key::Delete: return edited(editor.Delete(step, key == Key::Delete));
    default: break;
    }
    if (!command) return LineEdit::None;
    switch (key) {
    case Key::A: editor.SelectAll(); return LineEdit::Moved;
    case Key::C:
    case Key::X:
        if (!editor.HasSelection()) return LineEdit::Taken;
        // Cut keeps the text the clipboard did not take.
        if (clipboard == nullptr || !clipboard->write || !clipboard->write(editor.Selected())) return LineEdit::Taken;
        return edited(key == Key::X && editor.Delete(Step::Character, true));
    case Key::V: return edited(clipboard != nullptr && clipboard->read && editor.Insert(clipboard->read()));
    case Key::Z: return edited(modifiers.shift ? editor.Redo() : editor.Undo());
    default: return LineEdit::None;
    }
}

//@re D AppKit -[NSTextInsertionIndicator waitForTyping]
double CaretOpacity(double seconds) {
    if (seconds < kBlinkOn) return 1.0;
    const double t = std::fmod(seconds - kBlinkOn, kBlinkOff + kBlinkOn);
    const auto quarters = [](double since) { return std::min(std::floor(since / kBlinkStep + 1e-9), 4.0) * 0.25; };
    return t < kBlinkOff ? 1.0 - quarters(t) : quarters(t - kBlinkOff);
}

//@own: the time to the next step of CaretOpacity
double CaretNextChange(double seconds) {
    if (seconds < kBlinkOn) return kBlinkOn + kBlinkStep - seconds;
    const double t = std::fmod(seconds - kBlinkOn, kBlinkOff + kBlinkOn);
    const double since = t < kBlinkOff ? t : t - kBlinkOff, phase = t < kBlinkOff ? kBlinkOff : kBlinkOn;
    const double next = (std::floor(since / kBlinkStep + 1e-9) + 1.0) * kBlinkStep;
    return next <= 4.0 * kBlinkStep + 1e-9 ? next - since : phase + kBlinkStep - since;
}

//@re D AppKit __highlightColor
Color SelectedTextBackground(Appearance appearance) {
    const Color accent = AccentColor(appearance);
    const float over = appearance == Appearance::Dark ? 90.0f / 255.0f : 1.0f;
    const auto mix = [over](float c) { return over * 0.7f + c * 0.3f; };
    return {mix(accent.r), mix(accent.g), mix(accent.b), 1.0f};
}

// The text's colour is the cell's, controlTextColor (initTextCell: 0x18a42dba0), which is the primary label colour in both catalogs.
//@re D AppKit sub_18B64B89C
Runtime::Element EditedSearchFieldView::body() {
    TextFieldModel& kept = **model;
    if (kept.given != text) kept.given = text, kept.editor.SetText(text);
    const std::string& line = kept.editor.Text();
    SearchFieldView field{placeholder, line, !line.empty(), inToolbar, false, !Runtime::Env<IsEnabledKey>()};
    field.edited = true;
    Runtime::LeafOptions leaf = field.Leaf();
    const auto& drawing = *static_cast<const SearchFieldDrawing*>(leaf.payload.get());
    TextFieldLook look;
    look.model = *model, look.rightToLeft = Runtime::Env<Runtime::LayoutDirectionKey>() == Runtime::LayoutDirection::RightToLeft;
    look.pointSize = SearchFieldFontSize(drawing.sizeClass);
    look.leading = SearchFieldLeadingPadding + SearchFieldSearchButtonSize(drawing.controlSize).width;
    const double cancel = drawing.cancelVisible ? SearchFieldCancelButtonSide(drawing.controlSize) : 0.0;
    look.trailing = cancel > 0.0 ? cancel : SearchFieldLeadingPadding;
    look.focused = *focused;
    look.appearance = drawing.appearance;
    look.color = HierarchicalColor(drawing.disabled ? HierarchicalLevel::Tertiary : HierarchicalLevel::Primary, drawing.appearance);
    look.appearsActive = Runtime::Env<AppearsActiveKey>();
    if (const auto measure = Runtime::Env<LabelMeasureKey>()) {
        std::vector<std::string> seams;
        look.lineHeight = measure->Measure("x", look.pointSize, Runtime::Env<DisplayScaleKey>(), seams).height;
        MeasureLine(look, *measure, line, Runtime::Env<DisplayScaleKey>());
    } else {
        look.offsets.assign(line.size() + 1, 0.0);
    }
    look.name = placeholder;
    const auto input = std::make_shared<Input>(*this, std::move(look), cancel, Runtime::Env<ClipboardKey>(), !drawing.disabled);
    leaf.input = input;
    leaf.describe = [](const Runtime::DrawItem& item, Runtime::AccessibilityNode& node) {
        DescribeTextInput(item, node);
        node.role = Runtime::AccessibilityRole::SearchField;
    };
    auto menu = EditMenu(EditMenuKind::Text, leaf.input, [model = *model] { return model->editor.HasSelection(); });
    Runtime::Element shown = Runtime::Leaf(std::move(leaf)).ContextMenu(std::move(menu));
    const auto items = Runtime::Env<SearchSuggestionsKey>();
    if (!items) return shown;
    Presentation offers(PresentationKind::Suggestions, offering);
    offers.asked = *offering && *focused && !drawing.disabled && !items->empty() && Runtime::Env<AppearsActiveKey>();
    if (offers.asked) offers.content = SuggestionRows(items, chosen, reached, [input](std::size_t row) { input->Take(row); });
    return Presenting(std::move(shown), std::move(offers));
}

//@own: `.searchable(text:prompt:)` that is typed in
Runtime::Element EditedSearchField(std::string placeholder, std::string text, std::function<void(std::string)> action, bool inToolbar) {
    return EditedSearchFieldView{std::move(placeholder), std::move(text), std::move(action), inToolbar};
}

namespace {

// The field's LabeledContent in a grouped Form: HStack(.firstTextBaseline) of the label, itself a VStack(.leading, spacing 2) of a title and
// what may be under it, and the field.
//@re D SwiftUI SwiftUI.GroupedFormTextFieldLabeledContentStyle.makeBody
Runtime::Element InForm(const std::string& title, Runtime::Element field) {
    return Runtime::HStack({Runtime::VerticalAlignment::FirstTextBaseline, std::nullopt},
                           Runtime::VStack({Runtime::HorizontalAlignment::Leading, 2.0}, Text(title)), std::move(field));
}

} // namespace

// SystemTextField, whose border style is 0 for PlainTextFieldStyle and 1 for AutomaticBorderTextFieldStyle. Without a bezel the cell is as
// high as its text (cellSizeForBounds: of either visual provider), and the 2 points at the line's ends are the alignment rectangle's insets,
// outside the frame. With one the cell is the hosted UniversalTextField's size and the alignment insets are zero. The bezel's shape is the
// cell's borderShape, which -[NSTextFieldCell _bezelConfigurationInView:] makes a rounded rectangle when it is automatic. In a grouped Form
// (GroupedFormTextFieldStyle) the style is the plain one, and the display mode is the leading field's: the title goes before the line.
//@re D SwiftUI SwiftUI.PlatformTextFieldCoordinator.update
Runtime::Element TextFieldView::body() {
    TextFieldModel& kept = **model;
    if (kept.given != text) kept.given = text, kept.editor.SetText(text);
    const std::string& line = kept.editor.Text();
    const bool enabled = Runtime::Env<IsEnabledKey>(), inForm = Runtime::Env<InGroupedFormKey>(), bezelled = bordered && !inForm;
    TextFieldLook look;
    look.model = *model, look.rightToLeft = Runtime::Env<Runtime::LayoutDirectionKey>() == Runtime::LayoutDirection::RightToLeft;
    look.trailingAligned = inForm;
    look.pointSize = options.pointSize;
    look.focused = *focused;
    look.appearance = Runtime::Env<AppearanceKey>();
    look.color = TextFieldTextColor(look.appearance, enabled);
    look.appearsActive = Runtime::Env<AppearsActiveKey>();
    look.name = title;
    look.placeholder = inForm || !options.prompt.empty() ? options.prompt : title;
    look.placeholderColor = TextFieldPlaceholderColor(look.appearance, *focused);
    const Size padding = bezelled ? Size{TextFieldHorizontalPadding, TextFieldVerticalPadding} : Size{};
    look.leading = look.trailing = padding.width;
    double ideal = 0.0;
    std::optional<double> ascent;
    if (const auto measure = Runtime::Env<LabelMeasureKey>()) {
        std::vector<std::string> seams;
        const double scale = Runtime::Env<DisplayScaleKey>();
        look.lineHeight = measure->Measure("x", look.pointSize, scale, seams).height;
        if (options.secure) HideLine(look, measure.get(), line, scale);
        else MeasureLine(look, *measure, line, scale);
        look.placeholderWidth = measure->Measure(look.placeholder, look.pointSize, scale, seams).width;
        ideal = line.empty() ? look.placeholderWidth : look.offsets.back();
        ascent = measure->Ascent(look.pointSize, false);
    } else if (options.secure) {
        HideLine(look, nullptr, line, 1.0);
    } else {
        look.offsets.assign(line.size() + 1, 0.0);
    }
    Runtime::LeafOptions leaf;
    leaf.kind = bezelled ? TextFieldKind : PlainTextFieldKind;
    leaf.sizing = [ideal = ideal + 2.0 * padding.width, height = look.lineHeight + 2.0 * padding.height](const Runtime::ProposedSize& proposed) {
        return Size{proposed.width.value_or(ideal), height};
    };
    if (ascent)
        leaf.explicitAlignment = [ascent = *ascent + padding.height](Runtime::AlignmentKey key, Size) -> std::optional<double> {
            if (key == Runtime::AlignmentKey::Vertical(Runtime::VerticalAlignment::FirstTextBaseline)) return ascent;
            return std::nullopt;
        };
    std::shared_ptr<BezelDrawing> bezel;
    if (bezelled) {
        const BorderShape shape = options.shape.kind == ButtonBorderShape::Kind::Capsule ? BorderShape::Capsule : BorderShape::RoundedRectangle;
        bezel = std::make_shared<BezelDrawing>(BezelDrawing{shape, Runtime::Env<ControlSizeKey>(), look.appearance, enabled});
        leaf.payload = bezel;
    }
    leaf.describe = options.secure ? DescribeSecureInput : DescribeTextInput;
    if (options.secure) leaf.input = std::make_shared<SecureInput>(*this, std::move(look), std::move(bezel), Runtime::Env<ClipboardKey>(), enabled);
    else leaf.input = std::make_shared<FieldInput>(*this, std::move(look), std::move(bezel), Runtime::Env<ClipboardKey>(), enabled);
    auto menu = EditMenu(options.secure ? EditMenuKind::Secure : EditMenuKind::Text, leaf.input, [model = *model] { return model->editor.HasSelection(); });
    Runtime::Element field = Runtime::Leaf(std::move(leaf)).ContextMenu(std::move(menu));
    return inForm ? InForm(title, std::move(field)) : field;
}

//@own: TextField(_:text:) in the default style
Runtime::Element TextField(std::string title, std::string text, std::function<void(std::string)> action, TextFieldOptions options) {
    return TextFieldView{std::move(title), std::move(text), std::move(action), std::move(options)};
}

//@re D SwiftUI SwiftUI.SecureField.body.getter
Runtime::Element SecureField(std::string title, std::string text, std::function<void(std::string)> action, TextFieldOptions options) {
    options.secure = true;
    return TextFieldView{std::move(title), std::move(text), std::move(action), std::move(options)};
}

//@own: see the header
void SetFieldBezel(Runtime::LeafOptions& leaf) {
    leaf.kind = TextFieldKind;
    leaf.payload = std::make_shared<BezelDrawing>(BezelDrawing{BorderShape::RoundedRectangle, Runtime::Env<ControlSizeKey>(), Runtime::Env<AppearanceKey>(), Runtime::Env<IsEnabledKey>()});
}

//@own: TextField(_:text:) in the plain style
Runtime::Element PlainTextField(std::string title, std::string text, std::function<void(std::string)> action, TextFieldOptions options) {
    return TextFieldView{std::move(title), std::move(text), std::move(action), std::move(options), false};
}

//@re D AppKit -[NSTextFieldCell _textAttributesWithInteriorBackgroundStyle:]
Color TextFieldTextColor(Appearance appearance, bool enabled) {
    const float v = appearance == Appearance::Dark ? 1.0f : 0.0f;
    return {v, v, v, enabled ? 0xd8 / 255.0f : 0x3f / 255.0f};
}

// The content style's at rest; -[NSTextView drawPlaceholderInRect:] draws it while the field is edited.
//@re D AppKit -[NSAppearanceContentStyle _equivalentForegroundColorForColor:textStyleName:contentType:]
Color TextFieldPlaceholderColor(Appearance appearance, bool editing) {
    const bool dark = appearance == Appearance::Dark;
    const float v = dark ? 1.0f : 0.0f;
    return {v, v, v, (editing ? 0x3f : dark ? 0x8c : 0x7f) / 255.0f};
}

//@re D DesignLibrary DesignLibrary_TextFieldBackgroundStyle_resolve
Color TextFieldBackgroundColor(Appearance appearance) {
    constexpr float dark = 22.0f / 255.0f;
    return appearance == Appearance::Dark ? Color{dark, dark, dark, 0.85f} : Color{1.0f, 1.0f, 1.0f, 0.85f};
}

// _FillShapeStyle's linear greys 0.18782076 and 0.18116423 and blue 0.21586053 are sRGB 120 and 118 and 128, at 0.16 and 0.24.
//@re D DesignLibrary DesignLibrary_TextFieldStrokeStyle_resolve
Color TextFieldStrokeColor(Appearance appearance, bool enabled) {
    Color c = appearance == Appearance::Dark ? Color{118.0f / 255.0f, 118.0f / 255.0f, 128.0f / 255.0f, 0.24f}
                                             : Color{120.0f / 255.0f, 120.0f / 255.0f, 128.0f / 255.0f, 0.16f};
    if (!enabled) c.a *= 0.5f;
    return c;
}

// The stroke at position 2 (wantsPreSolariumMetrics false): the shape outset by half the line and stroked centred.
//@re D DesignLibrary DesignLibrary_PositionStrokeShapeView_body_getter
void AppendTextFieldBezel(const Rect& frame, double radius, Appearance appearance, bool enabled, std::vector<ControlOverlay>& parts, bool continuous) {
    ControlOverlay fill;
    fill.frame = frame, fill.cornerRadius = radius, fill.color = TextFieldBackgroundColor(appearance), fill.continuous = continuous;
    parts.push_back(fill);
    ControlOverlay stroke;
    stroke.frame = {frame.x - 1.0, frame.y - 1.0, frame.width + 2.0, frame.height + 2.0};
    stroke.cornerRadius = radius + 1.0, stroke.ring = 1.0, stroke.color = TextFieldStrokeColor(appearance, enabled), stroke.continuous = continuous;
    parts.push_back(stroke);
}

// UniversalTextField's background closure: the fill and the stroke in ResolvedControlBorderShape.
//@re D DesignLibrary sub_195E53058
void AppendTextFieldBezels(Runtime::DrawSpan list, Point origin, std::vector<ControlOverlay>& parts) {
    for (const Runtime::DrawItem& item : list) {
        if (item.kind != TextFieldKind || item.payload == nullptr) continue;
        const ContainerCut cut(item, origin, parts);
        const auto& d = *static_cast<const BezelDrawing*>(item.payload.get());
        const Rect frame{origin.x + item.frame.x, origin.y + item.frame.y, item.frame.width, item.frame.height};
        AppendTextFieldBezel(frame, BorderShapeCornerRadius(d.shape, d.controlSize, frame), d.appearance, d.enabled, parts, true);
    }
}

//@own: the caret's place, after the line has moved to show it; a field that is not edited shows its line from the start
Rect TextFieldCaret(const TextFieldLook& look, const Rect& frame) {
    TextFieldModel& model = *look.model;
    const double width = std::max(frame.width - look.leading - look.trailing, 0.0);
    const double x = CaretX(look, model.editor.Caret()), end = look.offsets.back();
    model.scroll = std::clamp(model.scroll, std::max(x - width + 2.0, 0.0), std::max(x - 2.0, 0.0));
    model.scroll = look.focused || look.keepsPlace ? std::min(model.scroll, std::max(end - width + 2.0, 0.0)) : look.places.rightToLeft ? std::max(end - width, 0.0) : 0.0;
    return {frame.x + LineStart(look, frame.width) + x - model.scroll - 1.0, frame.y + (frame.height - look.lineHeight) * 0.5, 2.0, look.lineHeight};
}

//@re D AppKit -[NSTextInsertionIndicator updateIndicatorFrame]
void AppendTextField(const TextFieldLook& look, const Rect& frame, double caretOpacity, std::vector<ControlOverlay>& parts) {
    if (look.offsets.empty()) return;
    const Rect caret = TextFieldCaret(look, frame);
    const Runtime::TextEditor& editor = look.model->editor;
    const double left = frame.x + LineStart(look, frame.width) - look.model->scroll;
    // A caret at either end shows whole: the line's clip is a point wider than the line on each side.
    const Rect clip{frame.x + LeftInset(look) - 1.0, frame.y, std::max(frame.width - look.leading - look.trailing, 0.0) + 2.0, frame.height};
    const auto run = [&](std::size_t from, std::size_t to, double y, double height, const Color& color) {
        std::vector<std::pair<double, double>> places = PlacesOf(look.places, from, to);
        if (look.places.characters.empty()) places.emplace_back(look.offsets[from], look.offsets[to]);
        for (const auto& [start, end] : places) {
            ControlOverlay part{{left + start, y, end - start, height}, 0.0, color, 1.0, {}};
            part.clip = clip;
            parts.push_back(std::move(part));
        }
    };
    if (editor.HasSelection() && look.focused)
        run(editor.SelectionStart(), editor.SelectionEnd(), caret.y, caret.height,
            look.selection ? *look.selection
            : look.appearsActive ? SelectedTextBackground(look.appearance) : HierarchicalColor(HierarchicalLevel::Quaternary, look.appearance));
    const bool empty = editor.Text().empty();
    if (!empty || !look.placeholder.empty()) {
        ControlOverlay text;
        const double room = clip.width - 2.0, indent = RightAligned(look) ? std::max(room - look.placeholderWidth, 0.0) : 0.0;
        text.frame = empty ? Rect{frame.x + LeftInset(look) + indent, caret.y, room - indent, caret.height} : Rect{left, caret.y, look.offsets.back(), caret.height};
        text.color = empty ? look.placeholderColor : look.color, text.text = empty ? look.placeholder : look.bullets.empty() ? editor.Text() : look.bullets, text.pointSize = look.pointSize, text.medium = look.medium, text.clip = clip;
        parts.push_back(std::move(text));
    }
    if (const auto composed = editor.Composition()) run(composed->first, composed->second, caret.y + caret.height - 1.0, 1.0, look.color);
    if (look.focused && look.appearsActive && !editor.HasSelection() && caretOpacity > 0.0)
        parts.push_back({caret, 1.1, look.caret.value_or(AccentColor(look.appearance)), caretOpacity, {}});
}

} // namespace Glassier::Components
