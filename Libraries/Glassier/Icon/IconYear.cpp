#include "Icon/IconYear.h"

#include <array>
#include <numbers>

namespace Glassier::Icon {

namespace {

constexpr double kPi = std::numbers::pi, kDegree = kPi / 180.0;

// The lights of an icon's plate and of its glyphs, in the order they are drawn: the key light, sharp and diffuse, the fill light across from
// it, the dark ones at its sides, the rim.
constexpr std::array<EdgeLight, 6> kPlate27{{{1.1, 0.2, -1, 10, 0, 0, 0, 2 * kPi / 3, 0.5, 0, 0.75},
                                             {1.1, 0.5, -1, 40, 0, 0, 0, kPi / 2, 0.08, 0, 1},
                                             {1.1, 0.2, -1, 10, 0, 0, 0, 2 * kPi / 3, 0.5, kPi, 0.75},
                                             {1.1, 0.25, -1, 40, 0, 0, 0, kPi / 2, 0.08, kPi, 1},
                                             {0, 0.2, -1, 10, 0, 0, 0, kPi / 3, 0.5, kPi / 2, 0.75},
                                             {0, 0.2, -1, 10, 0, 0, 0, kPi / 3, 0.5, -kPi / 2, 0.75}}};
constexpr std::array<EdgeLight, 6> kPlateClear27{{{1, 1.25, -1, 10, 0, 0, 0, 5 * kPi / 9, 0.5, 0, 0.75},
                                                  {1, 0.5, -1, 44, 0, 0, 0, kPi / 4, 0.5, 0, 1},
                                                  {1, 1.25, -1, 10, 0, 0, 0, 5 * kPi / 9, 0.5, kPi, 0.75},
                                                  {1, 0.5, -1, 44, 0, 0, 0, kPi / 4, 0.5, kPi, 1},
                                                  {0, 0.1, -1, 8, 0, 0, 0, 65 * kDegree, 0.5, kPi / 2, 0.75},
                                                  {0, 0.1, -1, 8, 0, 0, 0, 65 * kDegree, 0.5, -kPi / 2, 0.75}}};
constexpr std::array<EdgeLight, 4> kPlateScreened27{{{1, 0.7, -1, 10, 0, 0, 0, 5 * kPi / 9, 0.5, 0, 0.75},
                                                     {1, 0.3, -1, 44, 0, 0, 0, kPi / 4, 0.5, 0, 1},
                                                     {1, 0.7, -1, 10, 0, 0, 0, 5 * kPi / 9, 0.5, kPi, 0.75},
                                                     {1, 0.3, -1, 44, 0, 0, 0, kPi / 4, 0.5, kPi, 1}}};
constexpr std::array<EdgeLight, 6> kGlyph27{{{1, 1, -1, 6, 1, 0, 0, kPi / 2, 0.5, 0, 0.75},
                                             {1, 1, -1, 24, 4, 0, 0, kPi / 3, 0.08, 0, 1},
                                             {1, 1, -1, 6, 1, 0, 0, kPi / 3, 0.5, kPi, 0.75},
                                             {1, 1, -1, 24, 4, 0, 0, kPi / 3, 0.08, kPi, 1},
                                             {0, 1, 0.9, 6, 1, 0, 0, kPi / 2, 0.2, kPi / 2, 0.75},
                                             {0, 1, 0.9, 6, 1, 0, 0, kPi / 2, 0.2, -kPi / 2, 0.75}}};

constexpr std::array<EdgeLight, 3> kPlate26{{{1.1, 0.6, -1, 22, 0, 0, 0, 78 * kDegree, 0.5, 0, 1},
                                             {1.1, 0.4, -1, 22, 0, 0, 0, 65 * kDegree, 0.5, kPi, 1},
                                             {1, 0.08, -1, 22, 0, 0, 0, kPi, 0.5, 0, 1}}};
constexpr std::array<EdgeLight, 3> kPlateDim26{{{1.1, 0.4, -1, 22, 0, 0, 0, 78 * kDegree, 0.5, 0, 1},
                                                {1.1, 0.25, -1, 22, 0, 0, 0, 65 * kDegree, 0.5, kPi, 1},
                                                {1, 0.05, -1, 22, 0, 0, 0, kPi, 0.5, 0, 1}}};
//@own: 26's two lights of a glyph, which three sets have with other opacities
constexpr std::array<EdgeLight, 2> Glyph26(double key, double rim) {
    return {{{1, key, -1, 12, 0, 6, 1, 3 * kPi / 5, 0.5, 0, 0.8}, {1, rim, -1, 12, 0, 6, 1, 2 * kPi, 0.5, 0, 0.8}}};
}
constexpr std::array<EdgeLight, 2> kGlyph26 = Glyph26(0.3, 0.08), kGlyphBright26 = Glyph26(0.2, 0.04);

} // namespace

//@re D IconRendering ICRRenderingParameters.Highlights
std::span<const EdgeLight> IconYear::Plate(LightSet set) const {
    if (year26) return set == LightSet::Dim ? kPlateDim26 : kPlate26;
    if (set == LightSet::Clear) return kPlateClear27;
    if (set == LightSet::Screened) return kPlateScreened27;
    return kPlate27;
}

//@re D IconRendering ICRRenderingParameters.Highlights
std::span<const EdgeLight> IconYear::Glyph(LightSet set) const {
    if (!year26) return kGlyph27;
    return set == LightSet::Bright ? kGlyphBright26 : kGlyph26;
}

//@re D IconRendering ICRRenderingParameters
const IconYear& IconYearOf(bool year26) {
    static constexpr IconYear k27{.year26 = false,
                                  .lightFrom = 0,
                                  .lightsMoveColor = true,
                                  .dimByLightest = false,
                                  .plateByAppearance = false,
                                  .lightTop = 1.0,
                                  .lightBottom = 245.0 / 255.0,
                                  .darkTop = 31.0 / 255.0,
                                  .darkBottom = 15.0 / 255.0,
                                  .gradientBase = 0,
                                  .gradientDim = 0.04,
                                  .gradientMidDim = 0.08,
                                  .gradientMidBright = 0.15,
                                  .gradientBright = -0.05,
                                  .refraction = 640,
                                  .nearestField = true,
                                  .shadowX = 0,
                                  .shadowY = 32,
                                  .shadowBlur = 64 * 0.3,
                                  .shadowRing = 16,
                                  .shadowVibrant = 0.75,
                                  .shadowNeutral = 0.375,
                                  .shadowBrightness = 0.75,
                                  .shadowBlend = IconBlend::Multiply,
                                  .shadowOnDim = IconBlend::Normal,
                                  .shadowOverContent = true,
                                  .shadowOfOpaqueFill = true,
                                  .glowRadius = 0,
                                  .glowOpacity = 0,
                                  .simpleTranslucency = true,
                                  .systemFillsWholeCanvas = true,
                                  .paintsHiddenFills = false,
                                  .tintsPlateLights = true,
                                  .clearLooks = true};
    static constexpr IconYear k26{.year26 = true,
                                  .lightFrom = -kPi / 4,
                                  .lightsMoveColor = false,
                                  .dimByLightest = true,
                                  .plateByAppearance = true,
                                  .lightTop = 1.0,
                                  .lightBottom = 0.925,
                                  .darkTop = 49.0 / 255.0,
                                  .darkBottom = 20.0 / 255.0,
                                  .gradientBase = 0.3,
                                  .gradientDim = 0.2,
                                  .gradientMidDim = 0.25,
                                  .gradientMidBright = 0.3,
                                  .gradientBright = -0.1,
                                  .refraction = 0,
                                  .nearestField = false,
                                  .shadowX = 16,
                                  .shadowY = 16,
                                  .shadowBlur = 64 * 0.35,
                                  .shadowRing = 0,
                                  .shadowVibrant = 0.5,
                                  .shadowNeutral = 0.1,
                                  .shadowBrightness = 1,
                                  .shadowBlend = IconBlend::PlusDarker,
                                  .shadowOnDim = IconBlend::PlusDarker,
                                  .shadowOverContent = false,
                                  .shadowOfOpaqueFill = false,
                                  .glowRadius = 42.38,
                                  .glowOpacity = 0.03,
                                  .simpleTranslucency = false,
                                  .systemFillsWholeCanvas = false,
                                  .paintsHiddenFills = true,
                                  .tintsPlateLights = false,
                                  .clearLooks = false};
    return year26 ? k26 : k27;
}

} // namespace Glassier::Icon
