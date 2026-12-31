// The backdrop scale estimators: the scale of the backdrop the face reads, from a list of buckets (a
// Swift array of floats whose address the input holds), by the perceptual error of the blur or by the
// resolution the uncovered area needs.
#include "RecipeInternal.h"

#include <bit>
#include <cmath>
#include <limits>

namespace Glassier::Material::Recipe {

namespace {

// FLT_EPSILON (MOVI #0x34, LSL#24) and 2^23 (MOVI #0x4B, LSL#24).
constexpr float Epsilon = 0x1p-23f;
constexpr float TwoTo23 = 0x1p23f;

// The buckets: a Swift array object, its count at +16 and its floats from +32.
struct Buckets {
    const std::uint8_t* Object;
    std::uint64_t Count() const { return Load<std::uint64_t>(Object, 16); }
    float At(std::uint64_t i) const { return Load<float>(Object, 32 + 4 * i); }
};

//@own: libsystem_m's expf, whose result is the correctly rounded one
float ExpF(float x) {
    return static_cast<float>(std::exp(static_cast<double>(x)));
}

} // namespace

// The terms of the perceptual estimate at a bucket `t`: the gaussian falloffs of the non-negative
// first two floats of the input, and their mix by the third and fourth (each held to [0, 1]).
//@re D DesignLibrary sub_195EA0618
PerceptualTerms PerceptualFalloff(const std::uint8_t* input, float t) {
    const float a = Load<float>(input, 8);
    const float b = Load<float>(input, 12);
    float u0 = Load<float>(input, 0);
    float u1 = Load<float>(input, 4);
    u0 = u0 >= 0.0f ? u0 : 0.0f;
    u1 = u1 >= 0.0f ? u1 : 0.0f;
    float level = 0.0f;
    if (a >= 0.0f) {
        level = a < 1.0f ? a : 1.0f;
    }
    float mixer = 0.0f;
    if (b >= 0.0f) {
        mixer = std::fmin(b, 1.0f);
    }
    const float minusPiSquared = std::bit_cast<float>(0xC11DE9E5u);
    float x0 = minusPiSquared * u0;
    x0 = x0 * u0;
    x0 = t * x0;
    x0 = t * x0;
    x0 = x0 * 0.25f;
    const float e0 = ExpF(x0);
    float x1 = minusPiSquared * u1;
    x1 = x1 * u1;
    x1 = t * x1;
    x1 = t * x1;
    x1 = x1 * 0.25f;
    const float e1 = ExpF(x1);
    float mix = mixer * e1;
    const float rest = (1.0f - mixer) * e0;
    mix = mix + rest;
    return {e0, e1, (1.0f - level) * mix};
}

// The first bucket whose falloff is within the tolerance (at least FLT_EPSILON), else the last (0.5
// when there is none); the output is the three terms at it, 0.42 over it, whether the falloff
// exceeds the tolerance, and the bucket at +20.
//@re D DesignLibrary _$s13DesignLibrary21GlassMaterialProviderV32BackdropScalePerceptualEstimatorV8estimateyAE6OutputVAE5InputVFZ
void BackdropScalePerceptualEstimate(const std::uint8_t* input, std::uint8_t* result) {
    const Buckets buckets{Load<const std::uint8_t*>(input, 24)};
    const float tolerance = std::fmax(Load<float>(input, 16), Epsilon);
    const std::uint64_t count = buckets.Count();
    float chosen = count != 0 ? buckets.At(count - 1) : 0.5f;
    for (std::uint64_t i = 0; i < count; ++i) {
        const float candidate = buckets.At(i);
        if (PerceptualFalloff(input, candidate).C <= tolerance) {
            chosen = candidate;
            break;
        }
    }
    const PerceptualTerms terms = PerceptualFalloff(input, chosen);
    float over = 0.42f / chosen;
    if (!(chosen > 0.0f)) {
        over = std::numeric_limits<float>::infinity();
    }
    Store<float>(result, 0, terms.A);
    Store<float>(result, 4, terms.B);
    Store<float>(result, 8, terms.C);
    Store<float>(result, 12, over);
    Store<std::uint8_t>(result, 16, tolerance < terms.C ? 1 : 0);
    Store<float>(result, 20, chosen);
}

// The first bucket whose pixels cover the uncovered area's need, else the last (0.25 and 0.5 stand
// for the first and last when there are none); the bucket at +16.
//@re D DesignLibrary _$s13DesignLibrary21GlassMaterialProviderV32BackdropScaleResolutionEstimatorV8estimateyAE6OutputVAE5InputVFZ
void BackdropScaleResolutionEstimate(const std::uint8_t* input, std::uint8_t* result) {
    const float v3 = Load<float>(input, 0);
    const float v2 = Load<float>(input, 4);
    const float v4 = Load<float>(input, 8);
    const Buckets buckets{Load<const std::uint8_t*>(input, 32)};
    const std::uint64_t count = buckets.Count();
    const float first = count != 0 ? buckets.At(0) : 0.25f;
    const float last = count != 0 ? buckets.At(count - 1) : 0.5f;
    const double pixels = Load<double>(input, 16);
    const float v10 = Load<float>(input, 24);
    const float clampedV4 = v4 >= 0.0f ? std::fmin(v4, 1.0f) : 0.0f;
    const float clampedV2 = v2 >= 0.0f ? (v2 < 1.0f ? v2 : 1.0f) : 0.0f;
    const float w = (1.0f - clampedV4) * (1.0f - clampedV2);
    if (w <= Epsilon) {
        const float floor = first <= Epsilon ? Epsilon : first;
        Store<float>(result, 0, static_cast<float>(pixels) / floor);
        Store<std::uint32_t>(result, 4, 0x7F800000);
        Store<float>(result, 8, w);
        Store<std::uint8_t>(result, 12, 0);
        Store<float>(result, 16, first);
        return;
    }
    float need;
    if (v3 >= 0.0f) {
        need = v10 >= 0.0f ? (v3 * v10) / w : (v3 * 0.0f) / w;
    } else {
        need = v10 >= 0.0f ? (v10 * 0.0f) / w : 0.0f / w;
    }
    float bucket = last;
    const float area = static_cast<float>(pixels);
    const float scaled = area * TwoTo23;
    for (std::uint64_t i = 0; i < count; ++i) {
        const float candidate = buckets.At(i);
        if (!(candidate <= Epsilon)) {
            if (area / candidate <= need) {
                bucket = candidate;
                break;
            }
        } else if (scaled <= need) {
            bucket = candidate;
            break;
        }
    }
    float out0;
    float divisor;
    if (bucket <= Epsilon) {
        out0 = area * TwoTo23;
        divisor = Epsilon;
    } else {
        out0 = area / bucket;
        divisor = bucket;
    }
    Store<float>(result, 0, out0);
    Store<float>(result, 4, need);
    Store<float>(result, 8, w);
    Store<std::uint8_t>(result, 12, need < area / divisor ? 1 : 0);
    Store<float>(result, 16, bucket);
}

} // namespace Glassier::Material::Recipe
