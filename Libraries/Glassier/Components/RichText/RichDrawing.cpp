#include "RichDrawing.h"

#include "../Control/TextRules.h"
#include "../Control/TextSelecting.h"

#include <Glassier/Components/ControlArt.h>
#include <Glassier/Components/LayerParts.h>
#include <Glassier/Components/Primitives.h>
#include <Glassier/Components/Text.h>
#include <Glassier/Components/WindowActions.h>

#include <algorithm>
#include <cmath>
#include <limits>
#include <memory>
#include <utility>

namespace Glassier::Components {

//@own: a look's number, a new one for one not seen before
std::uint32_t TextLooks::Of(const TextAttributes& look) {
    const auto at = std::ranges::find(all, look);
    if (at == all.end()) return all.push_back(look), static_cast<std::uint32_t>(all.size() - 1);
    return static_cast<std::uint32_t>(at - all.begin());
}

//@own: see the header
Runtime::StyleSpans StylesOf(const AttributedString& text, TextLooks& looks) {
    Runtime::StyleSpans styles;
    for (const AttributedString::Run& run : text.Runs()) styles.push_back({run.to, looks.Of(run.attributes)});
    return styles;
}

//@own: see the header
AttributedString Attributed(const std::string& text, const Runtime::StyleSpans& styles, const TextLooks& looks) {
    AttributedString out;
    std::size_t from = 0;
    for (const Runtime::StyleSpan& span : styles) out += AttributedString(text.substr(from, span.end - from), looks.all[span.style]), from = span.end;
    return out;
}

//@own: see the header
std::vector<TextLines::Span> SpansOf(const std::string& text, const Runtime::StyleSpans& styles, const TextLooks& looks, const Font& font) {
    std::vector<TextLines::Span> spans;
    const auto add = [&](std::size_t end, std::uint32_t style) {
        const Font of = looks.all[style].font.value_or(font);
        spans.push_back({end, of.pointSize, of.face, style});
        spans.back().face.kerning = font.face.kerning;
    };
    for (const Runtime::StyleSpan& span : styles) add(span.end, span.style);
    if (spans.empty()) add(std::max<std::size_t>(text.size(), 1), 0);
    return spans;
}

//@re D SwiftUICore EnvironmentValues.effectiveLinkColor.getter
Color LinkColor(Appearance appearance) {
    const auto art = Runtime::Env<ControlArtKey>();
    return Runtime::Env<Runtime::TintKey>().value_or(art ? art->SystemColor("linkColor", appearance).value_or(AccentColor(appearance)) : AccentColor(appearance));
}

//@own: the text and its lines
void AppendRich(const TextLines::Run& run, std::string written, const TextAttributes& look, const RichStyle& style, double x, double baseline, double width, std::vector<ControlOverlay>& parts) {
    const bool link = !look.link.empty();
    const auto faded = [&](Color color) { return color.a *= style.opacity, color; };
    ControlOverlay text;
    text.frame = {x, baseline - run.ascent, width, run.height};
    text.text = std::move(written), text.pointSize = run.span.pointSize, text.face = run.span.face;
    text.color = faded(link ? style.link : look.foregroundColor.value_or(style.color));
    const std::size_t at = parts.size();
    parts.push_back(std::move(text));
    if (!style.measure) return;
    if (look.underline || style.underline.shown || (link && style.linkUnderlined)) {
        const ControlOverlay of = parts[at];
        AppendTextRule(*style.measure, of, baseline, false, style.underline.shown && style.underline.color ? faded(*style.underline.color) : of.color, parts);
    }
    if (look.strikethrough || style.strikethrough.shown) {
        const ControlOverlay of = parts[at];
        AppendTextRule(*style.measure, of, baseline, true, style.strikethrough.shown && style.strikethrough.color ? faded(*style.strikethrough.color) : of.color, parts);
    }
}

namespace {

// A width no line is broken at.
constexpr double kUnbroken = 1e6;

struct RichDrawing {
    std::string text;
    Runtime::StyleSpans styles;
    TextLooks looks;
    std::vector<TextLines::Span> spans;
    RichStyle style;
    std::shared_ptr<const LabelMeasure> measure;
    double scale = 1.0, spacing = 0.0;
    std::optional<int> limit;
    TextAlignment alignment = TextAlignment::Leading;
    bool mirrored = false;           // a point's x is from the right
    std::optional<TextMark> marked = {};

