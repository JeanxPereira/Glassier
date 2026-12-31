// Addresses are SwiftUI's.
#include <Glassier/Components/TextEditor.h>

#include "../RichText/RichDrawing.h"
#include "../TextField/EditMenu.h"
#include "Finder.h"

#include <Glassier/Components/HierarchicalColors.h>
#include <Glassier/Components/Primitives.h>
#include <Glassier/Components/WindowActions.h>
#include <Glassier/Window/Metrics.h>

#include <algorithm>
#include <cmath>
#include <limits>
#include <mutex>
#include <utility>

namespace Glassier::Components {

namespace {

// textBackgroundColor (Aqua ff ff ff, DarkAqua 1e 1e 1e).
//@re D SwiftUI TextEditorScrollView.updateBackground
Color TextBackgroundColor(Appearance appearance) {
    const float v = appearance == Appearance::Dark ? 30.0f / 255.0f : 1.0f;
    return {v, v, v, 1.0f};
}

// The text last copied from an editor of this program, with its looks: what the clipboard has of it is the letters.
struct RichCopy {
    std::mutex mutex;
    AttributedString text;
};
//@own: one for the program
RichCopy& Copied() {
    static RichCopy copy;
    return copy;
}

// The text's input: a click places the caret, two take a word, three a paragraph, a drag extends.
class EditorInput final : public TextFieldInput {
public:
    //@own: an editor's input
    EditorInput(const TextEditorView& view, TextFieldLook look, RichStyle style, const Font& font, std::shared_ptr<TextEditorModel> model, std::shared_ptr<const Clipboard> clipboard, bool enabled, Finder finder)
        : look_(std::move(look)), style_(std::move(style)), font_(font), rich_(view.rich.has_value()), model_(std::move(model)), clipboard_(std::move(clipboard)), open_(Runtime::Env<OpenURLKey>()), action_(view.action), revision_(view.revision), focused_(view.focused), enabled_(enabled), finder_(std::move(finder)) {}

    const TextFieldLook& Look() const override { return look_; }
    bool TakesText() const override { return enabled_; }
    bool Focusable() const override { return enabled_; }
    FocusShape Focus(Size) const override { return {}; }

    // A click on a link that is not selected opens it when it is let go of with nothing selected.
    //@re D AppKit -[NSTextView mouseDown:]
    void OnPointer(Runtime::PointerPhase phase, Point point, Size size, int clicks, Runtime::KeyModifiers modifiers) override {
        using Phase = Runtime::PointerPhase;
        const Point over{(look_.rightToLeft ? size.width - point.x : point.x) - TextEditorLinePadding, point.y};
        if (phase == Phase::Up || phase == Phase::Cancel) {
            model_->selecting = false;
            const std::string link = std::exchange(model_->link, {});
            if (phase == Phase::Up && !link.empty() && !Editor().HasSelection() && LinkAt(over) == link) open_(link);
        }
        if (!enabled_ || (phase != Phase::Down && phase != Phase::Drag) || (phase == Phase::Drag && !model_->selecting)) return;
        const TextLines::Place place = model_->lines.Nearest(over);
        if (phase == Phase::Down) {
            model_->selecting = true;
            const bool selected = Editor().HasSelection() && place.at >= Editor().SelectionStart() && place.at < Editor().SelectionEnd();
            model_->link = clicks == 1 && !modifiers.shift && !selected ? LinkAt(over) : std::string();
            if (clicks >= 3) Editor().SelectParagraphAt(place.at);
            else if (clicks == 2) Editor().SelectWordAt(place.at);
            else Editor().PlaceCaret(place.at, modifiers.shift);
        } else if (clicks == 1) {
            Editor().PlaceCaret(place.at, true);
        } else {
            return;
        }
        Moved(clicks == 1 && place.before);
    }

