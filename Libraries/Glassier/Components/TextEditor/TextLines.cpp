#include <Glassier/Components/TextEditor.h>

#include <Glassier/Components/Paragraph.h>

#include <algorithm>
#include <cmath>
#include <utility>

namespace Glassier::Components {

namespace {

//@own: the x before a byte of a run
double RunX(const TextLines::Run& run, std::size_t at) {
    return run.x + (run.places.characters.empty() ? run.offsets[std::min(at - run.from, run.offsets.size() - 1)] : CaretPlace(run.places, at - run.from));
}

} // namespace

// Word wrapping (line break mode 0): what is over the width goes on after the last break that fits, a word wider than the line at its last
// character; the spaces at a line's end hang over it.
//@own: a paragraph's lines
std::shared_ptr<const TextLines::Paragraph> TextLines::Break(std::string text, std::vector<Span> spans, const LabelMeasure& measure) const {
    auto out = std::make_shared<Paragraph>();
    // Where a piece ends: at a tab, or at another span.
    const auto pieceEnd = [&](std::size_t from, std::size_t limit) {
        const auto span = std::ranges::upper_bound(spans, from, {}, &Span::end);
        return std::min({text.find('\t', from), span == spans.end() ? limit : span->end, limit});
    };
    const auto spanAt = [&](std::size_t at) -> const Span& {
        const auto span = std::ranges::upper_bound(spans, at, {}, &Span::end);
        return span == spans.end() ? spans.back() : *span;
    };
    // How wide a piece is before each of its bytes, and before the byte it ends at, which begins another.
    std::vector<double> begins(text.size() + 1, 0.0), ends(text.size() + 1, 0.0);
    for (std::size_t from = 0; from < text.size();) {
        const std::size_t to = pieceEnd(from, text.size());
        if (to == from) { ++from; continue; }
        const Span& span = spanAt(from);
        const std::vector<double> offsets = measure.Offsets(text.substr(from, to - from), span.pointSize, span.face, scale_);
        for (std::size_t i = from; i <= to && i - from < offsets.size(); ++i) {
            if (i < to) begins[i] = offsets[i - from];
            if (i > from) ends[i] = offsets[i - from];
        }
        from = to;
    }
    std::vector<bool> breaks(text.size() + 1, false);
    for (const std::size_t at : LineBreaks(text)) breaks[text[at] == ' ' ? at + 1 : at] = true;
    std::size_t start = 0;
    double top = 0.0;
    do {
        double x = 0.0;
        std::size_t at = start, fits = start;
        while (at < text.size()) {
            const std::size_t next = Runtime::NextCharacter(text, at);
            const bool tab = text[at] == '\t', space = text[at] == ' ';
            const double after = tab ? (std::floor(x / TextEditorTabWidth + 1e-9) + 1.0) * TextEditorTabWidth : x + ends[next] - begins[at];
            if (after > width_ + 1e-6 && !space && at > start) break;
            x = after, at = next;
            if (tab || breaks[at]) fits = at;
        }
        const std::size_t end = at == text.size() ? at : fits > start ? fits : at;
        Line line;
        line.from = start, line.to = end, line.ends = end == text.size(), line.top = top;
        double across = 0.0, below = 0.0;
        bool back = false;
        for (std::size_t from = start; from <= end;) {
            const std::size_t to = pieceEnd(from, end);
            const std::string piece = text.substr(from, to - from);
            const Span& span = spanAt(from);
            Run run{from, to, across, measure.Offsets(piece, span.pointSize, span.face, scale_), measure.Places(piece, span.pointSize, span.face), span};
            if (run.offsets.empty()) run.offsets = {0.0};
            run.height = measure.LineHeightIn(span.pointSize, span.face, scale_);
            run.ascent = measure.AscentIn(span.pointSize, span.face).value_or(run.height);
            across += run.offsets.back();
            back = back || (from == start && run.places.rightToLeft);
            // An empty piece is as high as what would be written there, but not one that stands before another.
            if (to > from || line.runs.empty()) line.ascent = std::max(line.ascent, run.ascent), below = std::max(below, run.height - run.ascent);
            line.runs.push_back(std::move(run));
            if (to == end) break;
            if (text[to] == '\t') across = (std::floor(across / TextEditorTabWidth + 1e-9) + 1.0) * TextEditorTabWidth, from = to + 1;
            else from = to;
        }
        line.width = across, line.height = line.ascent + below;
        top += line.height;
        if (back) line.x = std::max(width_ - across, 0.0);
        out->lines.push_back(std::move(line));
        start = end;
    } while (start < text.size());
    out->text = std::move(text), out->spans = std::move(spans);
    return out;
}

//@own: a text all alike
void TextLines::Lay(const std::string& text, const LabelMeasure& measure, double pointSize, double scale, double width) {
    Lay(text, {{std::max<std::size_t>(text.size(), 1), pointSize}}, measure, scale, width);
}

//@own: the text's paragraphs, those at both ends that are as they were kept
void TextLines::Lay(const std::string& text, const std::vector<Span>& spans, const LabelMeasure& measure, double scale, double width) {
    std::vector<Placed> before;
    if (width == width_ && scale == scale_) before = std::move(paragraphs_);
    width_ = width, scale_ = scale;
    struct Asked {
        std::size_t from, to;
        std::vector<Span> spans;
    };
    std::vector<Asked> asked;
    std::size_t at = 0;
    for (std::size_t from = 0;;) {
        const std::size_t to = std::min(text.find('\n', from), text.size());
        while (at + 1 < spans.size() && spans[at].end <= from) ++at;
        Asked one{from, to, {}};
        // A paragraph with nothing in it has the look of its break.
        for (std::size_t i = at; i < spans.size() && (one.spans.empty() || one.spans.back().end < to - from); ++i) one.spans.push_back(spans[i]), one.spans.back().end = std::min(std::max(spans[i].end, from) - from, to - from);
        if (one.spans.empty()) one.spans.emplace_back();
        one.spans.back().end = to - from;
        asked.push_back(std::move(one));
        if (to == text.size()) break;
        from = to + 1;
    }
    const auto same = [&](const Placed& kept, const Asked& one) { return text.compare(one.from, one.to - one.from, kept.paragraph->text) == 0 && kept.paragraph->spans == one.spans; };
    std::size_t head = 0, tail = 0;
    const std::size_t shared = std::min(before.size(), asked.size());
    while (head < shared && same(before[head], asked[head])) ++head;
    while (tail < shared - head && same(before[before.size() - 1 - tail], asked[asked.size() - 1 - tail])) ++tail;
    paragraphs_.clear(), count_ = 0, height_ = 0.0;
    for (std::size_t i = 0; i < asked.size(); ++i) {
        Asked& one = asked[i];
        std::shared_ptr<const Paragraph> paragraph = i < head                    ? before[i].paragraph
                                                     : i >= asked.size() - tail ? before[before.size() - (asked.size() - i)].paragraph
                                                                                : Break(text.substr(one.from, one.to - one.from), std::move(one.spans), measure);
        const std::size_t lines = paragraph->lines.size();
        const double high = paragraph->lines.back().top + paragraph->lines.back().height;
        paragraphs_.push_back({std::move(paragraph), one.from, count_, height_});
        count_ += lines, height_ += high;
    }
    lineHeight_ = paragraphs_.front().paragraph->lines.front().height;
}

//@own: the paragraph a line is in
const TextLines::Placed& TextLines::ParagraphOf(std::size_t line) const { return *std::prev(std::ranges::upper_bound(paragraphs_, line, {}, &Placed::firstLine)); }

//@own: see the header
TextLines::Line TextLines::At(std::size_t index) const {
    const Placed& of = ParagraphOf(index);
    Line line = of.paragraph->lines[std::min(index - of.firstLine, of.paragraph->lines.size() - 1)];
    line.from += of.from, line.to += of.from, line.top += of.top;
    for (Run& run : line.runs) run.from += of.from, run.to += of.from;
    return line;
}

//@own: see the header
std::size_t TextLines::RowAt(double y) const {
    if (count_ == 0) return 0;
    const auto after = std::ranges::upper_bound(paragraphs_, y, {}, &Placed::top);
    const Placed& of = after == paragraphs_.begin() ? *after : *std::prev(after);
    const std::vector<Line>& lines = of.paragraph->lines;
    const auto next = std::ranges::upper_bound(lines, y - of.top, {}, &Line::top);
    return of.firstLine + static_cast<std::size_t>(std::max<std::ptrdiff_t>(next - lines.begin(), 1) - 1);
}

//@own: see the header
std::size_t TextLines::LineOf(Place place) const {
    const auto after = std::ranges::upper_bound(paragraphs_, place.at, {}, &Placed::from);
    if (after == paragraphs_.begin()) return 0;
    const Placed& of = *std::prev(after);
    const std::size_t at = place.at - of.from;
    const std::vector<Line>& lines = of.paragraph->lines;
    std::size_t i = 0;
    while (i + 1 < lines.size() && (at > lines[i].to || (at == lines[i].to && !place.before))) ++i;
    return of.firstLine + i;
}

//@own: the caret's x before a byte of a line
double TextLines::X(const Line& line, std::size_t at) {
    for (const Run& run : line.runs)
        if (at <= run.to) return line.x + RunX(run, std::max(at, run.from));
    return line.x + line.width;
}

//@own: the character's edge nearest an x
std::size_t TextLines::NearestIn(const Line& line, double x) {
    x -= line.x;
    std::size_t best = line.from;
    double off = 1e30;
    for (const Run& run : line.runs) {
        if (!run.places.characters.empty()) {
            const std::size_t at = run.from + IndexAtPlace(run.places, x - run.x);
            if (const double away = std::fabs(RunX(run, at) - x); away < off) off = away, best = at;
            continue;
        }
        for (std::size_t i = run.from; i <= run.to; ++i) {
            // The bytes within a character have its offset: the first of them is its boundary.
            if (const double away = std::fabs(RunX(run, i) - x); away < off) off = away, best = i;
        }
    }
    return best;
}

//@own: the line at the point's height, and the place in it
TextLines::Place TextLines::Nearest(Point point) const {
    if (count_ == 0) return {};
    const Line line = At(RowAt(point.y));
    const std::size_t best = NearestIn(line, point.x);
    // Past the end of a line that goes on in the next, the caret stays at the end.
    return {best, best == line.to && !line.ends};
}

//@own: see the header
std::vector<std::pair<double, double>> TextLines::Covered(const Line& line, std::size_t from, std::size_t to) {
    std::vector<std::pair<double, double>> out;
    for (std::size_t i = 0; i < line.runs.size(); ++i) {
        const Run& run = line.runs[i];
        const std::size_t a = std::max(from, run.from), b = std::min(to, run.to);
        if (a < b) {
            if (run.places.characters.empty()) out.emplace_back(line.x + RunX(run, a), line.x + RunX(run, b));
            else for (const auto& [left, right] : PlacesOf(run.places, a - run.from, b - run.from)) out.emplace_back(line.x + run.x + left, line.x + run.x + right);
        }
        // The tab after it.
        if (i + 1 < line.runs.size() && line.runs[i + 1].from > run.to && from <= run.to && to > run.to) out.emplace_back(line.x + run.x + run.offsets.back(), line.x + line.runs[i + 1].x);
    }
    return out;
}

} // namespace Glassier::Components
