// The gaussianBlur filter's plan on 26B131 (Glassier-Evidence Notes/QuartzCore/GaussianBlur26B131.md). narrowBlurParameters and
// blur_downsample_alignment are judged; the planner and the pass arguments are read from Context and BlurState methods, which
// take a context and are not run under the judge: NOT VERIFIED beyond their reading.
#include "Material/Blur/GaussianBlur.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>

namespace Glassier::Material::Blur {

// The pseudocode at 0x18dd9a130: e_k = expl(k^2 * -0.5 * (1 / v)) for k = -13..-1, summed from k = -13 up; the thirteen and
// the centre 1.0 scaled by 1 / (2 sum + 1). Pairs (w_{2i+1}, w_{2i}) from the outside in: p0 the centre's half and w1 (offset
// w1 / (w1 + c / 2)), p1 (w2, w3) at 2 + w3 / W1, p2 and p3 at 4 and 6 (both vector lanes masked where W < 0.002), p4, p5, p6
// at 8, 10, 12 (masked where W < 0.002 or the width under 19, 23, 27). The weights: 0.5 less the kept pairs' sum, then W1..W6
// kept, 0 last; the sum's order is the asm's ((W4 + W5) + ((W1 + W2) + W3)) + W6, in double.
//@re D QuartzCore __ZN2CA3OGL12_GLOBAL__N_120narrowBlurParametersEfibPfS2_
void NarrowBlurParameters(float variance, int width, bool horizontal, float (&offsets)[16], float (&weights)[8]) {
    // e[0] is k = -13 (w13) .. e[12] is k = -1 (w1); e[13] the centre.
    double e[14];
    const double inverse = 1.0 / static_cast<double>(variance);
    double sum = 0.0;
    int k = -13;
    for (int i = 0; i < 13; ++i, ++k) {
        e[i] = std::exp(static_cast<double>(static_cast<unsigned>(k * k)) * -0.5 * inverse);
        sum = e[i] + sum;
    }
    e[13] = 1.0;
    const double norm = 1.0 / (sum * 2.0 + 1.0);
    for (double& value : e) value = value * norm;
    const auto w = [&](int index) { return e[13 - index]; };   // w(0) the centre, w(1)..w(13)
    // The pair sums as the vector adds them: lane 0 + lane 1 of (w_{2i+1}, w_{2i}).
    const double w1 = w(2) + w(3);   // v18 = vaddv(v61): (w3, w2)
    const double w2 = w(5) + w(4);   // v60: (w5, w4)
    const double w3 = w(7) + w(6);   // v59
    const double w4 = w(9) + w(8);   // v58
    const double w5 = w(11) + w(10); // v57
    const double w6 = w(13) + w(12); // v56
    const unsigned limit = static_cast<unsigned>(width);
    const bool drop4 = w4 < 0.002 || limit < 19;
    const bool drop5 = w5 < 0.002 || limit < 23;
    const bool drop6 = w6 < 0.002 || limit < 27;
    const double o4 = drop4 ? 0.0 : w(9) / w4 + 8.0;
    const double o5 = drop5 ? 0.0 : w(11) / w5 + 10.0;
    const double o6 = drop6 ? 0.0 : w(13) / w6 + 12.0;
    const double k4 = drop4 ? 0.0 : w4;
    const double k5 = drop5 ? 0.0 : w5;
    const double k6 = drop6 ? 0.0 : w6;
    const double k3 = w3 >= 0.002 ? w3 : 0.0;
    const double k2 = w2 >= 0.002 ? w2 : 0.0;
    const double o1 = w1 >= 0.002 ? w(3) / w1 + 2.0 : 0.0;
    const float o0 = static_cast<float>(w(1) / (w(1) + w(0) * 0.5));
    const float o2 = 0.002 > w2 ? 0.0f : static_cast<float>(w(5) / w2 + 4.0);
    const float o3 = 0.002 > w3 ? 0.0f : static_cast<float>(w(7) / w3 + 6.0);
    const float pairs[7] = {o0, static_cast<float>(o1), o2, o3, static_cast<float>(o4), static_cast<float>(o5),
                            static_cast<float>(o6)};
    for (int i = 0; i < 7; ++i) {
        offsets[2 * i] = horizontal ? pairs[i] : 0.0f;
        offsets[2 * i + 1] = horizontal ? 0.0f : pairs[i];
    }
    const double k1 = w1 < 0.002 ? 0.0 : w1;
    weights[0] = static_cast<float>(0.5 - (k4 + k5 + (k1 + k2 + k3) + k6));
    weights[1] = static_cast<float>(k1);
    weights[2] = static_cast<float>(k2);
    weights[3] = static_cast<float>(k3);
    weights[4] = static_cast<float>(k4);
    weights[5] = static_cast<float>(k5);
    weights[6] = static_cast<float>(k6);
    weights[7] = 0.0f;
}

// Thresholds (3.5, 5.5, 20) up to a variance of 100, (5.5, 9.5, 20) above, each one more above 3600 and again above 10000;
// (3.5, 5.5, 20) when asked for fixed thresholds. Then 8 above the third squared, 4 above the second, 2 above the first.
//@re D QuartzCore __ZN2CA3OGL25blur_downsample_alignmentEdb
std::int64_t BlurDownsampleAlignment(double variance, bool fixedThresholds) {
    double a = 3.5, b = 5.5, c = 20.0;
    if (!fixedThresholds) {
        if (variance > 100.0) a = 5.5, b = 9.5;
        if (variance > 3600.0) a += 1.0, b += 1.0, c = 21.0;
        if (variance > 10000.0) a += 1.0, b += 1.0, c += 1.0;
    }
    if (variance > c * c) return 8;
    if (variance > b * b) return 4;
    if (variance <= a * a) return 0;
    return 2;
}

// After narrowBlurParameters (0x18de28918..): the width starts at 7 with the weight index 2 and grows by 4 while the weight
// is not 0, a count of ((n - 8) & ~3) + 4 down by 4 a step; when the count runs out the width is ((n - 8) & ~3) + 11.
//@re D QuartzCore __ZN2CA3OGL7Context28create_blur_surface_internalEfPNS0_7SurfaceEfRKNS1_10BlurParamsEPfPK10__CFString
int NarrowBlurWidth(const float (&weights)[8], int limit) {
    const unsigned below = static_cast<unsigned>(limit - 8);
    long long count = static_cast<long long>(below & ~3u) + 4;
    int width = 7;
    int index = 2;
    while (index < 8 && weights[index] != 0.0f) {
        width += 4;
        ++index;
        count -= 4;
        if (count == 0) return static_cast<int>((below & ~3u) + 11);
    }
    return width;
}

//@re D QuartzCore __ZN2CA3OGL9BlurState11narrow_blurEiPKfS3_b
std::uint8_t NarrowBlurTextureFunction(int width) {
    if (width > 26) return 38;
    if (width > 22) return 37;
    if (width > 18) return 36;
    if (width > 14) return 35;
    if (width > 10) return 34;
    return 33;
}

// Per axis w = expl(-0.5 / v), d = 2 w + 1, (c, c w) = (1 / d, w / d); the second axis takes the first's numbers when the two
// variances are equal or within three units in the last place of one sign (the compare at the head). The offset is
// (4 c) (c w) in double, made float, negated per tap and multiplied by the texel pair (vmulq_f32).
//@re D QuartzCore __ZN2CA3OGL9BlurState16single_pass_blurEffb
void SinglePassBlurOffsets(float varianceX, float varianceY, float texelX, float texelY, float (&offsets)[8]) {
    const double wx = std::exp(-0.5 / static_cast<double>(varianceX));
    const double dx = wx * 2.0 + 1.0;
    const double cwx = wx / dx;
    const double cx = 1.0 / dx;
    double cy = cx, cwy = cwx;
    const bool unordered = std::isnan(varianceX) || std::isnan(varianceY);
    const std::uint32_t distance =
        std::bit_cast<std::uint32_t>(varianceX) - std::bit_cast<std::uint32_t>(varianceY) + 3u;
    if (unordered ||
        (varianceX != varianceY && ((varianceX >= 0.0f) == (varianceY < 0.0f) || distance >= 7u))) {
        const double wy = std::exp(-0.5 / static_cast<double>(varianceY));
        const double dy = wy * 2.0 + 1.0;
        cwy = wy / dy;
        cy = 1.0 / dy;
    }
    const float ox = static_cast<float>(cx * 4.0 * cwx);
    const float oy = static_cast<float>(cy * 4.0 * cwy);
    const float taps[8] = {-ox, oy, ox, oy, -ox, -oy, ox, -oy};
    const float texel[2] = {texelX, texelY};
    for (int i = 0; i < 8; ++i) offsets[i] = taps[i] * texel[i & 1];
}

// The texel pair (the draw state's +0x60) times xmmword_18E117E50 (-1, 1, 1, 1) and xmmword_18E117E60 (-1, -1, 1, -1).
//@re D QuartzCore __ZN2CA3OGL9BlurState16downsample_box_4Ev
void DownsampleBox4Offsets(float texelX, float texelY, float (&offsets)[8]) {
    const float signs[8] = {-1.0f, 1.0f, 1.0f, 1.0f, -1.0f, -1.0f, 1.0f, -1.0f};
    const float texel[2] = {texelX, texelY};
    for (int i = 0; i < 8; ++i) offsets[i] = texel[i & 1] * signs[i];
}

// The texel pair t (the draw state's +0x60) as (t, (t.x, 3 t.y), (3 t.x, t.y), 3 t) at Context+176..+207.
//@re D QuartzCore __ZN2CA3OGL9BlurState16downsample_box_8Ev
void DownsampleBox8Offsets(float texelX, float texelY, float (&offsets)[8]) {
    const float taps[8] = {texelX, texelY, texelX, texelY * 3.0f, texelX * 3.0f, texelY, texelX * 3.0f, texelY * 3.0f};
    std::copy(taps, taps + 8, offsets);
}

// Steps 5 to 11 of the note (pseudocode lines 640..1140): the variance per axis min(sigma^2, 1e8) in float; the narrow width
// limit n = get(15) = 27 (Metal) and the per-pass limit L = 6.1; flags bit 2 (quality high) takes the weighted downsample
// branch, not ported; otherwise the thresholds of blur_downsample_alignment (bit 1 fixes them), by 8 while both axes are
// above the third squared (get(14) is 1 on Metal; downsample_box_8, the tile path not taken), by 4 while both are
// above the second, by 2 while both are above the first, then by 2 on one axis while either is. A variance of at most 0.6
// takes single_pass_blur (function 45 is supported); otherwise, with the simd path (get(38)) not taken, each axis takes
// ceil(v / L^2) passes of variance v / k through narrowBlurParameters, x then y.
//@re D QuartzCore __ZN2CA3OGL7Context28create_blur_surface_internalEfPNS0_7SurfaceEfRKNS1_10BlurParamsEPfPK10__CFString
GaussianBlurPlan PlanGaussianBlur(float sigmaX, float sigmaY, std::uint16_t flags) {
    GaussianBlurPlan plan;
    if (!std::isfinite(sigmaX) || !std::isfinite(sigmaY)) return plan;
    const float limitVariance = std::bit_cast<float>(0x4CBEBC20u);
    double vx = static_cast<double>(std::fmin(sigmaX * sigmaX, limitVariance));
    double vy = static_cast<double>(std::fmin(sigmaY * sigmaY, limitVariance));
    constexpr int kNarrowLimit = 27;   // MetalContext::get(15)
    constexpr double kPassLimit = 6.1;
    if ((flags & 4) != 0) {
        plan.seams.push_back("GaussianBlur: the quality-high downsample_blur_4 / downsample_blur_2 branch (flags bit 2)");
        return plan;
    }
    double a = 3.5, b = 5.5, c = 20.0;
    if ((flags & 2) == 0) {
        const double largest = std::fmax(vx, vy);
        if (largest > 100.0) a = 5.5, b = 9.5;
        if (largest > 3600.0) a += 1.0, b += 1.0, c = 21.0;
        if (largest > 10000.0) a += 1.0, b += 1.0, c += 1.0;
    }
    while (c * c < vx && c * c < vy) {
        GaussianBlurStep step;
        step.kind = GaussianBlurStep::Kind::DownsampleBox8;
        step.factorX = step.factorY = 8;
        plan.steps.push_back(step);
        plan.factorX *= 8;
        plan.factorY *= 8;
        vx = vx * 0.015625 + -0.140625;
        vy = vy * 0.015625 + -0.140625;
    }
    const auto box2 = [&](int fx, int fy) {
        GaussianBlurStep step;
        step.kind = GaussianBlurStep::Kind::DownsampleBox2;
        step.factorX = fx;
        step.factorY = fy;
        plan.steps.push_back(step);
        plan.factorX *= fx;
        plan.factorY *= fy;
    };
    for (const double j = b * b; vx > j && vy > j; vy = vy * 0.0625 + -0.47265625) {
        GaussianBlurStep step;
        step.kind = GaussianBlurStep::Kind::DownsampleBox4;
        step.factorX = step.factorY = 4;
        plan.steps.push_back(step);
        plan.factorX *= 4;
        plan.factorY *= 4;
        vx = vx * 0.0625 + -0.47265625;
    }
    const double k = a * a;
    for (; vx > k && vy > k; vy = vy * 0.25 + -0.765625) {
        box2(2, 2);
        vx = vx * 0.25 + -0.765625;
    }
    bool yAbove = vy > k;
    for (bool xAbove = vx > k; vx > k || vy > k; xAbove = vx > k) {
        if (xAbove) {
            box2(2, 1);
            vx = vx * 0.25 + -0.765625;
        }
        if (yAbove) {
            box2(1, 2);
            vy = vy * 0.25 + -0.765625;
        }
        yAbove = vy > k;
    }
    const double largest = vx <= vy ? vy : vx;
    if (largest <= 0.6) {
        GaussianBlurStep step;
        step.kind = GaussianBlurStep::Kind::SinglePassBlur;
        step.varianceX = static_cast<float>(vx);
        step.varianceY = static_cast<float>(vy);
        plan.steps.push_back(step);
        return plan;
    }
    const double perPass = kPassLimit * kPassLimit;
    const auto passes = [](double v, double limit) {
        const double up = std::ceil(v / limit);
        const long long count = static_cast<long long>(up);
        return count < 0 ? 0LL : count;
    };
    const long long kx = passes(vx, perPass);
    const long long ky = passes(vy, perPass);
    GaussianBlurStep x;
    x.kind = GaussianBlurStep::Kind::NarrowBlur;
    x.horizontal = true;
    x.variance = static_cast<float>(vx / static_cast<double>(kx));
    NarrowBlurParameters(x.variance, kNarrowLimit, true, x.offsets, x.weights);
    x.width = NarrowBlurWidth(x.weights, kNarrowLimit);
    GaussianBlurStep y;
    y.kind = GaussianBlurStep::Kind::NarrowBlur;
    y.horizontal = false;
    y.variance = static_cast<float>(vy / static_cast<double>(ky));
    NarrowBlurParameters(y.variance, kNarrowLimit, false, y.offsets, y.weights);
    y.width = NarrowBlurWidth(y.weights, kNarrowLimit);
    for (long long pass = 1; pass <= std::max(kx, ky); ++pass) {
        if (pass <= kx) plan.steps.push_back(x);
        if (pass <= ky) plan.steps.push_back(y);
    }
    return plan;
}

} // namespace Glassier::Material::Blur