    // A line as it is shown: its bytes from `offset` on, up to `to`, and an ellipsis after them where there is more of the text.
    struct Shown {
        TextLines::Line line;
        std::size_t offset = 0, to = 0;
        double top = 0.0, width = 0.0, textWidth = 0.0, ellipsis = 0.0;
    };
    struct Laid {
        double width = 0.0, height = 0.0;   // proposed
        Size size;
        std::vector<Shown> lines;
    };
    mutable std::vector<std::shared_ptr<const Laid>> kept;

    //@own: a line's text without the spaces that hang over its end
    double Extent(const TextLines& lines, const TextLines::Line& line, std::size_t offset) const {
        std::size_t to = line.to;
        while (!line.ends && to > line.from && text[offset + to - 1] == ' ') --to;
        double right = 0.0;
        for (const auto& [a, b] : lines.Covered(line, line.from, to)) right = std::max(right, b - line.x);
        return right;
    }

    // The last line there is room for, filled with what comes after it in its paragraph and cut at a character for the ellipsis.
    //@own: see Shown
    Shown Cut(const TextLines::Line& last, double width) const {
        const std::size_t end = std::min(text.find('\n', last.from), text.size());
        std::vector<TextLines::Span> rest;
        for (const TextLines::Span& span : spans)
            if (span.end > last.from) rest.push_back(span), rest.back().end = std::max<std::size_t>(std::min(span.end, end) - last.from, 1);
        TextLines tail;
        tail.Lay(text.substr(last.from, end - last.from), rest, *measure, scale, kUnbroken);
        Shown shown{tail.At(0), last.from};
        const std::string part = text.substr(last.from, end - last.from);
        for (shown.to = part.size();; shown.to = Runtime::PreviousCharacter(part, shown.to)) {
            const TextLines::Span& of = RunAt(shown.line, shown.to).span;
            shown.ellipsis = measure->MeasureIn("\u2026", of.pointSize, of.face, scale).width;
            shown.textWidth = tail.X(shown.line, shown.to) - shown.line.x;
            shown.width = shown.textWidth + shown.ellipsis;
            if (shown.to == 0 || (shown.width <= width + 1e-6 && part[shown.to - 1] != ' ')) return shown;
        }
    }
    //@own: the run a byte ends or is in
    static const TextLines::Run& RunAt(const TextLines::Line& line, std::size_t at) {
        const auto run = std::ranges::find_if(line.runs, [&](const TextLines::Run& r) { return at <= r.to; });
        return run == line.runs.end() ? line.runs.back() : *run;
    }

    //@own: the lines for a width and a height, infinite where nothing is proposed, one at the least
    const Laid& In(double width, double height) const {
        for (const auto& laid : kept)
            if (laid->width == width && laid->height == height) return *laid;
        auto made = std::make_shared<Laid>(Laid{width, height, {}, {}});
        if (measure) {
            TextLines lines;
            lines.Lay(text, spans, *measure, scale, std::min(width, kUnbroken));
            const std::size_t most = limit ? static_cast<std::size_t>(std::max(*limit, 1)) : lines.Count();
            double bottom = 0.0;
            for (std::size_t i = 0; i < std::min(lines.Count(), most); ++i) {
                const TextLines::Line line = lines.At(i);
                const double top = line.top + spacing * static_cast<double>(i);
                if (i > 0 && top + line.height > height + 1e-6) break;
                const double extent = Extent(lines, line, 0);
                made->lines.push_back({line, 0, line.to, top, extent, extent, 0.0});
                bottom = top + line.height;
            }
            if (made->lines.size() < lines.Count()) {
                Shown cut = Cut(made->lines.back().line, std::min(width, kUnbroken));
                cut.top = made->lines.back().top, bottom = cut.top + cut.line.height;
                made->lines.back() = std::move(cut);
            }
            double widest = 0.0;
            for (const Shown& shown : made->lines) widest = std::max(widest, shown.width);
            made->size = {std::min(std::ceil(widest * scale - 1e-6) / scale, std::max(width, 0.0)), bottom};
        }
        if (kept.size() >= 8) kept.erase(kept.begin());
        kept.push_back(std::move(made));
        return *kept.back();
    }
    //@own: the lines of a size the leaf was given: those laid out at it, else broken for it
    const Laid& Of(const Size& size) const {
        for (const auto& laid : kept)
            if (laid->size.width == size.width && laid->size.height == size.height) return *laid;
        return In(size.width, size.height);
    }
    //@own: where a line begins in the leaf
    double Left(const Shown& shown, double width) const {
        return alignment == TextAlignment::Leading ? 0.0 : (width - shown.width) * (alignment == TextAlignment::Center ? 0.5 : 1.0);
    }

