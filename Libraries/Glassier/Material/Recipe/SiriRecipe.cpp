// The Siri glass (SiriRecipe.h). Judged: Glassier-Evidence\Tools\Glass\SiriRecipeCases.py.
#include "RegularRecipeInternal.h"

#include "Material/Recipe/ClearRecipe.h"
#include <Glassier/Material/SiriRecipe.h>

#include <bit>
#include <cstring>

namespace Glassier::Material::Recipe {

namespace {

//@own: the context's subvariant as the recipe compares it, its kind and whether it is named
std::uint32_t SubvariantOf(const ParametersContext& context) {
    const std::uint8_t* tag = context.Bytes + ContextSubvariant;
    return Load<std::uint16_t>(tag, 0) | (std::uint32_t(tag[2]) << 16);
}

// _Glass.Subvariant.Kind.listening (10, SiriModifier's test) and compose (15, ComposeCondition 0x195F2EB9C), named.
constexpr std::uint32_t kListening = 0x1000A, kCompose = 0x1000F;

// The Environment's dimensions as the regular glass reads them: 48 when absent or fixed, else the minimum distance, or the second
// (+152) when present.
//@re D DesignLibrary sub_195F30B54
double DimensionOf(const ParametersContext& context) {
    const std::uint8_t* dimensions = context.Bytes + EnvironmentDimensions;
    if (dimensions[25] == 1) return 48.0;
    double dimension = dimensions[8] == 1 ? 48.0 : Load<double>(dimensions, 0);
    if (dimensions[24] != 1) dimension = Load<double>(dimensions, 16);
    return dimension;
}

// One of the Siri highlights' first two blocks over one group of a highlights image (group 1 at +0, group 2 at +120): a light of
// width `width`, white, at 80 degrees, and the group's last angle.
//@re D DesignLibrary sub_195F2F530
void SiriHighlightsBlock(std::uint8_t* h, double width, double secondAngle) {
    Store<double>(h, 16, width);
    Store<float>(h, 24, 1.0f);
    Store<std::uint64_t>(h, 32, 0x3FF657184AE74487ULL); // 80 degrees (xmmword_195FAEC40)
    Store<double>(h, 40, 0.75);
    Store<double>(h, 48, 0.5);
    Store<float>(h, 56, 0.0f);
    Store<float>(h, 60, 1.0f);
    Store<float>(h, 64, 1.0f);
    std::memset(h + 68, 0, 16);
    h[84] = 1;
    const float white[4] = {1.0f, 1.0f, 1.0f, 1.0f};
    std::memcpy(h + 88, white, 16);
    h[104] = 0;
    std::memset(h + 108, 0, 16);
    h[124] = 1;
    Store<double>(h, 128, secondAngle);
}

// The highlights of the Parameters to edit: their image, or the zero one (its six colours nil) when they are nil.
//@re D DesignLibrary sub_195F2F530
void HighlightsImage(const std::uint8_t* p, std::uint8_t* out) {
    if (OptionalHighlightsCase(p + ParametersHighlights) == 1) {
        std::memset(out, 0, 269);
        for (const std::size_t nil : {84, 104, 124, 204, 224, 244}) out[nil] = 1;
        return;
    }
    std::memcpy(out, p + ParametersHighlights, 269);
}

// An edited image back into the Parameters: nil when it equals the zero one (sub_195ED8068, sub_195E7D8D4).
//@re D DesignLibrary sub_195F2F530
void StoreHighlights(std::uint8_t* p, const std::uint8_t* image) {
    alignas(8) std::uint8_t zero[269] = {};
    for (const std::size_t nil : {84, 104, 124, 204, 224, 244}) zero[nil] = 1;
    if (HighlightsEqual(image, zero)) HighlightsNil(p + ParametersHighlights);
    else std::memcpy(p + ParametersHighlights, image, 269);
}

} // namespace

// The refraction, blur, face and dark specular of the Siri glass over the regular one; the ring shadow off. The listening glass (or the
// context's byte +44 at 2) is the orb's, with its own lensing and ring shadow: a seam.
//@re D DesignLibrary DesignLibrary_GlassRecipes_SiriRecipe_anon_SiriModifier_Schema_method5
void SiriModifier(Spec& spec, const ParametersContext& context, Seams&) {
    std::uint8_t* s = spec.Bytes;
    static constexpr std::uint8_t kScale[16] = {0x00, 0x00, 0x00, 0x3f};                                                    // xmmword_195FA3790
    static constexpr std::uint8_t kBlur[16] = {0x00, 0x00, 0x40, 0x3f, 0, 0, 0, 0, 0x00, 0x00, 0x40, 0x3f, 0x00, 0x00, 0x80, 0x3f};  // xmmword_195FAEC50
    std::memcpy(s, kScale, 16);
    Store<std::uint64_t>(s, 440, 0xBFE70A3D70A3D70AULL);
    Store<std::uint64_t>(s, 416, 0x3FD999999999999AULL);
    Store<std::uint64_t>(s, 488, 0x3FD999999999999AULL);
    Store<std::uint64_t>(s, 464, 0x3FD999999999999AULL);
    Store<std::uint32_t>(s, 512, 0x3F800000u);
    Store<std::uint64_t>(s, 360, 0x41000000u);
    std::memset(s + 368, 0, 34);
    std::memcpy(s + 308, kBlur, 16);
    Store<std::uint32_t>(s, 324, 0xC2700000u);
    s[328] = 0;
    Store<std::uint32_t>(s, 332, 0xBF800000u);
    s[336] = 0;
    Store<std::uint32_t>(s, 340, 0);
    s[344] = 0;
    Store<std::uint32_t>(s, 348, 0);
    s[352] = 0;
    Store<std::uint32_t>(s, 404, 0);
    s[408] = 1;
    Store<std::uint32_t>(s, 676, 0x3DCCCCCDu);
    Store<std::uint64_t>(s, 680, 0x3FA000003F800000ULL);
    std::memset(s + 688, 0, 16);
    s[704] = 1;
    std::memset(s + 708, 0, 16);
    s[724] = 1;
    std::memset(s + 728, 0, 16);
    Store<std::uint64_t>(s, 748, 0x3F8000003F800000ULL);
    s[744] = 1;
    std::memset(s + 520, 0, 42);   // the edge bleed, off
    std::memset(s + 40, 0, 42);
    const double pixel = Load<double>(context.Bytes, EnvironmentPixelLength);
    Store<double>(s, 1224, pixel < 0.5 ? pixel * 1.6 : pixel);
    Store<std::uint64_t>(s, 1232, 0x3FF4F1A6C638D03FULL);   // 75 degrees
    Store<std::uint64_t>(s, 1240, 0x3FF4F1A6C638D03FULL);
    Store<double>(s, 1264, pixel < 0.5 ? -0.3 : -0.25);
    Store<std::uint64_t>(s, 1248, 0x3FD999999999999AULL);
    Store<std::uint64_t>(s, 1256, 0);
    Store<std::uint64_t>(s, 1172, 0x3F0000003F400000ULL);
    if (!(SubvariantEqual(SubvariantOf(context), kListening) || context.Bytes[44] == 2)) {
        Store<std::uint32_t>(s, 1208, 0);
        return;
    }
    // The listening glass (the island's orb): its backdrop, face and blur fill, the second lensing unless the wave's personality is
    // thinking (the island's listening wave is attending), and the ring shadow of the orb's size.
    Store<float>(s, 0, 0.99f);
    Store<std::uint32_t>(s, 304, 0);
    Store<std::uint64_t>(s, 1168, 0);
    Store<std::uint32_t>(s, 1176, 0);
    const float face[4] = {0.0f, 0.0f, 1.0f, 1.0f};
    std::memcpy(s + 672, face, 16);
    Store<double>(s, 1544, 0.25);
    Store<std::uint64_t>(s, 1552, 0xBFDCCCCCCCCCCCCDULL);
    std::memset(s + 1560, 0, 48);
    Store<float>(s, 1608, 0.0f);
    Store<float>(s, 1612, 1.0f);
    const double scale = DimensionOf(context) / 105.0;
    Store<double>(s, 1184, 32.0 * scale);
    Store<double>(s, 1192, 12.0 * scale);
    Store<double>(s, 1200, 12.0 * scale);
    Store<std::uint32_t>(s, 1208, 0x3ECCCCCDu);
    Store<std::uint64_t>(s, 1216, 0);
}

// The listening glass's highlights: two lights, white at 80 degrees and of width 4 x dimensions / 719,
// the first group's last angle 140 degrees and the second's 130, and a third block that sets the tail (16, 0.65, 0.15). Each block
// edits the image and stores it back, nil when it equals the zero one. Any other subvariant: no change.
//@re D DesignLibrary sub_195F2F530
void SiriHighlightsModifier(Parameters& parameters, const ParametersContext& context) {
    if (!SubvariantEqual(SubvariantOf(context), kListening)) return;
    std::uint8_t* p = parameters.Bytes;
    const std::uint8_t* dimensions = context.Bytes + EnvironmentDimensions;
    const double width = (dimensions[25] == 1 || dimensions[8] == 1) ? std::bit_cast<double>(0x3FD11724AC54071FULL)
                                                                     : DimensionOf(context) / 719.0 * 4.0;
    alignas(8) std::uint8_t image[269];
    HighlightsImage(p, image);
    SiriHighlightsBlock(image, width, std::bit_cast<double>(0x40038C35418A5BF6ULL)); // 140 degrees
    StoreHighlights(p, image);
    HighlightsImage(p, image);
    SiriHighlightsBlock(image + 120, width, std::bit_cast<double>(0x400226C3BCDBE7AEULL)); // 130 degrees
    StoreHighlights(p, image);
    HighlightsImage(p, image);
    Store<float>(image, 256, 16.0f);
    Store<float>(image, 260, std::bit_cast<float>(0x3F266666u));
    Store<float>(image, 264, std::bit_cast<float>(0x3E19999Au));
    StoreHighlights(p, image);
}

// The gradient along the shape's contour (the compare chain 0x195f3083c..0x195f30b20): sRGB black from a position, one alpha to
// another, at an angle of pi. Listening (10) from 0.5, whole to clear; thinking (11) and spotlightField (13) whole to half;
// searchResults (14) half to a fifth; the kinds below 10 and response (12) whole to a fifth. Compose (15) and the kinds past it are
// seams.
//@re D DesignLibrary DesignLibrary_GlassRecipes_SiriRecipe_anon_SiriContourGradientModifier_Schema_method5
void SiriContourGradientModifier(Parameters& parameters, const ParametersContext& context, Seams& seams) {
    std::uint8_t* p = parameters.Bytes + ParametersContourGradient;
    const std::uint32_t named = SubvariantOf(context);
    const std::uint32_t kind = named & 0xFFFFu;
    if ((named >> 16) != 1 || kind >= 15) {
        seams.Hit("SiriContourGradientModifier: compose, the kinds past it, or no subvariant");
        return;
    }
    float position = 0.0f, from = 1.0f, to = std::bit_cast<float>(0x3E4CCCCDu);
    if (kind == 10) position = 0.5f, to = 0.0f;
    else if (kind == 11 || kind == 13) to = 0.5f;
    else if (kind == 14) from = 0.5f;
    const float colors[9] = {position, 0.0f, 0.0f, 0.0f, from, 0.0f, 0.0f, 0.0f, to};
    std::memcpy(p, colors, sizeof colors);
    Store<std::uint64_t>(p, 40, 0x400921FB54442D18ULL);
    Store<float>(p, 48, 1.0f);
    p[52] = 0;
}

// The regular base without its adaptivity; then the Parameters' steps. With no Siri wave given the wave modifier keeps the nil value,
// and the highlights modifier is the listening glass's; the legacy steps change nothing in an active window at standard contrast.
//@own: the schemas' steps in their order (0x195FC1A3C, 0x195FC1A64), as the generic _Recipe runs them
bool SiriRecipeParameters(const ParametersContext& context, Parameters& result, Seams& seams) {
    if (SubvariantEqual(SubvariantOf(context), kCompose)) seams.Hit("SiriRecipe: the compose glass (ComposeModifier, ComposeHighlightsModifier)");
    Spec spec = DefaultSpec();
    RegularBase(spec, context, seams);
    RegularDiffusionAmount(spec, context, seams);
    if (InactiveCondition(1, context)) seams.Hit("SiriRecipe.Inactive: the window is not the active one");
    if (ReducedTransparencyCondition(context)) seams.Hit("ApplyAdaptivityReducedTransparency and ApplyLegacyAXReducedTransparency");
    if (IncreaseContrastCondition(context)) seams.Hit("ApplyAdaptivityIncreasedContrast (0x195EF7D88)");
    ApplyAccessibility(spec, context, false, true, true, seams);
    SiriModifier(spec, context, seams);
    result = Parameters{};
    if (!GlassSpecToParameters(spec, context, result)) seams.Hit("SpecToParameters: the adaptivity edit sub_195EEBA24 (options bit 8)");
    ApplyPostProcessing(result, context, seams);
    SiriHighlightsModifier(result, context);
    SiriContourGradientModifier(result, context, seams);
    ApplyLegacySubvariant(result, context, seams);
    DisableUncessaryLayers(result, context, seams);
    return seams.Reached.empty();
}

} // namespace Glassier::Material::Recipe
