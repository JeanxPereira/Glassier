#include <Glassier/Components/FocusBorderLayers.h>

#include <Glassier/Components/GlassLayers.h>
#include <Glassier/Components/LayerParts.h>
#include <Glassier/Material/HighlightGroup.h>
#include "Material/SdfEffect/KeyFillHighlightLayer.h"
#include "Material/SdfEffect/ShadowAndHighlight.h"
#include <Glassier/Material/ColorMap.h>
#include <Glassier/Render/Filter.h>

#include <array>
#include <cstddef>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace Glassier::Components {

namespace F = Material::Filter;
namespace R = Material::Recipe;
namespace S = Material::SdfEffect;
namespace T = Material::Tint;
using Render::Layer;

namespace {

//@own: a recipe layer's property, which the composer always sets
const std::vector<double>& PropertyOf(const R::GlassLayer& layer, const char* name) {
    for (const R::LayerProperty& property : layer.Properties)
        if (property.Name == name) return property.Values;
    throw std::logic_error(std::string("FocusBorderLayers: ") + layer.Kind + " without " + name);
}

// A recipe layer and the group around it.
struct Found {
    const R::GlassLayer& group;
    const R::GlassLayer& layer;
};

//@own: the two found by what the composer calls them
Found Find(const R::ResolvedGlass& glass, std::string_view detail) {
    for (std::size_t i = 0; i + 1 < glass.Layers.size(); ++i)
        if (glass.Layers[i].Kind == "GroupLayer" && glass.Layers[i].Detail == detail) return {glass.Layers[i], glass.Layers[i + 1]};
    throw std::logic_error("FocusBorderLayers: the recipe has no " + std::string(detail));
}

// The CGColor updateSDFEffects takes from the ResolvedHDR cache, one stop of five numbers from `at`.
//@own: a recipe's colour property as the cache's colour
S::CGColorValue ColorOf(const std::vector<double>& v, std::size_t at = 0) {
    const auto f = [&](std::size_t i) { return static_cast<float>(v.at(at + i)); };
    return S::ResolvedHDRCGColor({f(0), f(1), f(2), f(3), f(4)});
}

// updateSDFEffects' shadow: setEffectOffset, setColor, setRadius, setOffset, setPunchout, setInvert.
//@re D SwiftUICore _$s7SwiftUI8SDFLayerC16updateSDFEffects33_05C1F5BE6EE7940FED05100EA822F7B3LL3for2at2in15backdropGroupID5blend7opacity7options4gain17maxColorComponentyAA8SDFStyleO_Siz
F::SdfLayer ShadowOf(const R::GlassLayer& layer) {
    const std::vector<double>& offset = PropertyOf(layer, "offset");
    S::SdfShadowValues v;
    v.effectOffset = PropertyOf(layer, "inset").at(0);
    v.color = S::ConvertCGColor(ColorOf(PropertyOf(layer, "color")));
    v.radius = PropertyOf(layer, "radius").at(0);
    v.offset[0] = offset.at(0), v.offset[1] = offset.at(1);
    v.punchout = PropertyOf(layer, "knockout").at(0) != 0.0;
    v.invert = PropertyOf(layer, "inverted").at(0) != 0.0;
    return S::SdfShadowRecord(v);
}

// Its glass highlight: setEffectOffset, setColor, setHeight, setAngle, setGlobal, setSpread, setAmount, setCurvature.
//@re D SwiftUICore _$s7SwiftUI8SDFLayerC16updateSDFEffects33_05C1F5BE6EE7940FED05100EA822F7B3LL3for2at2in15backdropGroupID5blend7opacity7options4gain17maxColorComponentyAA8SDFStyleO_Siz
F::SdfLayer HighlightOf(const R::GlassLayer& layer) {
    S::SdfGlassHighlightValues v;
    v.effectOffset = PropertyOf(layer, "inset").at(0);
    v.color = S::ConvertCGColor(ColorOf(PropertyOf(layer, "color")));
    v.height = PropertyOf(layer, "height").at(0);
    v.angle = PropertyOf(layer, "angle").at(0);
    v.global = PropertyOf(layer, "appliesDisplayAngle").at(0) != 0.0;
    v.spread = PropertyOf(layer, "spread").at(0);
    v.amount = PropertyOf(layer, "amount").at(0);
    v.curvature = PropertyOf(layer, "curvature").at(0);
    return S::SdfGlassHighlightRecord(v);
}

// Its gradient: setColors (the cache's CGColors), setDistances, no interpolations, setPremultiplied.
//@re D SwiftUICore _$s7SwiftUI8SDFLayerC16updateSDFEffects33_05C1F5BE6EE7940FED05100EA822F7B3LL3for2at2in15backdropGroupID5blend7opacity7options4gain17maxColorComponentyAA8SDFStyleO_Siz
T::Gradient GradientOf(const R::GlassLayer& layer) {
    const std::vector<double>& colors = PropertyOf(layer, "colors");
    std::vector<T::GradientStop> stops;
    for (std::size_t i = 0; i < colors.size(); i += 5) {
        const S::CGColorValue c = ColorOf(colors, i);
        stops.push_back({static_cast<float>(c.components[0]), static_cast<float>(c.components[1]), static_cast<float>(c.components[2]),
                         static_cast<float>(c.components[3]), static_cast<float>(colors[i + 4])});
    }
    std::vector<float> distances;
    for (const double d : PropertyOf(layer, "distances")) distances.push_back(static_cast<float>(d));
    return T::SdfGradientOf(stops, distances, std::nullopt, true);
}

} // namespace

