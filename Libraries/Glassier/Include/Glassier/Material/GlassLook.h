#pragma once

#include <Glassier/Material/SpecToParameters.h>
#include <Glassier/Types.h>

#include <array>

// The glass a recipe resolves to as values a person can change: read from a recipe's Parameters, edited, and laid over them again
// (GlassConfiguration::Look), so what draws it is the recipe's own path. Glassier's own: Apple's recipes give no such control. Lengths are
// points, angles degrees, colours straight sRGB; a colour's amount is the opacity of its fill, 0 for none.
namespace Glassier::Material::Recipe {

// A picture's levels and colour: its black and white points, its saturation (1 as it is), and a colour laid over it.
struct GlassLevels {
    double black = 0.0, white = 1.0, saturation = 1.0;
    Color colour{1.0f, 1.0f, 1.0f, 1.0f};
    double amount = 0.0;
    bool operator==(const GlassLevels&) const = default;
};

// One of the rim's two lights.
struct GlassRimLight {
    double opacity = 0.0;
    double width = 0.0;
    double spread = 0.0;    // how far round the shape it reaches from where it falls
    double angle = 0.0;     // turned from the recipe's direction
    double falloff = 0.0;
    bool operator==(const GlassRimLight&) const = default;
};

struct GlassLook {
    // The blur of what is behind: its radius, its opacity, and its share at each of four depths from the middle to the edge.
    double blurRadius = 0.0, blurOpacity = 1.0;
    std::array<double, 4> blurShares{}, blurDepths{};
    // The refraction: how far the picture is pulled (negative: inwards) and how deep from the edge; the outer one is a second picture
    // mixed in between two distances.
    double refraction = 0.0, refractionDepth = 0.0;
    double outerRefraction = 0.0, outerRefractionDepth = 0.0, outerRefractionOpacity = 0.0;
    std::array<double, 2> outerRefractionRange{};
    // The colours pulled apart by the refraction: QuartzCore's aberration inputs, which no text recipe sets.
    double dispersion = 0.0, dispersionDepth = 20.0, dispersionOffset = 0.0, dispersionAngle = 0.0;
    // The body: the picture inside through its levels, at an opacity.
    double bodyOpacity = 0.0;
    GlassLevels body;
    // The light from the picture's surroundings along the edge.
    double bleedOpacity = 0.0, bleed = 0.0, bleedDepth = 0.0, bleedBlur = 0.0;
    std::array<double, 2> bleedRange{};
    GlassLevels bleedLevels;
    bool bleedDarkens = false;
    // The second blur laid over the body.
    double veilRadius = 0.0, veilLighten = 0.0, veilDarken = 0.0, veilNormal = 0.0;
    // The rim: two lights opposite one another, drawn in the picture behind through one set of levels.
    GlassRimLight key, fill;
    double rimInset = 0.0, rimSoftness = 0.0, rimGain = 1.0;
    double rimGlowWidth = 0.0, rimGlowSpread = 0.0, rimGlow = 0.0;   // the diffuse light under it, as scales of its width, spread and amount
    GlassLevels rim;
    // The dark rim (the dark specular): a bias below 0 darkens the edge, above 0 lightens it.
    double darkRim = 0.0, darkRimWidth = 0.0, darkRimSpread = 0.0, darkRimAngle = 0.0, darkRimFalloff = 0.0, darkRimOffset = 0.0;
    double darkRimSpreadHDR = 0.0;   // the spread on a display with headroom; darkRimSpread is an SDR one's
    // The ring of shade inside the edge.
    double ringOpacity = 0.0, ringWidth = 0.0, ringBlur = 0.0, ringOffset = 0.0, ringInside = 0.0;
    // The shadow under the shape, and the picture seen in it.
    double shadowOpacity = 0.0, shadowRadius = 0.0, shadowX = 0.0, shadowY = 0.0, shadowSpread = 0.0;
    double shadowPicture = 0.0, shadowPull = 0.0, shadowPullDepth = 0.0, shadowPictureBlur = 0.0;
    GlassLevels shadow;

    bool operator==(const GlassLook&) const = default;
};

// The look of a glass's Parameters; a part they lack is one that draws nothing.
GlassLook GlassLookOf(const Parameters& parameters);
// The look laid over Parameters: every part it has is present and holds its values, the others stay as they are.
void ApplyGlassLook(const GlassLook& look, Parameters& parameters);

} // namespace Glassier::Material::Recipe
