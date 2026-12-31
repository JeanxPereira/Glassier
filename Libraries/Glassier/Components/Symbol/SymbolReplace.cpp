#include <Glassier/Components/ProgressIndicator.h>
#include <Glassier/Components/SymbolReplace.h>

#include <algorithm>
#include <array>
#include <initializer_list>
#include <set>
#include <utility>

namespace Glassier::Components {

namespace {

// The curves the replace takes: a stroke drawn on and off, a layer that comes and goes.
//@re D RenderBox curve_defs
constexpr std::array<double, 4> kDrawOn{0.2, 0.0, 0.25, 1.0}, kDrawOff{0.4, 0.0, 0.8, 1.0}, kGo{0.75, 0.0, 0.8, 1.0}, kCome{0.2, 0.0, 0.25, 1.0};
// The least of either half, the wait at the end of a stroke drawn off, and how much of it is left meanwhile.
//@re D RenderBox replace_draw_keyframes
constexpr double kHalf = 0.25, kHold = 1.0 / 30.0, kLeft = 1e-4;

//@re D RenderBox RB::Symbol::Animation::draw_duration
double HalfOf(const SymbolDrawing& symbol, bool off) {
    double half = kHalf;
    for (const double duration : symbol.durations)
        if (duration > 0.0) half = std::max(half, duration + (off ? kHold : 0.0));
    return half;
}

// How much later than the last group a group begins to go, or sooner it has come.
//@re D RenderBox make_replace_from_keyframes
double Later(const SymbolDrawing& symbol, std::size_t layer) {
    const int others = symbol.groups - 1;
    return others > 0 ? (others - symbol.glyph.layers[layer].motionGroup) * std::min(0.15 / others, 0.05) : 0.0;
}

constexpr const char *kSlash = "_slash", *kBadge = "_badge";

//@own: whether a layer has a tag
bool Has(const Symbol::GlyphLayer& layer, const char* tag) { return std::ranges::find(layer.tags, tag) != layer.tags.end(); }

using Tags = std::set<std::string>;
struct Parts {
    Tags own;    // what every layer with the tag has
    Tags base;   // what every other layer has, less that
    bool any = false;
};
//@re D RenderBox sub_196B1A4B4
Parts PartsOf(const SymbolDrawing& symbol, const char* tag) {
    Parts parts;
    bool first = true;
    for (const Symbol::GlyphLayer& layer : symbol.glyph.layers) {
        const Tags tags(layer.tags.begin(), layer.tags.end());
        const bool has = Has(layer, tag);
        Tags& into = has ? parts.own : parts.base;
        if (has ? !std::exchange(parts.any, true) : std::exchange(first, false)) into = tags;
        else std::erase_if(into, [&](const std::string& each) { return !tags.contains(each); });
    }
    std::erase_if(parts.base, [&](const std::string& each) { return parts.own.contains(each); });
    return parts;
}

// Which layers a kind moves, and how fast the others are matched.
struct Magic {
    const char* tag;
    double seconds, rate;
};
//@re D RenderBox RB::Symbol::Animation::local_duration
std::optional<Magic> MagicOf(SymbolReplaceKind kind) {
    switch (kind) {
    case SymbolReplaceKind::AddSlash: return Magic{kSlash, 2.0 / 3.0, 2.0};
    case SymbolReplaceKind::RemoveSlash: return Magic{kSlash, 0.7, 2.8};
    case SymbolReplaceKind::AddBadge: return Magic{kBadge, 1.0, 3.0};
    case SymbolReplaceKind::RemoveBadge: return Magic{kBadge, 1.0, 4.191617};
    case SymbolReplaceKind::ChangeBadge: return Magic{kBadge, 1.0, 1.5};
    default: return std::nullopt;
    }
}

//@own: a curve's value at a time, 0 before and 1 after
double At(const std::array<double, 4>& curve, double t, double duration) {
    return t <= 0.0 ? 0.0 : t >= duration ? 1.0 : TimingFunctionAt(curve, t, duration);
}

//@re D RenderBox replace_draw_keyframes
void Leave(const SymbolDrawing& symbol, bool strokes, double t, std::vector<Symbol::LayerState>& states) {
    for (std::size_t i = 0; i < states.size(); ++i) {
        Symbol::LayerState& state = states[i];
        if (const double duration = strokes ? symbol.durations[i] : 0.0; duration > 0.0) {
            state.strokeBegin = At(kDrawOff, t, duration) * (1.0 - kLeft);
            if (t >= duration + kHold) state.opacity = 0.0;
        } else {
            const double begin = Later(symbol, i);
            state.scale = 1.0 - 0.5 * At(kGo, t - begin, kHalf - begin);
            if (t >= kHalf) state.opacity = 0.0;
        }
    }
}

//@re D RenderBox replace_draw_keyframes
void Arrive(const SymbolDrawing& symbol, bool strokes, double t, std::vector<Symbol::LayerState>& states) {
    for (std::size_t i = 0; i < states.size(); ++i) {
        Symbol::LayerState& state = states[i];
        if (t < 0.0) state.opacity = 0.0;
        if (const double duration = strokes ? symbol.durations[i] : 0.0; duration > 0.0) state.strokeEnd = At(kDrawOn, t, duration);
        else state.scale = 0.5 + 0.5 * At(kCome, t, kHalf - Later(symbol, i));
    }
}

struct Step {
    std::array<double, 4> curve;
    double seconds, value;
};
//@re D RenderBox RB::Symbol::Animation::Keyframes::eval
double Along(double from, std::initializer_list<Step> steps, double t) {
    for (const Step& step : steps) {
        if (t < step.seconds) return from + (step.value - from) * At(step.curve, t, step.seconds);
        t -= step.seconds, from = step.value;
    }
    return from;
}

// The tables of a slash and of a badge; `to`: of the symbol that comes.
//@re D RenderBox replace_badge_keyframes
void MoveParts(SymbolReplaceKind kind, const SymbolDrawing& symbol, bool to, double t, std::vector<Symbol::LayerState>& states) {
    using Curve = std::array<double, 4>;
    constexpr Curve kSwell{0.55, 0.0, 0.67, 1.0}, kSink{0.45, 0.0, 0.67, 1.0}, kRest{0.25, 0.0, 0.55, 1.0}, kEven{0.33, 0.0, 0.67, 1.0};
    constexpr Curve kBadgeIn{0.33, 0.0, 0.2, 1.0}, kBadgeOut{0.33, 0.0, 0.8, 0.7};
    double whole = 1.0, badge = 1.0, shown = 1.0, stroke = 1.0;
    switch (kind) {
    case SymbolReplaceKind::AddSlash: stroke = Along(0.0, {{kEven, 1.0 / 3.0, 1.08}, {kEven, 1.0 / 3.0, 1.0}}, t); break;
    case SymbolReplaceKind::RemoveSlash:
        stroke = Along(1.0, {{kEven, 0.25, 0.0}}, t);
        whole = Along(1.0, {{kSwell, 0.22, 1.05}, {kSink, 0.22, 0.97}, {kRest, 0.26, 1.0}}, t);
        break;
    case SymbolReplaceKind::AddBadge:
        whole = Along(1.0, {{kSwell, 0.217, 1.05}, {kSink, 0.217, 0.959}, {kRest, 0.266, 1.0}}, t - 0.05);
        badge = Along(0.75, {{kBadgeIn, 0.25, 1.0}}, t), shown = Along(0.0, {{kEven, 0.25, 1.0}}, t);
        break;
    case SymbolReplaceKind::RemoveBadge:
        whole = Along(1.0, {{kSwell, 0.217, 0.95}, {kSink, 0.217, 1.059}, {kRest, 0.266, 1.0}}, t);
        badge = Along(1.0, {{kBadgeOut, 0.167, 0.75}}, t), shown = Along(1.0, {{kEven, 0.167, 0.0}}, t);
        break;
    case SymbolReplaceKind::ChangeBadge:
        whole = Along(1.0, {{kSwell, 0.217, 0.95}, {kSink, 0.217, 1.059}, {kRest, 0.266, 1.0}}, t - 0.05);
        badge = to ? Along(0.5, {{kCome, 0.25, 1.0}}, t - 0.25) : Along(1.0, {{kGo, 0.25, 0.5}}, t), shown = (t >= 0.25) == to ? 1.0 : 0.0;
        break;
    default: return;
    }
    const char* const tag = MagicOf(kind)->tag;
    for (std::size_t i = 0; i < states.size(); ++i) {
        Symbol::LayerState& state = states[i];
        state.scale = whole;
        if (!Has(symbol.glyph.layers[i], tag)) continue;
        state.contentScale = badge, state.opacity *= shown;
        if (symbol.durations[i] > 0.0) state.strokeEnd = std::min(stroke, 1.0);
        else state.opacity *= std::min(stroke, 1.0);
    }
}

// The layers a kind moves stay as they are at either end of the lists; the others are matched, first from the front, then from the back, then by
// the longest run in common. What a layer looks like is not asked.
//@re D RenderBox RB::Symbol::Presentation::apply_interpolations
std::vector<SymbolReplaceFrame::Joined> Match(const SymbolDrawing& from, const SymbolDrawing& to, const char* tag) {
    using Joined = SymbolReplaceFrame::Joined;
    const auto &a = from.glyph.layers, &b = to.glyph.layers;
    std::vector<Joined> front, middle, back;
    std::size_t a0 = 0, a1 = a.size(), b0 = 0, b1 = b.size();
    while (a0 < a1 && Has(a[a0], tag)) front.push_back({a0++, {}});
    while (b0 < b1 && Has(b[b0], tag)) front.push_back({{}, b0++});
    std::vector<Joined> last;
    while (a1 > a0 && Has(a[a1 - 1], tag)) last.push_back({--a1, {}});
    std::ranges::reverse(last);
    const std::size_t old = last.size();
    while (b1 > b0 && Has(b[b1 - 1], tag)) last.push_back({{}, --b1});
    std::reverse(last.begin() + static_cast<std::ptrdiff_t>(old), last.end());
    const auto same = [&](std::size_t i, std::size_t j) { return a[i].clearBehind == b[j].clearBehind; };
    while (a0 < a1 && b0 < b1 && same(a0, b0)) front.push_back({a0++, b0++});
    while (a0 < a1 && b0 < b1 && same(a1 - 1, b1 - 1)) back.push_back({--a1, --b1});
    std::ranges::reverse(back);
    const std::size_t rows = a1 - a0, columns = b1 - b0;
    std::vector<std::size_t> longest((rows + 1) * (columns + 1));
    const auto at = [&](std::size_t i, std::size_t j) -> std::size_t& { return longest[i * (columns + 1) + j]; };
    for (std::size_t i = rows; i-- > 0;)
        for (std::size_t j = columns; j-- > 0;) at(i, j) = same(a0 + i, b0 + j) ? at(i + 1, j + 1) + 1 : std::max(at(i + 1, j), at(i, j + 1));
    for (std::size_t i = 0, j = 0; i < rows || j < columns;) {
        if (i < rows && j < columns && same(a0 + i, b0 + j)) middle.push_back({a0 + i++, b0 + j++});
        else if (j >= columns || (i < rows && at(i + 1, j) >= at(i, j + 1))) middle.push_back({a0 + i++, {}});
        else middle.push_back({{}, b0 + j++});
    }
    for (const auto* part : {&middle, &back, &last}) front.insert(front.end(), part->begin(), part->end());
    return front;
}

} // namespace

// The sizes and the weight are the same here: both symbols are mixed for the same place.
//@re D RenderBox RB::Symbol::Animation::infer_replace_subtype
SymbolReplaceKind SymbolReplaceKindOf(const SymbolDrawing& from, const SymbolDrawing& to) {
    using Kind = SymbolReplaceKind;
    if (const Parts a = PartsOf(from, kSlash), b = PartsOf(to, kSlash); (a.any || b.any) && !a.base.empty() && a.base == b.base) {
        if (!a.any) return Kind::AddSlash;
        if (!b.any) return Kind::RemoveSlash;
    }
    if (const Parts a = PartsOf(from, kBadge), b = PartsOf(to, kBadge); (a.any || b.any) && !a.base.empty() && a.base == b.base) {
        if (!a.any) return Kind::AddBadge;
        if (!b.any) return Kind::RemoveBadge;
        if (a.own != b.own) return Kind::ChangeBadge;
    }
    const auto strokes = [](const SymbolDrawing& symbol) {
        return std::ranges::any_of(symbol.glyph.layers, [](const Symbol::GlyphLayer& layer) { return !layer.stroke.empty() && !Has(layer, kSlash); });
    };
    return strokes(from) || strokes(to) ? Kind::Draw : Kind::Plain;
}

//@own: the runs with the time since each began
std::vector<SymbolChange> SymbolReplace::At(double now) const {
    std::vector<SymbolChange> changes = runs_;
    for (SymbolChange& change : changes) change.elapsed = now - change.elapsed;
    return changes;
}

//@own: those surely over forgotten
void SymbolReplace::Advance(double now) {
    std::erase_if(runs_, [&](const SymbolChange& run) { return now - run.elapsed >= SymbolReplaceLongest; });
}

// A layer's time by its stroke's length at the glyph's point size.
//@re D RenderBox RB::Symbol::Animation::draw_duration
SymbolDrawing MakeSymbolDrawing(Symbol::MixedGlyph glyph) {
    SymbolDrawing drawing{std::move(glyph), {}, 1, true};
    for (const Symbol::GlyphLayer& layer : drawing.glyph.layers) {
        const bool stroke = Symbol::StrokeClippable(layer.path, layer.stroke);
        if (!stroke && !layer.stroke.empty()) drawing.drawable = false;
        const double x = stroke ? std::clamp(Symbol::StrokeLength(layer.path, layer.stroke) * 0.17182131 / drawing.glyph.referencePointSize, 0.0, 1.0) : 0.0;
        drawing.durations.push_back(stroke ? x * 0.8666667 * (2.0 - x) + 0.13333334 : 0.0);
        drawing.groups = std::max(drawing.groups, layer.motionGroup + 1);
    }
    return drawing;
}

//@re D RenderBox RB::Symbol::Animation::local_duration
double SymbolReplaceDuration(const SymbolDrawing& from, const SymbolDrawing& to) {
    const SymbolReplaceKind kind = SymbolReplaceKindOf(from, to);
    if (const std::optional<Magic> magic = MagicOf(kind)) return magic->seconds;
    return kind == SymbolReplaceKind::Plain ? 2.0 * kHalf : HalfOf(from, true) + HalfOf(to, false);
}

// Each replace sets what it moves of its two symbols, a later one over an earlier; their opacities multiply. Only the newest matches the layers of
// its symbols: an earlier one fades what its kind does not move.
//@re D RenderBox RB::Symbol::Animation::apply
SymbolReplaceFrame SymbolReplaceStates(std::span<const SymbolDrawing* const> symbols, std::span<const SymbolChange> changes) {
    SymbolReplaceFrame frame;
    std::vector<std::vector<Symbol::LayerState>>& states = frame.states;
    states.resize(symbols.size());
    const auto runs = [&](std::size_t i) { return changes[i].elapsed < SymbolReplaceDuration(*symbols[i], *symbols[i + 1]); };
    for (std::size_t i = 0; i < symbols.size(); ++i)
        if (i == changes.size() || runs(i)) states[i].resize(symbols[i]->glyph.layers.size());
    for (std::size_t i = 0; i < changes.size(); ++i) {
        if (!runs(i)) continue;
        const SymbolDrawing &from = *symbols[i], &to = *symbols[i + 1];
        const double t = std::max(changes[i].elapsed, 0.0);
        const SymbolReplaceKind kind = SymbolReplaceKindOf(from, to);
        const std::optional<Magic> magic = MagicOf(kind);
        if (!magic) {
            const bool strokes = kind == SymbolReplaceKind::Draw;
            Leave(from, strokes, t, states[i]);
            if (!states[i + 1].empty()) Arrive(to, strokes, t - (strokes ? HalfOf(from, true) : kHalf), states[i + 1]);
            continue;
        }
        MoveParts(kind, from, false, t, states[i]), MoveParts(kind, to, true, t, states[i + 1]);
        const double weight = std::clamp(t / magic->seconds * magic->rate, 0.0, 1.0);
        std::vector<bool> goes(states[i].size(), true), comes(states[i + 1].size(), true);
        if (i + 1 == changes.size()) {
            frame.joined = Match(from, to, magic->tag), frame.weight = weight;
            for (const SymbolReplaceFrame::Joined& pair : frame.joined)
                if (pair.from && pair.to) goes[*pair.from] = comes[*pair.to] = false;
        }
        for (std::size_t l = 0; l < goes.size(); ++l)
            if (goes[l] && !Has(from.glyph.layers[l], magic->tag)) states[i][l].opacity *= 1.0 - weight;
        for (std::size_t l = 0; l < comes.size(); ++l)
            if (comes[l] && !Has(to.glyph.layers[l], magic->tag)) states[i + 1][l].opacity *= weight;
    }
    return frame;
}

} // namespace Glassier::Components
