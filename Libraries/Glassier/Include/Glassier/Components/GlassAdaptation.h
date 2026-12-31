#pragma once

// A glass adapting to what is behind it, on the client's side (Glassier-Evidence Notes/DesignLibrary/AdaptiveGlass26B131.md): the luma its
// backdrop layer is told, as SDFLayer and the luminance aggregator pass it on, and the colour scheme GlassMaterialProvider.updateState
// keeps from it.

#include <Glassier/Material/GlassAdaptation.h>
#include <Glassier/Material/GlassRecipe.h>
#include <Glassier/Render/Layer.h>
#include <Glassier/Runtime/AnimatedValue.h>

#include <cstdint>
#include <optional>

namespace Glassier::Components {

class GlassAdaptation {
public:
    // The glass's state brought to `now`: the backdrop layer's samples taken (`frame` the layer's rectangle in its host), the settle timer
    // run, the scheme held through the range under the environment's. True when the adapted appearance changed.
    bool Step(const Render::LayerContext& context, const Render::Layer& backdrop, const Rect& frame, Material::Recipe::GlassAppearance environment,
              double now);
    // The appearance the glass and what is on it resolve with: the environment's before a luminance is known.
    Material::Recipe::GlassAppearance Appearance() const { return dark_ ? Material::Recipe::GlassAppearance::Dark : Material::Recipe::GlassAppearance::Light; }
    // The weight of that appearance's glass against the other's while the glass changes (GlassScene::adapting); none at rest. The scheme
    // changes under Animation.default; what is on the glass takes the new one at once.
    std::optional<double> Weight() const;
    // The luminance the scheme was last taken from.
    std::optional<float> Luminance() const { return aggregator_.Published(); }
    // When Step is wanted again without a new sample (the settle timer).
    std::optional<double> Due() const { return aggregator_.Due(); }

private:
    Material::Recipe::LuminanceAggregator aggregator_;
    std::uint32_t samples_ = 0;
    std::optional<float> layerLuma_;                          // SDFLayer.currentLuminance
    std::optional<Material::Recipe::GlassAppearance> environment_;
    std::optional<bool> adapted_;                             // the State's adapted scheme
    bool dark_ = false;
    Runtime::AnimatedValue darkness_ {0.0};   // 1 the dark glass
    std::optional<double> last_;
};

} // namespace Glassier::Components
