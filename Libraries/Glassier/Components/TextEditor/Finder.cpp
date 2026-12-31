#include "Finder.h"

#include "Text/Fold.h"

#include <Glassier/Components/Button.h>
#include <Glassier/Components/Checkbox.h>
#include <Glassier/Components/ControlGroup.h>
#include <Glassier/Components/HierarchicalColors.h>
#include <Glassier/Components/LayerParts.h>
#include <Glassier/Components/PopUpButton.h>
#include <Glassier/Components/Primitives.h>
#include <Glassier/Components/PushButton.h>
#include <Glassier/Components/SearchField.h>
#include <Glassier/Components/Text.h>
#include <Glassier/Runtime/TextEditor.h>
#include <Glassier/Symbol/Name.h>
#include <Glassier/Window/Metrics.h>
#include <GlassierWords/Strings.h>

#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>
#include <string_view>
#include <utility>
#include <vector>

namespace Glassier::Components {

using namespace GlassierWords;

namespace {

// The veil: white 0.1 at 0.25, in over 0.2 s.
constexpr Color kVeil{0.1f, 0.1f, 0.1f, 0.25f};
constexpr double kVeilTime = 0.2;
// The indicator's growth.
constexpr double kPulseTime = 0.3;

//@own: whether a byte is of a word: a letter, a digit or anything past ASCII
bool OfWord(char c) {
    const auto byte = static_cast<unsigned char>(c);
    return byte >= 0x80 || (byte >= '0' && byte <= '9') || (byte >= 'A' && byte <= 'Z') || (byte >= 'a' && byte <= 'z');
}

//@own: whether a match may stand where it does
bool Stands(const std::string& text, std::size_t from, std::size_t to, FindMatching matching) {
    if (matching == FindMatching::Contains) return true;
    if (from > 0 && OfWord(text[from - 1]) && OfWord(text[from])) return false;
    return matching == FindMatching::StartsWith || to >= text.size() || !OfWord(text[to]) || !OfWord(text[to - 1]);
}

// When the layer began to show and its last pulse, by the host's clock.
struct FindMotion {
    std::optional<double> shown, pulsed;
    std::uint64_t pulse = 0;
};

struct FindLayerView {
    Finder finder;
    Runtime::State<std::shared_ptr<FindMotion>> motion = std::make_shared<FindMotion>();
    // The veil is what no match covers, so that a match is as it was, with a light rim; the current one is written again on yellow.
    //@re D AppKit -[_NSFindIndicatorOverlayView drawRect:]
    Runtime::Element body() {
        const FindMatches& matches = finder.Matches();
        if (matches.empty()) return Runtime::Spacer();
        DrawnLeaf layer{[model = finder.model, matches, current = finder.Current(), pulse = finder.model->find->pulses, motion = *motion](const Runtime::DrawItem& item, Point origin, std::optional<double> time, double, std::vector<ControlOverlay>& parts) {
            const TextLines& lines = model->lines;
            const Rect whole{origin.x + item.frame.x, origin.y + item.frame.y, item.frame.width, item.frame.height};
            const std::optional<ContainerBounds> container = ContainerBoundsOf(item, origin);
            if (lines.Count() == 0 || lines.Height() <= 0.0) return false;
            const double top = std::max(whole.y, container ? container->frame.y : whole.y), bottom = std::min(whole.y + whole.height, container ? container->frame.y + container->frame.height : whole.y + whole.height);
            if (bottom <= top) return false;
            if (time && !motion->shown) motion->shown = time;
            if (time && (motion->pulse != pulse || !motion->pulsed)) motion->pulse = pulse, motion->pulsed = time;
            const double veil = time ? std::clamp((*time - *motion->shown) / kVeilTime, 0.0, 1.0) : 1.0;
            const double grown = time ? std::clamp((*time - *motion->pulsed) / kPulseTime, 0.0, 1.0) : 1.0;
            const double value = std::pow(std::sin(grown * std::numbers::pi * 0.5), 2.0);
            const double scale = 1.0 / (1.0 - 0.4 * std::min(value, 1.0 - value));

            const auto fill = [&](double x, double y, double width, double high, const Color& color) {
                if (width > 0.0 && high > 0.0) parts.push_back({{x, y, width, high}, 0.0, color, veil, {}});
            };
            const double left = whole.x + TextEditorLinePadding, right = whole.x + whole.width;
            const std::size_t first = lines.RowAt(top - whole.y), end = lines.RowAt(bottom - whole.y) + 1;
            struct Hole {
                Rect rect;
                std::size_t line, from, to;
                bool current;
            };
            std::vector<Hole> holes;
            auto match = std::ranges::lower_bound(matches, lines.At(first).from, {}, [](const auto& m) { return m.second; });
            for (std::size_t i = first; i < end; ++i) {
                const TextLines::Line line = lines.At(i);
                const double y = whole.y + line.top, height = line.height;
                while (match != matches.end() && match->second <= line.from) ++match;
                std::vector<std::pair<double, double>> covered;
                for (auto at = match; at != matches.end() && at->first < line.to; ++at)
                    for (const auto& [a, b] : lines.Covered(line, std::max(at->first, line.from), std::min(at->second, line.to))) {
                        covered.emplace_back(left + a, left + b);
                        holes.push_back({{left + a, y, b - a, height}, i, std::max(at->first, line.from), std::min(at->second, line.to), current && static_cast<std::size_t>(at - matches.begin()) == *current});
                    }
                std::ranges::sort(covered);
                double x = whole.x;
                for (const auto& [a, b] : covered) fill(x, y, a - x, height, kVeil), x = std::max(x, b);
                fill(x, y, right - x, height, kVeil);
            }
            const double under = whole.y + lines.Height();
            fill(whole.x, std::max(under, top), whole.width, bottom - std::max(under, top), kVeil);
            for (const Hole& hole : holes) {
                const auto ring = [&](double out, double width, const Color& color) {
                    ControlOverlay rim;
                    rim.frame = {hole.rect.x - out, hole.rect.y - out, hole.rect.width + 2.0 * out, hole.rect.height + 2.0 * out};
                    rim.ring = width, rim.color = color, rim.opacity = veil;
                    parts.push_back(std::move(rim));
                };
                // The rim's shadow, black 0.5 of radius 0.5, as a ring of what it leaves on the half point around it (a ring has no shadow); within it is cleared.
                ring(1.5, 0.5, {0.0f, 0.0f, 0.0f, 0.17f}), ring(1.0, 1.0, {1.0f, 1.0f, 1.0f, 1.0f});
            }
            //@re D AppKit sub_18AF3E864
            for (const Hole& hole : holes) {
                if (!hole.current) continue;
                const Rect& r = hole.rect;
                const Rect shown{r.x - r.width * (scale - 1.0) * 0.5, r.y - r.height * (scale - 1.0) * 0.5, r.width * scale, r.height * scale};
                // The shadows of corners of 1, the least the renderer casts; the yellow over them has none.
                parts.push_back({shown, 1.0, {1.0f, 1.0f, 0.0f, 1.0f}, 1.0, {{{0.0f, 0.0f, 0.0f, 0.2f}, 2.5, 0.0, 1.0}, {{0.0f, 0.0f, 0.0f, 0.45f}, 0.5, 0.0, 0.0}}});
                parts.push_back({shown, 0.0, {1.0f, 1.0f, 0.0f, 1.0f}, 1.0, {}});
                const TextLines::Line line = lines.At(hole.line);
                for (const TextLines::Run& run : line.runs) {
                    const std::size_t from = std::max(hole.from, run.from), to = std::min(hole.to, run.to);
                    if (from >= to) continue;
                    const auto covered = lines.Covered(line, from, to);
                    if (covered.empty()) continue;
                    // Grown about the match's middle, whatever part of it this is.
                    const Rect at{left + covered.front().first, whole.y + line.top + line.ascent - run.ascent, covered.back().second - covered.front().first, run.height};
                    const Point middle{r.x + r.width * 0.5, r.y + r.height * 0.5};
                    ControlOverlay text;
                    text.frame = {middle.x + (at.x + at.width * 0.5 - middle.x) * scale - at.width * 0.5, middle.y + (at.y + at.height * 0.5 - middle.y) * scale - at.height * 0.5, at.width, at.height};
                    text.zoom = scale, text.color = TextFieldTextColor(Appearance::Light, true);
                    text.text = model->editor.Text().substr(from, to - from), text.pointSize = run.span.pointSize, text.face = run.span.face;
                    parts.push_back(std::move(text));
                }
            }
            return time && (veil < 1.0 || grown < 1.0);
        }};
        return Drawn(std::move(layer), [](const Runtime::ProposedSize& p) { return Size{p.width.value_or(0.0), p.height.value_or(0.0)}; });
    }
};

struct FindBarView {
    Finder finder;
    Runtime::State<bool> menu = false;