    // moveUp: and moveDown: keep the x they began at; past the first and the last line they go to the text's ends. The rest are a field's keys.
    //@own: see the header
    bool OnKey(Runtime::Key key, Runtime::KeyPhase phase, Runtime::KeyModifiers modifiers) override {
        using Runtime::Key;
        if (!enabled_ || phase == Runtime::KeyPhase::Up) return false;
        const bool command = modifiers.control && !modifiers.option;
        const TextLines& lines = model_->lines;
        if (command && finder_.enabled) {
            if (key == Key::F || key == Key::H) return finder_.Open(key == Key::H), true;
            if (key == Key::G) return finder_.Go(!modifiers.shift), true;
        }
        switch (key) {
        case Key::Return: return !command && Editor().Insert("\n") && Changed();
        case Key::Tab: return !command && !modifiers.shift && Editor().Insert("\t") && Changed();
        case Key::Up: return Rows(-1, modifiers.shift);
        case Key::Down: return Rows(1, modifiers.shift);
        case Key::PageUp:
        case Key::PageDown: {
            const int rows = std::max(static_cast<int>(model_->scroller->Viewport().height / std::max(lines.LineHeight(), 1.0)) - 1, 1);
            return Rows(key == Key::PageUp ? -rows : rows, modifiers.shift);
        }
        case Key::Home:
        case Key::End: {
            const bool end = key == Key::End;
            if (command || lines.Count() == 0) return Editor().PlaceCaret(end ? Editor().Text().size() : 0, modifiers.shift), Moved();
            const TextLines::Line line = lines.At(lines.LineOf(Caret()));
            return Editor().PlaceCaret(end ? line.to : line.from, modifiers.shift), Moved(end && !line.ends);
        }
        default: break;
        }
        if (rich_ && command) {
            if (key == Key::B || key == Key::I || key == Key::U) return Turn(key == Key::B ? TextTrait::Bold : key == Key::I ? TextTrait::Italic : TextTrait::Underline);
            if (key == Key::C || key == Key::X) Copy();
            if (key == Key::V && clipboard_ && clipboard_->read && Paste(clipboard_->read())) return Changed();
        }
        switch (EditLine(Editor(), key, modifiers, clipboard_.get())) {
        case LineEdit::None: return false;
        case LineEdit::Taken: return true;
        case LineEdit::Moved: return Moved();
        case LineEdit::Changed: return Changed();
        }
        return false;
    }

    // Return and Tab come as keys; a keyboard may give their characters too.
    //@own: typed text in place of the selection
    bool OnText(const std::string& utf8) override {
        if (!enabled_ || (utf8.size() == 1 && static_cast<unsigned char>(utf8[0]) < 0x20)) return false;
        return Editor().Insert(utf8) && Changed();
    }
    //@own: an input method's composition, which the caller does not see until it is committed
    void OnComposition(const std::string& utf8, std::size_t caret) override { Editor().Compose(utf8, caret), Moved(); }
    //@own: the focus as a State; a composition does not outlive it
    void OnFocus(bool focused) override {
        if (!focused) Editor().Compose({}, 0);
        if (*focused_ != focused) focused_ = focused;
        revision_ = ++model_->moves;
        if (focused) model_->shown = model_->moves;   // the text stays where it was scrolled to
    }

    //@own: the caret in the leaf
    std::optional<Rect> Caret(Size size) const override {
        Rect caret = CaretIn({0.0, 0.0, size.width, size.height});
        if (look_.rightToLeft) caret.x = size.width - caret.x - caret.width;
        return caret;
    }
    //@re D AppKit -[NSTextInsertionIndicator updateIndicatorFrame]
    Rect CaretIn(const Rect& frame) const override {
        const TextLines& lines = model_->lines;
        if (lines.Count() == 0) return {frame.x + TextEditorLinePadding - 1.0, frame.y, 2.0, look_.lineHeight};
        const std::size_t index = lines.LineOf(Caret());
        // The spaces that hang over a line's end leave the caret at the side.
        const double x = std::min(lines.X(lines.At(index), model_->editor.Caret()), std::max(lines.Width(), 0.0));
        const TextLines::Line line = lines.At(index);
        // As high as what is written beside it, on the line's baseline.
        const std::size_t caret = model_->editor.Caret();
        const auto beside = std::ranges::find_if(line.runs, [&](const TextLines::Run& run) { return caret <= run.to; });
        const TextLines::Run& run = beside == line.runs.end() ? line.runs.back() : *beside;
        return {frame.x + TextEditorLinePadding + x - 1.0, frame.y + line.top + line.ascent - run.ascent, 2.0, run.height};
    }

