#include <Glassier/Render/Downsample.h>

#include "Render/Blur.h"
#include <Glassier/Render/Context.h>
#include <Glassier/Render/Frame.h>

#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <string>

namespace Glassier::Render {

namespace F = Material::Filter;

//@re D QuartzCore __ZNK2CA3OGL16ContentsGeometry15fill_and_unbindERNS0_7ContextEPNS0_5ImageENS0_13TextureFilterEf
bool DownsamplesAt(double scaleX, double scaleY) {
    const double x = std::min(std::fabs(scaleX), 1.0), y = std::min(std::fabs(scaleY), 1.0);
    return std::max(x, y) < 0.999 && std::min(x, y) < 0.75;
}

// downsample_surface under filter 1. The surfaces are the passes' own size and clamped at their edges, which is what replicate_edges makes
// of Apple's larger ones; the whole image is made smaller, where Apple takes the part inside the clip.
//@re D QuartzCore __ZN2CA3OGL7Context18downsample_surfaceEPNS0_7SurfaceERKNS_4Vec2IdEERKNS_9TransformENS1_16DownsampleFilterEPK10__CFStringf
DownsampledImage DownsampleImage(Frame& c, Texture* texture, double scaleX, double scaleY) {
    Context& context = c.GetContext();
    if (const DownsampledImage kept = context.SmallerOf(texture, scaleX, scaleY); kept.surface != nullptr) return kept;
    double left[2] = {scaleX, scaleY}, halvings[2] = {1.0, 1.0};
    for (const int axis : {0, 1})
        for (double& scale = left[axis]; scale <= 0.5000005; scale += scale) halvings[axis] *= 0.5;
    // The halvings come before the rest, whatever is left: they are the image at a power of two, kept as one.
    const bool halved = halvings[0] != 1.0 || halvings[1] != 1.0;
    const bool only = std::fabs(left[0] - 1.0) <= 0.000001 && std::fabs(left[1] - 1.0) <= 0.000001;
    const bool first = halved && !only;
    DownsampledImage out {context.SurfaceOf(texture)};
    out.width = static_cast<float>(out.surface->width), out.height = static_cast<float>(out.surface->height);
    if (first) out = DownsampleImage(c, texture, halvings[0], halvings[1]);

    const Frame::Guard guard(c);
    Surface* const source = out.surface;
    const F::DrawState saved = c.draw_state;
    c.draw_state = F::DrawState{};
    c.draw_state.vertex_word = 0x3C003C003C003C00ull;
    F::Transform identity;
    identity.m[0] = identity.m[5] = identity.m[10] = identity.m[15] = 1.0;
    F::Gstate state;
    state.transform = &identity;
    state.flags = c.gstate != nullptr ? ((c.gstate->flags & 0x500u) | 1u) : 0x401u;
    state.parent = c.set_gstate(&state);

    Surface* from = source;
    // One pass along an axis: the image `factor` times its size there, by the six taps or by the quintic.
    const auto pass = [&](bool vertical, double factor, bool halves) {
        (vertical ? out.height : out.width) *= static_cast<float>(factor);
        const int w = std::max(1, static_cast<int>(std::ceil(out.width - 1e-3f))), h = std::max(1, static_cast<int>(std::ceil(out.height - 1e-3f)));
        std::string error;
        Surface* const to = context.CreateSurface({0, 0, w, h}, kGaussianBlurSurfaceFlags | kExactSize, {}, "contents-gemoetry-downsample", &error);
        if (to == nullptr) {
            if (from != source) context.ReleaseSurface(from);
            throw std::runtime_error("DownsampleImage: " + error);
        }
        c.PushSurface(to, false, 0x40, 0);
        c.bind_surface(from, 0, 1, 1, 0.0f);
        for (auto& slot : c.FunctionArguments()) std::ranges::fill(slot, 0.0f);
        float* const arguments = c.FunctionArguments()[0];
        if (halves) {
            c.draw_state.fragment_shader = 28;
            constexpr float kOffsets[3] = {0.732871f, 2.837838f, 4.696803f}, kWeights[3] = {0.581891f, -0.100636f, 0.018745f};
            for (int i = 0; i < 3; ++i) {
                arguments[2 * i + (vertical ? 1 : 0)] = kOffsets[i] * c.draw_state.state_60[vertical ? 1 : 0];
                c.FunctionArguments()[1][i] = kWeights[i];
            }
        } else {
            c.draw_state.fragment_shader = 30;
            arguments[vertical ? 1 : 0] = 1.0f;
        }
        const auto right = static_cast<float>(w), low = static_cast<float>(h);
        const float s = vertical ? right : static_cast<float>(w / factor), t = vertical ? static_cast<float>(h / factor) : low;
        c.ArrayStartChecked();
        c.array_rect(0.0f, 0.0f, right, low);
        F::Vertex* const v = c.array.vertices + c.array.vertex_count - 4;
        v[0].s0 = 0.0f, v[0].t0 = 0.0f;
        v[1].s0 = s, v[1].t0 = 0.0f;
        v[2].s0 = s, v[2].t0 = t;
        v[3].s0 = 0.0f, v[3].t0 = t;
        c.array_flush();
        c.unbind_surface(from, 0);
        c.PopSurface();
        if (from != source) context.ReleaseSurface(from);
        from = to;
    };
    if (!first)
        for (const bool vertical : {false, true})
            for (double scale = halvings[vertical]; scale < 1.0; scale += scale) pass(vertical, 0.5, true);
    bool twice[2] = {};
    for (const bool vertical : {false, true})
        if (const double scale = left[vertical]; std::fabs(scale - 1.0) > 0.000001) {
            twice[vertical] = scale <= 1.0;
            pass(vertical, twice[vertical] ? scale + scale : scale, false);
        }
    for (const bool vertical : {false, true})
        if (twice[vertical]) pass(vertical, 0.5, true);

    c.set_gstate(c.gstate->parent);
    c.draw_state = saved;
    out.surface = from;
    context.KeepSmaller(texture, scaleX, scaleY, out);
    return out;
}

} // namespace Glassier::Render
