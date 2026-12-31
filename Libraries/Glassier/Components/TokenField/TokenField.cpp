#include <Glassier/Components/TokenField.h>

#include "Components/TextField/EditMenu.h"
#include <Glassier/Components/ControlArt.h>
#include <Glassier/Components/HierarchicalColors.h>
#include <Glassier/Components/Presentation.h>

#include <algorithm>
#include <utility>

namespace Glassier::Components {

namespace {

// The rounded style's: the gaps before and after a token, the room at each side of its title, how far it starts under the line's top.
//@re D AppKit +[NSTokenAttachmentCell _metricsForTokenStyle:]
constexpr double GapBefore = 4.0, GapAfter = 2.0, TitlePadding = 12.0, TopInset = 1.0;
//@re D CoreUI CUICoreThemeRenderer::DrawTextToken
constexpr double TokenRadius = 4.0;
//@re D CoreUI CUICoreThemeRenderer::DrawTextToken
constexpr float RestingOpacity = 0.3f;

// Its menu's arrow: the picture, and how far it is from the end.
//@re D AppKit sub_18A6C7A9C
constexpr double ArrowWidth = 7.0, ArrowHeight = 4.0, ArrowInset = 4.0;
// A press that moves so far takes the token along.
//@re D AppKit sub_18B195638
constexpr double DragDistance = 3.0;

constexpr std::size_t TokenBytes = 4;

//@own: a line in what is between its tokens and the tokens, in order
template <class Text, class Token>
void ForRuns(const std::string& line, Text text, Token token) {
    std::size_t from = 0;
    for (std::size_t at = 0; at < line.size();) {
        if (!IsToken(line, at)) {
            ++at;
            continue;
        }
        if (at > from) text(from, at);
        token(at);
        at += TokenBytes, from = at;
    }
    if (from < line.size()) text(from, line.size());
}

//@own: without the spaces around it
std::string Trimmed(const std::string& text) {
    const std::size_t from = text.find_first_not_of(" \t"), to = text.find_last_not_of(" \t");
    return from == std::string::npos ? std::string() : text.substr(from, to - from + 1);
}

//@own: the titles of a line's tokens
std::vector<std::string> TokensOf(const TokenFieldModel& model, const std::string& line) {
    std::vector<std::string> tokens;
    ForRuns(line, [](std::size_t, std::size_t) {}, [&](std::size_t at) {
        if (const auto title = model.titles.find(line.substr(at, TokenBytes)); title != model.titles.end()) tokens.push_back(title->second);
    });
    return tokens;
}

//@own: a line in words, a comma between two of its pieces
std::string Written(const TokenFieldModel& model, const std::string& line) {
    std::string words;
    const auto add = [&](const std::string& piece) { words += (words.empty() ? "" : ", ") + piece; };
    ForRuns(line, [&](std::size_t from, std::size_t to) { add(line.substr(from, to - from)); },
            [&](std::size_t at) {
                if (const auto title = model.titles.find(line.substr(at, TokenBytes)); title != model.titles.end()) add(title->second);
            });
    return words;
}

//@own: a new token's character, one no other of the field has had, so that taking back a change finds its title
std::string Made(TokenFieldModel& model, std::string title) {
    const std::size_t number = model.titles.size() % 0xFFFE;
    const std::string code{'\xF3', static_cast<char>(0xB0 + (number >> 12)), static_cast<char>(0x80 + ((number >> 6) & 0x3F)), static_cast<char>(0x80 + (number & 0x3F))};
    model.titles[code] = std::move(title);
    return code;
}

// The clipboard as a field of tokens writes it: in words.
//@own: what is copied has the titles, not their characters
std::shared_ptr<const Clipboard> InWords(const std::shared_ptr<const Clipboard>& clipboard, const std::shared_ptr<TokenFieldModel>& model) {
    if (!clipboard || !clipboard->write) return clipboard;
    return std::make_shared<const Clipboard>(Clipboard{clipboard->read, [clipboard, model](const std::string& line) { return clipboard->write(Written(*model, line)); }});
}

class TokenInput final : public LineInput {
public:
    //@own: a field's input
    TokenInput(const TokenFieldView& view, TextFieldLook look, std::shared_ptr<const Clipboard> clipboard, ControlSize size, std::shared_ptr<const ControlArt> art, bool enabled)
        : LineInput(std::move(look), clipboard, enabled, view.revision, view.focused), model_(*view.model), action_(view.action), submit_(view.options.submit),
          clipboard_(std::move(clipboard)), size_(size), art_(std::move(art)), completions_(view.options.completions), offering_(view.offering), chosen_(view.chosen), reached_(view.reached),
          menu_(view.options.tokenMenu), present_(Runtime::Env<MenuPresenterKey>()), scale_(std::max(1, static_cast<int>(std::ceil(Runtime::Env<DisplayScaleKey>())))) {}

