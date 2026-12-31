// A glass adapting to what is behind it, on the client's side (Glassier-Evidence Notes/DesignLibrary/AdaptiveGlass26B131.md, 26B131).
#include <Glassier/Components/GlassAdaptation.h>

#include <algorithm>

namespace Glassier::Components {

namespace R = Material::Recipe;

// SDFLayer.backdropLayer(_:didChangeLuma:) keeps the sample in steps of 1/32 and tells its observer when it differs; the observer's
// aggregator smooths it (one producer here: a GlassLayers is one SDF layer; which glasses share an aggregator is not read, seam
// LuminanceAggregatorHost). updateState then takes the luminance (the measured one; the variant's fixed and initial luminances are not
// modelled) and GlassAdaptedColorScheme the scheme: the environment's without a luminance, else the scheme held (the State's adapted
// scheme, the environment's before one) through the default range. A change of the environment's scheme forgets the samples
// (MaterialLuminanceAggregator.update(colorScheme:)).
//@re D DesignLibrary GlassMaterialProvider.updateState(_:in:)
bool GlassAdaptation::Step(const Render::LayerContext& context, const Render::Layer& backdrop, const Rect& frame, R::GlassAppearance environment,
                           double now) {
    const bool environmentDark = environment == R::GlassAppearance::Dark;
    bool jump = false;   // the environment's scheme applies at once: nothing to animate from
    if (environment_ != environment) {
        if (environment_) aggregator_.Reset(), layerLuma_.reset(), adapted_.reset();
        environment_ = environment, jump = true;
    }
    darkness_.Advance(last_ ? std::max(0.0, now - *last_) : 0.0);
    last_ = now;
    std::uint32_t samples = 0;
    const std::optional<float> sample = context.BackdropLuma(backdrop, &samples);
    if (sample && samples != samples_) {
        samples_ = samples;
        const float kept = R::QuantizeLayerLuma(*sample);
        if (!layerLuma_ || *layerLuma_ != kept) layerLuma_ = kept, aggregator_.Update(1, kept, frame, now);
    }
    aggregator_.Step(now);
    const std::optional<bool> scheme =
        R::GlassAdaptedColorScheme({}, aggregator_.Published(), adapted_.value_or(environmentDark), environmentDark, R::DefaultHysteresisRange());
    adapted_ = scheme;
    const bool dark = scheme.value_or(environmentDark);
    const bool changed = dark != dark_;
    dark_ = dark;
    if (jump) darkness_.Jump(dark ? 1.0 : 0.0);
    else if (changed) darkness_.SetTarget(dark ? 1.0 : 0.0, Runtime::ValueAnimation::Spring(0.5, 1.0));
    return changed;
}

//@own: the new scheme's weight from the animated value
std::optional<double> GlassAdaptation::Weight() const {
    const double weight = dark_ ? darkness_.Value() : 1.0 - darkness_.Value();
    if (darkness_.Settled()) return std::nullopt;
    return std::clamp(weight, 0.0, 1.0);
}

} // namespace Glassier::Components
