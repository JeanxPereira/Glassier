#include <Glassier/Material/GlowTreeLayers.h>

#include <Glassier/Render/Filter.h>

#include <algorithm>
#include <array>
#include <vector>

namespace Glassier::Material::Glow {

namespace {

// `filters.vibrantColorMatrix` with inputBackdropAware and the layer's matrix, no clamp set.
//@re D SwiftUICore FlexCoreInteractionModifier.GlowContainer.body.getter
std::shared_ptr<const Render::Filter> GlowFilter(const Recipe::RecipeColorMatrix& matrix) {
    auto filter = Render::Filter::Make(Render::Filter::kVibrantColorMatrix);
    filter->values.set_numbers("inputColorMatrix", std::vector<double>(std::begin(matrix.M), std::end(matrix.M)));
    filter->values.set_numbers("inputBackdropAware", {1.0});
    return filter;
}

//@own: a layer's frame set only where it differs
void Place(Render::Layer& layer, double x, double y, double w, double h) {
    const Render::LayerFields& f = layer.Fields();
    if (f.bounds.w != w || f.bounds.h != h) layer.SetBounds({0.0, 0.0, w, h});
    if (f.position[0] != x + w * 0.5 || f.position[1] != y + h * 0.5) layer.SetPosition(x + w * 0.5, y + h * 0.5);
}

//@own: a layer's opacity, hidden at 0, set only where it differs
void Fade(Render::Layer& layer, double opacity) {
    const bool hidden = !(opacity > 0.0);
    if (layer.Fields().hidden != hidden) layer.SetHidden(hidden);
    const auto byte = static_cast<std::uint8_t>(std::clamp(opacity, 0.0, 1.0) * 255.0 + 0.5);
    if (layer.Fields().opacity != byte) layer.SetOpacity(static_cast<float>(opacity));
}

} // namespace

// BigGlow's white background; LittleGlow's shadow: white, opacity 1, offset 0, its path the bounds.
//@re D SwiftUICore FlexCoreInteractionModifier.GlowContainer.body.getter
GlowTreeLayers::GlowTreeLayers() {
    big_.SetName("FlexInteraction.BigGlow");
    big_.SetBackgroundColor(1.0f, 1.0f, 1.0f, 1.0f);
    little_.SetName("FlexInteraction.LittleGlow");
    const float white[4] = {1.0f, 1.0f, 1.0f, 1.0f};
    little_.SetShadowPathIsBounds(true);
    little_.SetShadowOffset(0.0f, 0.0f);
    little_.SetShadowOpacity(1.0f);
    little_.SetShadowColor(white);
    big_.SetFilters({GlowFilter(GlowBigMatrix())});
    clip_.SetMasksToBounds(true);
    clip_.AddSublayer(&big_);
    clip_.AddSublayer(&little_);
}

//@re D SwiftUICore FlexCoreInteractionModifier.GlowContainer.body.getter
void GlowTreeLayers::Update(const GlowValues& values, bool dark, const Rect& frame, double cornerRadius, double scale) {
    const GlowLayers layers = GlowLayersOf(values, dark);
    if (!dark_ || *dark_ != dark) little_.SetFilters({GlowFilter(GlowLittleMatrix(dark))}), dark_ = dark;
    Place(clip_, frame.x, frame.y, frame.width, frame.height);
    const double corner = std::min(cornerRadius, std::min(frame.width, frame.height) * 0.5);
    if (clip_.Fields().cornerRadius != corner) clip_.SetCornerRadius(corner);
    Place(big_, 0.0, 0.0, frame.width, frame.height);
    Fade(big_, layers.big.opacity);
    const GlowLittleLayer& l = layers.little;
    const bool drawn = l.diameter > 0.0 && l.scale > 0.0;
    Fade(little_, drawn ? l.opacity : 0.0);
    const bool hidden = big_.Fields().hidden && little_.Fields().hidden;
    if (clip_.Fields().hidden != hidden) clip_.SetHidden(hidden);
    if (!drawn) return;
    Place(little_, l.center.x - l.diameter * 0.5, l.center.y - l.diameter * 0.5, l.diameter, l.diameter);
    if (little_.Fields().cornerRadius != l.diameter * 0.5) little_.SetCornerRadius(l.diameter * 0.5);
    if (little_.Fields().contentsScale != scale) little_.SetContentsScale(scale);
    if (little_.Fields().shadowRadius != static_cast<float>(l.shadowRadius)) little_.SetShadowRadius(static_cast<float>(l.shadowRadius));
    const double s = l.scale;
    const std::array<double, 16> matrix {s, 0, 0, 0, 0, s, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
    if (little_.Fields().transform != matrix) little_.SetTransform(matrix);
}

} // namespace Glassier::Material::Glow