    //@own: the bezel's shape
    FocusShape Focus(Size size) const override {
        const Rect frame{0.0, 0.0, size.width, size.height};
        return {frame, BorderShapeCornerRadius(BorderShape::RoundedRectangle, size_, frame)};
    }

    // A click on a token chooses it, with Shift up to it; two turn it back into its text, chosen to be typed over.
    //@re D AppKit sub_18B195638
    void OnPointer(Runtime::PointerPhase phase, Point point, Size size, int clicks, Runtime::KeyModifiers modifiers) override {
        if (phase == Runtime::PointerPhase::Down) Hide(), model_->single.reset();
        // A press on one of several chosen leaves them for a drag, and the release has it alone.
        if (phase == Runtime::PointerPhase::Up && model_->single) Select(*model_->single, *model_->single + TokenBytes);
        if (phase == Runtime::PointerPhase::Up || phase == Runtime::PointerPhase::Cancel) model_->single.reset();
        if (phase == Runtime::PointerPhase::Down && enabled_ && clicks < 3) {
            if (const auto at = TokenAt(LineX(point, size))) {
                if (OnArrow(*at, LineX(point, size))) return Open(*at, size);
                if (clicks == 2) return Reopen(*at);
                const Runtime::TextEditor& editor = Editor();
                const std::size_t anchor = editor.Caret() == editor.SelectionStart() ? editor.SelectionEnd() : editor.SelectionStart();
                const bool among = editor.SelectionStart() <= *at && *at < editor.SelectionEnd();
                if (!modifiers.shift) among ? (model_->single = *at, void()) : Select(*at, *at + TokenBytes);
                else if (anchor <= *at) Select(anchor, *at + TokenBytes);
                else Select(anchor, *at);
                return;
            }
        }
        LineInput::OnPointer(phase, point, size, clicks, modifiers);
    }

    // A press of the other button: the token under it is chosen, and has its menu in place of the text's.
    //@re D AppKit sub_18B198328
    std::vector<MenuItem> MenuAt(Point point, Size size) {
        const auto at = enabled_ ? TokenAt(LineX(point, size)) : std::nullopt;
        if (!at) return {};
        Select(*at, *at + TokenBytes);
        return ItemsOf(*at);
    }

    // Whether a press there may take the tokens along.
    //@re D AppKit sub_18B195638
    bool Lifts(Point point, Size size) const {
        const double x = LineX(point, size);
        const auto at = enabled_ ? TokenAt(x) : std::nullopt;
        return at && !OnArrow(*at, x);
    }
    //@own: what is chosen, in words
    std::string Chosen() const { return Written(*model_, look_.model->editor.Selected()); }

    // Return makes a token of what is typed, and is the window's or the caller's where nothing is.
    //@re D AppKit sub_18B19A880
    bool OnKey(Runtime::Key key, Runtime::KeyPhase phase, Runtime::KeyModifiers modifiers) override {
        using Runtime::Key;
        if (!enabled_ || phase == Runtime::KeyPhase::Up) return false;
        if (model_->completing && !modifiers.control && !modifiers.option && !modifiers.shift)
            if (const std::optional<bool> taken = CompletionKey(key)) return *taken;
        Hide();
        if (key == Key::Return) {
            if (Finish()) return true;
            return submit_ ? (submit_(), true) : false;
        }
        const bool command = modifiers.control && !modifiers.option;
        if (command && key == Key::V) return clipboard_ && clipboard_->read ? (OnText(clipboard_->read()), true) : true;
        // A token is a word by itself.
        const std::string& line = Editor().Text();
        const std::size_t caret = Editor().Caret();
        const bool back = key == Key::Left || key == Key::Backspace;
        if (command && (back || key == Key::Right || key == Key::Delete) && (back ? caret >= TokenBytes && IsToken(line, caret - TokenBytes) : IsToken(line, caret))) modifiers.control = false;
        return LineInput::OnKey(key, phase, modifiers);
    }

