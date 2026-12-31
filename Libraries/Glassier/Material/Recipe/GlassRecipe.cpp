// The glass recipe's entry point: the context of a configuration, the regular recipe's Parameters,
// the composite of the lone glass, and the part of the layer composer (DesignLibrary sub_195EAF040,
// 26B131) the configuration reaches. What it does not port it records as a seam named "Composer: ...".
#include "RegularRecipeInternal.h"

#include "Material/Recipe/AppIconsRecipe.h"
#include "Material/Recipe/ClearRecipe.h"
#include "Material/Recipe/DockRecipe.h"
#include "Material/Recipe/ControlRecipe.h"
#include <Glassier/Material/FocusBorderRecipe.h>
#include "Material/Recipe/CartouchePopoverRecipe.h"
#include "Material/Recipe/MenuRecipe.h"
#include <Glassier/Material/NotificationCenterRecipe.h>
#include "Material/Recipe/SidebarRecipe.h"
#include "Material/Recipe/TabRecipe.h"
#include <Glassier/Material/SiriRecipe.h>

#include "Material/Recipe/Defaults.h"
#include <Glassier/Material/GlassMix.h>
#include <Glassier/Material/GlassRecipe.h>
#include <Glassier/Material/GlassTint.h>
#include "Material/Recipe/IdentityRecipe.h"

#include <algorithm>
#include <atomic>
#include <array>
#include <bit>
#include <cmath>
#include <limits>
#include <numbers>
#include <optional>
#include <span>
#include <string>

