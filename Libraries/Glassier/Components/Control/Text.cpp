#include <Glassier/Components/Text.h>

#include <Glassier/Components/Button.h>
#include <Glassier/Components/Primitives.h>
#include <Glassier/Components/TextField.h>
#include <Glassier/Runtime/TextEditor.h>
#include <Glassier/Text/Crossings.h>

#include "../Primitives/TextBlockDrawing.h"
#include "TextRules.h"
#include "TextSelecting.h"

#include <algorithm>
#include <cmath>
#include <memory>
#include <utility>

namespace Glassier::Components {

namespace {

//@own: the text itself
void Describe(const Runtime::DrawItem& item, Runtime::AccessibilityNode& node) {
    const std::string& text = static_cast<const TextDrawing*>(item.payload.get())->text;
    if (!text.empty()) node.role = Runtime::AccessibilityRole::StaticText, node.label = text;
}

// Whether the lines are the whole text in one, at its own size.
//@own: one line that nothing was cut from
bool InOneLine(const TextDrawing& drawing, const TextBlockDrawing::Laid& laid) { return laid.lines.size() == 1 && laid.lines.front() == drawing.text && laid.pointSize == drawing.pointSize; }

// The lines for a proposal; null where the text is in one line.
//@own: only a text that does not fit is broken
const TextBlockDrawing::Laid* LinesFor(const TextDrawing& drawing, const Runtime::ProposedSize& proposal) {
    if (drawing.lines == nullptr || drawing.text.empty()) return nullptr;
    const bool fits = proposal.width.value_or(drawing.whole.width) >= drawing.whole.width && !drawing.text.contains('\n');
    if (fits && !(drawing.lines->least < 1.0)) return nullptr;
    const TextBlockDrawing::Laid& laid = drawing.lines->For(proposal);
    return InOneLine(drawing, laid) ? nullptr : &laid;
}

// The lines of the size the text was given; null where it is in one line.
//@own: the whole line's size is told first
const TextBlockDrawing::Laid* LinesOf(const TextDrawing& drawing, const Size& size) {
    if (drawing.lines == nullptr || (size.width == drawing.whole.width && size.height == drawing.whole.height)) return nullptr;
    const TextBlockDrawing::Laid& laid = drawing.lines->Of(size);
    return InOneLine(drawing, laid) ? nullptr : &laid;
}

//@own: a text in one line as the lines of a block
TextBlockDrawing::Laid OneLine(const TextDrawing& drawing) { return {drawing.whole, {drawing.text}, drawing.pointSize, drawing.whole.height, drawing.whole.height}; }

// A text under textSelection(.enabled).
struct SelectableTextView {
    TextView text;
    TextSelecting selecting = {};
    //@own: the text's leaf with its selection, its input and its menu
    Runtime::Element body() {
        const std::optional<TextMark> mark = selecting.Mark(text.text);
        Runtime::LeafOptions leaf = text.Leaf();
        auto drawing = std::make_shared<TextDrawing>(*std::static_pointer_cast<const TextDrawing>(leaf.payload));
        if (mark) drawing->marked = mark;
        leaf.payload = drawing;
        SelectedText selected;
        if (drawing->lines)
            selected.at = [drawing, mirrored = Runtime::Env<Runtime::LayoutDirectionKey>() == Runtime::LayoutDirection::RightToLeft](Point point, Size size) {
                const TextBlockDrawing::Laid* const laid = LinesOf(*drawing, size);
                return drawing->lines->ByteAt(laid ? *laid : OneLine(*drawing), size.width, point, mirrored);
            };
        return selecting.Shown(std::move(leaf), std::move(selected));
    }
};

} // namespace

//@own: the text alone, or with what selects it
Runtime::Element TextView::body() const {
    if (Runtime::Env<TextSelectionKey>() && !text.empty()) return SelectableTextView{*this};
    return Runtime::Leaf(Leaf());
}

//@own: a text measured by the environment's measure, in the appearance's label colour
Runtime::LeafOptions TextView::Leaf() const {
    const std::shared_ptr<const LabelMeasure> measure = Runtime::Env<LabelMeasureKey>();
    const double scale = Runtime::Env<DisplayScaleKey>();
    Components::Font font = EnvironmentFont(pointSize);
    if (weight) font.face.weight = *weight;
    const std::optional<TextCase> cased = Runtime::Env<TextCaseKey>();
    const auto shown = [&](const std::string& written) { return cased ? CaseConverted(written, *cased) : written; };
    std::string text = shown(this->text);
    if (cased && !runs.empty()) {
        text.clear();
        for (const TextRun& run : runs) text += shown(run.text);
    }
    const Size size = measure ? measure->MeasureIn(text, font.pointSize, font.face, scale) : Size{};
    auto drawing = std::make_shared<TextDrawing>(TextDrawing{text, font.pointSize, LevelColor(level), font.face, size, nullptr});
    drawing->underline = Runtime::Env<UnderlineKey>(), drawing->strikethrough = Runtime::Env<StrikethroughKey>();
    std::size_t end = 0;
    for (const TextRun& run : runs) drawing->runs.push_back({end += shown(run.text).size(), run.color ? *run.color : LevelColor(run.level)});
    if (!Runtime::Env<IsEnabledKey>()) {
        drawing->color.a *= 0.5f;
        for (TextRule* const rule : {&drawing->underline, &drawing->strikethrough})
            if (rule->color) rule->color->a *= 0.5f;
        for (TextRunColor& run : drawing->runs) run.color.a *= 0.5f;
    }
    if (measure) {
        auto lines = std::make_shared<TextBlockDrawing>();
        lines->look.text = text, lines->look.pointSize = font.pointSize, lines->look.color = drawing->color;
        lines->look.face = font.face, lines->style.spacing = Runtime::Env<LineSpacingKey>();
        if (const std::optional<int> limit = Runtime::Env<LineLimitKey>()) lines->style.limit = static_cast<std::size_t>(std::max(*limit, 1));
        lines->measure = measure, lines->scale = scale, lines->least = Runtime::Env<MinimumScaleFactorKey>();
        lines->runs = drawing->runs;
        lines->bounded = true, lines->alignment = Runtime::Env<TextAlignmentKey>();
        drawing->lines = std::move(lines);
    }
    Runtime::LeafOptions leaf;
    leaf.kind = TextKind;
    leaf.sizing = [drawing](const Runtime::ProposedSize& proposal) {
        const TextBlockDrawing::Laid* const laid = LinesFor(*drawing, proposal);
        return laid ? laid->size : drawing->whole;
    };
    // The text baselines: the ascent of the first line's cell and of the last one's, where the drawing puts them. The firstTextLineCenter is taken as the middle of the first line's cell (its own reading is open).
    if (measure) {
        const std::optional<double> ascent = measure->AscentIn(font.pointSize, font.face);
        if (ascent)
            leaf.explicitAlignment = [drawing, ascent = *ascent](Runtime::AlignmentKey key, Size given) -> std::optional<double> {
                if (key == Runtime::AlignmentKey::Vertical(Runtime::VerticalAlignment::FirstTextLineCenter)) {
                    const TextBlockDrawing::Laid* const laid = LinesOf(*drawing, given);
                    return (laid ? laid->lineHeight : drawing->whole.height) * 0.5;
                }
                const bool last = key == Runtime::AlignmentKey::Vertical(Runtime::VerticalAlignment::LastTextBaseline);
                if (!last && key != Runtime::AlignmentKey::Vertical(Runtime::VerticalAlignment::FirstTextBaseline)) return std::nullopt;
                const TextBlockDrawing::Laid* const laid = LinesOf(*drawing, given);
                if (!laid) return ascent;
                return drawing->lines->measure->AscentIn(laid->pointSize, drawing->face).value_or(ascent) + (last ? laid->size.height - laid->lineHeight : 0.0);
            };
    }
    leaf.cuts = [drawing](Size given) {
        const TextBlockDrawing::Laid* const laid = LinesOf(*drawing, given);
        return laid && drawing->lines->Cut(*laid);
    };
    leaf.payload = std::move(drawing);
    leaf.describe = Describe;
    return leaf;
}

//@own: a line of text as a Runtime element
Runtime::Element Text(std::string text, std::optional<double> pointSize, HierarchicalLevel level) {
    return TextView{std::move(text), pointSize, level};
}

//@own: the runs' texts as one
Runtime::Element Text(std::vector<TextRun> runs, std::optional<double> pointSize) {
    TextView view;
    for (const TextRun& run : runs) view.text += run.text;
    view.pointSize = pointSize, view.runs = std::move(runs);
    return view;
}

//@own: a line of semibold text as a Runtime element
Runtime::Element SemiboldText(std::string text, std::optional<double> pointSize, HierarchicalLevel level) {
    return TextView{std::move(text), pointSize, level, FontWeight::Semibold};
}

//@own: a line of bold text as a Runtime element
Runtime::Element BoldText(std::string text, std::optional<double> pointSize, HierarchicalLevel level) {
    return TextView{std::move(text), pointSize, level, FontWeight::Bold};
}

//@own: a line of medium text as a Runtime element
Runtime::Element MediumText(std::string text, std::optional<double> pointSize, HierarchicalLevel level) {
    return TextView{std::move(text), pointSize, level, FontWeight::Medium};
}

//@own: see the header
ControlOverlay TextPart(const Runtime::DrawItem& item, Point origin) {
    const auto& drawing = *static_cast<const TextDrawing*>(item.payload.get());
    ControlOverlay part;
    part.frame = {origin.x + item.frame.x, origin.y + item.frame.y, item.frame.width, item.frame.height};
    part.color = drawing.color, part.text = drawing.text, part.pointSize = drawing.pointSize, part.face = drawing.face;
    part.opacity = Runtime::ShownOpacity(item);
    if (item.clip) part.clip = Rect{origin.x + item.clip->frame.x, origin.y + item.clip->frame.y, item.clip->frame.width, item.clip->frame.height}, part.clipRadius = item.clip->cornerRadius;
    return part;
}

// Stroked about its place, as wide as the text to a whole point.
//@re D CoreText TDecorator::DrawDecoration
void AppendTextRule(const LabelMeasure& measure, const ControlOverlay& text, double baseline, bool through, const Color& color, std::vector<ControlOverlay>& parts) {
    const Text::TextFace face = FaceOf(text);
    const LabelMeasure::RuleMetrics rules = measure.RulesIn(text.pointSize, face);
    const double thick = rules.thickness, high = (through ? rules.through : rules.underline) - thick * 0.5, width = std::ceil(text.frame.width);
    ControlOverlay line;
    line.color = color, line.opacity = text.opacity, line.clip = text.clip, line.clipRadius = text.clipRadius;
    std::vector<std::pair<double, double>> places;
    if (!through) places = measure.Crossings(text.text, text.pointSize, face, high, high + thick);
    for (const auto& [from, to] : Text::PartedLine(places, width, thick)) line.frame = {text.frame.x + from, baseline + high, to - from, thick}, parts.push_back(line);
}

namespace {

//@own: the lines of a text all alike, after its parts from `first` on
void AppendRules(const TextDrawing& drawing, std::size_t first, std::vector<ControlOverlay>& parts) {
    const std::size_t end = parts.size();
    for (const auto& [rule, through] : {std::pair{&drawing.underline, false}, std::pair{&drawing.strikethrough, true}}) {
        if (!rule->shown) continue;
        for (std::size_t i = first; i < end; ++i) {
            const ControlOverlay text = parts[i];
            if (text.text.empty()) continue;
            AppendTextRule(*drawing.lines->measure, text, text.frame.y + drawing.lines->measure->AscentIn(text.pointSize, drawing.face).value_or(0.0), through, rule->color.value_or(text.color), parts);
        }
    }
}

} // namespace

//@own: see the header
void AppendText(const Runtime::DrawItem& item, Point origin, std::vector<ControlOverlay>& parts) {
    const auto& drawing = *static_cast<const TextDrawing*>(item.payload.get());
    const TextBlockDrawing::Laid* const laid = LinesOf(drawing, item.settled);
    if (drawing.marked && drawing.lines) AppendMark(*drawing.lines, laid ? *laid : OneLine(drawing), *drawing.marked, item, origin, parts);
    const std::size_t first = parts.size();
    if (laid) AppendTextBlock(*drawing.lines, item, origin, parts);
    else if (!drawing.runs.empty() && drawing.lines) AppendRuns(*drawing.lines, TextPart(item, origin), 0, item.mirrored, parts);
    else parts.push_back(TextPart(item, origin));
    if (drawing.lines) AppendRules(drawing, first, parts);
}

} // namespace Glassier::Components

namespace Glassier::Runtime {

//@re D SwiftUI View.textSelection(_:)
Element Element::TextSelection(bool enabled) && { return std::move(*this).Environment<Components::TextSelectionKey>(enabled); }

} // namespace Glassier::Runtime