    //@own: the lines that show: the selection, the text, the composition's underline, then the caret
    void Append(const Rect& frame, const std::optional<Rect>& shown, double caretOpacity, std::vector<ControlOverlay>& parts) const override {
        const TextLines& lines = model_->lines;
        const Runtime::TextEditor& editor = model_->editor;
        if (lines.Count() == 0 || lines.Height() <= 0.0) return;
        const double top = shown ? shown->y - frame.y : 0.0, bottom = shown ? top + shown->height : frame.height;
        const double left = frame.x + TextEditorLinePadding;
        const auto fill = [&](double x, double y, double width, double high, const Color& color) { parts.push_back({{x, y, width, high}, 0.0, color, 1.0, {}}); };
        const auto composed = editor.Composition();
        const std::size_t last = lines.RowAt(bottom);
        for (std::size_t i = lines.RowAt(top); i <= last; ++i) {
            const TextLines::Line line = lines.At(i);
            const double y = frame.y + line.top, height = line.height;
            for (const TextLines::Run& run : line.runs)
                if (const std::optional<Color>& behind = model_->looks.all[run.span.style].backgroundColor; behind && run.from < run.to) fill(left + line.x + run.x, y, run.offsets.back(), height, *behind);
            const std::size_t from = editor.SelectionStart(), to = editor.SelectionEnd();
            if (look_.focused && from < to && from <= line.to && to > line.from) {
                const Color color = look_.selection ? *look_.selection : look_.appearsActive ? SelectedTextBackground(look_.appearance) : HierarchicalColor(HierarchicalLevel::Quaternary, look_.appearance);
                // A selection that goes on in the next line covers what is left of this one.
                if (to > line.to) {
                    const double x = from <= line.from ? 0.0 : lines.X(line, from);
                    if (lines.Width() > x) fill(left + x, y, lines.Width() - x, height, color);
                } else {
                    for (const auto& [a, b] : lines.Covered(line, from, to)) fill(left + a, y, b - a, height, color);
                }
            }
            for (const TextLines::Run& run : line.runs) {
                if (run.from == run.to) continue;
                AppendRich(run, editor.Text().substr(run.from, run.to - run.from), model_->looks.all[run.span.style], style_, left + line.x + run.x, y + line.ascent, run.offsets.back(), parts);
            }
            if (composed)
                for (const auto& [a, b] : lines.Covered(line, std::max(composed->first, line.from), std::min(composed->second, line.to))) fill(left + a, y + height - 1.0, b - a, 1.0, look_.color);
        }
        if (look_.focused && look_.appearsActive && !editor.HasSelection() && caretOpacity > 0.0) parts.push_back({CaretIn(frame), 1.1, look_.caret.value_or(AccentColor(look_.appearance)), caretOpacity, {}});
    }

private:
    Runtime::TextEditor& Editor() { return model_->editor; }
    TextLines::Place Caret() const { return {model_->editor.Caret(), model_->before}; }

    //@re D AppKit -[NSTextView _linkAtPoint:characterRange:]
    std::string LinkAt(Point point) const {
        const TextLines& lines = model_->lines;
        if (lines.Count() == 0) return {};
        const TextLines::Line line = lines.At(lines.RowAt(point.y));
        if (point.y < line.top || point.y >= line.top + line.height) return {};
        for (const TextLines::Run& run : line.runs)
            if (const double x = point.x - line.x - run.x; x >= 0.0 && x < run.offsets.back()) return model_->looks.all[run.span.style].link;
        return {};
    }

    // As NSTextView's underline: does, by what is first selected, or what is typed next.
    //@re D AppKit -[NSTextView underline:]
    bool Turn(TextTrait trait) {
        TextLooks& looks = model_->looks;
        const bool on = !HasTrait(looks.all[Editor().TypingStyle()], trait, font_), any = Editor().HasSelection();
        Editor().Restyle([&](std::uint32_t style) {
            TextAttributes look = looks.all[style];
            SetTrait(look, trait, on, font_);
            return looks.Of(look);
        });
        return any ? Changed() : Moved();
    }
    //@own: the selection with its looks
    void Copy() {
        const Runtime::TextEditor& editor = Editor();
        if (!editor.HasSelection()) return;
        const std::lock_guard<std::mutex> lock(Copied().mutex);
        Copied().text = Attributed(editor.Selected(), editor.StylesOf(editor.SelectionStart(), editor.SelectionEnd()), model_->looks);
    }
    //@own: the clipboard's text with the looks it was copied with; false for one of another program's
    bool Paste(const std::string& text) {
        const std::lock_guard<std::mutex> lock(Copied().mutex);
        return !text.empty() && Copied().text.String() == text && Editor().Insert(text, StylesOf(Copied().text, model_->looks));
    }