    //@re D AppKit sub_18A68A51C
    bool OnText(const std::string& utf8) override {
        if (!enabled_) return false;
        std::string typed;   // a token's character from elsewhere is none here
        ForRuns(utf8, [&](std::size_t from, std::size_t to) { typed += utf8.substr(from, to - from); }, [](std::size_t) {});
        Hide();
        if (typed.find(',') == std::string::npos) {
            const bool taken = LineInput::OnText(typed);
            if (taken) Complete();
            return taken;
        }
        const Runtime::TextEditor& editor = Editor();
        std::string line = editor.Text();
        line.replace(editor.SelectionStart(), editor.SelectionEnd() - editor.SelectionStart(), typed);
        Put(Tokenized({std::move(line), editor.SelectionStart() + typed.size()}, false, Maker()));
        return true;
    }

    //@own: the focus entering chooses the whole, as a text field's; leaving makes a token of what is typed
    void OnFocus(bool focused) override {
        if (focused) Editor().SelectAll();
        else Hide(), Editor().Compose({}, 0), Finish();
        LineInput::OnFocus(focused);
    }

    //@re D CoreUI CUICoreThemeRenderer::DrawTextToken
    void Append(const Rect& frame, const std::optional<Rect>&, double caretOpacity, std::vector<ControlOverlay>& parts) const override {
        const Runtime::TextEditor& editor = look_.model->editor;
        const std::string& line = editor.Text();
        if (line.empty() || look_.offsets.size() <= line.size()) return AppendTextField(look_, frame, caretOpacity, parts);
        const Rect caret = TextFieldCaret(look_, frame);
        const double left = caret.x + 1.0 - look_.offsets[std::min(editor.Caret(), line.size())];
        const Rect clip{frame.x + look_.leading - 1.0, frame.y, std::max(frame.width - look_.leading - look_.trailing, 0.0) + 2.0, frame.height};
        const auto box = [&](const Rect& at, double radius, const Color& color) {
            ControlOverlay part{at, radius, color, 1.0, {}};
            part.clip = clip;
            parts.push_back(std::move(part));
        };
        const auto words = [&](double x, double width, std::string text, const Color& color) {
            ControlOverlay part;
            part.frame = {x, caret.y, width, caret.height};
            part.text = std::move(text), part.color = color, part.pointSize = look_.pointSize, part.clip = clip;
            parts.push_back(std::move(part));
        };
        const auto place = [&](std::size_t at) { return left + look_.offsets[at]; };
        const bool chosen = editor.HasSelection() && look_.focused;
        ForRuns(line,
                [&](std::size_t from, std::size_t to) {
                    const std::size_t first = std::max(from, editor.SelectionStart()), last = std::min(to, editor.SelectionEnd());
                    if (chosen && first < last)
                        box({place(first), caret.y, place(last) - place(first), caret.height}, 0.0,
                            look_.appearsActive ? SelectedTextBackground(look_.appearance) : HierarchicalColor(HierarchicalLevel::Quaternary, look_.appearance));
                    words(place(from), place(to) - place(from), line.substr(from, to - from), look_.color);
                },
                [&](std::size_t at) {
                    const bool selected = chosen && editor.SelectionStart() <= at && at < editor.SelectionEnd();
                    const double x = place(at) + GapBefore, width = place(at + TokenBytes) - place(at) - GapBefore - GapAfter;
                    box({x, caret.y + TopInset, width, caret.height - TopInset}, TokenRadius, Fill(selected));
                    const auto title = model_->titles.find(line.substr(at, TokenBytes));
                    if (title == model_->titles.end()) return;
                    words(x + TitlePadding, width - 2.0 * TitlePadding, title->second, selected && look_.appearsActive ? Color{1.0f, 1.0f, 1.0f, 1.0f} : look_.color);
                    if (!art_ || ItemsOf(at).empty()) return;
                    ControlOverlay arrow;
                    arrow.frame = {x + width - ArrowWidth - ArrowInset, caret.y + std::round((caret.height - ArrowHeight) * 0.5), ArrowWidth, ArrowHeight};
                    arrow.picture = art_->Template("TokenPopDownArrow", scale_), arrow.pictureKey = "TokenPopDownArrow@" + std::to_string(scale_);
                    const Color color = selected && look_.appearsActive ? Color{1.0f, 1.0f, 1.0f, 1.0f} : look_.color;
                    arrow.multiply = {color.r, color.g, color.b, 1.0f}, arrow.opacity = color.a, arrow.clip = clip;
                    if (arrow.picture) parts.push_back(std::move(arrow));
                });
        if (const auto composed = editor.Composition()) box({place(composed->first), caret.y + caret.height - 1.0, place(composed->second) - place(composed->first), 1.0}, 0.0, look_.color);
        if (look_.focused && look_.appearsActive && !editor.HasSelection() && caretOpacity > 0.0) parts.push_back({caret, 1.1, AccentColor(look_.appearance), caretOpacity, {}});
    }