    //@re D AppKit -[NSTextFinderBarView _layoutBarSubviews]
    Runtime::Element body() {
        const std::shared_ptr<FindModel> find = finder.model->find;
        const FindMatches& matches = finder.Matches();
        const bool replacing = finder.replaces && finder.replacing.Get();
        const double magnifier = SearchFieldLeadingPadding + SearchFieldSearchButtonSize(ControlSize::Small).width, cancel = SearchFieldCancelButtonSide(ControlSize::Small);

        EditedSearchFieldView search{"Find"_localized, find->what, [finder = finder, find](std::string text) mutable { find->what = std::move(text), finder.Sought(); }, false};
        search.escapes = true;
        std::vector<Runtime::Element> fields, controls;
        fields.push_back(Runtime::Element(std::move(search)).Focused(finder.searchFocused)
                             .Overlay(Text(find->what.empty() ? std::string() : std::to_string(matches.size()), 11.0, HierarchicalLevel::Secondary).Padding({.trailing = cancel + 2.0}).AllowsHitTesting(false), {Runtime::HorizontalAlignment::Trailing, Runtime::VerticalAlignment::Center})
                             .Overlay(MenuArea([finder = finder, find] { return Choices(finder, find); }, menu).Frame(magnifier, std::nullopt), {Runtime::HorizontalAlignment::Leading, Runtime::VerticalAlignment::Center})
                             .Id("Find"));
        const Runtime::Element done = PushButton("Done"_localized, [finder = finder]() mutable { finder.Close(); });
        std::vector<Runtime::Element> row{ControlGroup({{.symbol = "chevron.left"_symbol, .action = [finder = finder]() mutable { finder.Go(false); }, .enabled = !matches.empty()},
                                                        {.symbol = "chevron.right"_symbol, .action = [finder = finder]() mutable { finder.Go(true); }, .enabled = !matches.empty()}}).Id("Steps")};
        if (!replacing) row.push_back(Runtime::Element(done).Id("Done"));
        if (finder.replaces) row.push_back(Checkbox("Replace"_localized, finder.replacing).Id("Replace"));
        controls.push_back(Runtime::HStack({Runtime::VerticalAlignment::Center, 8.0}, std::move(row)).Id("Find"));
        if (replacing) {
            fields.push_back(TextField("Replace"_localized, find->with, [find, revision = finder.revision, model = finder.model](std::string text) { find->with = std::move(text), revision.Set(++model->moves); }, {.pointSize = 11.0}).Id("Replace"));
            controls.push_back(Runtime::HStack({Runtime::VerticalAlignment::Center, 8.0},
                                               ControlGroup({{.title = "Replace"_localized, .action = [finder = finder]() mutable { finder.Replace(); }, .enabled = !matches.empty()},
                                                             {.title = "All"_localized, .action = [finder = finder]() mutable { finder.ReplaceAll(); }, .enabled = !matches.empty()}}),
                                               done).Id("Replace"));
        }
        return Runtime::HStack({Runtime::VerticalAlignment::Top, 8.0}, Runtime::VStack({Runtime::HorizontalAlignment::Leading, 4.0}, std::move(fields)).Frame(Runtime::FlexFrameOptions{.minWidth = 100.0, .maxWidth = std::numeric_limits<double>::infinity()}),
                               Runtime::VStack({Runtime::HorizontalAlignment::Leading, 4.0}, std::move(controls)))
            .Padding({6.0, 8.0, 6.0, 8.0})
            .ControlSize(ControlSize::Small)
            .Background(Shape(ShapeKind::Rectangle, Window::WindowBackground(Runtime::Env<AppearanceKey>())))
            .OnKeyPress([finder = finder](const Runtime::KeyPress& press) mutable {
                using Runtime::Key;
                if (press.key == Key::Escape) return finder.Close(), true;
                if (press.key == Key::Return || (press.key == Key::G && press.modifiers.control)) return finder.Go(!press.modifiers.shift), true;
                return false;
            });
    }

