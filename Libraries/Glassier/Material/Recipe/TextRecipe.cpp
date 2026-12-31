// The glass of a text (TextRecipe.h).
#include "RegularRecipeInternal.h"

#include <Glassier/Material/GlassMix.h>
#include "Material/Recipe/SidebarRecipe.h"
#include <Glassier/Material/TextRecipe.h>
#include <Glassier/Runtime/UnitCurve.h>
#include <Glassier/Text/FontFace.h>

#include <algorithm>
#include <bit>
#include <cmath>
#include <numbers>

namespace Glassier::Material::Recipe {

namespace {

constexpr std::size_t kEnvironmentTextDimensions = 96;   // the weight, the height, the size, its nil byte
constexpr std::size_t kEnvironmentLuminance = 124;       // a float, its nil byte

// A line of a weight or a height: a slope and a constant.
struct TextLine {
    double slope, constant;
    double At(double value) const { return value * slope + constant; }
};

// What the TextSpec of LegacyFrosted with V2TextDefaults holds that the conversion reads; the other two change what follows it.
struct TextSpec {
    Runtime::UnitCurveBezier heightCurve{0.5, 0.5, 1.0, 0.37};
    float blurRadius = 3.0f;
    float blurAmounts[4] = {0.5f, 1.0f, 0.5f, 1.0f};
    std::uint64_t blurDistances[4] = {0x13F000000ull, 0xBF800000ull, 0, 0};   // a Spec length: the float, its unit above
    TextLine refractionAmount[2] = {{-20.0, -50.0}, {-20.0, -50.0}};          // of the weight, of the height
    TextLine refractionHeight[2] = {{0.0, 6.0}, {0.0, 6.0}};
    float highlightOpacity = 1.0f;
    TextLine highlightHeight{0.0, 0.75};
    TextLine highlightSpread{10.0, 50.0};   // degrees
    float faceOpacity = 0.0f;
    float face[3] = {0.0f, 0.8f, 1.0f};     // the YCC of a light surround
    float edgeBleedScales[2] = {1.0f, 1.0f};
    double ringShadow[3] = {8.0, 4.0, 5.0};
};

// The glass at frost 0: hardly blurred, bent deeper, its highlights the whole height and wide.
//@re D DesignLibrary DesignLibrary_GlassRecipes_TextRegularClearSpec_Schema_method5
TextSpec TextClearSpec() {
    TextSpec spec;
    spec.blurRadius = 1.0f;
    spec.blurAmounts[0] = 0.0f, spec.blurAmounts[1] = 0.5f;
    for (TextLine& line : spec.refractionAmount) line = {-20.0, -80.0};
    spec.highlightHeight = {0.0, 1.0};
    spec.highlightSpread = {10.0, 80.0};
    spec.face[1] = 0.75f;
    return spec;
}

// The glass at frost 1: LegacyFrosted's under a blur of 10.
//@re D DesignLibrary DesignLibrary_GlassRecipes_TextRegularFrostedSpec_Schema_method5
TextSpec TextFrostedSpec() {
    TextSpec spec;
    spec.blurRadius = 10.0f;
    return spec;
}

// The highlights both sides wear, the same but for where they sit.
//@re D DesignLibrary sub_195EF28E0
void PutTextHighlight(std::uint8_t* side, const TextSpec& spec, double height) {
    const ResolvedColor dodge = ResolvedSRGB(0.6f, 0.6f, 0.6f, 1.0f);
    Store<double>(side, 0, spec.highlightHeight.At(height));
    Store<float>(side, 8, spec.highlightOpacity);
    Store<double>(side, 16, (height * spec.highlightSpread.slope + spec.highlightSpread.constant) * (std::numbers::pi / 180.0));
    Store<double>(side, 24, 0.7);
    Store<double>(side, 32, 0.5);
    Store<float>(side, 40, 0.4f);
    Store<float>(side, 44, 0.6f);
    Store<float>(side, 48, 1.5f);
    side[68] = 1;
    std::memcpy(side + 72, &dodge, sizeof dodge);
    side[108] = 1;
}

// The highlights: V2's headroom, the two sides, and the diffuse scales the V2 look sets (0x3F26666641000000, 0x3E19999A).
//@re D DesignLibrary sub_195EF28E0
void TextHighlights(const ParametersContext& context, const TextSpec& spec, double height, std::uint8_t* highlights, Seams& seams) {
    alignas(8) std::uint8_t defaults[408] = {};
    HighlightsDefault(context, defaults, seams);
    Store<float>(highlights, 0, Load<float>(defaults, 8));
    Store<double>(highlights, 8, Load<double>(defaults, 0));
    PutTextHighlight(highlights + 16, spec, height);
    PutTextHighlight(highlights + 136, spec, height);
    Store<float>(highlights, 256, 8.0f);
    Store<float>(highlights, 260, 0.65f);
    Store<float>(highlights, 264, 0.15f);
}

// The larger height and the deeper amount of the weight's lines and the height's.
//@re D DesignLibrary sub_195EF2794
void TextRefraction(const TextSpec& spec, double weight, double height, std::uint8_t* refraction) {
    Store<double>(refraction, 0, std::max(spec.refractionHeight[0].At(weight), spec.refractionHeight[1].At(height)));
    Store<double>(refraction, 8, std::min(spec.refractionAmount[0].At(weight), spec.refractionAmount[1].At(height)));
    Store<double>(refraction, 32, -1.0);
    Store<double>(refraction, 40, 10.0);
}

} // namespace

//@re D DesignLibrary sub_195EF3A1C
GlassTextDimensions GlassTextDimensionsOf(const Text::FontFace& face, double pointSize) {
    GlassTextDimensions out;
    out.PointSize = pointSize;
    for (const Text::AxisInfo& axis : face.Axes()) {
        const double value = face.Coordinate(axis.tag);
        if (axis.tag == Text::Tag('w', 'g', 'h', 't')) out.Weight = std::clamp((value - 110.0) / 750.0, 0.0, 1.0);
        if (axis.tag == Text::Tag('H', 'G', 'H', 'T')) {
            const double range = axis.maximum - axis.minimum;
            out.Height = std::fabs(range) > 0x1p-26 ? std::clamp((value - axis.minimum) / std::fabs(range), 0.0, 1.0) : 0.0;
        }
    }
    return out;
}

namespace {

// A spec under V2TextDefaults (0x195F33F48) to Parameters. The size of the text sets nothing without a subvariant.
//@re D DesignLibrary sub_195EF1348
void TextSpecParameters(const TextSpec& spec, const ParametersContext& context, Parameters& result, Seams& seams) {
    if (!V2Condition(context)) seams.Hit("TextRecipe: the looks under V1Condition");
    if (context.Bytes[ContextSubvariant + 2] != 1) seams.Hit("TextRecipe: a named subvariant");
    if (context.Bytes[ContextBase + 12] != 1) seams.Hit("TextRecipe: a normalized factor");
    if ((context.Bytes[ContextOptions] & 0x10) != 0) seams.Hit("TextRecipe: the always-on spec");
    if ((Load<std::uint64_t>(context.Bytes, ContextFlags) & 0x800000) != 0) seams.Hit("TextRecipe: the highlights of flag 0x800000");
    if (context.Bytes[kEnvironmentLuminance + 4] != 1 && Load<float>(context.Bytes, kEnvironmentLuminance) <= 0.5f)
        seams.Hit("TextRecipe: the face and the highlights over a dark surround");

    const double weight = Load<double>(context.Bytes, kEnvironmentTextDimensions);
    const double height = spec.heightCurve.ValueAt(Load<double>(context.Bytes, kEnvironmentTextDimensions + 8));

    result = Parameters{};
    std::uint8_t* p = result.Bytes;
    Store<float>(p, 0, 0.25f);
    Store<float>(p, ParametersPlatterOpacity, 1.0f);
    Store<float>(p, ParametersContentOpacity, 1.0f);

    // No shadow, but one present: its vibrancy's white point and saturation at 1.
    std::uint8_t* shadow = p + ParametersShadow;
    Store<float>(shadow, 60, 1.0f);
    Store<float>(shadow, 64, 1.0f);
    for (const std::size_t nil : {84u, 104u, 124u}) shadow[nil] = 1;

    std::uint8_t* blur = p + ParametersBlur;
    Store<float>(blur, 0, spec.blurRadius + spec.blurRadius);
    for (std::size_t i = 0; i < 4; ++i) {
        Store<float>(blur, 4 + 4 * i, OrderedUnitValue(i, spec.blurDistances, context));
        Store<float>(blur, 20 + 4 * i, spec.blurAmounts[i]);
    }
    Store<float>(blur, 36, 1.0f);

    TextRefraction(spec, weight, height, p + ParametersRefraction);

    std::uint8_t* face = p + ParametersFace;
    Store<float>(face, 0, spec.faceOpacity);
    for (std::size_t i = 0; i < 3; ++i) Store<float>(face, 4 + 4 * i, spec.face[i]);
    for (const std::size_t nil : {32u, 52u, 72u}) face[nil] = 1;
    Store<float>(face, 76, 1.0f);
    Store<float>(face, 80, 1.0f);

    std::uint8_t* edge = p + ParametersEdgeBleed;
    Store<float>(edge, 40, spec.edgeBleedScales[0]);
    Store<float>(edge, 44, spec.edgeBleedScales[1]);
    for (const std::size_t nil : {64u, 84u, 104u}) edge[nil] = 1;

    Store<float>(p, ParametersTinting, 1.0f);
    Store<float>(p, ParametersTinting + 4, -1.0f);

    TextHighlights(context, spec, height, p + ParametersHighlights, seams);

    p[ParametersBlurFill + 16] = 1;
    for (std::size_t i = 0; i < 3; ++i) Store<double>(p, ParametersRingShadow + 8 * i, spec.ringShadow[i]);

    // V2TextDefaults: the dark specular, its depth a point's pixel (two under half a point).
    const double pixel = Load<double>(context.Bytes, EnvironmentPixelLength);
    const double specular[7] = {1.0, std::numbers::pi / 2.0, std::numbers::pi / 2.0, std::bit_cast<double>(0x4000C152382D7365ull), 0.5,
                                pixel >= 0.5 ? -pixel : pixel * -2.0, std::bit_cast<double>(0xBFC999999999999Aull)};
    std::memcpy(p + ParametersDarkSpecular, specular, sizeof specular);

    Store<float>(p, ParametersSDRAdjustment, 1.2f);
    Store<float>(p, ParametersSDRAdjustment + 8, 1.0f);

    p[ParametersIntelligence + 32] = 1;
    p[ParametersBackgroundAberrationLensing + 48] = 1;
    p[ParametersContentLensing + 48] = 1;
    p[ParametersBackdropLensing + 48] = 1;
    p[ParametersControlContentLensing + 24] = 1;
    p[ParametersControlDisplacement + 24] = 1;
    p[ParametersContrastEdge + 16] = 1;
    p[ParametersInnerGlow + 16] = 1;
    p[ParametersRadiosity + 32] = 1;
    SiriWaveNil(p + ParametersSiriWave);
    DimensionalityNil(p + ParametersDimensionalityHighlights);
    p[ParametersContourGradient + 52] = 1;
}

// `from` at 0, `to` at 1: from + (to - from) * t over their animatable data, set into `from`; the update rate the larger one's.
//@re D DesignLibrary sub_195ED6C3C
void MixParameters(const Parameters& from, const Parameters& to, double t, Parameters& result, Seams& seams) {
    result = t >= 1.0 ? to : from;
    if (t <= 0.0 || t >= 1.0) return;
    ParametersAnimatable base{}, step{}, negative{};
    ParametersAnimatableData(from, base);
    ParametersAnimatableData(to, step);
    negative = base;
    AnimatableDataScale(negative, -1.0);
    AnimatableDataAddAssign(step, negative);
    AnimatableDataScale(step, t);
    AnimatableDataAddAssign(base, step);
    ParametersSetAnimatableData(result, base, seams);
    Store<double>(result.Bytes, 8, std::max(Load<double>(from.Bytes, 8), Load<double>(to.Bytes, 8)));
}

} // namespace

// _TextFrostMixRecipeImpl.parameters(in:): no frost factor the LegacyFrosted spec, 0 and below the clear one, 1 and above the frosted one,
// between them the two mixed.
//@re D DesignLibrary sub_195EE3650
bool TextRecipeParameters(const ParametersContext& context, Parameters& result, Seams& seams) {
    if (context.Bytes[ContextBase + 4] == 1) {
        TextSpecParameters(TextSpec{}, context, result, seams);
        return seams.Reached.empty();
    }
    const float frost = Load<float>(context.Bytes, ContextBase);
    Parameters clear{}, frosted{};
    if (frost < 1.0f) TextSpecParameters(TextClearSpec(), context, clear, seams);
    if (frost > 0.0f) TextSpecParameters(TextFrostedSpec(), context, frosted, seams);
    MixParameters(clear, frosted, static_cast<double>(frost), result, seams);
    return seams.Reached.empty();
}

} // namespace Glassier::Material::Recipe