    // The word a row's, and a token made of it.
    //@re D AppKit -[NSTextViewCompletionController tableAction:]
    void Take(std::size_t row) {
        if (!model_->completing || row >= model_->completing->items->size()) return Hide();
        Write(row);
        Hide();
        Editor().PlaceCaret(Editor().SelectionEnd(), false);
        Finish();
    }

    //@own: the line in words
    std::string Value() const { return Written(*model_, look_.model->editor.Text()); }

private:
    // What is between the tokens at the caret, once a character was typed at its end, and the first of what it may become.
    //@re D AppKit -[NSTokenFieldCell textDidChange:]
    void Complete() {
        const Runtime::TextEditor& editor = Editor();
        if (!completions_ || editor.HasSelection() || editor.Composition()) return;
        const std::string& line = editor.Text();
        std::optional<std::size_t> from;
        ForRuns(line, [&](std::size_t start, std::size_t end) { if (start < editor.Caret() && editor.Caret() == end) from = start; }, [](std::size_t) {});
        if (!from) return;
        while (*from < editor.Caret() && line[*from] == ' ') ++*from;
        const std::string typed = line.substr(*from, editor.Caret() - *from);
        if (typed.empty()) return;
        auto items = std::make_shared<std::vector<SearchSuggestion>>();
        for (std::string& word : completions_(typed)) items->push_back({.completion = std::move(word)});
        if (items->empty()) return;
        model_->completing = TokenFieldModel::Completing{*from, typed, typed.size(), std::move(items)};
        Write(0);
        offering_ = true;
    }

    // The row's word in place of the one that was typed, what it adds to it selected.
    //@re D AppKit -[NSTextView insertCompletion:forPartialWordRange:movement:isFinal:]
    void Write(std::size_t row) {
        TokenFieldModel::Completing& word = *model_->completing;
        const std::string& completion = (*word.items)[row].completion;
        Editor().PlaceCaret(word.from, false), Editor().PlaceCaret(word.from + word.written, true);
        Editor().Insert(completion);
        word.written = completion.size();
        std::size_t kept = 0;
        while (kept < completion.size() && kept < word.typed.size()) kept = Runtime::NextCharacter(completion, kept);
        Editor().PlaceCaret(word.from + kept, false), Editor().PlaceCaret(word.from + completion.size(), true);
        chosen_ = std::optional<std::size_t>(row), reached_ = std::optional<std::string>(std::to_string(row));
        Moved();
    }

