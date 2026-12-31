#pragma once

// QuartzCore's CA::Render::SDFLayer::sdf_padding (0x18dfdfd70 on 26B131; Glassier-Evidence Notes/QuartzCore/GlassDrawSeams.md,
// "The writers"): how far a signed-distance-field layer's effect reaches inside and outside its shape. prepare_layer_image's
// visitor for an SDFLayer stores the pair at the OGL layer's +0x68 (inner) and +0x6C (outer), which emit_sdf_bounds reads as
// Layer::padding_x and padding_y (it caps the outer at 4096); alloc_layer copies them to the layer's children.

#include <cstddef>
#include <cstdint>

namespace Glassier::Material::Filter {

// A gradient effect's gradient as sdf_padding reads it: its stop count (+0x10), its stops (+0x28, floats) and the record at
// +0x20, whose float +0xC (edge[3]) says whether the gradient is bounded outside.
struct SdfGradient {
    std::uint64_t count = 0;
    const float* stops = nullptr;
    const float* edge = nullptr;
};

// CA::Render::SDFLayer from +0x18: the run each -[CASDF...Effect configureLayer:transaction:] writes (its own fields, by their
// offset in the layer), the effect type it stores, and the layer's own smoothness, gaussianRadius and effectOffset.
struct SdfLayer {
    static constexpr std::size_t kEffectStart = 0x18;
    alignas(8) std::uint8_t effect[0x80] {};   // +0x18..+0x97
    std::uint8_t effect_type = 0;               // +0x98
    float smoothness = 0.0f;                    // +0x9C
    float gaussian_radius = 0.0f;               // +0xA0
    float effect_offset = 0.0f;                 // +0xA4

    static constexpr std::uint8_t kVisualization = 0;
    static constexpr std::uint8_t kOutput = 1;
    static constexpr std::uint8_t kFill = 2;
    static constexpr std::uint8_t kGradient = 3;
    static constexpr std::uint8_t kGradientContour = 4;
    static constexpr std::uint8_t kShadow = 5;
    static constexpr std::uint8_t kGlassHighlight = 6;
    static constexpr std::uint8_t kGlassDisplacement = 7;
    static constexpr std::uint8_t kKeyFillHighlight = 8;
};

// Writes into the effect run at the layer's own offset (0x18..0x97); a gradient effect's pointer goes at +0x18.
void set_effect_float(SdfLayer& layer, std::size_t offset, float value);
void set_effect_byte(SdfLayer& layer, std::size_t offset, std::uint8_t value);
void set_effect_gradient(SdfLayer& layer, const SdfGradient* gradient);

// The pair sdf_padding returns: `inner` goes to Layer+0x68, `outer` to Layer+0x6C.
struct SdfPadding {
    float inner = 0.0f;
    float outer = 0.0f;
};

SdfPadding sdf_padding(const SdfLayer& layer);

} // namespace Glassier::Material::Filter
