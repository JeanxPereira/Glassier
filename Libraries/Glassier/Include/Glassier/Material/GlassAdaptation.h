#pragma once

// A glass adapting to what is behind it (Glassier-Evidence Notes/DesignLibrary/AdaptiveGlass26B131.md): the backdrop's luma as
// QuartzCore samples it and SwiftUICore smooths it, and the colour scheme DesignLibrary's GlassMaterialProvider takes from it.

#include <Glassier/Types.h>

#include <cstdint>
#include <optional>
#include <vector>

namespace Glassier::Material::Recipe {

// CA::OGL::update_backdrop_luma: the time of a backdrop layer's next sample after one at `time`, `rate` its lumaUpdateRate (0.25 by
// default): on a grid of a quarter of a second.
double NextBackdropLumaTime(double time, double rate);

// The sample as the render server sends it (steps of 1/64) and as SDFLayer keeps it (steps of 1/32).
float QuantizeBackdropLuma(float luma);
float QuantizeLayerLuma(float luma);

// MaterialLuminanceAggregator: the glass layers under one host, each a producer with its luma and its rectangle in the host's space.
class LuminanceAggregator {
public:
    // A producer's sample taken or replaced, then the luma processed at `now`.
    void Update(std::uint64_t producer, float luma, const Rect& rect, double now);
    void Remove(std::uint64_t producer, double now);
    // update(colorScheme:): every sample, the mean and the published value forgotten.
    void Reset();
    // The settle timer run when its time has come. True when the published value changed.
    bool Step(double now);
    // The time Step is wanted at, when the timer is armed.
    std::optional<double> Due() const { return due_; }
    // The producers' mean weighted by their areas; nothing without a producer of some area.
    std::optional<float> Aggregated() const;
    // What the observers are told: the smoothed luma in steps of 1/32.
    std::optional<float> Published() const { return published_; }

private:
    struct Producer {
        std::uint64_t id = 0;
        float luma = 0.0f;
        Rect rect {};
    };
    bool Process(double now);
    std::vector<Producer> producers_;
    std::optional<float> ema_, published_;
    std::optional<double> due_;
};

inline constexpr float LuminanceEmaWeight = 0.7f;
inline constexpr double LuminanceSettleDelay = 0.35;

// GlassMaterialProvider.HysteresisRange: where the scheme is kept, by the environment's scheme.
struct HysteresisRange {
    float lightLow = 0.0f, lightHigh = 0.0f, darkLow = 0.0f, darkHigh = 0.0f;
    bool operator==(const HysteresisRange&) const = default;
};
HysteresisRange DefaultHysteresisRange();
inline constexpr HysteresisRange DisabledHysteresisRange {0.5f, 0.5f, 0.5f, 0.5f};
// The clear glass's range with the subvariants that make it adapt (xmmword 0x195fa03a0).
inline constexpr HysteresisRange AlternateHysteresisRange {0.7f, 0.75f, 0.7f, 0.75f};

// HysteresisRange.modifyColorScheme: `dark` the scheme held, brought to the luminance under the environment's scheme.
void ModifyColorScheme(const HysteresisRange& range, float luminance, bool environmentDark, bool& dark);

// GlassAdaptedColorScheme (sub_195F63E4C): the variant's fixed scheme; else nothing without a luminance (the caller takes the
// environment's); else the scheme held (`previous`) through the range.
std::optional<bool> GlassAdaptedColorScheme(std::optional<bool> fixedDark, std::optional<float> luminance, bool previousDark, bool environmentDark,
                                            const HysteresisRange& range);

} // namespace Glassier::Material::Recipe