    // None for a key that is the field's, once the list is gone.
    //@re D AppKit -[NSTextViewCompletionController displayCompletions:indexOfSelectedItem:forPartialWordRange:originalString:atPoint:forTextView:]
    std::optional<bool> CompletionKey(Runtime::Key key) {
        using Runtime::Key;
        const TokenFieldModel::Completing word = *model_->completing;
        switch (key) {
        case Key::Down:
        case Key::Up: {
            const std::size_t count = word.items->size(), at = chosen_->value_or(key == Key::Down ? count : 0), next = key == Key::Down ? (at + 1 < count ? at + 1 : at == count ? 0 : at) : at > 0 ? at - 1 : 0;
            if (*chosen_ != next) Write(next);
            return true;
        }
        case Key::Return:
        case Key::Tab: return Take(chosen_->value_or(0)), true;
        case Key::Right: return Hide(), Editor().PlaceCaret(word.from + word.written, false), Moved(), true;
        case Key::Left: return Hide(), Editor().PlaceCaret(std::min(word.from + word.typed.size(), Editor().SelectionStart()), false), Moved(), true;
        case Key::Escape:
            Editor().PlaceCaret(word.from, false), Editor().PlaceCaret(word.from + word.written, true);
            Editor().Insert(word.typed);
            return Hide(), Moved(), true;
        default: return std::nullopt;
        }
    }

    //@own: the list gone, the line as it is
    void Hide() {
        if (!model_->completing && !*offering_) return;
        model_->completing.reset();
        if (*offering_) offering_ = false;
        if (chosen_->has_value()) chosen_ = std::optional<std::size_t>();
        if (reached_->has_value()) reached_ = std::optional<std::string>();
    }

    //@re D CoreUI CUICoreThemeRenderer::DrawTextToken
    Color Fill(bool selected) const {
        if (!look_.appearsActive) return HierarchicalColor(selected ? HierarchicalLevel::Tertiary : HierarchicalLevel::Quaternary, look_.appearance);
        Color blue = (art_ ? art_->SystemColor("systemBlueColor", look_.appearance) : std::nullopt).value_or(AccentColor(look_.appearance));
        if (!selected) blue.a *= RestingOpacity;
        return blue;
    }

    //@own: the token whose capsule has an x of the line
    std::optional<std::size_t> TokenAt(double x) const {
        std::optional<std::size_t> found;
        const std::string& line = look_.model->editor.Text();
        if (look_.offsets.size() <= line.size()) return found;
        ForRuns(line, [](std::size_t, std::size_t) {}, [&](std::size_t at) {
            if (x >= look_.offsets[at] + GapBefore && x < look_.offsets[at + TokenBytes] - GapAfter) found = at;
        });
        return found;
    }

    //@own: the items the program gives a token
    std::vector<MenuItem> ItemsOf(std::size_t at) const {
        const auto title = model_->titles.find(look_.model->editor.Text().substr(at, TokenBytes));
        return menu_ && title != model_->titles.end() ? menu_(title->second) : std::vector<MenuItem>();
    }
    // The end of the token, from its title on.
    //@re D AppKit sub_18B195638
    bool OnArrow(std::size_t at, double x) const { return x >= look_.offsets[at + TokenBytes] - GapAfter - TitlePadding && !ItemsOf(at).empty(); }
    //@re D AppKit sub_18B198328
    void Open(std::size_t at, Size size) {
        Select(at, at + TokenBytes);
        if (!present_) return;
        MenuRequest request;
        request.items = ItemsOf(at);
        const Rect caret = TextFieldCaret(look_, {0.0, 0.0, size.width, size.height});
        const double left = caret.x + 1.0 - look_.offsets[std::min(look_.model->editor.Caret(), look_.model->editor.Text().size())];
        request.below = Rect{left + look_.offsets[at] + GapBefore, caret.y, look_.offsets[at + TokenBytes] - look_.offsets[at] - GapBefore - GapAfter, caret.height};
        request.owner = this;
        (*present_)(std::move(request));
    }

    //@re D AppKit sub_18B198098
    void Reopen(std::size_t at) {
        const auto title = model_->titles.find(Editor().Text().substr(at, TokenBytes));
        if (title == model_->titles.end()) return;
        Editor().PlaceCaret(at, false), Editor().PlaceCaret(at + TokenBytes, true);
        if (!Editor().Insert(title->second)) return;
        Editor().PlaceCaret(at, false), Editor().PlaceCaret(at + title->second.size(), true);
        Changed();
    }

    //@own: a token made for this field
    std::function<std::string(std::string)> Maker() const {
        return [model = model_](std::string title) { return Made(*model, std::move(title)); };
    }

