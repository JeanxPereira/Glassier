#pragma once
// SwiftUI's contentTransition(.symbolEffect(.replace)) with its default options, as RenderBox plays it (Notes\RenderBox\SymbolReplace26B131.md
// and SymbolEffects26B131.md). Two symbols that differ in a slash or a badge alone keep the rest where it is, and the slash is drawn or the badge
// comes; a pair with strokes has the old one's drawn off and then the new one's drawn on; any other shrinks to a half and the new one grows from it.
// Open seams:
//   SymbolInterpolate        a symbol that changes inside an animation morphs on the Mac when nothing is asked; here it changes at once.
//   SymbolReplaceEnclosure   two symbols in the same circle or square (infer_replace_subtype's 7 and 8) keep it; here they go as any other pair.
//   SymbolReplaceCorners     strokes with keyframes ClipStroke does not take: a pair that would draw them changes at once.
#include <Glassier/Symbol/Glyph.h>

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace Glassier::Components {

// A replace that runs: the symbol it leaves, seconds since it began. What it goes to is the next one's symbol, or the one shown.
struct SymbolChange {
    std::string from;
    double elapsed = 0.0;
    bool operator==(const SymbolChange&) const = default;
};

// What a pair of symbols does (infer_replace_subtype).
enum class SymbolReplaceKind : std::uint8_t { Plain, AddSlash, RemoveSlash, AddBadge, RemoveBadge, ChangeBadge, Draw };

// The longest one takes, both symbols' strokes as long as they are ever drawn.
inline constexpr double SymbolReplaceLongest = 2.0 * (1.0 + 1.0 / 30.0);

// What a symbol's owner keeps of its replaces: each goes on beside a later one (Animator::add_animation).
class SymbolReplace {
public:
    void Start(std::string from, double now) { runs_.push_back({std::move(from), now}); }
    void Clear() { runs_.clear(); }
    // Those that may still run, the first begun first.
    std::vector<SymbolChange> At(double now) const;
    void Advance(double now);

private:
    std::vector<SymbolChange> runs_;   // `elapsed` the time each began
};

// A symbol with what its replace needs: how long each layer takes to be drawn, 0 for one that is no stroke.
struct SymbolDrawing {
    Symbol::MixedGlyph glyph;
    std::vector<double> durations;
    int groups = 1;
    bool drawable = true;   // no layer with keyframes that are not taken
};
SymbolDrawing MakeSymbolDrawing(Symbol::MixedGlyph glyph);

SymbolReplaceKind SymbolReplaceKindOf(const SymbolDrawing& from, const SymbolDrawing& to);

// How long the replace of one by the other runs.
double SymbolReplaceDuration(const SymbolDrawing& from, const SymbolDrawing& to);

// `symbols`, each change's `from` and then the symbol shown, under the changes.
struct SymbolReplaceFrame {
    std::vector<std::vector<Symbol::LayerState>> states;   // of each symbol's layers; empty for a symbol that is gone
    // The last two symbols' layers in one order, where the newest change keeps what they share: a pair is one layer, `weight` of it the new one's.
    struct Joined {
        std::optional<std::size_t> from, to;
    };
    std::vector<Joined> joined;
    double weight = 1.0;
};
SymbolReplaceFrame SymbolReplaceStates(std::span<const SymbolDrawing* const> symbols, std::span<const SymbolChange> changes);

} // namespace Glassier::Components