    //@re D AppKit -[NSFindPatternSearchField _updateSearchMenu]
    static std::vector<MenuItem> Choices(const Finder& finder, const std::shared_ptr<FindModel>& find) {
        const auto choice = [&](std::string title, bool on, std::function<void()> act) {
            return MenuItem{.title = std::move(title), .checked = on, .action = [finder = finder, act = std::move(act)]() mutable { act(), finder.Sought(); }};
        };
        const auto matching = [&](std::string title, FindMatching by) { return choice(std::move(title), find->options.matching == by, [find, by] { find->options.matching = by; }); };
        return {choice("Ignore Case"_localized, find->options.ignoreCase, [find] { find->options.ignoreCase = !find->options.ignoreCase; }),
                choice("Wrap Around"_localized, find->options.wrapsAround, [find] { find->options.wrapsAround = !find->options.wrapsAround; }), MenuItem::Separator(),
                matching("Contains"_localized, FindMatching::Contains), matching("Starts With"_localized, FindMatching::StartsWith), matching("Full Word"_localized, FindMatching::FullWord)};
    }
};

} // namespace

//@own: the two texts compared as they are, or folded with where each of its characters was
FindMatches FindIn(const std::string& text, const std::string& what, const FindOptions& options) {
    FindMatches found;
    if (what.empty()) return found;
    const auto take = [&](std::size_t from, std::size_t to) { return Stands(text, from, to, options.matching) && (found.emplace_back(from, to), true); };
    if (!options.ignoreCase) {
        for (std::size_t at = text.find(what); at != std::string::npos; at = text.find(what, take(at, at + what.size()) ? at + what.size() : at + 1)) {}
        return found;
    }
    const std::u32string sought = Text::FoldedForSearch(what);
    if (sought.empty()) return found;
    std::u32string folded;
    std::vector<std::size_t> starts;
    folded.reserve(text.size()), starts.reserve(text.size() + 1);
    for (std::size_t at = 0; at < text.size();) {
        const std::size_t next = Runtime::NextCharacter(text, at);
        folded += Text::FoldedForSearch(std::string_view(text).substr(at, next - at));
        starts.resize(folded.size(), at);
        at = next;
    }
    starts.push_back(text.size());
    for (std::size_t at = folded.find(sought); at != std::u32string::npos; at = folded.find(sought, take(starts[at], starts[at + sought.size()]) ? at + sought.size() : at + 1)) {}
    return found;
}

//@own: see the header
const FindMatches& FindModel::In(const std::string& text) {
    if (text_ != text || sought_ != what || by_ != options) text_ = text, sought_ = what, by_ = options, matches_ = FindIn(text_, sought_, by_);
    return matches_;
}

//@own: see the header
std::optional<std::size_t> Finder::Current() const {
    const FindMatches& matches = Matches();
    const std::pair selected{model->editor.SelectionStart(), model->editor.SelectionEnd()};
    const auto at = std::ranges::lower_bound(matches, selected);
    return at != matches.end() && *at == selected ? std::optional(static_cast<std::size_t>(at - matches.begin())) : std::nullopt;
}

//@re D AppKit sub_18AF36E4C
void Finder::Open(bool replace) {
    if (replace && replaces) replacing.Set(true);
    textFocused.Set(false), searchFocused.Set(true);
    show(true);
    Moved();
}
//@re D AppKit sub_18AF37594
void Finder::Close() {
    searchFocused.Set(false), textFocused.Set(true);
    show(false);
    Moved();
}

//@own: see the header
void Finder::Sought() {
    const FindMatches& matches = Matches();
    if (matches.empty()) return Moved();
    const auto at = std::ranges::lower_bound(matches, model->editor.SelectionStart(), {}, [](const auto& m) { return m.first; });
    Choose(at == matches.end() ? 0 : static_cast<std::size_t>(at - matches.begin()));
}

//@own: see the header
bool Finder::Go(bool onward) {
    const FindMatches& matches = Matches();
    if (matches.empty()) return false;
    if (onward) {
        const auto next = std::ranges::lower_bound(matches, model->editor.SelectionEnd(), {}, [](const auto& m) { return m.first; });
        if (next == matches.end() && !model->find->options.wrapsAround) return false;
        return Choose(next == matches.end() ? 0 : static_cast<std::size_t>(next - matches.begin())), true;
    }
    const auto past = std::ranges::upper_bound(matches, model->editor.SelectionStart(), {}, [](const auto& m) { return m.second; });
    if (past == matches.begin() && !model->find->options.wrapsAround) return false;
    return Choose(static_cast<std::size_t>((past == matches.begin() ? matches.end() : past) - matches.begin()) - 1), true;
}

//@own: the current match replaced, and the next one chosen
void Finder::Replace() {
    if (Current()) model->editor.Insert(model->find->with) || model->editor.Delete(Runtime::TextEditor::Step::Character, true), Changed();
    Go(true);
}

//@own: every match replaced as one change
void Finder::ReplaceAll() {
    const FindMatches matches = Matches();
    if (matches.empty()) return;
    const std::string& text = model->editor.Text();
    std::string out;
    // What is put in has the style of the first letter it takes the place of.
    Runtime::StyleSpans styles;
    const auto keep = [&](std::size_t from, std::size_t to) {
        for (const Runtime::StyleSpan& span : model->editor.StylesOf(from, to)) styles.push_back({out.size() + span.end, span.style});
        out.append(text, from, to - from);
    };
    std::size_t at = 0;
    for (const auto& [from, to] : matches) {
        keep(at, from), at = to;
        out += model->find->with;
        if (!model->find->with.empty()) styles.push_back({out.size(), model->editor.StylesOf(from, from + 1).front().style});
    }
    keep(at, text.size());
    std::vector<Runtime::StyleSpan> joined;
    for (const Runtime::StyleSpan& span : styles) {
        if (!joined.empty() && joined.back().style == span.style) joined.back().end = span.end;
        else joined.push_back(span);
    }
    model->editor.SelectAll();
    model->editor.Insert(out, joined) || model->editor.Delete(Runtime::TextEditor::Step::Character, true);
    Changed();
}

//@re D SwiftUI AppKitTextEditorAdaptor.Coordinator.textDidChange(_:)
void Finder::Changed() {
    model->Give();
    Moved();
    if (action) action(model->editor.Text());
}

//@own: a match selected and brought in sight
void Finder::Choose(std::size_t match) {
    const auto [from, to] = Matches()[match];
    model->editor.PlaceCaret(from, false), model->editor.PlaceCaret(to, true);
    ++model->find->pulses;
    Moved();
}
//@own: the editor described again, its caret in sight
void Finder::Moved() {
    model->before = false, model->across.reset();
    revision.Set(++model->moves);
    model->Tell();
}

//@own: see the header
Runtime::Element FindBar(Finder finder) { return FindBarView{std::move(finder)}; }
//@own: see the header
Runtime::Element FindLayer(const Finder& finder) { return FindLayerView{finder}; }

} // namespace Glassier::Components

namespace Glassier::Runtime {

//@re D SwiftUI View.findNavigator(isPresented:)
Element Element::FindNavigator(Binding<bool> shown) && { return std::move(*this).Environment<Components::FindNavigatorKey>(std::make_shared<const Binding<bool>>(std::move(shown))); }
//@re D SwiftUI View.findDisabled(_:)
Element Element::FindDisabled(bool disabled) && { return std::move(*this).Environment<Components::FindDisabledKey>(disabled); }
//@re D SwiftUI View.replaceDisabled(_:)
Element Element::ReplaceDisabled(bool disabled) && { return std::move(*this).Environment<Components::ReplaceDisabledKey>(disabled); }

} // namespace Glassier::Runtime
