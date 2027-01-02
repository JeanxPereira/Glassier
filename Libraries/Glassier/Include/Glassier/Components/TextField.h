#pragma once

#include <Glassier/Components/Button.h>
#include <Glassier/Components/ControlParts.h>
#include <Glassier/Components/SearchField.h>
#include <Glassier/Components/SearchSuggestions.h>
#include <Glassier/Runtime/Input.h>
#include <Glassier/Runtime/TextEditor.h>
#include <Glassier/Runtime/View.h>

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

// The editing of a text field on the Runtime: a TextEditor, its caret and selection as AppKit draws them
// (Notes: AppKit\TextEditing.md), and the search field that takes typing.
//
// The caret is NSTextInsertionIndicator's: 2 points wide, corners of 1.1, in the accent; solid while it moves and 0.65 s after, then off
// for 0.35 s and on for 0.65 s, each change in steps of a quarter every 0.0375 s.
//
// The keys are the platform's habits, not AppKit's bindings: Control with an arrow moves by words, Home and End to the ends, Control with
// A, C, V, X, Z. Seams: TextSelectionInactive (an inactive window's selection colour), SearchFieldCancelVisibility (shown while there is
// text), CompositionUnderline (one point, own).
namespace Glassier::Components {

// The clipboard's text, the host's.
struct Clipboard {
    std::function<std::string()> read;
    std::function<bool(const std::string&)> write;   // whether it has the text now
    std::function<Image(int maxPixelSize)> readImage = {};   // empty when it holds no picture
    std::function<bool(const Image&)> writeImage = {};
};
struct ClipboardKey {
    using Value = std::shared_ptr<const Clipboard>;
    static Value DefaultValue() { return nullptr; }
};

// The caret's opacity `seconds` after it last moved, and how long until it changes next.
double CaretOpacity(double seconds);
double CaretNextChange(double seconds);

// selectedTextBackgroundColor over the accent: white at 0.7 over it, #5A5A5A at 0.7 in dark (SystemAppearance's Text Highlight effect).
Color SelectedTextBackground(Appearance appearance);

// What a field keeps between descriptions.
struct TextFieldModel {
    Runtime::TextEditor editor;
    std::string given;             // the text it was last described with
    double scroll = 0.0;           // how far the line is moved left, in points
    std::uint64_t moves = 0;       // changes of the caret or the text
    bool selecting = false;        // a press that began on the line
};

// What an edited field draws of its line.
struct TextFieldLook {
    std::shared_ptr<TextFieldModel> model;
    std::vector<double> offsets;   // how wide what is before every byte of the line is, in points: the caret's x where there are no `places`
    LinePlaces places = {};        // of a line with what is written from right to left
    double lineHeight = 0.0;
    double pointSize = 13.0;
    double leading = 0.0, trailing = 0.0;   // the line's insets in the field
    bool focused = false;
    Color color;
    Appearance appearance = Appearance::Light;
    bool appearsActive = true;
    std::optional<Color> caret = {};   // the accent without one
    std::optional<Color> selection = {};   // the selection's background, the accent's without one
    bool medium = false;               // the line in the medium weight
    std::string name = {};             // what the field is called to a screen reader
    std::string placeholder = {};      // shown while the line is empty, by a field that leaves it to AppendTextField
    Color placeholderColor = {};
    double placeholderWidth = 0.0;
    bool trailingAligned = false;      // a line that fits ends at the trailing inset instead of starting at the leading one
    bool rightToLeft = false;          // the field's leading side is its right one, and a point its input is told is counted from there
    std::string bullets = {};          // drawn in the text's place by a field that hides it (SecureBullets), its `offsets` still by the text's bytes
    bool keepsPlace = false;           // out of focus the line stays where its caret took it (Spotlight's while it closes), not at its start
};

// A line's offsets and places into its look.
void MeasureLine(TextFieldLook& look, const LabelMeasure& measure, const std::string& line, double scale);

// What a key that edits did to a line: nothing, for it is not one; nothing to see; the caret or the selection; the text.
enum class LineEdit : std::uint8_t { None, Taken, Moved, Changed };
LineEdit EditLine(Runtime::TextEditor& editor, Runtime::Key key, Runtime::KeyModifiers modifiers, const Clipboard* clipboard);
// The character boundary of the line nearest an x of it.
std::size_t LineIndexAt(const TextFieldLook& look, double x);

// The input of a field that edits a line, for the host of its scene.
class TextFieldInput : public Runtime::InputHandler {
public:
    bool KeepsTouch() const override { return true; }
    virtual const TextFieldLook& Look() const = 0;
    // The field placed at `frame` as parts, of which `shown` is what shows; and its caret's rectangle there.
    virtual void Append(const Rect& frame, const std::optional<Rect>& shown, double caretOpacity, std::vector<ControlOverlay>& parts) const;
    virtual Rect CaretIn(const Rect& frame) const;
    // The caret at a byte of the text, and the selection from another to it.
    virtual void Select(std::size_t anchor, std::size_t head) { (void)anchor, (void)head; }
};

// What a field with such an input is to a screen reader: a text to edit, at what it holds.
void DescribeTextInput(const Runtime::DrawItem& item, Runtime::AccessibilityNode& node);

// The editing every such field shares, over its node's model: a click places the caret, two take a word, three the line, a drag extends, the
// keys of EditLine, typed text and an input method's composition. A field adds what is its own over these.
class LineInput : public TextFieldInput {
public:
    LineInput(TextFieldLook look, std::shared_ptr<const Clipboard> clipboard, bool enabled, Runtime::State<std::uint64_t> revision, Runtime::State<bool> focused);
    const TextFieldLook& Look() const override { return look_; }
    bool TakesText() const override { return enabled_; }
    bool Focusable() const override { return enabled_; }
    void OnPointer(Runtime::PointerPhase phase, Point point, Size size, int clicks, Runtime::KeyModifiers modifiers) override;
    bool OnKey(Runtime::Key key, Runtime::KeyPhase phase, Runtime::KeyModifiers modifiers) override;
    bool OnText(const std::string& utf8) override;
    void OnComposition(const std::string& utf8, std::size_t caret) override;
    // The focus as a State; a composition does not outlive it.
    void OnFocus(bool focused) override;
    std::optional<Rect> Caret(Size size) const override;
    void Select(std::size_t anchor, std::size_t head) override;

protected:
    Runtime::TextEditor& Editor() { return look_.model->editor; }
    // A point of the field as an x of the line, to look up in its offsets.
    double LineX(Point point, Size size) const;
    // A new caret or selection: the body runs again and the blink starts over.
    bool Moved();
    // Before a key or a text that may change the line, and after a change of its text.
    virtual void Changing() {}
    virtual bool Changed() { return Moved(); }

