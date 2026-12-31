// A glass's look as values, read from Parameters and laid over them (GlassLook.h). The offsets are the sections' as BackgroundFilter.cpp and
// the composer's highlight layer (GlassRecipe.cpp) read them.
#include "RecipeInternal.h"

#include <Glassier/Material/GlassLook.h>
#include <Glassier/Material/RegularRecipe.h>

#include <algorithm>
#include <cmath>
#include <numbers>

namespace Glassier::Material::Recipe {

namespace {

constexpr double kDegree = std::numbers::pi / 180.0;
// The sides of the highlights: the key's values, then the fill's.
constexpr std::size_t kKeySide = 16, kFillSide = 136;
// The composer hides both lights when the key's opacity is under 0x39B504F3 (HighlightsLayer).
constexpr double kLeastKeyOpacity = 0.0004;

//@own: a linear component encoded as sRGB, ResolvedSRGB's inverse
float Encoded(float linear) {
    const float x = std::clamp(linear, 0.0f, 1.0f);
    return x <= 0.0031308f ? x * 12.92f : 1.055f * std::pow(x, 1.0f / 2.4f) - 0.055f;
}

//@own: black, white, saturation, then the fill at `fill` with its nil byte 16 after it
GlassLevels LevelsAt(const std::uint8_t* section, std::size_t levels, std::size_t fill) {
    GlassLevels out;
    out.black = Load<float>(section, levels), out.white = Load<float>(section, levels + 4), out.saturation = Load<float>(section, levels + 8);
    if (section[fill + 16] != 0) return out;
    out.colour = {Encoded(Load<float>(section, fill)), Encoded(Load<float>(section, fill + 4)), Encoded(Load<float>(section, fill + 8)), 1.0f};
    out.amount = Load<float>(section, fill + 12);
    return out;
}

//@own: LevelsAt's inverse, a fill of no amount absent
void PutLevels(std::uint8_t* section, std::size_t levels, std::size_t fill, const GlassLevels& value) {
    Store<float>(section, levels, static_cast<float>(value.black));
    Store<float>(section, levels + 4, static_cast<float>(value.white));
    Store<float>(section, levels + 8, static_cast<float>(value.saturation));
    const bool filled = value.amount > 0.0;
    const ResolvedColor colour = filled ? ResolvedSRGB(value.colour.r, value.colour.g, value.colour.b, static_cast<float>(value.amount)) : ResolvedColor{};
    std::memcpy(section + fill, &colour, sizeof colour);
    section[fill + 16] = filled ? 0 : 1;
}

//@own: one light of the highlights, its angle 112 after the side's start
GlassRimLight LightAt(const std::uint8_t* side) {
    return {Load<float>(side, 8), Load<double>(side, 0), Load<double>(side, 16) / kDegree, Load<double>(side, 112) / kDegree, Load<double>(side, 32)};
}

//@own: a float field from a look's value
void PutFloat(std::uint8_t* section, std::size_t at, double value) { Store<float>(section, at, static_cast<float>(value)); }

} // namespace

//@own: each section's values where it is present
GlassLook GlassLookOf(const Parameters& parameters) {
    const std::uint8_t* p = parameters.Bytes;
    GlassLook look;
    if (const std::uint8_t* s = p + ParametersBlur; s[40] != 1) {
        look.blurRadius = Load<float>(s, 0) * 0.5, look.blurOpacity = Load<float>(s, 36);
        for (std::size_t i = 0; i < 4; ++i) look.blurDepths[i] = Load<float>(s, 4 + 4 * i), look.blurShares[i] = Load<float>(s, 20 + 4 * i);
    }
    if (const std::uint8_t* s = p + ParametersRefraction; s[52] != 1) {
        look.refractionDepth = Load<double>(s, 0), look.refraction = Load<double>(s, 8);
        look.outerRefractionDepth = Load<double>(s, 16), look.outerRefraction = Load<double>(s, 24);
        look.outerRefractionRange = {Load<double>(s, 32), Load<double>(s, 40)};
        look.outerRefractionOpacity = Load<float>(s, 48);
    }
    if (const std::uint8_t* s = p + ParametersFace; s[84] != 1) look.bodyOpacity = Load<float>(s, 0), look.body = LevelsAt(s, 4, 16);
    if (const std::uint8_t* s = p + ParametersEdgeBleed; s[105] != 2) {
        look.bleed = Load<double>(s, 0), look.bleedDepth = Load<double>(s, 8), look.bleedBlur = Load<double>(s, 16);
        look.bleedOpacity = Load<float>(s, 24), look.bleedRange = {Load<float>(s, 28), Load<float>(s, 32)};
        look.bleedLevels = LevelsAt(s, 36, 48), look.bleedDarkens = s[105] != 0;
    }
    if (const std::uint8_t* s = p + ParametersBlurFill; s[16] != 1)
        look.veilRadius = Load<float>(s, 0) * 0.5, look.veilLighten = Load<float>(s, 4), look.veilDarken = Load<float>(s, 8), look.veilNormal = Load<float>(s, 12);
    if (const std::uint8_t* s = p + ParametersHighlights; OptionalHighlightsCase(s) == 0) {
        look.key = LightAt(s + kKeySide), look.fill = LightAt(s + kFillSide);
        look.rimGain = Load<float>(s, 0), look.rimInset = Load<double>(s, 8), look.rimSoftness = Load<double>(s, kKeySide + 24);
        // The recipe lights the rim by its dodge fill, after the normal one.
        look.rim = LevelsAt(s + kKeySide, 40, 72);
        look.rimGlowWidth = Load<float>(s, 256), look.rimGlowSpread = Load<float>(s, 260), look.rimGlow = Load<float>(s, 264);
    }
    if (const std::uint8_t* s = p + ParametersDarkSpecular; s[56] != 1) {
        look.darkRimWidth = Load<double>(s, 0), look.darkRimAngle = Load<double>(s, 8) / kDegree;
        look.darkRimSpreadHDR = Load<double>(s, 16) / kDegree, look.darkRimSpread = Load<double>(s, 24) / kDegree, look.darkRimFalloff = Load<double>(s, 32);
        look.darkRimOffset = Load<double>(s, 40), look.darkRim = -Load<double>(s, 48);
    }
    if (const std::uint8_t* s = p + ParametersRingShadow; s[40] != 1) {
        look.ringOffset = Load<double>(s, 0), look.ringWidth = Load<double>(s, 8), look.ringBlur = Load<double>(s, 16);
        look.ringOpacity = Load<float>(s, 24), look.ringInside = Load<double>(s, 32);
    }
    if (const std::uint8_t* s = p + ParametersShadow; OptionalShadowCase(s) == 0) {
        look.shadowX = Load<double>(s, 0), look.shadowY = Load<double>(s, 8);
        look.shadowPull = Load<double>(s, 16), look.shadowPullDepth = Load<double>(s, 24), look.shadowSpread = Load<double>(s, 32);
        look.shadowPictureBlur = Load<double>(s, 40), look.shadowRadius = Load<double>(s, 48);
        look.shadow = LevelsAt(s, 56, 68), look.shadowOpacity = Load<float>(s, 128), look.shadowPicture = Load<double>(s, 136);
    }
    return look;
}

//@own: GlassLookOf's inverse, each section made present
void ApplyGlassLook(const GlassLook& look, Parameters& parameters) {
    std::uint8_t* const p = parameters.Bytes;
    {
        std::uint8_t* const s = p + ParametersBlur;
        PutFloat(s, 0, look.blurRadius * 2.0), PutFloat(s, 36, look.blurOpacity);
        for (std::size_t i = 0; i < 4; ++i) PutFloat(s, 4 + 4 * i, look.blurDepths[i]), PutFloat(s, 20 + 4 * i, look.blurShares[i]);
        s[40] = 0;
    }
    {
        std::uint8_t* const s = p + ParametersRefraction;
        Store<double>(s, 0, look.refractionDepth), Store<double>(s, 8, look.refraction);
        Store<double>(s, 16, look.outerRefractionDepth), Store<double>(s, 24, look.outerRefraction);
        Store<double>(s, 32, look.outerRefractionRange[0]), Store<double>(s, 40, look.outerRefractionRange[1]);
        PutFloat(s, 48, look.outerRefractionOpacity);
        s[52] = 0;
    }
    {
        std::uint8_t* const s = p + ParametersFace;
        if (s[84] == 1) std::memcpy(s, DefaultFaceEffects(), 84);
        PutFloat(s, 0, look.bodyOpacity), PutLevels(s, 4, 16, look.body);
        s[84] = 0;
    }
    {
        std::uint8_t* const s = p + ParametersEdgeBleed;
        if (s[105] == 2) std::memset(s, 0, 106), s[84] = s[104] = 1;
        Store<double>(s, 0, look.bleed), Store<double>(s, 8, look.bleedDepth), Store<double>(s, 16, look.bleedBlur);
        PutFloat(s, 24, look.bleedOpacity), PutFloat(s, 28, look.bleedRange[0]), PutFloat(s, 32, look.bleedRange[1]);
        PutLevels(s, 36, 48, look.bleedLevels);
        s[105] = look.bleedDarkens ? 1 : 0;
    }
    {
        std::uint8_t* const s = p + ParametersBlurFill;
        PutFloat(s, 0, look.veilRadius * 2.0), PutFloat(s, 4, look.veilLighten), PutFloat(s, 8, look.veilDarken), PutFloat(s, 12, look.veilNormal);
        s[16] = 0;
    }
    {
        std::uint8_t* const s = p + ParametersHighlights;
        if (OptionalHighlightsCase(s) != 0) {
            std::memset(s, 0, 269);
            for (const std::size_t side : {kKeySide, kFillSide}) s[side + 68] = s[side + 108] = 1;
        }
        PutFloat(s, 0, look.rimGain), Store<double>(s, 8, look.rimInset);
        for (const bool key : {true, false}) {
            const GlassRimLight& light = key ? look.key : look.fill;
            std::uint8_t* const side = s + (key ? kKeySide : kFillSide);
            const bool lit = look.key.opacity > 0.0 || look.fill.opacity > 0.0;
            Store<double>(side, 0, light.width), PutFloat(side, 8, key && lit ? std::max(light.opacity, kLeastKeyOpacity) : light.opacity);
            Store<double>(side, 16, light.spread * kDegree), Store<double>(side, 24, look.rimSoftness), Store<double>(side, 32, light.falloff);
            // One set of levels for both: the composer draws them as one layer only when they are the same.
            PutLevels(side, 40, 72, look.rim);
            Store<double>(side, 112, light.angle * kDegree);
        }
        PutFloat(s, 256, look.rimGlowWidth), PutFloat(s, 260, look.rimGlowSpread), PutFloat(s, 264, look.rimGlow);
        s[268] = 0;
    }
    {
        std::uint8_t* const s = p + ParametersDarkSpecular;
        const double values[7] = {look.darkRimWidth, look.darkRimAngle * kDegree, look.darkRimSpreadHDR * kDegree, look.darkRimSpread * kDegree,
                                  look.darkRimFalloff, look.darkRimOffset, -look.darkRim};
        std::memcpy(s, values, sizeof values);
        s[56] = 0;
    }
    {
        std::uint8_t* const s = p + ParametersRingShadow;
        Store<double>(s, 0, look.ringOffset), Store<double>(s, 8, look.ringWidth), Store<double>(s, 16, look.ringBlur);
        PutFloat(s, 24, look.ringOpacity), Store<double>(s, 32, look.ringInside);
        s[40] = 0;
    }
    {
        std::uint8_t* const s = p + ParametersShadow;
        if (OptionalShadowCase(s) != 0) std::memset(s, 0, 144), s[104] = s[124] = 1;
        Store<double>(s, 0, look.shadowX), Store<double>(s, 8, look.shadowY);
        Store<double>(s, 16, look.shadowPull), Store<double>(s, 24, look.shadowPullDepth), Store<double>(s, 32, look.shadowSpread);
        Store<double>(s, 40, look.shadowPictureBlur), Store<double>(s, 48, look.shadowRadius);
        PutLevels(s, 56, 68, look.shadow), PutFloat(s, 128, look.shadowOpacity), Store<double>(s, 136, look.shadowPicture);
        ShadowPresent(s);
    }
}

} // namespace Glassier::Material::Recipe
