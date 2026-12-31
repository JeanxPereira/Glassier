#pragma once

// QuartzCore's gaussianBlur filter as its context plans it on 26B131 (Glassier-Evidence Notes/QuartzCore/GaussianBlur26B131.md):
// GaussianBlurFilter::render makes a standard deviation in pixels of the radius, Context::create_blur_surface_internal turns
// its variance into box downsamples and one separable narrow Gaussian per axis (or the 3-tap single pass), and
// upsample_blur_surface draws the result back with a bilinear copy. The pure functions of that plan are here; the passes are
// drawn by Render/Blur.

#include <cstdint>
#include <string>
#include <vector>

namespace Glassier::Material::Blur {

// The texture functions the passes draw with (texture_function_info, BlurState): the uber copy (downsample_box_2 and the
// upsample), downsample_4_frag_lph (downsample_box_4), narrow_blur_{7,11,15,19,23,27}_frag_lph (33..38) and
// single_pass_blur_3_lph (45).
inline constexpr std::uint8_t kTextureFunctionBlurCopy = 1;
inline constexpr std::uint8_t kTextureFunctionDownsample4 = 27;
inline constexpr std::uint8_t kTextureFunctionDownsample8 = 29;
inline constexpr std::uint8_t kTextureFunctionNarrowBlur7 = 33;
inline constexpr std::uint8_t kTextureFunctionNarrowBlur27 = 38;
inline constexpr std::uint8_t kTextureFunctionSinglePassBlur = 45;

// narrowBlurParameters: for a pass of variance `variance`, the 27-tap Gaussian folded into seven bilinear pairs: `offsets` (eight
// float2 in texels along the axis, the other component 0; the eighth pair is not written), `weights` (eight floats: the
// centre pair's, then one per pair, the eighth 0). A pair whose weight is under 0.002 is dropped (weight and offset 0), and
// pairs 4, 5 and 6 also when `width` is under 19, 23 and 27; the dropped mass goes to the centre pair.
void NarrowBlurParameters(float variance, int width, bool horizontal, float (&offsets)[16], float (&weights)[8]);

// blur_downsample_alignment: the downsample the planner's first step takes for a variance (8, 4, 2 or 0).
std::int64_t BlurDownsampleAlignment(double variance, bool fixedThresholds);

// The width of the narrow kernel for a pass's weights: 7, then 4 more for each pair from the third on whose weight is not 0
// (create_blur_surface_internal), at most `limit` (27 on Metal).
int NarrowBlurWidth(const float (&weights)[8], int limit);

// The narrow kernel's texture function for a width (BlurState::narrow_blur): 33 up to 10, 34 up to 14, ... 38 above 26.
std::uint8_t NarrowBlurTextureFunction(int width);

// What single_pass_blur stores at Context+176 for the variances of its two axes: four float2 offsets, the taps (-x, +y),
// (+x, +y), (-x, -y), (+x, -y), each 4 c (c w) texels times the texel pair it is given (w = exp(-0.5 / v), c = 1 / (1 + 2 w)).
void SinglePassBlurOffsets(float varianceX, float varianceY, float texelX, float texelY, float (&offsets)[8]);

// downsample_box_4's offsets at Context+176: the taps (-1, 1), (1, 1), (-1, -1), (1, -1) texels times the texel pair, each of
// weight 0.25 (downsample_box_4(void)::weight).
void DownsampleBox4Offsets(float texelX, float texelY, float (&offsets)[8]);
inline constexpr float kDownsampleBox4Weight = 0.25f;
// The four offsets downsample_box_8 gives the kernel, which mirrors them: (1, 1), (1, 3), (3, 1), (3, 3) texels.
void DownsampleBox8Offsets(float texelX, float texelY, float (&offsets)[8]);

// One step of a plan.
struct GaussianBlurStep {
    enum class Kind { DownsampleBox8, DownsampleBox4, DownsampleBox2, NarrowBlur, SinglePassBlur };
    Kind kind = Kind::NarrowBlur;
    // DownsampleBox2: the factor on each axis (2 or 1); DownsampleBox4: 4 and 4.
    int factorX = 1, factorY = 1;
    // NarrowBlur: the axis, the kernel's width and narrowBlurParameters' result for the pass's variance.
    bool horizontal = true;
    int width = 0;
    float variance = 0.0f;
    float offsets[16] = {};
    float weights[8] = {};
    // SinglePassBlur: the two axes' variances.
    float varianceX = 0.0f, varianceY = 0.0f;
};

struct GaussianBlurPlan {
    std::vector<GaussianBlurStep> steps;
    // The product of the downsamples on each axis: the factor the upsample scales back by.
    int factorX = 1, factorY = 1;
    // The paths the plan reached that are not ported, by name; a plan with seams is incomplete where they say.
    std::vector<std::string> seams;
};

// The BlurParams flags GaussianBlurFilter::render sets for SwiftUI's blur: 0x100 (inputQuality, inputDither and the bool
// argument not set).
inline constexpr std::uint16_t kGaussianBlurFlags = 0x100;

// create_blur_surface_internal's plan (steps 5 to 11 of the note) for the standard deviations of the two axes in pixels, on a
// Metal context (get(14) 1, get(15) 27, single_pass_blur supported) whose simd path is not taken.
GaussianBlurPlan PlanGaussianBlur(float sigmaX, float sigmaY, std::uint16_t flags = kGaussianBlurFlags);

} // namespace Glassier::Material::Blur
