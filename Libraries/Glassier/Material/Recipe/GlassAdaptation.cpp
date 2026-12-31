// A glass adapting to what is behind it (Glassier-Evidence Notes/DesignLibrary/AdaptiveGlass26B131.md, 26B131).
#include "Material/Recipe/Defaults.h"
#include <Glassier/Material/GlassAdaptation.h>

#include <algorithm>
#include <cmath>

namespace Glassier::Material::Recipe {

// t' = round((t + rate) * 4) * 0.25, never before ceil(t * 4 + 0.04) * 0.25.
//@re D QuartzCore CA::OGL::update_backdrop_luma
double NextBackdropLumaTime(double time, double rate) {
    return std::max(std::round((time + rate) * 4.0) * 0.25, std::ceil(time * 4.0 + 0.04) * 0.25);
}

// v = round(a2 * 64) * 0.015625 (the blend with the region's earlier samples is not here: BackdropLuma26B131).
//@re D QuartzCore ___ZN2CA3OGL20update_backdrop_lumaERNS0_8RendererE_block_invoke
float QuantizeBackdropLuma(float luma) {
    return std::round(luma * 64.0f) * 0.015625f;
}

//@re D SwiftUICore SDFLayer.backdropLayer(_:didChangeLuma:)
float QuantizeLayerLuma(float luma) {
    return std::round(luma * 32.0f) * 0.03125f;
}

//@re D SwiftUICore MaterialLuminanceAggregator.updateSample
void LuminanceAggregator::Update(std::uint64_t producer, float luma, const Rect& rect, double now) {
    const auto found = std::ranges::find(producers_, producer, &Producer::id);
    if (found != producers_.end()) found->luma = luma, found->rect = rect;
    else producers_.push_back({producer, luma, rect});
    Process(now);
}

//@own: a glass layer gone from its host takes its sample with it
void LuminanceAggregator::Remove(std::uint64_t producer, double now) {
    if (std::erase_if(producers_, [producer](const Producer& p) { return p.id == producer; }) != 0) Process(now);
}

//@re D SwiftUICore MaterialLuminanceAggregator.update(colorScheme:)
void LuminanceAggregator::Reset() {
    producers_.clear();
    ema_.reset(), published_.reset(), due_.reset();
}

// The settle timer's closure: the mean forgotten, the luma processed again.
//@re D SwiftUICore MaterialLuminanceAggregator.processAggregatedLuma
bool LuminanceAggregator::Step(double now) {
    if (!due_ || now < *due_) return false;
    due_.reset(), ema_.reset();
    return Process(now);
}

//@re D SwiftUICore MaterialLuminanceAggregator.aggregatedLuma
std::optional<float> LuminanceAggregator::Aggregated() const {
    double sum = 0.0, area = 0.0;
    for (const Producer& producer : producers_) {
        const double weight = producer.rect.width * producer.rect.height;
        sum += static_cast<double>(producer.luma) * weight, area += weight;
    }
    if (!(area > 0.0)) return std::nullopt;
    return static_cast<float>(sum / area);
}

// ema = new * 0.7 + old * 0.3 (the first sample is the mean itself); published = round(min(ema, 1) * 32) / 32, 0 for a mean not
// above 0; the mean more than 1/32 from the sample (re)arms the settle timer.
//@re D SwiftUICore MaterialLuminanceAggregator.processAggregatedLuma
bool LuminanceAggregator::Process(double now) {
    const std::optional<float> sample = Aggregated();
    if (!sample) return false;
    ema_ = ema_ ? *sample * LuminanceEmaWeight + *ema_ * (1.0f - LuminanceEmaWeight) : *sample;
    const float published = *ema_ <= 0.0f ? 0.0f : std::round(std::min(*ema_, 1.0f) * 32.0f) * 0.03125f;
    if (std::abs(*ema_ - *sample) > 0.03125f) due_ = now + LuminanceSettleDelay;
    const bool changed = !published_ || *published_ != published;
    published_ = published;
    return changed;
}

// sub_195E5D3D4 and sub_195E5D4D8 without the Defaults' arrays: light 0.1 to 0.3 and dark 0.7 to 0.9 with the settings' byte 12 set (a
// customer install), 0.2 to 0.5 and 0.6 to 0.9 without.
//@re D DesignLibrary GlassMaterialProvider.HysteresisRange.default
HysteresisRange DefaultHysteresisRange() {
    return (SharedDefaultsSettings().Byte12 & 1) != 0 ? HysteresisRange {0.1f, 0.3f, 0.7f, 0.9f} : HysteresisRange {0.2f, 0.5f, 0.6f, 0.9f};
}

//@re D DesignLibrary GlassMaterialProvider.HysteresisRange.modifyColorScheme(_:context:)
void ModifyColorScheme(const HysteresisRange& range, float luminance, bool environmentDark, bool& dark) {
    const float low = environmentDark ? range.darkLow : range.lightLow, high = environmentDark ? range.darkHigh : range.lightHigh;
    if (low <= luminance && luminance <= high) return;
    dark = luminance < low;
}

//@re D DesignLibrary sub_195F63E4C
std::optional<bool> GlassAdaptedColorScheme(std::optional<bool> fixedDark, std::optional<float> luminance, bool previousDark, bool environmentDark,
                                            const HysteresisRange& range) {
    if (fixedDark) return fixedDark;
    if (!luminance) return std::nullopt;
    bool dark = previousDark;
    ModifyColorScheme(range, *luminance, environmentDark, dark);
    return dark;
}

} // namespace Glassier::Material::Recipe