namespace Glassier::Material::Recipe {

namespace {
// The process legibility: its resolved amount's bits, whether it is a case (bit 32), whether a host applied it (bit 33).
std::atomic<std::uint64_t> systemDiffusion{0};
} // namespace

//@re D AppKit NSGlassEffectView.Legibility.systemLegibility()
std::optional<GlassDiffusionValue> SystemGlassDiffusion() {
    const std::uint64_t bits = systemDiffusion.load(std::memory_order_relaxed);
    if ((bits >> 33 & 1) == 0) return std::nullopt;
    return GlassDiffusionValue{std::bit_cast<float>(static_cast<std::uint32_t>(bits)), (bits >> 32 & 1) != 0};
}

//@re D AppKit NSGlassEffectView.Legibility.previewSystemLegibility(_:)
void SetSystemGlassDiffusion(GlassDiffusionValue diffusion) {
    systemDiffusion.store(std::bit_cast<std::uint32_t>(diffusion.Amount) | (diffusion.IsCase ? 1ull << 32 : 0ull) | 1ull << 33, std::memory_order_relaxed);
}

namespace {

// The Features.v2 object the context points at (48 bytes): its state at +16 is 1, the word at +24
// (the layers it keeps) 0, the byte at +32 (all layers kept) 1, the word at +40 (the layers it
// disables) 0. sub_195F40FEC builds it so, on 26A434 too.
struct FeaturesObject {
    alignas(8) std::uint8_t Bytes[48];
};

//@re D DesignLibrary sub_195F40FEC
const FeaturesObject& Features() {
    static const FeaturesObject features = [] {
        FeaturesObject built{};
        built.Bytes[16] = 1;
        built.Bytes[32] = 1;
        return built;
    }();
    return features;
}

//@own: formats a number for a layer's detail
std::string Number(double value) {
    std::string text = std::to_string(value);
    while (text.size() > 1 && text.back() == '0') text.pop_back();
    if (!text.empty() && text.back() == '.') text.pop_back();
    return text;
}

//@own: one layer of the result, its properties by name
GlassLayer Layer(std::string kind, int depth, std::string detail, std::vector<LayerProperty> properties) {
    GlassLayer layer;
    layer.Kind = std::move(kind);
    layer.Depth = depth;
    layer.Detail = std::move(detail);
    layer.Properties = std::move(properties);
    return layer;
}

// The content group: SDFLayer.group(.content, layers, []) in a GroupLayer of blend .normal at the
// content opacity. With no content layers that is the whole of it; content layers would be wrapped
// in a pass-through group first.
//@re D DesignLibrary sub_195EA11C4
void ContentGroupLayer(std::vector<GlassLayer>& layers, float opacity) {
    layers.push_back(Layer("GroupLayer", 0, "blend normal, opacity " + Number(opacity) + " (Parameters +20)",
                           {{"blend.mode", {0.0}}, {"opacity", {opacity}}}));
    layers.push_back(Layer("SDFLayer.group(content)", 1, "no layers, no filters", {{"layers", {0.0}}, {"filters", {0.0}}}));
}

// The inputs ForegroundFilter.resolve sets from a lensing (0x195ea0e8c), its 48 bytes in order; none for a nil one.
//@re D DesignLibrary $s16ForegroundFilterVN
std::vector<FilterInput> ForegroundFilterInputs(const std::uint8_t* lensing) {
    if (lensing[48] == 1) return {};
    static constexpr const char* kLengths[] = {"inputRefractionHeight", "inputRefractionAmount", "inputRefractionOffset",
                                               "inputAberrationHeight", "inputAberrationAmount", "inputAberrationOffset"};
    static constexpr const char* kEdges[] = {"inputEdgeStart", "inputEdgeEnd", "inputEdgeOpacityStart", "inputEdgeOpacityEnd"};
    std::vector<FilterInput> inputs;
    for (std::size_t i = 0; i < 6; ++i) inputs.push_back({kLengths[i], FilterInput::Kind::Float, {Load<float>(lensing, 4 * i)}});
    inputs.push_back({"inputAberrationAngle", FilterInput::Kind::Double, {Load<double>(lensing, 24)}});
    for (std::size_t i = 0; i < 4; ++i) inputs.push_back({kEdges[i], FilterInput::Kind::Float, {Load<float>(lensing, 32 + 4 * i)}});
    return inputs;
}

// The distances the backdrop group's output SDF holds: inward as far as the refraction and the aberration reach past their
// offsets, a point at least; outward a point, or the offset when it lies outside by more. -1...1 for a nil lensing.
//@re D DesignLibrary sub_195ED177C
std::array<double, 2> ForegroundFilterRange(const std::uint8_t* lensing) {
    if (lensing[48] == 1) return {-1.0, 1.0};
    const auto f = [&](std::size_t i) { return static_cast<double>(Load<float>(lensing, 4 * i)); };
    const auto low = [&](std::size_t height, std::size_t offset) { return std::min(-f(offset) - std::fabs(f(height)), -1.0); };
    const auto high = [&](std::size_t offset) { return f(offset) < -1.0 ? -f(offset) : 1.0; };
    return {std::min(low(0, 2), low(3, 5)), std::max(high(2), high(5))};
}

// The content step with layers bit 27 (bits 5 and 20 clear), asm 0x195eb1fbc..0x195eb2914: the Siri wave's layer when the wave
// is there (Parameters +1296, nil by its tag at +328; the default's first float 0 builds none), then the contour gradient's
// GroupLayer (sub_195EA3684: the record at +2136, or with byte +2188 at 1 the default, opacity 0; bit 33 the compose one), the
// content group (sub_195EA11C4) and the backdrop group (sub_195EA3128): SDFLayer.group(.backdrop) in a GroupLayer, holding the
// output SDF over the backdrop lensing's range and a ForegroundFilter of the same lensing (-1...1 and inset 0 for a nil one).
//@re D DesignLibrary sub_195EAF040
void ContourContentLayers(std::vector<GlassLayer>& stack, ResolvedGlass& glass, const std::uint8_t* p, std::uint64_t layers, std::uint64_t flags, Seams& seams) {
    if (Load<std::uint64_t>(p + ParametersSiriWave, 328) != 1 && Load<float>(p, ParametersSiriWave) > 0.0f)
        seams.Hit("Composer: the Siri wave's layer (sub_195EB4B40)");
    if ((layers & 0x200000000ull) != 0) seams.Hit("Composer: the compose contour gradient (layers bit 33, sub_195EA38B8)");
    const std::uint8_t* c = p + ParametersContourGradient;
    const bool nil = c[52] == 1;
    const float nan = std::bit_cast<float>(0x7FC00000u);
    const auto f = [&](std::size_t at) { return nil ? 0.0 : static_cast<double>(Load<float>(c, at)); };
    const double start[4] = {f(4), f(8), f(12), nil ? 1.0 : f(16)}, end[4] = {f(20), f(24), f(28), nil ? 1.0 : f(32)};
    const double opacity = nil ? 0.0 : Load<float>(c, 48), angle = nil ? 0.0 : Load<double>(c, 40);
    stack.push_back(Layer("GroupLayer", 0, "the contour gradient, blend normal, opacity " + Number(opacity) + " (Parameters +2184)",
                          {{"blend.mode", {0.0}}, {"opacity", {opacity}}}));
    stack.push_back(Layer("SDFLayer.gradientContour", 1, "offset " + Number(f(0)) + ", angle " + Number(angle),
                          {{"gradientOffset", {f(0)}},
                           {"startColor", {start[0], start[1], start[2], start[3], nan}},
                           {"endColor", {end[0], end[1], end[2], end[3], nan}},
                           {"angle", {angle}},
                           {"radius", {0.0}},
                           {"shadowEffectOffset", {0.0}},
                           {"shadowGradientStart", {0.0}},
                           {"shadowGradientEnd", {0.0}},
                           {"shadowAlpha", {0.0}}}));
    ContentGroupLayer(stack, Load<float>(p, ParametersContentOpacity));
    const std::array<double, 2> range = ForegroundFilterRange(p + ParametersBackdropLensing);
    glass.GlassForeground = ForegroundFilterInputs(p + ParametersBackdropLensing);
    stack.push_back(Layer("GroupLayer", 0, "the backdrop group, blend normal, opacity 1", {{"blend.mode", {0.0}}, {"opacity", {1.0}}}));
    stack.push_back(Layer("SDFLayer.group(backdrop)", 1, "no scale, updateRate or inverse mesh",
                          {{"allowsWindowServerAware", {(flags & 0x80000) != 0 ? 1.0 : 0.0}}, {"tracksLuminance", {0.0}}}));
    stack.push_back(Layer("GroupLayer.outputSDF", 2, "inset 0, range " + Number(range[0]) + "..." + Number(range[1]),
                          {{"inset", {0.0}}, {"range", {range[0], range[1]}}, {"blend.mode", {0.0}}, {"opacity", {1.0}}}));
    stack.push_back(Layer("Filter.foreground", 2, std::to_string(glass.GlassForeground.size()) + " inputs", {}));
}

// The highlights layer. The light angle: 0 for the design idiom 4, else from the features object's
// state (0: -pi/4; 2 or no object: -pi/4 unless the Defaults' byte +156 bit 0; others: 0), then
// moved by the focus offset unless `skipFocus`; 0 with `appliesDisplayAngle`. Highlights whose key
// and fill YCCs and curvatures are equal are one GlassKeyFillHighlight in a GroupLayer of gain the
// HDR (+0), blend the key YCC's color matrix (mode 27 for the highlights' byte +268 set to 1), the
// max color component max(HDR, 1), opacity 1 (0 for a key opacity under 2^-11.5). Others are two glassHighlight_v2, the key's and
// then the fill's, each in a GroupLayer of its own YCC's matrix.
//@re D DesignLibrary sub_195EAB3A4
void HighlightsLayer(std::vector<GlassLayer>& layers, const std::uint8_t* h, std::uint64_t flags,
                     bool appliesDisplayAngle, double focusX, double focusY, bool skipFocus,
                     const std::uint8_t* features, std::uint8_t idiom, Seams& seams) {
    double angle = 0.0;
    if (!appliesDisplayAngle) {
        if (idiom != 4) {
            bool askDefaults = features == nullptr;
            if (features != nullptr) {
                const std::uint8_t state = features[16];
                if (state == 0) angle = -0.7853981633974483;
                askDefaults = state == 2;
            }
            if (askDefaults && (SharedDefaultsSettings().Byte12 & 1) == 0) angle = -0.7853981633974483;
        }
        if (!skipFocus) angle = LightAngleFocus(angle, focusX, focusY);
    }
    if ((flags & 0x800000) != 0) {
        seams.Hit("Composer: the highlights stroke of flags bit 23 (sub_195EAB3A4)");
        return;
    }
    const ResolvedColor white = ResolvedSRGB(1.0f, 1.0f, 1.0f, 1.0f);
    const double headroom = std::bit_cast<float>(0x7FC00000u); // vneg of 0xFFC00000: no headroom
    const float keyOpacity = Load<float>(h, 24);
    const double keyAngle = AngleWithAnimatableData(AngleAnimatableData(Load<double>(h, 128)) + AngleAnimatableData(angle));
    const double opposite = AngleWithAnimatableData(AngleAnimatableData(3.141592653589793) + AngleAnimatableData(angle));
    const double fillAngle =
        AngleWithAnimatableData(AngleAnimatableData(Load<double>(h, 248)) + AngleAnimatableData(opposite));
    const float hdr = Load<float>(h, 0);
    const auto groupOf = [&](std::string detail, float opacity, std::size_t ycc) {
        std::vector<LayerProperty> group = {{"opacity", {std::fabs(opacity) < std::bit_cast<float>(0x39B504F3u) ? 0.0 : 1.0}}, {"gain", {hdr}}};
        if (h[268] == 1) {
            group.push_back({"blend.mode", {27.0}});
        } else {
            const RecipeColorMatrix matrix = YCCColorMatrix(h + ycc);
            group.push_back({"blend.colorMatrix", std::vector<double>(std::begin(matrix.M), std::end(matrix.M))});
        }
        group.push_back({"maxColorComponent", {std::fmax(hdr, 1.0f)}});
        layers.push_back(Layer("GroupLayer", 0, std::move(detail), std::move(group)));
    };
    if (!YCCEqual(h + 56, h + 176) || Load<double>(h, 40) != Load<double>(h, 160)) {
        const auto lobe = [&](const char* detail, std::size_t at, double turned) {
            const float opacity = Load<float>(h, at + 8);
            groupOf(detail, opacity, at + 40);
            layers.push_back(Layer("SDFLayer.glassHighlight", 1, detail,
                                   {{"inset", {Load<double>(h, 8)}},
                                    {"color", {white.Red, white.Green, white.Blue, opacity, headroom}},
                                    {"height", {Load<double>(h, at)}},
                                    {"angle", {turned}},
                                    {"appliesDisplayAngle", {appliesDisplayAngle ? 1.0 : 0.0}},
                                    {"curvature", {Load<double>(h, at + 24)}},
                                    {"spread", {Load<double>(h, at + 16)}},
                                    {"amount", {Load<double>(h, at + 32)}}}));
        };
        lobe("the key highlight", 16, keyAngle);
        lobe("the fill highlight", 136, fillAngle);
        return;
    }

    groupOf("the key-fill highlight", keyOpacity, 56);
    layers.push_back(Layer(
        "SDFLayer.glassKeyFillHighlight", 1, "Highlights +8..+264",
        {{"inset", {Load<double>(h, 8)}},
         {"appliesDisplayAngle", {appliesDisplayAngle ? 1.0 : 0.0}},
         {"curvature", {Load<double>(h, 40)}},
         {"keyColor", {white.Red, white.Green, white.Blue, keyOpacity, headroom}},
         {"keyAngle", {keyAngle}},
         {"keyHeight", {Load<double>(h, 16)}},
         {"keySpread", {Load<double>(h, 32)}},
         {"keyAmount", {Load<double>(h, 48)}},
         {"fillColor", {white.Red, white.Green, white.Blue, Load<float>(h, 144), headroom}},
         {"fillAngle", {fillAngle}},
         {"fillHeight", {Load<double>(h, 136)}},
         {"fillSpread", {Load<double>(h, 152)}},
         {"fillAmount", {Load<double>(h, 168)}},
         {"diffuseHeightScale", {Load<float>(h, 256)}},
         {"diffuseSpreadScale", {Load<float>(h, 260)}},
         {"diffuseAmountScale", {Load<float>(h, 264)}}}));
}

// The inner glow (layers bit 14; Parameters +1232): a group that composites, holding the shape's shadow turned inside and cut by it, grey
// by the first number (above 1 it is the headroom too), under blend plusLighter (27) at the second; a nil one is all zeros.
//@re D DesignLibrary sub_195EAF040
void InnerGlowLayers(std::vector<GlassLayer>& stack, const std::uint8_t* glow) {
    const bool nil = glow[16] == 1;
    const float level = nil ? 0.0f : Load<float>(glow, 0), opacity = nil ? 0.0f : Load<float>(glow, 4);
    const double headroom = level > 1.0f ? level : std::bit_cast<float>(0x7FC00000u);
    stack.push_back(Layer("GroupLayer", 0, "the inner glow, blend normal, opacity 1", {{"blend.mode", {0.0}}, {"opacity", {1.0}}}));
    stack.push_back(Layer("SDFLayer.group(compositing)", 1, "the inner glow's layers", {{"filters", {0.0}}}));
    stack.push_back(Layer("GroupLayer", 2, "the inner glow", {{"blend.mode", {27.0}}, {"opacity", {opacity}}}));
    stack.push_back(Layer("SDFLayer.shadow", 3, "Parameters +1232",
                          {{"inset", {0.0}},
                           {"color", {level, level, level, 1.0, headroom}},
                           {"radius", {nil ? 0.0 : Load<double>(glow, 8)}},
                           {"offset", {0.0, 0.0}},
                           {"knockout", {1.0}},
                           {"inverted", {1.0}}}));
}

// The contrast edge (layers bit 15; Parameters +1208): a gradient over the distance, nothing to a quarter of a point, then the grey 1 plus the
// first number at the second's opacity from half a point to the width past it, under blend plusDarker (26).
//@re D DesignLibrary sub_195EB42C4
void ContrastEdgeLayers(std::vector<GlassLayer>& stack, const std::uint8_t* edge, Seams& seams) {
    if (edge[16] == 1) {
        seams.Hit("Composer: the contrast edge of nil Parameters (sub_195EB42C4)");
        return;
    }
    const double grey = 1.0f + Load<float>(edge, 0), opacity = Load<float>(edge, 4), nan = std::bit_cast<float>(0x7FC00000u);
    stack.push_back(Layer("GroupLayer", 0, "the contrast edge", {{"blend.mode", {26.0}}, {"opacity", {1.0}}}));
    stack.push_back(Layer("SDFLayer.gradient", 1, "the contrast edge",
                          {{"colors", {grey, grey, grey, 0.0, nan, grey, grey, grey, opacity, nan, grey, grey, grey, opacity, nan}},
                           {"distances", {0.25, 0.5, Load<double>(edge, 8) + 0.5}},
                           {"interpolations", {}}}));
}

// The tint group (sub_195EB6510; the composer passes self the Resolved, a2 the Parameters, a3 the colour scheme, a4 the
// flags, a5 the flags' bit 7). With flags bit 10 clear, one GroupLayer per element of the Resolved's tints: the gradient
// SDFLayer.gradient of sRGB white 1, white 1, white 0 at the tinting's distances (Parameters +468: word0 >> 32, word1 lo,
// word1 hi; 0 for a nil tinting), interpolations [(0, 0, 1, 1) of sub_195F89C50, xmmword_195FA3740], in GroupLayer(blend
// .backdropAwareColorMatrix(GlassTintColorMatrix(scheme, sub_195F3F89C(flags), the tint recipe, the features, the element's
// colour, the tinting opacity +468 word0 lo)), opacity 1), its shapeFilter (tags, -1) and maxColorComponent
// fmax(sub_195F41848(), 1). The group: with the Defaults' +152 bit 0 the masked pass-through (a seam); otherwise wide
// (the largest distance above 0 and a5 bit 0) adds SDFLayer.color(sRGB white, inset) in GroupLayer(blend .mode(22), opacity
// 1) and the group is compositing, the inset Parameters +872 when the flags' bit 0 is clear, the feature on (features byte
// 1; null or 2: the Defaults' +156 bit 0) and +888 not nil, else 0; not wide, pass-through. The outer GroupLayer: blend
// .mode(0), opacity 1.
// The tint the group takes with flags bit 10 and no tint of the glass's own: none for a tint recipe of flag 1, for the
// subvariants 0x10016..0x10019 and 0x10030, or for flags bit 2; else every shape (tags -1) in sRGB black at 0.1, white in dark.
//@re D DesignLibrary sub_195EBAB00
std::optional<GlassTintElement> DefaultTintElement(bool dark, std::uint64_t flags, const TintRecipe& recipe) {
    if (recipe.Flag == 1) return std::nullopt;
    if ((recipe.Half & 0xFF00) != 0x100) {
        const std::uint32_t subvariant = static_cast<std::uint32_t>(recipe.Value >> 48) | (static_cast<std::uint32_t>(recipe.Half & 0xFF) << 16);
        for (const std::uint32_t kind : {0x10016u, 0x10017u, 0x10018u, 0x10019u, 0x10030u})
            if (SubvariantEqual(subvariant, kind)) return std::nullopt;
    }
    if ((flags & 4) != 0) return std::nullopt;
    const float channel = dark ? 1.0f : 0.0f;
    GlassTintElement element;
    element.Tags = ~std::uint64_t{0};
    element.Color = ResolvedSRGB(channel, channel, channel, 0.1f);
    return element;
}

//@re D DesignLibrary sub_195EB6510
void TintGroupLayers(std::vector<GlassLayer>& layers, const ResolvedGlass& glass, std::span<const GlassTintElement> tints,
                     const TintRecipe& recipe, const std::uint8_t* features, std::uint64_t flags, bool dark, Seams& seams) {
    // Flags bit 10 (the variant's internal base 4, 5 or 6): one group of the last tint, or of the default element when there is none.
    std::optional<GlassTintElement> single;
    if ((flags & 0x400) != 0) single = tints.empty() ? DefaultTintElement(dark, flags, recipe) : std::optional<GlassTintElement>(tints.back());
    if (single) tints = std::span<const GlassTintElement>(&*single, 1);
    if (tints.empty()) return;
    const std::uint8_t* p = glass.Parameters.Bytes;
    const bool tintingNil = p[ParametersTinting + 16] == 1;
    const std::uint64_t word0 = Load<std::uint64_t>(p, ParametersTinting);
    const std::uint64_t word1 = Load<std::uint64_t>(p, ParametersTinting + 8);
    const float opacity = tintingNil ? 0.0f : std::bit_cast<float>(static_cast<std::uint32_t>(word0));
    const float d0 = tintingNil ? 0.0f : std::bit_cast<float>(static_cast<std::uint32_t>(word0 >> 32));
    const float d1 = tintingNil ? 0.0f : std::bit_cast<float>(static_cast<std::uint32_t>(word1));
    const float d2 = tintingNil ? 0.0f : std::bit_cast<float>(static_cast<std::uint32_t>(word1 >> 32));
    float widest = d0;
    if (widest <= d1) widest = d1;
    if (widest <= d2) widest = d2;
    const bool wide = widest > 0.0f && (flags & 0x80) != 0;
    if ((SharedDefaultsSettings().Byte8 & 1) != 0) {
        seams.Hit("Composer: the tint group's masked pass-through group (the Defaults' +152 bit 0, sub_195EB6510)");
        return;
    }
    const ResolvedColor white = ResolvedSRGB(1.0f, 1.0f, 1.0f, 1.0f);
    const ResolvedColor clear = ResolvedSRGB(1.0f, 1.0f, 1.0f, 0.0f);
    const double nan = std::bit_cast<float>(0x7FC00000u);
    const float maxComponent = std::fmax(GlassTintMaxColorComponent(), 1.0f);
    const std::uint32_t style = GlassTintStyleFlags(flags);

    layers.push_back(Layer("GroupLayer", 0, "the tint group, blend normal, opacity 1", {{"blend.mode", {0.0}}, {"opacity", {1.0}}}));
    layers.push_back(Layer(wide ? "SDFLayer.group(compositing)" : "SDFLayer.group(passThrough)", 1, "the tint group's layers",
                           {{"filters", {0.0}}}));
    for (const GlassTintElement& element : tints) {
        const RecipeColorMatrix matrix = GlassTintColorMatrix(dark, style, recipe, features, element.Color, opacity);
        layers.push_back(Layer("GroupLayer.tint", 2, "backdrop-aware colour matrix, opacity 1",
                               {{"blend.backdropAwareColorMatrix", std::vector<double>(std::begin(matrix.M), std::end(matrix.M))},
                                {"opacity", {1.0}},
                                {"shapeFilter", {static_cast<double>(element.Tags), -1.0}},
                                {"maxColorComponent", {maxComponent}},
                                {"tint", {element.Color.Red, element.Color.Green, element.Color.Blue, element.Color.Opacity,
                                          element.Headroom}}}));
        layers.push_back(Layer("SDFLayer.gradient", 3, "white 1, white 1, white 0 at the tinting's distances",
                               {{"colors", {white.Red, white.Green, white.Blue, white.Opacity, nan, white.Red, white.Green,
                                            white.Blue, white.Opacity, nan, clear.Red, clear.Green, clear.Blue, clear.Opacity, nan}},
                                {"distances", {d0, d1, d2}},
                                {"interpolations", {0.0, 0.0, 1.0, 1.0, std::bit_cast<float>(0x3F1C0054u),
                                                    std::bit_cast<float>(0x3BD94079u), std::bit_cast<float>(0x3EF1465Fu),
                                                    std::bit_cast<float>(0x3F7DBC02u)}}}));
    }
    if (wide) {
        bool featureOn;
        if (features == nullptr || features[16] == 2) {
            featureOn = (SharedDefaultsSettings().Byte12 & 1) != 0;
        } else {
            featureOn = features[16] == 1;
        }
        const double inset =
            (flags & 1) == 0 && featureOn && p[888] != 1 ? Load<double>(p, 872) : 0.0;
        layers.push_back(Layer("GroupLayer.destIn", 2, "blend destIn (22), opacity 1", {{"blend.mode", {22.0}}, {"opacity", {1.0}}}));
        layers.push_back(Layer("SDFLayer.color", 3, "sRGB white, inset " + Number(inset),
                               {{"color", {white.Red, white.Green, white.Blue, white.Opacity}}, {"inset", {inset}}}));
    }
}

// The layers sub_195EAF040 builds for a glass with a mask group (flags bit 7) and background layers
// (0x7000005F), no fixed background color and no pre-resolved recipe: the background group at the
// platter opacity (Parameters +16) holding the background layer (sub_195E9C6AC); the tint group
// (bit 17); the content group (bit 8); the highlights (bit 9); then the outer pass-through group,
// its ovalization and options. The mask group skips the inner effects and the substrate.
//@re D DesignLibrary sub_195EAF040
void ComposeLayers(ResolvedGlass& glass, const std::uint8_t* features, std::uint32_t subvariant, std::uint8_t idiom,
                   std::span<const GlassTintElement> tints, const TintRecipe& tintRecipe, double focusX, double focusY) {
    const std::uint8_t* p = glass.Parameters.Bytes;
    const std::uint64_t layers = Load<std::uint64_t>(glass.Recipe.Bytes, ResolvedRecipeLayers);
    const std::uint64_t flags = Load<std::uint64_t>(glass.Recipe.Bytes, ResolvedRecipeFlags);
    Seams& seams = glass.Seams;
    if ((layers & 0x80000) != 0) seams.Hit("Composer: the control displacement layer (layers bit 19, sub_195EA56C0)");
    if ((flags & 0x80) == 0) {
        seams.Hit("Composer: a glass without a mask group");
        return;
    }
    if ((layers & 0x4000000) != 0) seams.Hit("Composer: the glassForeground lensing layer (layers bit 26, sub_195EAD9A4)");

    // The background group and the background layer (sub_195E9C6AC); none for a glass without background layers.
    std::vector<GlassLayer> stack;
    if ((layers & 0x7000005F) != 0) {
        const float platter = Load<float>(p, ParametersPlatterOpacity);
        stack.push_back(Layer("GroupLayer", 0,
                              "blend normal, opacity " + Number(platter) + " (Parameters +16), allowsHitTesting | ignoresHitTesting",
                              {{"blend.mode", {0.0}}, {"opacity", {platter}}, {"allowsHitTesting", {1.0}}, {"ignoresHitTesting", {1.0}}}));
        stack.push_back(Layer("SDFLayer.group(backdropLayer)", 1,
                              "scale " + Number(Load<float>(p, 0)) + ", updateRate " + Number(Load<double>(p, 8)),
                              {{"scale", {Load<float>(p, 0)}},
                               {"updateRate", {Load<double>(p, 8)}},
                               {"allowsWindowServerAware", {(flags & 0x80000) != 0 ? 1.0 : 0.0}},
                               {"tracksLuminance", {(flags & 0x1000) != 0 ? 1.0 : 0.0}},
                               {"inverseMeshed", {(flags & 0x100000) != 0 ? 1.0 : 0.0}}}));
        stack.push_back(Layer("GroupLayer.outputSDF", 2,
                              "inset 0, range " + Number(glass.Shape.ExtentLower) + "..." + Number(glass.Shape.ExtentUpper),
                              {{"inset", {0.0}},
                               {"range", {glass.Shape.ExtentLower, glass.Shape.ExtentUpper}},
                               {"blend.mode", {0.0}},
                               {"opacity", {1.0}},
                               {"allowsHitTesting", {1.0}}}));
        stack.push_back(Layer("Filter.glassBackground", 2, std::to_string(glass.GlassBackground.size()) + " inputs", {}));
    }

    if ((layers & 0x2000) != 0) seams.Hit("Composer: the shadow group (layers bit 13)");
    if ((layers & 0x80000000) != 0) seams.Hit("Composer: layers bit 31 (sub_195F2DC7C)");
    // The tint group (sub_195EB6510), nil for a glass with no tint (flags bit 10 clear and the Resolved's tints empty).
    if ((layers & 0x20000) != 0) {
        TintGroupLayers(stack, glass, tints, tintRecipe, features, flags,
                        glass.Recipe.Bytes[ResolvedRecipeColorScheme] == 1, seams);
    }
    if ((layers & 0x1400) != 0) seams.Hit("Composer: layers bits 10 and 12 after the tint group");
    // The content: no content layers. With layers bit 5 clear and no content layers the group is sub_195EA11C4 whatever
    // the content lensing (+1032) holds: the lensing is read only on the bit 5 branch (LABEL_174..LABEL_179).
    if ((layers & 0x8000100) != 0) {
        if ((layers & 0x100020) != 0) {
            seams.Hit("Composer: the content lensing and control content layers (layers bits 5, 20)");
        } else if ((layers & 0x8000000) != 0) {
            ContourContentLayers(stack, glass, p, layers, flags, seams);
        } else {
            ContentGroupLayer(stack, Load<float>(p, ParametersContentOpacity));
        }
    }
    if ((layers & 0x700000) != 0) seams.Hit("Composer: the backdrop lensing, radiosity and black gradient (layers bits 20, 21, 22)");
    if ((layers & 0x4000) != 0) InnerGlowLayers(stack, p + ParametersInnerGlow);
    if ((layers & 0x200) != 0) {
        if (OptionalHighlightsCase(p + ParametersHighlights) == 1) {
            seams.Hit("Composer: the zero highlights of nil Parameters highlights");
        } else {
            const bool appliesDisplayAngle = (flags & 0x800) != 0 && (flags & 0x20) == 0;
            std::vector<GlassLayer> highlight;
            HighlightsLayer(highlight, p + ParametersHighlights, flags, appliesDisplayAngle, focusX, focusY, false, features,
                            idiom, seams);
            stack.insert(stack.end(), highlight.begin(), highlight.end());
        }
    }
    // Bit 32, the dimensionality highlights (Parameters +1648): a nil record is the default whose four entries have opacity 0,
    // and an entry builds a layer only above 0 (sub_195EACB54).
    if ((layers & 0x100000000ull) != 0 && p[ParametersDimensionalityHighlights + 480] != 2)
        seams.Hit("Composer: the dimensionality highlights (layers bit 32, sub_195EACB54)");
    if ((layers & 0x1000000ull) != 0) seams.Hit("Composer: the intelligence (layers bit 24)");
    if ((layers & 0x8000) != 0) ContrastEdgeLayers(stack, p + ParametersContrastEdge, seams);

    // The outer group: SDFLayer.group(.passThrough, layers, []), its ovalization from the edge bleed
    // (unless flags bit 17), 0.5 for layers bit 27; mergeElements for the variant's subvariant 65539.
    if ((flags & 0x20000) == 0) {
        const bool bleedNil = p[ParametersEdgeBleed + 105] == 2;
        glass.Shape.Ovalization = bleedNil ? 0.0f : (Load<float>(p, ParametersEdgeBleed + 24) <= 0.0f ? 0.0f : 0.5f);
    }
    if ((layers & 0x8000000) != 0) glass.Shape.Ovalization = 0.5f;
    const bool merge = SubvariantEqual(subvariant, 65539);
    for (GlassLayer& layer : stack) layer.Depth += 1;
    glass.Layers.push_back(Layer("SDFLayer.group(passThrough)", 0, "ovalizationAmount " + Number(glass.Shape.Ovalization),
                                 {{"ovalizationAmount", {glass.Shape.Ovalization}}, {"mergeElements", {merge ? 1.0 : 0.0}}}));
    glass.Layers.insert(glass.Layers.end(), stack.begin(), stack.end());
}

} // namespace

//@own: the features object's bytes, for the callers outside the composer
const std::uint8_t* GlassFeaturesBytes() { return Features().Bytes; }

// The angle in degrees (times 180/pi) leans the focus x against 45 degrees on its side; the sum, in
// Angle's animatable data, is scaled by 1 + 0.3 y.
//@re D DesignLibrary sub_195EAB2B8
double LightAngleFocus(double angle, double focusX, double focusY) {
    const double degrees = angle * 57.29577951308232;
    const double lean = focusX > 0.0 ? focusX * (45.0 - degrees) : -(focusX * (-45.0 - degrees));
    const double scale = focusY * 0.3 + 1.0;
    const double moved =
        AngleWithAnimatableData(AngleAnimatableData(lean * 0.017453292519943295) + AngleAnimatableData(angle));
    return AngleWithAnimatableData(scale * AngleAnimatableData(moved));
}

namespace {

// resolveLayers' Environment field 24 (f32 amount at 184, the tag at 188) from the configuration's ResolvedDiffusion.
//@re D DesignLibrary DesignLibrary.GlassMaterialProvider.resolveLayers
void GlassContextDiffusion(const GlassDiffusionValue& diffusion, ParametersContext& context) {
    Store<float>(context.Bytes, EnvironmentDiffusion, diffusion.Amount);
    context.Bytes[EnvironmentDiffusion + 4] = diffusion.IsCase ? 1 : 0;
}

// The flags builder raises 0x1000000 for a case with a non-zero payload (the increased diffusion).
//@re D DesignLibrary sub_195F3F8E0
std::uint64_t GlassContextDiffusionFlags(const GlassDiffusionValue& diffusion) {
    return diffusion.IsCase && diffusion.Amount != 0.0f ? 0x1000000u : 0u;
}

// The flags builder raises 0x40000 (TintedCondition's flag) from the Environment's hasTintedElements, which resolveLayers
// stores as the container's tint table being non-empty. No recipe step reads it on 26B131: TintedCondition's metadata,
// witness table and accessor have no reference, and the only mangled names naming it are its own and NotCondition<it>.
//@re D DesignLibrary sub_195F3F8E0
std::uint64_t GlassContextTintFlags(bool hasTintedElements) {
    return hasTintedElements ? 0x40000u : 0u;
}

// The flags builder tests the options against identity (0x195f4039c) and raises 0x200; it has no test of
// forceColorResolution.
//@re D DesignLibrary sub_195F3F8E0
std::uint64_t GlassContextIdentityFlags(std::uint64_t options) {
    return (options & GlassOptionIdentity) == GlassOptionIdentity ? 0x200u : 0u;
}

// The table the recipe resolves with: the container's, or for a lone glass its own tint with tags 1.
//@own: a lone glass effect is the one entry of its own container (GlassEffectLocalModifier)
std::vector<GlassTintElement> GlassTintsOf(const GlassConfiguration& configuration) {
    if (!configuration.Tints.empty()) return configuration.Tints;
    if (!configuration.Tint) return {};
    std::vector<std::uint64_t> tags;
    const std::optional<ResolvedColor> own = configuration.Tint;
    return ContainerTintTable(std::span(&own, 1), tags);
}

} // namespace

// The fold of GlassSizeShapeMetrics.value (SwiftUICore 0x1911ecc04, the Partial: smallest short from +inf, largest long
// from -inf, largest area and its short from -inf) and the closure (0x1911f1c00) that makes the ShapeMetrics of it.
//@re D SwiftUICore _$s7SwiftUI23GlassEffectContextStateV11updateValueyyFSbyXEfU_AA8MaterialVAAE12ShapeMetricsVSgycfU_
std::optional<GlassShapeMetrics> GlassShapeMetricsOf(std::span<const GlassShapeSize> sizes) {
    double shortest = std::numeric_limits<double>::infinity();
    double longest = -std::numeric_limits<double>::infinity();
    double area = -std::numeric_limits<double>::infinity();
    double shortOfLargest = -std::numeric_limits<double>::infinity();
    for (const GlassShapeSize& size : sizes) {
        const double w = std::fabs(size.Width);
        const double h = std::fabs(size.Height);
        const double s = h >= w ? w : h;
        const double l = w > h ? w : h;
        if (s > l) continue;
        if (s < shortest) shortest = s;
        if (longest < l) longest = l;
        if (area < s * l) {
            shortOfLargest = s;
            area = s * l;
        }
    }
    if (shortest > longest) return std::nullopt;
    return GlassShapeMetrics{shortest, shortOfLargest, longest};
}

//@own: whether a glass is a control's knob
bool IsKnob(GlassVariant variant) { return variant == GlassVariant::Control || variant == GlassVariant::Slider; }

//@own: whether a glass starts from ClearSpec
bool IsClear(GlassVariant variant) { return variant == GlassVariant::Clear || variant == GlassVariant::ControlCenter; }

// The flags builder raises 0x2000 for the boostWhitePoint option (tested after the adaptivity ones) and 0x400 for the
// variant's internal base 4, 5 or 6 (appIcons, widgets, text; sub_195E6F330).
//@re D DesignLibrary sub_195F3F8E0
std::uint64_t GlassContextVariantFlags(GlassVariant variant, std::uint64_t options) {
    return ((options & GlassOptionBoostWhitePoint) != 0 ? 0x2000u : 0u) | (variant == GlassVariant::AppIcons || variant == GlassVariant::Text ? 0x400u : 0u);
}

//@own: the base of the configuration a variant is
std::uint64_t GlassBaseOf(GlassVariant variant) {
    switch (variant) {
    case GlassVariant::Regular:
    case GlassVariant::Window:
    case GlassVariant::Tab: return 1;
    case GlassVariant::Clear: return GlassBaseClear;
    case GlassVariant::Control: return GlassBaseControl;
    case GlassVariant::Slider: return GlassBaseSlider;
    case GlassVariant::Menu: return GlassBaseMenu;
    case GlassVariant::ControlCenter: return GlassBaseControlCenter;
    case GlassVariant::Siri: return GlassBaseSiri;
    case GlassVariant::NotificationCenter: return GlassBaseNotificationCenter;
    case GlassVariant::Sidebar: return GlassSidebarProperty;
    case GlassVariant::Inspector: return 0;   // the inspector's configuration sets the sidebar's property byte to 0
    case GlassVariant::Dock: return GlassBaseDock;
    case GlassVariant::CartouchePopover: return GlassBaseCartouchePopover;
    case GlassVariant::AppIcons: return GlassBaseAppIcons;
    case GlassVariant::Text: return GlassBaseText;
    case GlassVariant::FocusBorder: return GlassBaseFocusBorder;
    }
    return 1;
}

//@own: the parameters(in:) of the recipe a glass asks for
void RecipeParameters(const GlassConfiguration& configuration, const ParametersContext& context, Parameters& recipe, Seams& seams) {
    if (IsKnob(configuration.Variant)) ControlRecipeParameters(context, configuration.Variant == GlassVariant::Slider, recipe, seams);
    else if (configuration.Variant == GlassVariant::Menu) MenuRecipeParameters(context, recipe, seams);
    else if (configuration.Variant == GlassVariant::Window) WindowRecipeParameters(context, recipe, seams);
    else if (configuration.Variant == GlassVariant::Siri) SiriRecipeParameters(context, recipe, seams);
    else if (configuration.Variant == GlassVariant::NotificationCenter) NotificationCenterRecipeParameters(context, recipe, seams);
    else if (configuration.Variant == GlassVariant::Sidebar || configuration.Variant == GlassVariant::Inspector) SidebarRecipeParameters(context, recipe, seams);
    else if (configuration.Variant == GlassVariant::Tab) TabRecipeParameters(context, recipe, seams);
    else if (configuration.Variant == GlassVariant::Dock) DockRecipeParameters(context, recipe, seams);
    else if (configuration.Variant == GlassVariant::CartouchePopover) CartouchePopoverRecipeParameters(context, recipe, seams);
    else if (configuration.Variant == GlassVariant::AppIcons) AppIconsRecipeParameters(context, recipe, seams);
    else if (configuration.Variant == GlassVariant::Text) TextRecipeParameters(context, recipe, seams);
    else if (configuration.Variant == GlassVariant::FocusBorder) FocusBorderRecipeParameters(context, recipe, seams);
    else if (IsClear(configuration.Variant)) ClearRecipeParameters(context, configuration.Variant == GlassVariant::ControlCenter, recipe, seams);
    else RegularRecipeParameters(context, recipe, seams);
}

// The context of the regular capsule. NOT VERIFIED: the values are a capture on 26A434: pixel length 0.5, luminance 1, idiom 1, an active
// window, pocket and headroom nil, flags 0x88183, options 4, base 1, subvariant tag 1,
// layers 0x7006035F. The dimensions are the capsule's shorter side. The diffusion (field 24) and
// its flag are the configuration's, as resolveLayers and the flags builder write them.
//@own: the selection that fills these is not read on 26B131
void GlassContext(const GlassConfiguration& configuration, ParametersContext& context) {
    std::uint8_t* c = context.Bytes;
    std::memset(c, 0, sizeof context.Bytes);
    const double minimum = std::min(configuration.Width, configuration.Height);
    Store<double>(c, EnvironmentPixelLength, 0.5);
    c[EnvironmentColorScheme] = configuration.Appearance == GlassAppearance::Dark ? 1 : 0;
    Store<float>(c, 124, 1.0f);
    // The dimensions: the metrics' minimumDistance and minimumDistanceOfLargestArea (26A434), a lone shape's
    // short side for both.
    Store<double>(c, EnvironmentDimensions, configuration.Metrics ? configuration.Metrics->MinimumDistance : minimum);
    Store<double>(c, 152, configuration.Metrics ? configuration.Metrics->MinimumDistanceOfLargestArea : minimum);
    c[EnvironmentIdiom] = configuration.Variant == GlassVariant::FocusBorder ? GlassIdiomTV : configuration.Idiom;
    c[163] = c[164] = c[165] = c[166] = 1;
    GlassContextDiffusion(configuration.Diffusion, context);
    c[181] = 1;
    c[196] = 1;
    Store<const void*>(c, EnvironmentFeatures, Features().Bytes);
    Store<std::uint64_t>(c, ContextFlags, 0x88183 | GlassContextDiffusionFlags(configuration.Diffusion) |
                                              GlassContextTintFlags(!GlassTintsOf(configuration).empty()) |
                                              GlassContextIdentityFlags(configuration.Options) |
                                              GlassContextVariantFlags(configuration.Variant, configuration.Options) |
                                              ((configuration.Options & GlassOptionForceSubdued) != 0 ? 4u : 0u));
    Store<std::uint64_t>(c, ContextOptions, 4);
    Store<std::uint64_t>(c, ContextBase, GlassBaseOf(configuration.Variant));
    if (configuration.Variant == GlassVariant::Text) {
        c[ContextBase + 12] = 1;   // no normalized factor
        if (configuration.TextFrost) Store<float>(c, ContextBase, *configuration.TextFrost);
        else c[ContextBase + 4] = 1;
        if (configuration.TextDimensions) Store<GlassTextDimensions>(c, 96, *configuration.TextDimensions);
        else c[120] = 1;
    }
    if (IsKnob(configuration.Variant)) c[EnvironmentTint + 16] = 1;   // no tint; only the slider's step reads it
    c[320] = configuration.Variant == GlassVariant::Sidebar || configuration.Variant == GlassVariant::Inspector ? GlassSidebarTag : configuration.Variant == GlassVariant::Text ? 0 : 0x80;
    c[324] = 1;
    c[ContextInteraction] = static_cast<std::uint8_t>(configuration.Interaction);
    if (configuration.Variant == GlassVariant::Window) Store<std::uint16_t>(c, ContextSubvariant, GlassSubvariantWindow);
    if (configuration.Variant == GlassVariant::Siri) Store<std::uint16_t>(c, ContextSubvariant, configuration.Subvariant);
    if (configuration.Variant == GlassVariant::Tab) Store<std::uint16_t>(c, ContextSubvariant, GlassSubvariantTab);
    // The layers excluded for the options (sub_195EB55E0).
    const std::uint64_t layers = configuration.Variant == GlassVariant::Siri          ? GlassSiriLayers
                                 : configuration.Variant == GlassVariant::FocusBorder ? GlassFocusBorderLayers
                                                                                      : 0x7006035F;
    Store<std::uint64_t>(c, ContextLayers, layers & ~(((configuration.Options & GlassOptionExcludeShadow) != 0 ? std::uint64_t{0x20002001} : 0) |
                                                             ((configuration.Options & GlassOptionExcludeForegroundEffects) != 0 ? std::uint64_t{0x10C320} : 0)));
}

namespace {

// The shape of the result: a capsule is the rounded rectangle whose radius is half its shorter side (the shape is the
// caller's, not the recipe's); a rounded rectangle's radius and curve are the caller's too.
//@own: the caller's shape carried into the result
ResolvedGlass GlassWithShape(const GlassConfiguration& configuration) {
    ResolvedGlass glass;
    glass.Shape.Width = configuration.Width;
    glass.Shape.Height = configuration.Height;
    glass.Shape.CornerRadius =
        configuration.CornerRadius.value_or(std::min(configuration.Width, configuration.Height) * 0.5);
    glass.Shape.CornerCurve = configuration.CornerCurve;
    return glass;
}

// NOT VERIFIED: the key's fields beyond the context's are a capture on 26A434 (platter opacity 1, optimization level 0,
// content effect 0).
//@own: the ResolvedComposite.Key of a configuration's context, as GlassResolveRecipe (sub_195F54CD8) passes it
CompositeKey GlassCompositeKeyOf(const ParametersContext& context) {
    CompositeKey key;
    key.Flags = Load<std::uint64_t>(context.Bytes, ContextFlags);
    key.Layers = Load<std::uint64_t>(context.Bytes, ContextLayers);
    key.SubvariantTag = context.Bytes[ContextSubvariant + 2];
    key.ColorScheme = context.Bytes[EnvironmentColorScheme];
    return key;
}

//@own: after the composite, the layer extent, the background filter and the composer, as ResolveGlass runs them
void ComposeResolvedGlass(ResolvedGlass& glass, const GlassConfiguration& configuration, const ParametersContext& context) {
    std::memcpy(glass.Parameters.Bytes, glass.Recipe.Bytes, ParametersSize);
    if (configuration.Look) {
        ApplyGlassLook(*configuration.Look, glass.Parameters);
        std::memcpy(glass.Recipe.Bytes, glass.Parameters.Bytes, ParametersSize);
    }
    GlassLayerExtent(glass.Parameters, glass.Shape.ExtentLower, glass.Shape.ExtentUpper);
    const std::uint64_t flags = Load<std::uint64_t>(glass.Recipe.Bytes, ResolvedRecipeFlags);
    BackgroundFilterValue background{};
    BackgroundFilterFromParameters(glass.Parameters, flags, Features().Bytes, background, glass.Seams);
    glass.GlassBackground = BackgroundFilterInputs(background);
    if (configuration.Look && configuration.Look->dispersion != 0.0) {
        const GlassLook& look = *configuration.Look;
        const auto put = [&](const char* key, double value) { glass.GlassBackground.push_back({key, FilterInput::Kind::Double, {value}}); };
        put("inputAberrationAmount", look.dispersion), put("inputAberrationHeight", std::max(look.dispersionDepth, 0.1));
        put("inputAberrationOffset", look.dispersionOffset), put("inputAberrationAngle", look.dispersionAngle * std::numbers::pi / 180.0);
    }
    glass.Background = background;
    const std::uint8_t* subvariant = context.Bytes + ContextSubvariant;
    const std::vector<GlassTintElement> tints = GlassTintsOf(configuration);
    ComposeLayers(glass, Features().Bytes, Load<std::uint16_t>(subvariant, 0) | (std::uint32_t(subvariant[2]) << 16),
                  context.Bytes[EnvironmentIdiom], tints,
                  GlassTintRecipeOf(GlassRoleOf(configuration.Variant), Features().Bytes), configuration.FocusX, configuration.FocusY);
}

} // namespace

// The recipe, the composite of the lone glass (one key of weight one: GlassResolveRecipe, sub_195F54CD8, with the
// context's flags, layers, platter opacity 1 and color scheme), then the composer.
//@own: the entry point, the recipe then the composer
ResolvedGlass ResolveGlass(const GlassConfiguration& configuration) {
    ResolvedGlass glass = GlassWithShape(configuration);
    ParametersContext context{};
    GlassContext(configuration, context);
    Parameters recipe{};
    RecipeParameters(configuration, context, recipe, glass.Seams);
    const CompositeKey key = GlassCompositeKeyOf(context);
    GlassCompositeParameters(recipe, key, context, Features().Bytes, glass.Recipe, glass.Seams);
    ComposeResolvedGlass(glass, configuration, context);
    return glass;
}

// The materialize's glass at progress p: the composite {G2: 1 - p, G: p} (GlassMaterialAnimation26B131.md), G2 the glass
// with identity and forceColorResolution. Each key's Parameters are its recipe's, the identity modifier for G2, with the
// key's platter opacity; the weighted branch sums them (two keys always take it, a weight of 0 or 1 included); then the
// composite's tail as for one key with the keys' layers and flags ORed and the mixed platter opacity kept (the colour
// scheme is the glass's: both keys have it, so the signed weight sum has its sign). The tint, when the glass has one, is
// Color.MixProvider(clear, tint, perceptual) at p.
//@own: the materialize's entry point, the two keys' recipes, the weighted composite, then the composer
ResolvedGlass ResolveGlassMixed(const GlassConfiguration& configuration, double progress) {
    ResolvedGlass glass = GlassWithShape(configuration);
    GlassConfiguration start = configuration;
    start.Options |= GlassOptionIdentity | GlassOptionForceColorResolution;
    const GlassConfiguration* ends[2] = {&start, &configuration};
    Parameters keys[2] = {};
    CompositeKey composite;
    ParametersContext context{};
    for (int i = 0; i < 2; ++i) {
        GlassContext(*ends[i], context);
        RecipeParameters(configuration, context, keys[i], glass.Seams);
        const CompositeKey key = GlassCompositeKeyOf(context);
        GlassCompositeKeyParameters(keys[i], key, context, glass.Seams);
        Store<float>(keys[i].Bytes, ParametersPlatterOpacity, key.PlatterOpacity);
        if (i == 0) {
            composite = key;
        } else {
            composite.Flags |= key.Flags;
            composite.Layers |= key.Layers;
        }
    }
    const double weights[2] = {1.0 - progress, progress};
    Parameters mixed{};
    GlassCompositeWeightedParameters(keys, weights, mixed, glass.Seams);
    composite.PlatterOpacity = Load<float>(mixed.Bytes, ParametersPlatterOpacity);
    GlassCompositeParameters(mixed, composite, Features().Bytes, glass.Recipe, glass.Seams);

    GlassConfiguration tinted = configuration;
    const float fraction = static_cast<float>(progress);
    if (tinted.Tint) tinted.Tint = MaterializeTint(*tinted.Tint, fraction);
    for (GlassTintElement& element : tinted.Tints) element.Color = MaterializeTint(element.Color, fraction);
    ComposeResolvedGlass(glass, tinted, context);
    return glass;
}

//@own: the mix's entry point, IdentityRecipe and the glass's recipe mixed, then as for one key
ResolvedGlass ResolveGlassMix(const GlassConfiguration& configuration, double fraction) {
    ResolvedGlass glass = GlassWithShape(configuration);
    ParametersContext context{};
    GlassContext(configuration, context);
    Parameters recipe{};
    RecipeParameters(configuration, context, recipe, glass.Seams);
    Parameters identity = recipe, mixed{};
    IdentityRecipeModifier(identity, context, false, glass.Seams);
    GlassMixParameters(identity, recipe, fraction, mixed, glass.Seams);
    GlassCompositeParameters(mixed, GlassCompositeKeyOf(context), context, Features().Bytes, glass.Recipe, glass.Seams);
    ComposeResolvedGlass(glass, configuration, context);
    return glass;
}

namespace {

// The composite of several keys, each its own configuration's: their Parameters summed by weight, their flags and layers ORed, and the rest
// composed under the key `leads`.
//@own: the weighted composite's glass, as the materialize's
ResolvedGlass ResolveGlassWeighted(const GlassConfiguration& shape, std::span<const GlassConfiguration> ends, std::span<const double> weights, std::size_t leads) {
    ResolvedGlass glass = GlassWithShape(shape);
    std::vector<Parameters> keys(ends.size());
    std::vector<ParametersContext> contexts(ends.size());
    CompositeKey composite;
    for (std::size_t i = 0; i < ends.size(); ++i) {
        GlassContext(ends[i], contexts[i]);
        RecipeParameters(ends[i], contexts[i], keys[i], glass.Seams);
        const CompositeKey key = GlassCompositeKeyOf(contexts[i]);
        GlassCompositeKeyParameters(keys[i], key, contexts[i], glass.Seams);
        Store<float>(keys[i].Bytes, ParametersPlatterOpacity, key.PlatterOpacity);
        if (i == 0) {
            composite = key;
        } else {
            composite.Flags |= key.Flags;
            composite.Layers |= key.Layers;
        }
    }
    Parameters mixed{};
    GlassCompositeWeightedParameters(keys, weights, mixed, glass.Seams);
    composite.PlatterOpacity = Load<float>(mixed.Bytes, ParametersPlatterOpacity);
    GlassCompositeParameters(mixed, composite, Features().Bytes, glass.Recipe, glass.Seams);
    ComposeResolvedGlass(glass, ends[leads], contexts[leads]);
    return glass;
}

} // namespace

// The Resolved's animatable data is its keys' weights: a flip of the adapted scheme under an animation gives the keys of the two
// schemes the weights 1 - p and p, and GlassCompositeParameters' weighted branch their Parameters' sum. The result's scheme byte is
// not animated: it is the scheme whose weight is the larger (asm 0x195f57f84..0x195f58634). That the old and the new Resolved are
// mixed this way is the note's inference.
//@own: the adapting glass's entry point, the two schemes' recipes, the weighted composite, then the composer
ResolvedGlass ResolveGlassAdapting(const GlassConfiguration& configuration, double progress) {
    GlassConfiguration ends[2] = {configuration, configuration};
    ends[0].Appearance = configuration.Appearance == GlassAppearance::Dark ? GlassAppearance::Light : GlassAppearance::Dark;
    const double weights[2] = {1.0 - progress, progress};
    return ResolveGlassWeighted(configuration, ends, weights, progress < 0.5 ? 0 : 1);
}

// The same composite over the two interaction states, both glasses of one variant, as a floating view's material changes under UIKit's focus
// animation; that UIKit mixes them this way is deduced from the Resolved's animatable data, as above.
//@own: the focused glass's entry point, a key for each state
ResolvedGlass ResolveGlassRollover(const GlassConfiguration& configuration, double progress) {
    GlassConfiguration ends[2] = {configuration, configuration};
    ends[0].Interaction = GlassInteraction::Idle, ends[1].Interaction = GlassInteraction::Rollover;
    const double weights[2] = {1.0 - progress, progress};
    return ResolveGlassWeighted(configuration, ends, weights, 1);
}

// The same composite over the subvariants. The metrics are the glass's own for every key: the surface's size changes with the state itself, not
// under the subvariant's animation (sub_263F59A34).
//@own: the changing Siri glass's entry point, a key for each subvariant
ResolvedGlass ResolveGlassSubvariants(const GlassConfiguration& configuration, std::span<const GlassSubvariantWeight> subvariants) {
    std::vector<GlassConfiguration> ends(subvariants.size(), configuration);
    std::vector<double> weights(subvariants.size());
    for (std::size_t i = 0; i < subvariants.size(); ++i) ends[i].Subvariant = subvariants[i].Subvariant, weights[i] = subvariants[i].Weight;
    return ResolveGlassWeighted(configuration, ends, weights, ends.size() - 1);
}

} // namespace Glassier::Material::Recipe