    //@own: the whole line in place of the one there, as one change
    void Put(const TokenLine& line) {
        Editor().SelectAll();
        if (line.text.empty()) Editor().Delete(Runtime::TextEditor::Step::Character, true);
        else Editor().Insert(line.text);
        Editor().PlaceCaret(line.caret, false);
        Changed();
    }

    //@own: tokens of all that is typed; false when nothing was
    bool Finish() {
        const std::string& line = Editor().Text();
        TokenLine made = Tokenized({line, Editor().Caret()}, true, Maker());
        if (made.text == line) return false;
        Put(made);
        return true;
    }

    //@own: the caller told where the tokens are others
    bool Changed() override {
        Moved();
        std::vector<std::string> tokens = TokensOf(*model_, Editor().Text());
        if (tokens == model_->tokens) return true;
        model_->tokens = tokens;
        if (action_) action_(std::move(tokens));
        return true;
    }

    std::shared_ptr<TokenFieldModel> model_;
    std::function<void(std::vector<std::string>)> action_;
    std::function<void()> submit_;
    std::shared_ptr<const Clipboard> clipboard_;
    ControlSize size_;
    std::shared_ptr<const ControlArt> art_;
    std::function<std::vector<std::string>(const std::string&)> completions_;
    Runtime::State<bool> offering_;
    Runtime::State<std::optional<std::size_t>> chosen_;
    Runtime::State<std::optional<std::string>> reached_;
    std::function<std::vector<MenuItem>(const std::string&)> menu_;
    std::shared_ptr<const std::function<void(MenuRequest)>> present_;
    int scale_;
};

//@own: a text field to a screen reader, its value in words; where its caret is in them is not told
void DescribeTokens(const Runtime::DrawItem& item, Runtime::AccessibilityNode& node) {
    DescribeTextInput(item, node);
    node.value = std::static_pointer_cast<TokenInput>(item.input)->Value();
    node.selection.reset(), node.selectText = nullptr;
}

//@re D AppKit -[NSTokenAttachmentCell cellSizeForBounds:]
void MeasureTokens(TextFieldLook& look, const TokenFieldModel& model, const LabelMeasure& measure, const std::string& line, double scale) {
    look.offsets.assign(line.size() + 1, 0.0);
    double x = 0.0;
    std::vector<std::string> seams;
    ForRuns(line,
            [&](std::size_t from, std::size_t to) {
                const std::vector<double> offsets = measure.CaretOffsets(line.substr(from, to - from), look.pointSize, scale);
                for (std::size_t at = from; at <= to; ++at) look.offsets[at] = x + offsets[at - from];
                x += offsets.back();
            },
            [&](std::size_t at) {
                for (std::size_t i = 0; i < TokenBytes; ++i) look.offsets[at + i] = x;
                const auto title = model.titles.find(line.substr(at, TokenBytes));
                x += (title != model.titles.end() ? measure.Measure(title->second, look.pointSize, scale, seams).width : 0.0) + GapBefore + GapAfter + 2.0 * TitlePadding;
                look.offsets[at + TokenBytes] = x;
            });
}

} // namespace

//@own: plane 15 in UTF-8
bool IsToken(const std::string& line, std::size_t at) {
    return at + TokenBytes <= line.size() && line[at] == '\xF3' && static_cast<unsigned char>(line[at + 1]) >= 0xB0;
}

//@own: see the header
TokenLine Tokenized(const TokenLine& line, bool all, const std::function<std::string(std::string)>& make) {
    TokenLine made;
    std::size_t copied = 0;   // up to where the line is in `made`
    const auto put = [&](std::size_t to, const std::string& as, bool same) {
        if (line.caret > copied && line.caret <= to) made.caret = made.text.size() + (same ? line.caret - copied : as.size());
        made.text += as, copied = to;
    };
    ForRuns(line.text,
            [&](std::size_t from, std::size_t to) {
                for (std::size_t at = from; at < to;) {
                    const std::size_t comma = std::min(line.text.find(',', at), to);
                    if (comma == to && !all) return put(to, line.text.substr(at, to - at), true);
                    const std::string title = Trimmed(line.text.substr(at, comma - at));
                    at = std::min(comma + 1, to);
                    put(at, title.empty() ? std::string() : make(title), false);
                }
            },
            [&](std::size_t at) { put(at + TokenBytes, line.text.substr(at, TokenBytes), true); });
    return made;
}

//@own: a text field's leaf over a line with tokens
Runtime::Element TokenFieldView::body() {
    TokenFieldModel& kept = **model;
    if (kept.tokens != tokens) {
        std::string line;
        for (const std::string& token : tokens) line += Made(kept, token);
        kept.tokens = tokens, kept.editor.SetText(std::move(line));
    }
    const std::string& line = kept.editor.Text();
    const bool enabled = Runtime::Env<IsEnabledKey>();
    TextFieldLook look;
    look.model = *model, look.rightToLeft = Runtime::Env<Runtime::LayoutDirectionKey>() == Runtime::LayoutDirection::RightToLeft;
    look.pointSize = options.pointSize, look.focused = *focused;
    look.appearance = Runtime::Env<AppearanceKey>(), look.appearsActive = Runtime::Env<AppearsActiveKey>();
    look.color = TextFieldTextColor(look.appearance, enabled);
    look.name = title, look.placeholder = options.prompt.empty() ? title : options.prompt;
    look.placeholderColor = TextFieldPlaceholderColor(look.appearance, *focused);
    look.leading = look.trailing = TextFieldHorizontalPadding;
    std::optional<double> ascent;
    if (const auto measure = Runtime::Env<LabelMeasureKey>()) {
        std::vector<std::string> seams;
        const double scale = Runtime::Env<DisplayScaleKey>();
        look.lineHeight = measure->Measure("x", look.pointSize, scale, seams).height;
        look.placeholderWidth = measure->Measure(look.placeholder, look.pointSize, scale, seams).width;
        MeasureTokens(look, kept, *measure, line, scale);
        if (const auto own = measure->Ascent(look.pointSize, false)) ascent = *own + TextFieldVerticalPadding;
    } else {
        look.offsets.assign(line.size() + 1, 0.0);
    }
    const double ideal = (line.empty() ? look.placeholderWidth : look.offsets.back()) + 2.0 * TextFieldHorizontalPadding;
    Runtime::LeafOptions leaf;
    SetFieldBezel(leaf);
    leaf.sizing = [ideal, height = look.lineHeight + 2.0 * TextFieldVerticalPadding](const Runtime::ProposedSize& proposed) { return Size{proposed.width.value_or(ideal), height}; };
    leaf.explicitAlignment = [ascent](Runtime::AlignmentKey key, Size) { return key == Runtime::AlignmentKey::Vertical(Runtime::VerticalAlignment::FirstTextBaseline) ? ascent : std::nullopt; };
    leaf.describe = DescribeTokens;
    const auto input = std::make_shared<TokenInput>(*this, std::move(look), InWords(Runtime::Env<ClipboardKey>(), *model), Runtime::Env<ControlSizeKey>(), Runtime::Env<ControlArtKey>(), enabled);
    leaf.input = input;
    auto menu = EditMenu(EditMenuKind::Text, leaf.input, [model = *model] { return model->editor.HasSelection(); });
    Runtime::Gesture lift = Runtime::DragGesture(DragDistance);
    lift.lift = [input] { return Runtime::Carrying(input->Chosen()); };
    lift.lifts = [input](Point point, Size size) { return input->Lifts(point, size); };
    Runtime::Element shown = Runtime::Leaf(std::move(leaf)).ContextMenu([menu = std::move(menu), input](Point point, Size size) {
        std::vector<MenuItem> own = input->MenuAt(point, size);
        return own.empty() ? menu() : own;
    }).Gesture(std::move(lift));
    if (!options.completions) return shown;
    Presentation offers(PresentationKind::Suggestions, offering);
    offers.asked = *offering && kept.completing && *focused && enabled && Runtime::Env<AppearsActiveKey>();
    if (offers.asked) offers.content = SuggestionRows(kept.completing->items, chosen, reached, [input](std::size_t row) { input->Take(row); });
    return Presenting(std::move(shown), std::move(offers));
}

//@own: see the header
Runtime::Element TokenField(std::string title, std::vector<std::string> tokens, std::function<void(std::vector<std::string>)> action, TextFieldOptions options) {
    return TokenFieldView{std::move(title), std::move(tokens), std::move(action), std::move(options)};
}

} // namespace Glassier::Components
