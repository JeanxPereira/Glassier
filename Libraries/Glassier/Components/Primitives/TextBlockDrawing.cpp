#include "TextBlockDrawing.h"

#include <Glassier/Runtime/TextEditor.h>

#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>

namespace Glassier::Components {

namespace {

//@re D UIFoundation -[NSAttributedString _ui_scaledStringWithAttributes:font:scale:]
double ScaledSize(double pointSize, double by) { return std::round(by * pointSize * 4.0) * 0.25; }

// How many lines a height has room for: a line goes in while its end is at most 0.001 past it, the first always.
//@re D UIFoundation -[NSCoreTypesetter _stringDrawingCoreTextEngineWithOriginalString:rect:padding:graphicsContext:forceClipping:attributes:stringDrawingOptions:drawingContext:stringDrawingInterface:]
std::size_t LinesIn(double height, double lineHeight, double spacing) {
    constexpr double kPast = 0.001;
    if (!(lineHeight > 0.0) || height == std::numeric_limits<double>::infinity()) return std::numeric_limits<std::size_t>::max();
    return static_cast<std::size_t>(std::max(std::floor((height + spacing + kPast) / (lineHeight + spacing)), 1.0));
}

} // namespace

//@own: a line's carets in the look's face
std::vector<double> TextBlockDrawing::Offsets(const std::string& line, double pointSize) const { return measure->Offsets(line, pointSize, FaceOf(look), scale); }

//@own: a line's width
double TextBlockDrawing::WidthOf(const std::string& line, double pointSize) const {
    return measure ? measure->MeasureIn(line, pointSize, FaceOf(look), scale).width : 0.0;
}

//@own: the text at a size, in lines for a width
TextBlockDrawing::Laid TextBlockDrawing::At(double pointSize, double width, std::size_t limit) const {
    Laid next;
    next.pointSize = pointSize;
    next.textHeight = measure ? measure->LineHeightIn(pointSize, FaceOf(look), scale) : 0.0;
    next.lineHeight = style.lineHeight > 0.0 ? style.lineHeight : next.textHeight;
    next.lines = measure ? LimitedLines(*measure, look.text, pointSize, FaceOf(look), scale, std::min(width, style.widest), limit) : std::vector<std::string>{look.text};
    if (caret && next.lines.empty()) next.lines.emplace_back();
    for (const std::string& line : next.lines) next.size.width = std::max(next.size.width, WidthOf(line, pointSize));
    next.spacing = style.spacing;
    if (!next.lines.empty()) next.size.height = next.Pitch() * static_cast<double>(next.lines.size()) - next.spacing;
    return next;
}

// Whether the text at a part of its size is too large: a line past the width, more lines than the limit or than the height has, or a word
// that goes on in the next line (of a text of at most 512 characters; seam ClusterWrap: the typesetter's own rule).
//@re D UIFoundation __NSScaledTextOversized
bool TextBlockDrawing::Oversized(double pointSize, double width, double height) const {
    const Laid whole = At(pointSize, style.limit == 1 ? std::numeric_limits<double>::infinity() : width, 0);
    if (whole.size.height > height) return true;
    if (style.limit == 1) return whole.size.width > width;
    if (style.limit > 1 && whole.lines.size() > style.limit) return true;
    constexpr std::size_t kWords = 512;
    if (look.text.size() > kWords) return false;
    std::size_t from = 0;
    std::vector<std::size_t> breaks = LineBreaks(look.text);
    for (std::size_t at = look.text.find('\n'); at != std::string::npos; at = look.text.find('\n', at + 1)) breaks.push_back(at);
    breaks.push_back(look.text.size());
    std::ranges::sort(breaks);
    for (const std::size_t to : breaks) {
        std::string word = look.text.substr(from, to - from);
        std::erase_if(word, [](char c) { return c == ' ' || c == '\n'; });
        if (WidthOf(word, pointSize) > std::min(width, style.widest)) return true;
        from = to;
    }
    return false;
}

// The size the text shrinks to: its own where it fits, the least where nothing between them does, else what halving comes to.
//@re D UIFoundation -[NSAttributedString boundingRectWithSize:options:context:]
double TextBlockDrawing::Fitted(double width, double height) const {
    const double whole = look.pointSize;
    if (!measure || !(least < 1.0) || !Oversized(whole, width, height)) return whole;
    constexpr double kEnough = 0.01;
    double low = std::max(least, 0.0), high = 1.0;
    if (low > kEnough && ScaledSize(whole, low) != whole && Oversized(ScaledSize(whole, low), width, height)) return ScaledSize(whole, low);
    bool fitted = false;
    for (int i = 0; i < 20 && (!fitted || high - low >= kEnough); ++i) {
        const double middle = high - (high - low) * 0.5;
        if (Oversized(ScaledSize(whole, middle), width, height)) high = middle;
        else low = middle, fitted = true;
    }
    return ScaledSize(whole, low);
}

//@own: the lines for a proposal, kept
const TextBlockDrawing::Laid& TextBlockDrawing::In(double width, double height) const {
    if (!(least < 1.0) && !bounded) height = std::numeric_limits<double>::infinity();
    for (const Kept& known : laid)
        if (known.width == width && known.height == height) return known.laid;
    const double fitted = Fitted(width, height);
    Laid next = At(fitted, width, style.limit);
    if (bounded)
        if (const std::size_t room = LinesIn(height, next.lineHeight, next.spacing); next.lines.size() > room) next = At(fitted, width, room);
    // A Text is as wide as its widest line, even where one character is wider than its room.
    if (caret || !bounded) next.size.width = caret ? width : std::min(next.size.width, width);
    return laid.emplace_back(width, height, std::move(next)).laid;
}

//@own: see the header
const TextBlockDrawing::Laid& TextBlockDrawing::For(const Runtime::ProposedSize& proposal) const {
    constexpr double kAny = std::numeric_limits<double>::infinity();
    return In(std::max(proposal.width.value_or(kAny), 0.0), std::max(proposal.height.value_or(kAny), 0.0));
}

//@own: the lines laid out at the size, or at one that rounding took it from
const TextBlockDrawing::Laid& TextBlockDrawing::Of(const Size& size) const {
    for (const Kept& known : laid)
        if (known.laid.size.width == size.width && known.laid.size.height == size.height) return known.laid;
    for (const Kept& known : laid)
        if (std::abs(known.laid.size.width - size.width) < 1.0 && std::abs(known.laid.size.height - size.height) < 1.0) return known.laid;
    return In(size.width, size.height);
}

//@own: an ellipsis that the text does not have
bool TextBlockDrawing::Cut(const Laid& of) const {
    constexpr std::string_view kEllipsis = "\u2026";
    return (style.limit == 0 || of.lines.size() < style.limit) && !of.lines.empty() && of.lines.back().ends_with(kEllipsis) && !look.text.ends_with(kEllipsis);
}

namespace {

//@own: the bytes of a mark that says the line's way (LimitedLines), which is no part of the text
std::size_t WayMark(const std::string& line) { return line.starts_with("\u200E") || line.starts_with("\u200F") ? 3 : 0; }

} // namespace

// A line with a mark of its way, or cut, is not in the text as it is: it begins after the spaces the last one ended at.
//@own: the lines looked for one after another
std::vector<std::size_t> TextBlockDrawing::Starts(const Laid& of) const {
    std::vector<std::size_t> starts;
    std::size_t from = 0;
    for (const std::string& line : of.lines) {
        std::size_t found = look.text.find(line, from);
        if (found == std::string::npos)
            for (found = from; found < look.text.size() && (look.text[found] == ' ' || look.text[found] == '\n');) ++found;
        starts.push_back(found);
        from = std::min(found + line.size() - WayMark(line), look.text.size());
    }
    return starts;
}

//@own: the line at its alignment
std::pair<double, double> TextBlockDrawing::Across(const std::string& line, double pointSize, double width) const {
    const std::vector<double> offsets = measure ? Offsets(line, pointSize) : std::vector<double>{};
    const double wide = offsets.empty() ? 0.0 : offsets.back();
    const std::optional<TextAlignment> at = style.centered ? TextAlignment::Center : alignment;
    return {at ? (width - wide) * (*at == TextAlignment::Center ? 0.5 : *at == TextAlignment::Trailing ? 1.0 : 0.0) : 0.0, wide};
}

//@own: the line at the point's height, and the character whose edge is nearest in it
std::size_t TextBlockDrawing::ByteAt(const Laid& of, double width, Point point, bool mirrored) const {
    if (of.lines.empty() || !measure || !(of.lineHeight > 0.0)) return 0;
    const auto at = static_cast<std::size_t>(std::clamp(std::floor(point.y / of.Pitch()), 0.0, static_cast<double>(of.lines.size() - 1)));
    const std::string& line = of.lines[at];
    const auto [start, wide] = Across(line, of.pointSize, width);
    const double x = mirrored ? wide - (point.x - start) : point.x - start;
    const LinePlaces places = measure->Places(line, of.pointSize);
    const std::vector<double> offsets = Offsets(line, of.pointSize);
    std::size_t best = 0;
    if (!places.characters.empty()) best = IndexAtPlace(places, x);
    else
        for (std::size_t i = 0;; i = Runtime::NextCharacter(line, i)) {
            if (i < offsets.size() && std::fabs(offsets[i] - x) < std::fabs(offsets[best] - x)) best = i;
            if (i >= line.size()) break;
        }
    const std::size_t mark = WayMark(line);
    return std::min(Starts(of)[at] + (best > mark ? best - mark : 0), look.text.size());
}

// A line that is cut is marked to its end where the mark goes on past it.
//@own: a rectangle for each stretch of the lines
void AppendMark(const TextBlockDrawing& drawing, const TextBlockDrawing::Laid& laid, const TextMark& mark, const Runtime::DrawItem& item, Point origin, std::vector<ControlOverlay>& parts) {
    if (!drawing.measure || mark.to <= mark.from) return;
    const std::vector<std::size_t> starts = drawing.Starts(laid);
    for (std::size_t i = 0; i < laid.lines.size(); ++i) {
        const std::string& line = laid.lines[i];
        const std::size_t way = WayMark(line), begins = starts[i], ends = begins + line.size() - way;
        if (mark.to <= begins || mark.from >= ends) continue;
        const std::size_t from = mark.from > begins ? mark.from - begins + way : 0, to = std::min(mark.to, ends) - begins + way;
        const auto [start, wide] = drawing.Across(line, laid.pointSize, item.frame.width);
        const LinePlaces places = drawing.measure->Places(line, laid.pointSize);
        const std::vector<double> offsets = drawing.Offsets(line, laid.pointSize);
        std::vector<std::pair<double, double>> covered = PlacesOf(places, from, to);
        if (places.characters.empty() && to < offsets.size()) covered.emplace_back(offsets[from], offsets[to]);
        for (const auto& [left, right] : covered) {
            ControlOverlay part;
            part.frame = {origin.x + item.frame.x + start + (item.mirrored ? wide - right : left), origin.y + item.frame.y + static_cast<double>(i) * laid.Pitch(), right - left, laid.lineHeight};
            part.color = mark.color, part.opacity = Runtime::ShownOpacity(item);
            if (item.clip) part.clip = Rect{origin.x + item.clip->frame.x, origin.y + item.clip->frame.y, item.clip->frame.width, item.clip->frame.height}, part.clipRadius = item.clip->cornerRadius;
            parts.push_back(std::move(part));
        }
    }
}

// The part of a mirrored leaf is to be turned over with its frame, so a run is put as far from the line's other end.
//@own: the line cut at the runs' ends, each piece where the whole line has its characters
void AppendRuns(const TextBlockDrawing& drawing, const ControlOverlay& whole, std::size_t from, bool mirrored, std::vector<ControlOverlay>& parts) {
    const std::string& line = whole.text;
    const std::size_t mark = WayMark(line);
    const std::vector<double> offsets = drawing.Offsets(line, whole.pointSize);
    const LinePlaces places = drawing.measure->Places(line, whole.pointSize);
    if (offsets.size() <= line.size()) return parts.push_back(whole);
    const double wide = offsets.back();
    // A cut line's ellipsis goes with the run it cuts.
    const bool cut = line.ends_with("\xE2\x80\xA6") && drawing.look.text.compare(std::min(from, drawing.look.text.size()), line.size() - mark, line, mark) != 0;
    const std::size_t body = line.size() - (cut ? 3 : 0);
    std::size_t at = 0;
    for (std::size_t i = 0; i < drawing.runs.size() && at < line.size(); ++i) {
        const std::size_t end = drawing.runs[i].end > from ? drawing.runs[i].end - from + mark : 0;
        if (end <= at) continue;
        const std::size_t to = end >= body || i + 1 == drawing.runs.size() ? line.size() : end;
        double left = offsets[at], right = offsets[to];
        if (!places.characters.empty()) {
            left = places.width, right = 0.0;
            for (const auto& [low, high] : PlacesOf(places, at, to)) left = std::min(left, low), right = std::max(right, high);
        }
        ControlOverlay part = whole;
        part.text = line.substr(at, to - at), part.color = drawing.runs[i].color;
        part.frame.x += mirrored ? wide - right : left, part.frame.width = right - left;
        parts.push_back(std::move(part));
        at = to;
    }
}

//@own: the lines at their places, the insertion point in the line that holds it
void AppendTextBlock(const TextBlockDrawing& drawing, const Runtime::DrawItem& item, Point origin, std::vector<ControlOverlay>& parts) {
    const double opacity = Runtime::ShownOpacity(item);
    std::optional<Rect> clip;
    if (item.clip) clip = Rect{origin.x + item.clip->frame.x, origin.y + item.clip->frame.y, item.clip->frame.width, item.clip->frame.height};
    const TextBlockDrawing::Laid& laid = drawing.Of(item.settled);
    const std::vector<std::string>& lines = laid.lines;
    const std::vector<std::size_t> starts = drawing.caret || !drawing.runs.empty() ? drawing.Starts(laid) : std::vector<std::size_t>(lines.size());
    std::size_t caretLine = 0, caretByte = 0;
    for (std::size_t i = 0; i < lines.size(); ++i) {
        const std::size_t begins = starts[i];
        if (drawing.caret && drawing.caret->at >= begins) caretLine = i, caretByte = std::min(drawing.caret->at - begins, lines[i].size());
        if (lines[i].empty()) continue;
        ControlOverlay part = drawing.look;
        part.text = lines[i], part.pointSize = laid.pointSize;
        part.frame = {origin.x + item.frame.x, origin.y + item.frame.y + static_cast<double>(i) * laid.Pitch() + (laid.lineHeight - laid.textHeight) * 0.5,
                      item.frame.width, laid.textHeight};
        if ((drawing.style.centered || drawing.alignment) && drawing.measure) {
            const auto [start, wide] = drawing.Across(lines[i], laid.pointSize, part.frame.width);
            part.frame.x += start, part.frame.width = wide;
        }
        part.opacity *= opacity;
        if (clip) part.clip = clip, part.clipRadius = item.clip->cornerRadius;
        if (!drawing.runs.empty() && drawing.measure) AppendRuns(drawing, part, begins, item.mirrored, parts);
        else parts.push_back(std::move(part));
    }
    if (!drawing.caret || !(drawing.caret->opacity > 0.0) || !drawing.measure) return;
    constexpr double kWidth = 2.0, kCorner = 1.1;
    const std::vector<double> offsets = drawing.measure->CaretOffsets(lines[caretLine], drawing.look.pointSize, drawing.scale);
    const LinePlaces places = drawing.measure->Places(lines[caretLine], drawing.look.pointSize);
    double at = !places.characters.empty() ? CaretPlace(places, caretByte) : caretByte < offsets.size() ? offsets[caretByte] : 0.0;
    // The line ends at the leaf's right edge, and the mirror counts from there.
    if (item.mirrored) at = (offsets.empty() ? 0.0 : offsets.back()) - at;
    ControlOverlay mark;
    mark.frame = {origin.x + item.frame.x + at - kWidth * 0.5,
                  origin.y + item.frame.y + static_cast<double>(caretLine) * laid.Pitch(), kWidth, laid.lineHeight};
    mark.cornerRadius = kCorner, mark.color = drawing.caret->color, mark.opacity = drawing.caret->opacity * opacity;
    mark.clip = clip;
    parts.push_back(std::move(mark));
}

} // namespace Glassier::Components
