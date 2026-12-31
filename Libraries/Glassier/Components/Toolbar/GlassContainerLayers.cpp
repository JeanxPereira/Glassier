#include <Glassier/Components/GlassContainerLayers.h>

#include <Glassier/Render/Filter.h>

#include <algorithm>
#include <array>
#include <cmath>

namespace Glassier::Components {

//@own: the opacity, the scale about the centre and the gaussianBlur of a content's Appearance (GlassAppearanceBlur26B131.md)
void SetContentEffect(Render::Layer& layer, const GlassContentEffect& effect, Point shift) {
    const Render::LayerFields& f = layer.Fields();
    const auto byte = static_cast<std::uint8_t>(std::lround(std::clamp(effect.opacity, 0.0, 1.0) * 255.0));
    if (f.opacity != byte) layer.SetOpacity(static_cast<float>(effect.opacity));
    const std::array<double, 16> matrix {effect.scaleX, 0, 0, 0, 0, effect.scaleY, 0, 0, 0, 0, 1, 0, shift.x, shift.y, 0, 1};
    if (f.transform != matrix) layer.SetTransform(matrix);
    const double held = f.filters.empty() ? 0.0 : f.filters[0]->values.get_float_key("inputRadius", 0.0);
    if (held == effect.blurRadius) return;
    if (effect.blurRadius > 0.0) {
        auto blur = Render::Filter::Make(Render::Filter::kGaussianBlur);
        blur->values.set_numbers("inputRadius", {effect.blurRadius});
        layer.SetFilters({blur});
    } else {
        layer.SetFilters({});
    }
}

//@own: the plan's steps as layers in order
void GlassContainerLayers::Update(Render::LayerContext& context, const GlassContainer::ContainerFrame& frame, Point origin, double scale,
                                  std::optional<double> spacing, const GlassContainerContent& content, const std::string& contentKey, Size size) {
    SetLayerFrame(root_, {0.0, 0.0, size.width, size.height});
    std::vector<Render::Layer*> order;
    std::size_t glasses = 0, contents = 0;
    for (const GlassContainerStep& step : GlassContainerPlanOf(frame, origin, scale, spacing).steps) {
        if (glasses == glass_.size()) glass_.push_back(std::make_unique<GlassGroupLayer>());
        const bool materializes = step.kind == GlassContainerStep::Kind::Materialize;
        GlassScene scene {step.shapes, step.kind == GlassContainerStep::Kind::Container ? step.spacing : std::nullopt, {}};
        if (materializes) scene.progress = step.progress;
        glass_[glasses]->Update(context, scene, size);
        order.push_back(&glass_[glasses++]->Root());
        if (!materializes || !content) continue;
        const GlassItemContent item = content(frame.elements[step.elements.front()]);
        if (item.image == nullptr || item.image->width <= 0 || item.image->height <= 0 || step.effect.opacity == 0.0) continue;
        if (contents == contents_.size()) contents_.push_back(std::make_unique<ContentsLayer>(context_));
        ContentsLayer& layer = *contents_[contents++];
        layer.Show(contentKey, *item.image, static_cast<int>(std::lround(item.x)), static_cast<int>(std::lround(item.y)), scale);
        SetContentEffect(layer.Root(), step.effect);
        order.push_back(&layer.Root());
    }
    ArrangeSublayers(root_, order);
}

} // namespace Glassier::Components