    //@own: the caret so many lines on, at the x the first such move began at
    bool Rows(int by, bool extend) {
        const TextLines& lines = model_->lines;
        if (lines.Count() == 0) return true;
        const std::size_t at = lines.LineOf(Caret()), last = lines.Count() - 1;
        const double across = model_->across.value_or(lines.X(lines.At(at), Editor().Caret()));
        bool before = false;
        if (by < 0 && at == 0) {
            Editor().PlaceCaret(0, extend);
        } else if (by > 0 && at == last) {
            Editor().PlaceCaret(Editor().Text().size(), extend);
        } else {
            const std::ptrdiff_t to = std::clamp<std::ptrdiff_t>(static_cast<std::ptrdiff_t>(at) + by, 0, static_cast<std::ptrdiff_t>(last));
            const TextLines::Line middle = lines.At(static_cast<std::size_t>(to));
            const TextLines::Place place = lines.Nearest({across, middle.top + middle.height * 0.5});
            Editor().PlaceCaret(place.at, extend), before = place.before;
        }
        Moved(before);
        model_->across = across;
        return true;
    }
    //@own: a new caret or selection: the body runs again, the caret comes in sight and its blink starts over
    bool Moved(bool before = false) {
        model_->before = before, model_->across.reset();
        revision_ = ++model_->moves;
        model_->Tell();
        return true;
    }
    //@re D SwiftUI AppKitTextEditorAdaptor.Coordinator.textDidChange(_:)
    bool Changed() {
        model_->Give();
        Moved();
        if (action_) action_(Editor().Text());
        return true;
    }