struct FocusBorderLayers::Impl {
    // An SDF layer over the shape: the effect's layer, the subset SwiftUI puts between, the element.
    struct Effect {
        Layer layer, subset, element;
    };
    Layer root, glowGroup;
    Effect glow, key, fill, edge;
    R::GlassConfiguration shown;
    bool made = false;

    //@own: the layers in the compositor's order, back to front
    Impl() {
        for (Effect* e : {&glow, &key, &fill, &edge}) e->subset.AddSublayer(&e->element), e->layer.AddSublayer(&e->subset);
        glowGroup.SetAllowsGroupBlending(true);
        glowGroup.AddSublayer(&glow.layer);
        for (Layer* l : {&glowGroup, &key.layer, &fill.layer, &edge.layer}) root.AddSublayer(l);
    }

    //@own: an effect's group's properties on its layer: opacity, gain, the compositing filter or the matrix
    void Dress(Effect& effect, const R::GlassLayer& group, F::SdfLayer record) {
        const S::EffectLayerProperties properties = S::EffectLayerPropertiesOf(S::GroupLayerValuesOf(group));
        S::ApplySdfShapeSmoothing(S::GlassEffectLocalSmoothing(), record);
        effect.layer.SetSdfLayer(record);
        effect.layer.SetOpacity(properties.opacity);
        effect.layer.SetGain(properties.gain);
        effect.layer.SetCompositingFilter(properties.compositingFilter != 0 ? Render::Filter::Make(properties.compositingFilter) : nullptr);
        if (!properties.filters.empty()) effect.layer.SetFilters({VibrantFilterOf(properties.filters[0])});
    }
};

//@own: the layers are there from the start, empty until the first Show
FocusBorderLayers::FocusBorderLayers() : impl_(std::make_unique<Impl>()) {}

//@own: the layers leave with it
FocusBorderLayers::~FocusBorderLayers() = default;

//@own: the layer that holds the rim
Layer& FocusBorderLayers::Root() { return impl_->root; }

//@own: the recipe resolved when what it reads differs, the frames set where they do
void FocusBorderLayers::Show(const Rect& frame, double cornerRadius, bool continuous, bool dark, double focusX, double focusY) {
    Impl& d = *impl_;
    R::GlassConfiguration c;
    c.Variant = R::GlassVariant::FocusBorder;
    c.Appearance = dark ? R::GlassAppearance::Dark : R::GlassAppearance::Light;
    c.Width = frame.width, c.Height = frame.height;
    c.CornerRadius = cornerRadius, c.CornerCurve = continuous ? 1 : 0;
    c.FocusX = focusX, c.FocusY = focusY;
    SetLayerFrame(d.root, frame);
    if (d.made && SameGlassConfiguration(d.shown, c)) return;

    const R::ResolvedGlass glass = R::ResolveGlass(c);
    if (!glass.Seams.Reached.empty()) throw std::logic_error("FocusBorderLayers: " + glass.Seams.Reached.front());
    const Found glow = Find(glass, "the inner glow"), key = Find(glass, "the key highlight"), fill = Find(glass, "the fill highlight"), edge = Find(glass, "the contrast edge");
    d.Dress(d.key, key.group, HighlightOf(key.layer));
    d.Dress(d.fill, fill.group, HighlightOf(fill.layer));
    const bool sameShape = d.made && d.shown.Width == c.Width && d.shown.Height == c.Height && d.shown.CornerRadius == c.CornerRadius && d.shown.CornerCurve == c.CornerCurve;
    if (!d.made || d.shown.Appearance != c.Appearance) {
        d.Dress(d.glow, glow.group, ShadowOf(glow.layer));
        F::SdfLayer record;
        record.effect_type = F::SdfLayer::kGradient;
        d.Dress(d.edge, edge.group, record);
        d.edge.layer.SetSdfGradient(GradientOf(edge.layer));
    }
    if (!sameShape) {
        const Rect whole {0.0, 0.0, frame.width, frame.height};
        SetLayerFrame(d.glowGroup, whole);
        for (Impl::Effect* e : {&d.glow, &d.key, &d.fill, &d.edge}) {
            for (Layer* l : {&e->layer, &e->subset, &e->element}) SetLayerFrame(*l, whole);
            e->element.SetCornerRadius(glass.Shape.CornerRadius);
            e->element.SetCornerCurve(static_cast<std::uint8_t>(glass.Shape.CornerCurve));
            Render::SdfElement element;
            element.gradientOvalization = glass.Shape.Ovalization;
            e->element.SetSdfElement(element);
        }
    }
    d.shown = c;
    d.made = true;
}

} // namespace Glassier::Components
