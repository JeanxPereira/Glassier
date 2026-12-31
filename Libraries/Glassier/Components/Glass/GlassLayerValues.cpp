#include <Glassier/Components/GlassLayers.h>

#include <Glassier/Material/HighlightGroup.h>
#include "Material/SdfEffect/KeyFillHighlightLayer.h"
#include <Glassier/Material/SdfElementGroup.h>
#include <Glassier/Material/ColorMap.h>
#include "Material/Tint/TintDraw.h"
#include <Glassier/Render/Filter.h>

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <stdexcept>
#include <string>
#include <utility>

// The values a resolved glass gives its layers: the field's SDF layer, the highlight's and the tint group's, and which shapes each tint
// element meets.
namespace Glassier::Components {

namespace F = Material::Filter;
namespace R = Material::Recipe;

// The recipe's filter inputs as the key-value array render reads. A colour is a CGColor there, and CAFilter's values reach
// the render tree through CA::Render::copy_render_value, which makes a colour a Vector of its RGB components (in the
// context's colour space, here taken as the components' own) multiplied by alpha, then alpha, then the colour's content
// headroom; get_float_color_key reads the first four. A missing colour and a sublayer name are absent keys.
//@re D QuartzCore __ZN2CA6Render17copy_render_valueEPKvP12CGColorSpaceh
F::KeyValueArray GlassFilterKeys(const std::vector<Material::Recipe::FilterInput>& inputs) {
    using Kind = Material::Recipe::FilterInput::Kind;
    F::KeyValueArray keys;
    for (const Material::Recipe::FilterInput& input : inputs) {
        switch (input.Type) {
        case Kind::Float:
        case Kind::Double:
        case Kind::Bool: keys.set_numbers(input.Key, {input.Value[0]}); break;
        case Kind::Size: keys.set_numbers(input.Key, {input.Value[0], input.Value[1]}); break;
        case Kind::Color: {
            const double a = input.Value[3];
            keys.set_numbers(input.Key, {input.Value[0] * a, input.Value[1] * a, input.Value[2] * a, a});
            break;
        }
        case Kind::NilColor:
        case Kind::SublayerIndex: break;
        }
    }
    return keys;
}

// The Output effect's minimum and maximum at +0x18 and +0x1C are read off -[CASDFOutputEffect
// configureLayer:transaction:] on 26A434; that the recipe's range is that effect's minimum and maximum, and the zeros for the
// effect offset taken as 0, are the FieldPadding seam (Glass/GlassLayers.h). The smoothness is read: a lone glass effect's
// container smooths its SDFShape by Spacing.defaultValue's smaller side with the default function
// (GlassEffectLocalSmoothing), which SDFLayer.update(shape:) sets on every CASDFLayer of the shape as its smoothness
// (ApplySdfShapeSmoothing); gaussianRadius keeps +[CASDFLayer defaultValueForKey:]'s 0.
//@own: the recipe's outputSDF layer as the SDFLayer record sdf_padding reads, as far as ResolvedGlass and the readings give it
F::SdfLayer GlassFieldLayerOf(const R::ResolvedGlass& glass) {
    F::SdfLayer layer;
    layer.effect_type = F::SdfLayer::kOutput;
    F::set_effect_float(layer, 0x18, static_cast<float>(glass.Shape.ExtentLower));
    F::set_effect_float(layer, 0x1C, static_cast<float>(glass.Shape.ExtentUpper));
    Material::SdfEffect::ApplySdfShapeSmoothing(Material::SdfEffect::GlassEffectLocalSmoothing(), layer);
    return layer;
}

// SDFLayer.update(shape:) ~238-262 and ~479-486: s = max(the SDFShape's smoothness, 0); the Output style's range [a, b] gives
// lo = min(a, 0) and hi = max(s, b), then max(hi, 0); more than one element raises hi by 4.
//@re D SwiftUICore SDFLayer.update(shape:size:in:backdropGroupID:)
GlassFieldRange GlassPathFieldRange(const R::GlassConfiguration& configuration, std::optional<double> spacing, std::size_t elements) {
    const R::ResolvedGlass glass = R::ResolveGlass(configuration);
    const double smoothness = elements > 1 ? Material::SdfEffect::GlassEffectContainerSmoothness(spacing) : Material::SdfEffect::GlassEffectLocalSmoothing().smoothness;
    const double s = std::max(smoothness, 0.0);
    double hi = std::max(std::max(s, glass.Shape.ExtentUpper), 0.0);
    if (elements > 1) hi += 4.0;
    return {static_cast<float>(std::min(glass.Shape.ExtentLower, 0.0)), static_cast<float>(hi)};
}

//@own: the vibrantColorMatrix filter of a recipe's group as the tree's Filter
std::shared_ptr<Render::Filter> VibrantFilterOf(const Material::SdfEffect::VibrantColorMatrixFilter& m) {
    auto f = Render::Filter::Make(Render::Filter::kVibrantColorMatrix);
    f->values.set_numbers("inputColorMatrix", std::vector<double>(m.matrix.begin(), m.matrix.end()));
    f->values.set_numbers("inputBackdropAware", {m.backdropAware ? 1.0 : 0.0});
    if (m.clamp) f->values.set_numbers("inputClamp", {double(*m.clamp)});
    f->values.set_numbers("inputClampPreserveHue", {m.clampPreservesHue ? 1.0 : 0.0});
    return f;
}

//@own: the recipe's highlight layer and its group as the tree's CASDFLayer and filter, each step a reading named in Glass/GlassLayers.h
GlassHighlightLayer GlassHighlightLayerOf(const R::ResolvedGlass& glass, const Material::SdfEffect::SdfShapeSmoothing& smoothing) {
    namespace S = Material::SdfEffect;
    const R::GlassLayer* layer = nullptr;
    const R::GlassLayer* group = nullptr;
    for (const R::GlassLayer& candidate : glass.Layers) {
        if (candidate.Kind == "SDFLayer.glassKeyFillHighlight") layer = &candidate;
        if (candidate.Kind == "GroupLayer" && candidate.Detail == "the key-fill highlight") group = &candidate;
    }
    if (layer == nullptr || group == nullptr) throw std::invalid_argument("GlassHighlightOf: the recipe has no key/fill highlight");
    const S::EffectLayerProperties properties = S::EffectLayerPropertiesOf(S::GroupLayerValuesOf(*group));
    if (properties.opacity != 1.0f) throw std::logic_error("GlassHighlightOf: a highlight group opacity other than 1 is not read");
    if (properties.compositingFilter != 0 || properties.filters.size() != 1)
        throw std::logic_error("GlassHighlightOf: a highlight layer without one vibrantColorMatrix filter is not read");
    const S::KeyFillHighlightEffect effect = S::UpdateKeyFillHighlight(S::GlassKeyFillHighlightOf(*layer));
    const S::KeyFillHighlightRecord record = S::ConfigureLayer(effect.values);
    GlassHighlightLayer out;
    out.sdf.effect_type = F::SdfLayer::kKeyFillHighlight;
    std::memcpy(out.sdf.effect, record.bytes.data() + F::SdfLayer::kEffectStart, sizeof out.sdf.effect);
    S::ApplySdfShapeSmoothing(smoothing, out.sdf);
    out.sdf.effect_offset = S::RenderEffectOffset(effect.effectOffset);
    out.filter = properties.filters[0];
    out.gain = properties.gain;
    return out;
}

namespace {

// The tint group's layers in the recipe (GlassRecipe.cpp TintGroupLayers): the group "SDFLayer.group(compositing)" or
// "(passThrough)" at depth 1, its GroupLayer.tint and SDFLayer.gradient pairs, then on the wide path GroupLayer.destIn and
// SDFLayer.color.
struct TintLayers {
    bool present = false;
    bool compositing = false;
    std::vector<std::pair<const R::GlassLayer*, const R::GlassLayer*>> elements;
    const R::GlassLayer* fill = nullptr;
};

//@own: the recipe's tint group found by its layer kinds
TintLayers TintLayersOf(const R::ResolvedGlass& glass) {
    TintLayers t;
    for (std::size_t i = 0; i < glass.Layers.size(); ++i) {
        const R::GlassLayer& layer = glass.Layers[i];
        if (layer.Kind != "SDFLayer.group(compositing)" && layer.Kind != "SDFLayer.group(passThrough)") continue;
        if (layer.Detail != "the tint group's layers") continue;
        t.present = true;
        t.compositing = layer.Kind == "SDFLayer.group(compositing)";
        for (std::size_t k = i + 1; k < glass.Layers.size() && glass.Layers[k].Depth > layer.Depth; ++k) {
            const R::GlassLayer& child = glass.Layers[k];
            if (child.Kind == "GroupLayer.tint" && k + 1 < glass.Layers.size() && glass.Layers[k + 1].Kind == "SDFLayer.gradient")
                t.elements.emplace_back(&child, &glass.Layers[k + 1]);
            if (child.Kind == "SDFLayer.color") t.fill = &child;
        }
        break;
    }
    return t;
}

//@own: a recipe layer's property, empty when absent
std::vector<double> PropertyOf(const R::GlassLayer& layer, const char* name) {
    for (const R::LayerProperty& property : layer.Properties)
        if (property.Name == name) return property.Values;
    return {};
}

//@own: whether a shape's tags meet a tint element's shapeFilter (TintShapeFilter)
bool MeetsShapeFilter(const GlassShape& shape, const R::GlassLayer& tintGroup) {
    const std::vector<double> filter = PropertyOf(tintGroup, "shapeFilter");
    return !filter.empty() && (shape.tintTags & static_cast<std::uint64_t>(filter[0])) != 0;
}

//@own: whether two lists of filter inputs set the same keys to the same values, in order
bool SameInputs(const std::vector<R::FilterInput>& a, const std::vector<R::FilterInput>& b) {
    if (a.size() != b.size()) return false;
    for (std::size_t i = 0; i < a.size(); ++i) {
        if (a[i].Type != b[i].Type || std::strcmp(a[i].Key, b[i].Key) != 0) return false;
        for (std::size_t k = 0; k < 4; ++k)
            if (a[i].Value[k] != b[i].Value[k]) return false;
    }
    return true;
}

} // namespace

// updateSDFEffects' case 2 (TintGroup26B131.md "makeSDFEffects"): setColors (each 20-byte entry: RGBA and the headroom,
// SwiftUI's 0x7FC00000, which create_color_map's largest-headroom test passes over), setDistances as the locations,
// setInterpolations (lanes 0..3 c1x, c1y, c2x, c2y), setPremultiplied:1; no setEffectOffset (0). Case 0 (the fill):
// setEffectOffset:(inset), setColor. The gradient's padding is sdf_padding of effect type 3, the stops' +0xC the first
// stop's alpha (the colours at Gradient +0x20, five floats a stop); the fill's of type 2. SDFNode::apply's field flag of
// the gradient's own SDF layer (one element) inlines it.
//@own: the tint element's layers as a tree carries them, from the recipe's tint group (GlassTintOf's readings)
GlassTintLayers GlassTintLayersOf(const R::ResolvedGlass& glass, std::size_t element, const Material::SdfEffect::SdfShapeSmoothing& smoothing) {
    namespace S = Material::SdfEffect;
    namespace T = Material::Tint;
    const TintLayers layers = TintLayersOf(glass);
    if (element >= layers.elements.size() || layers.compositing != (layers.fill != nullptr))
        throw std::logic_error("GlassTintOf: the recipe has no tint group with that element");
    const R::GlassLayer& group = *layers.elements[element].first;
    const R::GlassLayer& gradientLayer = *layers.elements[element].second;
    const S::EffectLayerProperties properties = S::EffectLayerPropertiesOf(S::GroupLayerValuesOf(group));
    if (properties.opacity != 1.0f) throw std::logic_error("GlassTintOf: a tint group opacity other than 1 is not read");
    if (properties.gain != 1.0f) throw std::logic_error("GlassTintOf: a tint group gain other than 1 is not read");
    if (properties.filters.size() != 1 || !properties.filters[0].backdropAware)
        throw std::logic_error("GlassTintOf: a tint layer without one backdrop-aware vibrantColorMatrix is not read");
    GlassTintLayers out;
    out.gradientFilter = properties.filters[0];
    const std::vector<double> colors = PropertyOf(gradientLayer, "colors");
    const std::vector<double> distances = PropertyOf(gradientLayer, "distances");
    const std::vector<double> curves = PropertyOf(gradientLayer, "interpolations");
    if (colors.size() % 5 != 0 || colors.empty() || curves.size() % 4 != 0)
        throw std::logic_error("GlassTintOf: the gradient's colours or interpolations are malformed");
    std::vector<T::GradientStop> stops;
    for (std::size_t i = 0; i < colors.size(); i += 5)
        stops.push_back({static_cast<float>(colors[i]), static_cast<float>(colors[i + 1]), static_cast<float>(colors[i + 2]),
                         static_cast<float>(colors[i + 3]), static_cast<float>(colors[i + 4])});
    std::vector<float> locations;
    for (const double d : distances) locations.push_back(static_cast<float>(d));
    std::vector<std::array<double, 4>> interpolations;
    for (std::size_t i = 0; i < curves.size(); i += 4) interpolations.push_back({curves[i], curves[i + 1], curves[i + 2], curves[i + 3]});
    out.gradient = T::SdfGradientOf(stops, locations, interpolations, true);
    out.gradientSdf.effect_type = F::SdfLayer::kGradient;
    S::ApplySdfShapeSmoothing(smoothing, out.gradientSdf);

    // passThrough: the gradient alone.
    if (layers.fill == nullptr) return out;
    out.fills = true;
    const std::vector<double> inset = PropertyOf(*layers.fill, "inset");
    const std::vector<double> color = PropertyOf(*layers.fill, "color");
    if (color.size() != 4) throw std::logic_error("GlassTintOf: the fill has no colour");
    out.fillColor = {static_cast<float>(color[0]), static_cast<float>(color[1]), static_cast<float>(color[2]), static_cast<float>(color[3])};
    out.fillSdf.effect_type = F::SdfLayer::kFill;
    out.fillSdf.effect_offset = S::RenderEffectOffset(inset.empty() ? 0.0 : inset[0]);
    std::memcpy(out.fillSdf.effect, out.fillColor.data(), sizeof out.fillColor);
    const float headroom = 1.0f;
    std::memcpy(out.fillSdf.effect + 0x10, &headroom, sizeof headroom);
    S::ApplySdfShapeSmoothing(smoothing, out.fillSdf);
    return out;
}

// updateSDFEffects' case 0xB (SwiftUICore 0x190e58b7c): setGradientOffset, setStartColor, setEndColor, setAngle, setRadius, the
// shadow's four; configureLayer: (0x18e074524) stores the colours through convert_cgcolor (premultiplied) at the record's +24 and
// +44 with their headroom after, the angle as a float at +64, the radius, shadow effect offset, gradient start and end and alpha at
// +68..+84, the gradient offset at +88, the type 4 at +152. No setEffectOffset: 0.
//@re D QuartzCore -[CASDFGradientContourEffect configureLayer:transaction:]
std::optional<GlassContourLayer> GlassContourLayerOf(const R::ResolvedGlass& glass, const Material::SdfEffect::SdfShapeSmoothing& smoothing) {
    const R::GlassLayer* group = nullptr;
    const R::GlassLayer* layer = nullptr;
    for (std::size_t k = 0; k + 1 < glass.Layers.size(); ++k)
        if (glass.Layers[k + 1].Kind == "SDFLayer.gradientContour") group = &glass.Layers[k], layer = &glass.Layers[k + 1];
    if (layer == nullptr) return std::nullopt;
    GlassContourLayer out;
    out.opacity = PropertyOf(*group, "opacity").at(0);
    F::SdfLayer& sdf = out.sdf;
    sdf.effect_type = F::SdfLayer::kGradientContour;
    const auto put = [&](std::size_t offset, float value) { std::memcpy(sdf.effect + offset, &value, sizeof value); };
    const auto colour = [&](std::size_t offset, const std::vector<double>& c) {
        const float a = static_cast<float>(c.at(3));
        for (std::size_t i = 0; i < 3; ++i) put(offset + 4 * i, static_cast<float>(c.at(i)) * a);
        put(offset + 12, a);
        put(offset + 16, static_cast<float>(c.at(4)));
    };
    colour(0x00, PropertyOf(*layer, "startColor"));
    colour(0x14, PropertyOf(*layer, "endColor"));
    put(0x28, static_cast<float>(PropertyOf(*layer, "angle").at(0)));
    put(0x2C, static_cast<float>(PropertyOf(*layer, "radius").at(0)));
    put(0x30, static_cast<float>(PropertyOf(*layer, "shadowEffectOffset").at(0)));
    put(0x34, static_cast<float>(PropertyOf(*layer, "shadowGradientStart").at(0)));
    put(0x38, static_cast<float>(PropertyOf(*layer, "shadowGradientEnd").at(0)));
    put(0x3C, static_cast<float>(PropertyOf(*layer, "shadowAlpha").at(0)));
    put(0x40, static_cast<float>(PropertyOf(*layer, "gradientOffset").at(0)));
    Material::SdfEffect::ApplySdfShapeSmoothing(smoothing, sdf);
    return out;
}

//@own: the backdrop group's output SDF and filter as a tree carries them, the background's way (GlassFieldLayerOf)
std::optional<GlassForegroundLayer> GlassForegroundLayerOf(const R::ResolvedGlass& glass, const Material::SdfEffect::SdfShapeSmoothing& smoothing) {
    if (glass.GlassForeground.empty()) return std::nullopt;
    const R::GlassLayer* output = nullptr;
    for (const R::GlassLayer& layer : glass.Layers)
        if (layer.Kind == "GroupLayer.outputSDF") output = &layer;   // the first is the background's
    if (output == nullptr) return std::nullopt;
    const std::vector<double> range = PropertyOf(*output, "range");
    GlassForegroundLayer out;
    out.field.effect_type = F::SdfLayer::kOutput;
    F::set_effect_float(out.field, 0x18, static_cast<float>(range.at(0)));
    F::set_effect_float(out.field, 0x1C, static_cast<float>(range.at(1)));
    Material::SdfEffect::ApplySdfShapeSmoothing(smoothing, out.field);
    out.inputs = GlassFilterKeys(glass.GlassForeground);
    return out;
}

// updateSDFEffects case 9 (SwiftUICore 0x190e58fc0..0x190e59060): the mask's CASDFLayer, a fill effect of offset 0 and white
// (premultiplied, its headroom 1), the shape's smoothing.
//@re D SwiftUICore sub_190E58B7C
F::SdfLayer GlassWaveMaskOf(const Material::SdfEffect::SdfShapeSmoothing& smoothing) {
    F::SdfLayer sdf;
    sdf.effect_type = F::SdfLayer::kFill;
    sdf.effect_offset = Material::SdfEffect::RenderEffectOffset(0.0);
    const float white[5] = {1.0f, 1.0f, 1.0f, 1.0f, 1.0f};
    std::memcpy(sdf.effect, white, sizeof white);
    Material::SdfEffect::ApplySdfShapeSmoothing(smoothing, sdf);
    return sdf;
}

//@own: the shapes each tint element's shapeFilter meets (TintShapeFilter)
std::vector<std::vector<std::size_t>> GlassTintShapes(const R::ResolvedGlass& glass, std::span<const GlassShape> shapes) {
    std::vector<std::vector<std::size_t>> out;
    const TintLayers layers = TintLayersOf(glass);
    if (!layers.present) return out;
    for (const auto& element : layers.elements) {
        out.emplace_back();
        for (std::size_t i = 0; i < shapes.size(); ++i)
            if (MeetsShapeFilter(shapes[i], *element.first)) out.back().push_back(i);
    }
    return out;
}

//@own: the shapes' recipes resolved and compared, filter inputs, range and scale
bool GlassContainerDiffers(std::span<const GlassShape> shapes) {
    if (shapes.empty()) return false;
    const R::ResolvedGlass first = R::ResolveGlass(shapes[0].configuration);
    for (const GlassShape& shape : shapes.subspan(1)) {
        const R::ResolvedGlass r = R::ResolveGlass(shape.configuration);
        if (shape.scale != shapes[0].scale || !SameInputs(r.GlassBackground, first.GlassBackground) ||
            !SameInputs(r.GlassForeground, first.GlassForeground) || r.Shape.ExtentLower != first.Shape.ExtentLower ||
            r.Shape.ExtentUpper != first.Shape.ExtentUpper)
            return true;
    }
    return false;
}

} // namespace Glassier::Components