    TextFieldLook look_;
    RichStyle style_;
    Font font_;
    bool rich_;
    std::shared_ptr<TextEditorModel> model_;
    std::shared_ptr<const Clipboard> clipboard_;
    OpenURLAction open_;
    std::function<void(std::string)> action_;
    Runtime::State<std::uint64_t> revision_;
    Runtime::State<bool> focused_;
    bool enabled_;
    Finder finder_;
};

// The text at a width, as high as its lines and no less than what shows, so that a press under them is its too.
struct EditorText {
    TextEditorView view;
    Size room;
    Finder finder;
    //@re D SwiftUI AppKitTextEditorAdaptor.updateNSView(_:context:)
    Runtime::Element body() const {
        TextEditorModel& kept = **view.model;
        (void)*view.revision;
        TextFieldLook look;
        look.model = *view.model, look.rightToLeft = Runtime::Env<Runtime::LayoutDirectionKey>() == Runtime::LayoutDirection::RightToLeft;
        const Font font = EnvironmentFont(view.options.pointSize);
        look.pointSize = font.pointSize;
        look.focused = *view.focused;
        look.appearance = Runtime::Env<AppearanceKey>();
        look.color = TextFieldTextColor(look.appearance, true);
        look.appearsActive = Runtime::Env<AppearsActiveKey>();
        if (const auto measure = Runtime::Env<LabelMeasureKey>()) kept.lines.Lay(kept.editor.Text(), SpansOf(kept.editor.Text(), kept.editor.Styles(), kept.looks, font), *measure, Runtime::Env<DisplayScaleKey>(), std::max(room.width - 2.0 * TextEditorLinePadding, 0.0));
        look.lineHeight = kept.lines.LineHeight();
        const Size size{room.width, std::max(kept.lines.Height(), room.height)};
        RichStyle style{look.color, LinkColor(look.appearance), true};
        style.measure = Runtime::Env<LabelMeasureKey>();
        auto input = std::make_shared<EditorInput>(view, std::move(look), style, font, *view.model, Runtime::Env<ClipboardKey>(), Runtime::Env<IsEnabledKey>(), finder);
        if (kept.shown != kept.moves) {
            // The caret in sight in the text as it now is, before the scroll view has laid it out.
            kept.shown = kept.moves;
            const Rect caret = input->CaretIn({0.0, 0.0, size.width, size.height});
            kept.scroller->SetGeometry(room, size, kept.scroller->Start());
            kept.scroller->Reveal(caret.y, caret.y + caret.height);
        }
        Runtime::LeafOptions leaf;
        leaf.kind = TextEditorKind;
        leaf.describe = [](const Runtime::DrawItem& item, Runtime::AccessibilityNode& node) {
            DescribeTextInput(item, node);
            node.role = Runtime::AccessibilityRole::TextEditor;
        };
        leaf.sizing = [size](const Runtime::ProposedSize&) { return size; };
        auto menu = EditMenu(view.rich ? EditMenuKind::Rich : EditMenuKind::Text, input, [model = *view.model] { return model->editor.HasSelection(); });
        leaf.input = std::move(input);
        return Runtime::Leaf(std::move(leaf)).ContextMenu(std::move(menu)).Overlay(finder.open ? FindLayer(finder) : Runtime::Spacer().Frame(0.0, 0.0));
    }
};

} // namespace

//@own: see the header; a write of what is there already is none
void TextEditorModel::Tell() {
    if (!select) return;
    AttributedTextSelection now{editor.SelectionStart(), editor.SelectionEnd()};
    if (const auto typed = editor.TypedStyle(); typed && !editor.HasSelection()) now.typing = looks.all[*typed];
    if (now == selection) return;
    selection = now;
    select(std::move(now));
}

//@re D SwiftUI AppKitTextEditorAdaptor.makeNSView(context:)
Runtime::Element TextEditorView::body() {
    TextEditorModel& kept = **model;
    kept.editor.SetMultiline(true);
    bool other = false;
    if (rich) {
        Runtime::StyleSpans styles = StylesOf(*rich, kept.looks);
        other = kept.given != rich->String();
        if (other || kept.givenStyles != styles) kept.given = rich->String(), kept.givenStyles = styles, kept.editor.SetText(kept.given, std::move(styles));
        action = [model = *model, richAction = richAction](const std::string& written) {
            if (richAction) richAction(Attributed(written, model->editor.Styles(), model->looks));
        };
    } else if (kept.given != text) {
        other = true, kept.given = text, kept.editor.SetText(text);
    }
    if (other) kept.before = false;
    kept.select = options.selection ? options.selection->Setter() : std::function<void(AttributedTextSelection)>();
    if (options.selection) {
        const AttributedTextSelection asked = options.selection->Get();
        if (other || asked != kept.selection) {
            kept.selection = asked;
            if (asked.from != kept.editor.SelectionStart() || asked.to != kept.editor.SelectionEnd() || (!asked.typing && kept.editor.TypedStyle())) kept.editor.PlaceCaret(asked.from, false), kept.editor.PlaceCaret(asked.to, true), kept.before = false, ++kept.moves;
            if (asked.typing && asked.from == asked.to) kept.editor.Restyle([&](std::uint32_t) { return kept.looks.Of(*asked.typing); });
        }
    }
    const auto navigator = Runtime::Env<FindNavigatorKey>();
    Finder finder{*model, revision, action, [finding = finding, navigator](bool shown) { navigator ? navigator->Set(shown) : finding.Set(shown); }, replacing, searchFocused, textFocused};
    finder.enabled = !Runtime::Env<FindDisabledKey>(), finder.open = finder.enabled && (navigator ? navigator->Get() : *finding), finder.replaces = Runtime::Env<IsEnabledKey>() && !Runtime::Env<ReplaceDisabledKey>();
    Runtime::Element scroll = Runtime::GeometryReader([view = *this, scroller = kept.scroller, finder](const Runtime::GeometryProxy& proxy) -> Runtime::Element {
        return ScrollContainer{{.model = scroller}, EditorText{view, proxy.GetSize(), finder}};
    });
    if (finder.enabled) scroll = std::move(scroll).Focused(textFocused);
    // As high as its text where nothing is proposed (_overrideLayoutTraits 0x19b931e78), as it was last laid out.
    Runtime::FlexFrameOptions frame;
    frame.idealHeight = std::max(kept.lines.Height(), kept.lines.LineHeight());
    Runtime::Element placed = std::move(scroll).Frame(frame);
    if (options.background) placed = std::move(placed).Background(Shape(ShapeKind::Rectangle, TextBackgroundColor(Runtime::Env<AppearanceKey>())));
    if (!finder.enabled) return placed;
    std::vector<Runtime::Element> rows;
    if (finder.open) rows.push_back(FindBar(finder).Transition(Runtime::Transition::Identity()).Id("Bar")), rows.push_back(Divider().Background(Shape(ShapeKind::Rectangle, Window::WindowBackground(Runtime::Env<AppearanceKey>()))).Transition(Runtime::Transition::Identity()).Id("Edge"));
    rows.push_back(std::move(placed).Id("Text"));
    return Runtime::VStack({Runtime::HorizontalAlignment::Leading, 0.0}, std::move(rows));
}

//@own: see the header
Runtime::Element TextEditor(std::string text, std::function<void(std::string)> action, TextEditorOptions options) { return TextEditorView{std::move(text), std::move(action), std::move(options)}; }
//@own: see the header
Runtime::Element TextEditor(AttributedString text, std::function<void(AttributedString)> action, TextEditorOptions options) {
    TextEditorView view{.text = {}, .action = {}, .options = std::move(options)};
    view.rich = std::move(text), view.richAction = std::move(action);
    return view;
}

} // namespace Glassier::Components