    TextFieldLook look_;
    bool enabled_;

private:
    std::shared_ptr<const Clipboard> clipboard_;
    Runtime::State<std::uint64_t> revision_;
    Runtime::State<bool> focused_;
};

// The search field that is typed in; `action` is told each new text.
struct EditedSearchFieldView {
    std::string placeholder;
    std::string text;
    std::function<void(std::string)> action;
    bool inToolbar = true;   // AppKit sizes a toolbar's field itself; elsewhere it has the environment's control size
    bool escapes = false;    // Escape is left to who is around the field, in place of emptying it
    Runtime::State<std::uint64_t> revision = std::uint64_t{0};
    Runtime::State<bool> focused = false;
    Runtime::State<std::shared_ptr<TextFieldModel>> model = std::make_shared<TextFieldModel>();
    // The suggestions around it (SearchSuggestions.h): whether they show, the row chosen, and the one the keys went to.
    Runtime::State<bool> offering = false;
    Runtime::State<std::optional<std::size_t>> chosen = std::optional<std::size_t>();
    Runtime::State<std::optional<std::string>> reached = std::optional<std::string>();
    Runtime::Element body();
};

Runtime::Element EditedSearchField(std::string placeholder, std::string text, std::function<void(std::string)> action, bool inToolbar = true);
//@own: the binding's value and its write
inline Runtime::Element EditedSearchField(std::string placeholder, Runtime::Binding<std::string> text, bool inToolbar = true) {
    return EditedSearchField(std::move(placeholder), *text, text.Setter(), inToolbar);
}

// SwiftUI's TextField. The default style is AutomaticBorderTextFieldStyle: the line in UniversalTextField's bezel, its text 6 points in from
// the sides and 4 from the top and bottom, the focus ring around the bezel (Notes: SwiftUI\BorderedTextField26B131.md). `.textFieldStyle(.plain)`
// is the line alone, with no bezel, no background and no focus ring, the text at its very edge (Notes: SwiftUI\PlainControls26B131.md).
// Both are as wide as they are proposed. The control size gives the bezel its radius and leaves the font alone.
//
// In a grouped Form a field of either style is GroupedFormTextFieldStyle's: the plain line, its text at the trailing edge, after the title
// (Notes: SwiftUI\FormTextField26B131.md); a row of its own is FormCellRow(TextField("Name", name)). The title is the placeholder everywhere
// else, unless there is a prompt; in a Form only the prompt is.
//
// Seam: TextFieldEscape (what Escape does to the line; it is left to the window).
struct TextFieldOptions {
    std::function<void()> submit = {};   // told of Return (onSubmit)
    // Told of a key before the line is; true when it is taken. With it the arrows of a number's field change the number in place of moving the caret.
    std::function<bool(const Runtime::KeyPress&)> keys = {};
    std::string prompt = {};             // TextField(_:text:prompt:)
    double pointSize = 13.0;             // the environment's font, the body's without one
    ButtonBorderShape shape = {};        // textInputBorderShape: a capsule, or the control size's rounded rectangle for any other
    bool secure = false;                 // SecureField's: bullets for the text, which is never copied
    // TokenField's: what the word being typed may become, the likeliest first (tokenField(_:completionsForSubstring:…)).
    std::function<std::vector<std::string>(const std::string& typed)> completions = {};
    // TokenField's: the menu of a token, which its arrow opens and a press of the other button (tokenField(_:menuForRepresentedObject:)). A token
    // it gives no items for has no arrow.
    std::function<std::vector<MenuItem>(const std::string& token)> tokenMenu = {};
};
struct TextFieldView {
    std::string title;
    std::string text;
    std::function<void(std::string)> action;
    TextFieldOptions options = {};
    bool bordered = true;
    Runtime::State<std::uint64_t> revision = std::uint64_t{0};
    Runtime::State<bool> focused = false;
    Runtime::State<std::shared_ptr<TextFieldModel>> model = std::make_shared<TextFieldModel>();
    Runtime::Element body();
};
inline constexpr const char* TextFieldKind = "TextField";
inline constexpr const char* PlainTextFieldKind = "PlainTextField";
// UniversalTextField's paddings around the line.
inline constexpr double TextFieldHorizontalPadding = 6.0;
inline constexpr double TextFieldVerticalPadding = 4.0;

Runtime::Element TextField(std::string title, std::string text, std::function<void(std::string)> action, TextFieldOptions options = {});
//@own: the binding's value and its write
inline Runtime::Element TextField(std::string title, Runtime::Binding<std::string> text, TextFieldOptions options = {}) {
    return TextField(std::move(title), *text, text.Setter(), std::move(options));
}

// SwiftUI's SecureField: TextField with a bullet for each character. The text is not cut, copied or told to a screen reader, two clicks take
// all of it, and what moves or deletes by words does it by characters (Notes: SwiftUI\SecureField26B131.md). The plain one is
// PlainTextField with `secure`. An input method's composition is not shown: only what it commits is typed.
Runtime::Element SecureField(std::string title, std::string text, std::function<void(std::string)> action, TextFieldOptions options = {});
//@own: the binding's value and its write
inline Runtime::Element SecureField(std::string title, Runtime::Binding<std::string> text, TextFieldOptions options = {}) {
    return SecureField(std::move(title), *text, text.Setter(), std::move(options));
}
// The bullets of a text, one for each UTF-16 unit as NSSecureTextStorage counts them.
std::string SecureBullets(const std::string& text, std::string_view bullet);

// The bordered field's bezel as a leaf's kind and payload, for the fields that are not a line of text; enabled as the environment says.
void SetFieldBezel(Runtime::LeafOptions& leaf);

Runtime::Element PlainTextField(std::string title, std::string text, std::function<void(std::string)> action, TextFieldOptions options = {});
//@own: the binding's value and its write
inline Runtime::Element PlainTextField(std::string title, Runtime::Binding<std::string> text, TextFieldOptions options = {}) {
    return PlainTextField(std::move(title), *text, text.Setter(), std::move(options));
}

// NSTextFieldCell's text colours (controlTextColor and disabledControlTextColor, black in Aqua and white in DarkAqua at 0xd8 and 0x3f), and
// an empty field's placeholder: secondaryLabelColor through the Solarium content style (black 0x7f, white 0x8c), and while it is edited the
// field editor's placeholderTextColor (0x3f).
Color TextFieldTextColor(Appearance appearance, bool enabled);
Color TextFieldPlaceholderColor(Appearance appearance, bool editing = false);

// UniversalTextField's and MacCombobox's background (TextFieldBackgroundStyle: white in light, grey 22/255 in dark, at 0.85) and stroke
// (TextFieldStrokeStyle: the hierarchical fill, level 1 light and 2 dark, at half opacity when disabled), stroked at position 2: the shape
// outset by half the line and stroked centred, the point outside the shape.
Color TextFieldBackgroundColor(Appearance appearance);
Color TextFieldStrokeColor(Appearance appearance, bool enabled);
void AppendTextFieldBezel(const Rect& frame, double radius, Appearance appearance, bool enabled, std::vector<ControlOverlay>& parts,
                          bool continuous = false);

// The bezels of a list's bordered fields, under their lines.
void AppendTextFieldBezels(Runtime::DrawSpan list, Point origin, std::vector<ControlOverlay>& parts);

// The line of a field placed at `frame` as parts: the selection, the text, the composition's underline, the caret at `caretOpacity`. The
// line is moved so that the caret shows.
void AppendTextField(const TextFieldLook& look, const Rect& frame, double caretOpacity, std::vector<ControlOverlay>& parts);
// The caret's rectangle in the body for a field at `frame`, where an input method puts its window.
Rect TextFieldCaret(const TextFieldLook& look, const Rect& frame);

} // namespace Glassier::Components
