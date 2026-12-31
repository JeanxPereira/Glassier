#pragma once

#include <array>

// The fit of a rounded rectangle under a Gaussian that emit_shadow_round_rect evaluates (QuartzCore 26B131, 0x18e10e5c8 and 0x18e10e780;
// Glassier-Evidence Notes/QuartzCore/LayerShadow26B131.md, Path 2): five numbers of the corner radius over the sigma, for a circular corner
// and for a continuous one. The window server's shadow is the same function (WindowShadow.h).
namespace Glassier::Material {

// c0..c10 of each number, the circular corner first.
extern const std::array<std::array<std::array<float, 11>, 5>, 2> kShadowTerms;
// a, b and c of each, past a ratio of 20: a + b 2^(-ratio / c).
extern const std::array<std::array<std::array<float, 3>, 5>, 2> kShadowTails;

std::array<float, 5> ShadowFit(float ratio, bool continuous);
// The seven numbers rr_gaussian_image takes; `reach` is the corner's inset and 2.8 sigma (E).
std::array<float, 7> ShadowUniform(double radius, double sigma, double reach, bool continuous);

} // namespace Glassier::Material