    //@own: what is behind the letters, then the letters
    bool Draw(const Runtime::DrawItem& item, Point origin, std::vector<ControlOverlay>& parts) const {
        const Laid& laid = Of(item.settled);
        for (const Shown& shown : laid.lines) {
            const double left = origin.x + item.frame.x + Left(shown, item.settled.width), top = origin.y + item.frame.y + shown.top;
            for (const bool behind : {true, false}) {
                if (!behind && marked) Mark(shown, left, top, parts);
                for (const TextLines::Run& run : shown.line.runs) {
                    const std::size_t to = std::min(run.to, shown.to);
                    if (to <= run.from) continue;
                    const TextAttributes& look = looks.all[run.span.style];
                    const double wide = run.offsets[std::min(to - run.from, run.offsets.size() - 1)];
                    if (!behind) {
                        AppendRich(run, text.substr(shown.offset + run.from, to - run.from), look, style, left + run.x, top + shown.line.ascent, wide, parts);
                    } else if (look.backgroundColor) {
                        Color color = *look.backgroundColor;
                        color.a *= style.opacity;
                        parts.push_back({{left + run.x, top, wide, shown.line.height}, 0.0, color, 1.0, {}});
                    }
                }
            }
            if (shown.ellipsis > 0.0) {
                const TextLines::Run& run = RunAt(shown.line, shown.to);
                AppendRich(run, "\u2026", looks.all[run.span.style], style, left + shown.textWidth, top + shown.line.ascent, shown.ellipsis, parts);
            }
        }
        return false;
    }

    // A line that is cut is marked to its end where the mark goes on past it.
    //@own: a rectangle for each stretch of a line
    void Mark(const Shown& shown, double left, double top, std::vector<ControlOverlay>& parts) const {
        const std::size_t begins = shown.offset + shown.line.from, ends = shown.offset + shown.to;
        const auto fill = [&](double from, double to) {
            if (to > from) parts.push_back({{left + from, top, to - from, shown.line.height}, 0.0, marked->color, 1.0, {}});
        };
        if (marked->from < ends && marked->to > begins)
            for (const auto& [a, b] : TextLines::Covered(shown.line, std::max(marked->from, begins) - shown.offset, std::min(marked->to, ends) - shown.offset)) fill(a - shown.line.x, std::min(b - shown.line.x, shown.textWidth));
        if (shown.ellipsis > 0.0 && marked->to > ends) fill(shown.textWidth, shown.width);
    }

    //@own: the byte whose character's edge is nearest a point of the leaf
    std::size_t ByteAt(Point point, Size size) const {
        const std::vector<Shown>& lines = Of(size).lines;
        if (lines.empty()) return 0;
        const Shown* at = &lines.front();
        for (const Shown& shown : lines)
            if (shown.top <= point.y) at = &shown;
        const double x = (mirrored ? size.width - point.x : point.x) - Left(*at, size.width);
        return at->offset + std::min(TextLines::NearestIn(at->line, x + at->line.x), at->to);
    }

