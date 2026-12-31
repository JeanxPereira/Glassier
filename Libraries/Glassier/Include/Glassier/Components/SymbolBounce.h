#pragma once
// SwiftUI's BounceSymbolEffect with its default options (up, by layer) as RenderBox plays it (Notes\SwiftUI\SliderEnds26B131.md):
// -[RBSymbolAnimator addAnimation:options:] makes it animation type 3, bounce_keyframes scales each symbol layer about its anchor
// 1.0 -> 1.25 over 0.2167 s, 1.25 -> 0.909 over 0.2167 s, 0.909 -> 1.0 over the 0.2667 s left of the 0.7 s (local_duration), on the
// cubic curves (0.55, 0, 0.67, 1), (0.45, 0, 0.67, 1) and (0.25, 0, 0.55, 1) of curve_defs. What is not read, named where it is taken:
//   SymbolBounceLayers   the symbols' layer counts: each is drawn as one layer, so no layer starts late (the stagger is
//                        min(0.15 / (n - 1), 0.05) a layer, every layer ending at 0.7 s).
//   SymbolBounceAnchor   each layer's anchor: the symbol's centre.
//   SymbolBounceRetrigger a bounce asked while one runs: it starts again.
#include <optional>

namespace Glassier::Components {

inline constexpr double SymbolBounceDuration = 0.7;

// The up bounce's scale `t` seconds after it began (1 before and after).
double SymbolBounceScale(double t);

// One symbol's bounces: started at a time, its scale at another.
class SymbolBounce {
public:
    void Start(double now) { begin_ = now; }
    double Scale(double now) const { return begin_ ? SymbolBounceScale(now - *begin_) : 1.0; }
    bool Animating(double now) const { return begin_ && now - *begin_ < SymbolBounceDuration; }

private:
    std::optional<double> begin_;
};

} // namespace Glassier::Components