    //@own: the address under a point of the leaf, none where there is no link
    std::string LinkAt(Point point, Size size) const {
        for (const Shown& shown : Of(size).lines) {
            if (point.y < shown.top || point.y >= shown.top + shown.line.height) continue;
            const double x = (mirrored ? size.width - point.x : point.x) - Left(shown, size.width);
            for (const TextLines::Run& run : shown.line.runs)
                if (x >= run.x && x < run.x + run.offsets.back() && x < shown.width) return looks.all[run.span.style].link;
        }
        return {};
    }
};

// The links of a text: a press let go of on the one it began on opens it. The rest of the text takes no press.
class LinkInput final : public Runtime::InputHandler {
public:
    explicit LinkInput(std::shared_ptr<const RichDrawing> drawing) : drawing_(std::move(drawing)), open_(Runtime::Env<OpenURLKey>()) {}
    //@own: only its links are pressed
    bool Contains(Point point, Size size) const override { return !drawing_->LinkAt(point, size).empty(); }
    //@own: see the class
    void OnPointer(Runtime::PointerPhase phase, Point point, Size size, int, Runtime::KeyModifiers) override {
        using Phase = Runtime::PointerPhase;
        if (phase == Phase::Down) pressed_ = drawing_->LinkAt(point, size);
        if (phase == Phase::Cancel) pressed_.clear();
        if (phase != Phase::Up || pressed_.empty()) return;
        const std::string address = std::exchange(pressed_, {});
        if (drawing_->LinkAt(point, size) == address) open_(address);
    }

private:
    std::shared_ptr<const RichDrawing> drawing_;
    OpenURLAction open_;
    std::string pressed_;
};

struct RichTextView {
    AttributedString text;
    Runtime::Element body() const;
    //@own: a text whose parts are laid out each in its font
    std::pair<Runtime::LeafOptions, std::shared_ptr<RichDrawing>> Leaf() const {
        auto drawing = std::make_shared<RichDrawing>();
        const Font font = EnvironmentFont();
        AttributedString shown = text;
        if (const std::optional<TextCase> cased = Runtime::Env<TextCaseKey>()) {
            shown = {};
            for (const AttributedString::Run& run : text.Runs()) shown += AttributedString(CaseConverted(text.String().substr(run.from, run.to - run.from), *cased), run.attributes);
        }
        drawing->text = shown.String(), drawing->styles = StylesOf(shown, drawing->looks), drawing->spans = SpansOf(drawing->text, drawing->styles, drawing->looks, font);
        const Appearance appearance = Runtime::Env<AppearanceKey>();
        drawing->style = {LevelColor(HierarchicalLevel::Primary), LinkColor(appearance), false, Runtime::Env<UnderlineKey>(), Runtime::Env<StrikethroughKey>(), Runtime::Env<IsEnabledKey>() ? 1.0f : 0.5f, Runtime::Env<LabelMeasureKey>()};
        drawing->measure = drawing->style.measure, drawing->scale = Runtime::Env<DisplayScaleKey>(), drawing->spacing = Runtime::Env<LineSpacingKey>();
        drawing->limit = Runtime::Env<LineLimitKey>(), drawing->alignment = Runtime::Env<TextAlignmentKey>();
        drawing->mirrored = Runtime::Env<Runtime::LayoutDirectionKey>() == Runtime::LayoutDirection::RightToLeft;

        Runtime::LeafOptions leaf;
        leaf.kind = DrawnKind;
        leaf.sizing = [drawing](const Runtime::ProposedSize& proposal) {
            constexpr double kAny = std::numeric_limits<double>::infinity();
            return drawing->In(proposal.width.value_or(kAny), proposal.height.value_or(kAny)).size;
        };
        leaf.explicitAlignment = [drawing](Runtime::AlignmentKey key, Size given) -> std::optional<double> {
            const auto& lines = drawing->Of(given).lines;
            if (lines.empty()) return std::nullopt;
            if (key == Runtime::AlignmentKey::Vertical(Runtime::VerticalAlignment::FirstTextLineCenter)) return lines.front().line.height * 0.5;
            if (key == Runtime::AlignmentKey::Vertical(Runtime::VerticalAlignment::FirstTextBaseline)) return lines.front().line.ascent;
            if (key == Runtime::AlignmentKey::Vertical(Runtime::VerticalAlignment::LastTextBaseline)) return lines.back().top + lines.back().line.ascent;
            return std::nullopt;
        };
        leaf.payload = std::make_shared<const DrawnLeaf>(DrawnLeaf{[drawing](const Runtime::DrawItem& item, Point origin, std::optional<double>, double, std::vector<ControlOverlay>& parts) { return drawing->Draw(item, origin, parts); }});
        return {std::move(leaf), std::move(drawing)};
    }
};

// The same under textSelection(.enabled).
struct SelectableRichTextView {
    RichTextView text;
    TextSelecting selecting = {};
    //@own: the text's leaf with its selection, its input and its menu
    Runtime::Element body() {
        auto [leaf, drawing] = text.Leaf();
        drawing->marked = selecting.Mark(drawing->text);
        return selecting.Shown(std::move(leaf), {[drawing](Point point, Size size) { return drawing->ByteAt(point, size); }, [drawing](Point point, Size size) { return drawing->LinkAt(point, size); }});
    }
};

//@own: the text alone, or with what selects it
Runtime::Element RichTextView::body() const {
    const auto told = [&](Runtime::Element shown) { return std::move(shown).AccessibilityLabel(text.String()).AccessibilityAddTraits(Runtime::AccessibilityTraits::IsStaticText); };
    if (Runtime::Env<TextSelectionKey>() && !text.String().empty()) return told(SelectableRichTextView{*this});
    auto [leaf, drawing] = Leaf();
    if (std::ranges::any_of(text.Runs(), [](const AttributedString::Run& run) { return !run.attributes.link.empty(); })) leaf.input = std::make_shared<LinkInput>(drawing);
    return told(Runtime::Leaf(std::move(leaf)));
}

} // namespace

//@own: see the header
Runtime::Element Text(AttributedString text) { return RichTextView{std::move(text)}; }

} // namespace Glassier::Components
