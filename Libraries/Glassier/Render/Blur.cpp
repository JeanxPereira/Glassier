#include "Render/Blur.h"

#include <Glassier/Render/Frame.h>
#include "Render/Primitives.h"

#include <algorithm>
#include <cstring>
#include <iterator>
#include <stdexcept>

// The passes of a Gaussian blur, as BlurState draws them; the readings and the seams are named
// in Blur.h.

namespace Glassier::Render {

namespace F = Material::Filter;

namespace {

// The uber copy (texture function 1).
constexpr std::uint8_t kCopy = 1;


// One pass's quad: `rect` of the target (in its coordinates) drawn with the bound source read at (s0, t0)..(s1, t1), in the
// source's pixels from its corner (the vertex kernel scales them by the texel pair bind_surface set).
//@own: PingPongState::render_pass's quad (not read, BlurPassGeometry): the target's rectangle over the source's, corner to corner
void Quad(Frame& c, float x0, float y0, float x1, float y1, float s0, float t0, float s1, float t1) {
    c.ArrayStartChecked();
    c.array_rect(x0, y0, x1, y1);
    F::Vertex* v = c.array.vertices + c.array.vertex_count - 4;
    v[0].s0 = s0, v[0].t0 = t0;
    v[1].s0 = s1, v[1].t0 = t0;
    v[2].s0 = s1, v[2].t0 = t1;
    v[3].s0 = s0, v[3].t0 = t1;
    c.array_flush();
}

// The arguments BlurState's passes leave at Context+176 (the five 80-byte slots): offsets in slot 0, weights in slot 1, the
// divide flag in slot 2 (0: edge mode 0 is not BlurState's mode 2). Slots the pass does not write are zero here (Apple
// leaves what an earlier draw left; no kernel reads them).
//@own: the five argument slots of a blur pass, cleared
void ClearSlots(float (&slots)[5][20]) {
    for (auto& slot : slots) std::fill(std::begin(slot), std::end(slot), 0.0f);
}

} // namespace

// The plan of create_blur_surface_internal drawn as BlurState's methods draw it, and upsample_blur_surface's copy.
//@own: the driver of the Gaussian blur's passes on a frame, the upsample left out
Surface* DrawGaussianBlurSteps(Frame& c, Surface* source, const Material::Blur::GaussianBlurPlan& plan, int pad, Surface* padded,
                               std::span<Surface* const> targets, bool divides, const Bounds* hard) {
    const Frame::Guard guard(c);
    const F::DrawState saved = c.draw_state;
    F::Transform identity;
    identity.m[0] = identity.m[5] = identity.m[10] = identity.m[15] = 1.0;
    F::Gstate state;
    state.transform = &identity;
    state.flags = c.gstate != nullptr ? ((c.gstate->flags & 0x500u) | 1u) : 0x401u;
    state.parent = c.set_gstate(&state);
    const auto copyArguments = [&] {
        c.draw_state.state_13 = 5;
        c.CoordFunctionArguments()[0] = 0.0f, c.CoordFunctionArguments()[1] = 0.0f;
        c.CoordFunctionArguments()[2] = 1.0f, c.CoordFunctionArguments()[3] = 1.0f;
    };

    // The source into the padded surface, texel for texel (the copy at its texel centres).
    c.PushSurface(padded, false, 0, 0);
    c.bind_surface(source, 0, 1, 1, 0.0f);
    c.draw_state.fragment_shader = kCopy;
    copyArguments();
    const Bounds part = hard != nullptr ? *hard : Bounds{0, 0, source->width, source->height};
    const float x = static_cast<float>(part.x), y = static_cast<float>(part.y), w = static_cast<float>(part.w), h = static_cast<float>(part.h);
    const float at = static_cast<float>(pad);
    Quad(c, at, at, at + w, at + h, x, y, x + w, y + h);
    if (hard != nullptr) {
        // What is left at the right and at the bottom repeats the part's last column and row, pinned to their texels' centres as BlurState's
        // replicate_edges pins them; the passes after read past it by the clamp.
        const float right = static_cast<float>(padded->width), bottom = static_cast<float>(padded->height), u = x + w - 0.5f, v = y + h - 0.5f;
        if (right > w) Quad(c, w, 0.0f, right, h, u, y, u, y + h);
        if (bottom > h) Quad(c, 0.0f, h, w, bottom, x, v, x + w, v);
        if (right > w && bottom > h) Quad(c, w, h, right, bottom, u, v, u, v);
    }
    c.unbind_surface(source, 0);
    c.PopSurface();

    Surface* from = padded;
    for (std::size_t i = 0; i < plan.steps.size(); ++i) {
        const Material::Blur::GaussianBlurStep& step = plan.steps[i];
        Surface* to = targets[i];
        c.PushSurface(to, false, 0, 0);
        c.bind_surface(from, 0, 1, 1, 0.0f);
        const float texelX = c.draw_state.state_60[0];
        const float texelY = c.draw_state.state_60[1];
        ClearSlots(c.FunctionArguments());
        c.draw_state.state_13 = 0;
        using Kind = Material::Blur::GaussianBlurStep::Kind;
        switch (step.kind) {
        case Kind::DownsampleBox8: {
            c.draw_state.fragment_shader = Material::Blur::kTextureFunctionDownsample8;
            float offsets[8];
            Material::Blur::DownsampleBox8Offsets(texelX, texelY, offsets);
            std::copy(std::begin(offsets), std::end(offsets), c.FunctionArguments()[0]);
            break;
        }
        case Kind::DownsampleBox4: {
            c.draw_state.fragment_shader = Material::Blur::kTextureFunctionDownsample4;
            float offsets[8];
            Material::Blur::DownsampleBox4Offsets(texelX, texelY, offsets);
            std::copy(std::begin(offsets), std::end(offsets), c.FunctionArguments()[0]);
            for (int k = 0; k < 4; ++k) c.FunctionArguments()[1][k] = Material::Blur::kDownsampleBox4Weight;
            break;
        }
        case Kind::DownsampleBox2:
            c.draw_state.fragment_shader = kCopy;
            copyArguments();
            break;
        case Kind::NarrowBlur:
            c.draw_state.fragment_shader = Material::Blur::NarrowBlurTextureFunction(step.width);
            for (int k = 0; k < 14; ++k) c.FunctionArguments()[0][k] = step.offsets[k] * ((k & 1) == 0 ? texelX : texelY);
            std::copy(std::begin(step.weights), std::end(step.weights), c.FunctionArguments()[1]);
            c.FunctionArguments()[2][0] = divides ? 1.0f : 0.0f;
            break;
        case Kind::SinglePassBlur: {
            if (divides) throw std::logic_error("NOT VERIFIED: single_pass_blur under inputNormalizeEdges");
            c.draw_state.fragment_shader = Material::Blur::kTextureFunctionSinglePassBlur;
            float offsets[8];
            Material::Blur::SinglePassBlurOffsets(step.varianceX, step.varianceY, texelX, texelY, offsets);
            std::copy(std::begin(offsets), std::end(offsets), c.FunctionArguments()[0]);
            c.FunctionArguments()[1][0] = 0.25f;
            break;
        }
        }
        Quad(c, 0.0f, 0.0f, static_cast<float>(to->width), static_cast<float>(to->height), 0.0f, 0.0f,
                         static_cast<float>(to->width * step.factorX), static_cast<float>(to->height * step.factorY));
        c.unbind_surface(from, 0);
        c.PopSurface();
        from = to;
    }
    c.set_gstate(c.gstate->parent);
    c.draw_state = saved;
    return from;
}

// The pass over the blur's last surface: the matrix's function with image function 42 (the destination as the image), a quad
// over the whole surface at colour 1, no blending. Where its quad, colour and blend come from (PingPongState::render_pass,
// 0x18de26ffc's callee) is not read (FilterApply26B131.md Open): the surface's rectangle, the draw state's colour and a copy
// are what the pass has to be for it to be a pass over each pixel once.
//@re D QuartzCore __ZN2CA3OGL9BlurState21in_place_color_matrixEPKNS_11ColorMatrixEb
void DrawBlurColorMatrix(Frame& c, Surface* surface, const float matrix[20]) {
    const Frame::Guard guard(c);
    const F::DrawState saved = c.draw_state;
    F::Transform identity;
    identity.m[0] = identity.m[5] = identity.m[10] = identity.m[15] = 1.0;
    F::Gstate state;
    state.transform = &identity;
    state.flags = 1;
    state.parent = c.set_gstate(&state);
    c.PushSurface(surface, false, 0x40, 0);
    F::DrawState& d = c.draw_state;
    d.uber_fixed = true;
    d.blend = 1;
    d.blend_flags = static_cast<std::uint8_t>(d.blend_flags & ~1u);
    d.vertex_word = 0x3C003C003C003C00ull;
    ColorMatrixFunction(c, matrix, false, false, true);
    d.vertex_shader = 42;
    d.byte_12 = 0;
    const std::uint64_t colour = d.vertex_word;
    c.ArrayStartChecked();
    c.array_rect(0.0f, 0.0f, static_cast<float>(surface->width), static_cast<float>(surface->height));
    F::Vertex* v = c.array.vertices + c.array.vertex_count - 4;
    for (int k = 0; k < 4; ++k) {
        v[k].s0 = k == 1 || k == 2 ? static_cast<float>(surface->width) : 0.0f;
        v[k].t0 = k >= 2 ? static_cast<float>(surface->height) : 0.0f;
        std::memcpy(v[k].tail, &colour, sizeof colour);
    }
    c.array_flush();
    c.PopSurface();
    c.set_gstate(c.gstate->parent);
    c.draw_state = saved;
}

//@own: the bilinear copy of a part of a surface, in its pixels, over the whole of another
void DrawBilinearCopy(Frame& c, Surface* from, Surface* to, float s0, float t0, float s1, float t1) {
    const Frame::Guard guard(c);
    const F::DrawState saved = c.draw_state;
    F::Transform identity;
    identity.m[0] = identity.m[5] = identity.m[10] = identity.m[15] = 1.0;
    F::Gstate state;
    state.transform = &identity;
    state.flags = c.gstate != nullptr ? ((c.gstate->flags & 0x500u) | 1u) : 0x401u;
    state.parent = c.set_gstate(&state);
    c.PushSurface(to, false, 0, 0);
    c.bind_surface(from, 0, 1, 1, 0.0f);
    c.draw_state.fragment_shader = kCopy;
    c.draw_state.state_13 = 5;
    c.CoordFunctionArguments()[0] = 0.0f, c.CoordFunctionArguments()[1] = 0.0f;
    c.CoordFunctionArguments()[2] = 1.0f, c.CoordFunctionArguments()[3] = 1.0f;
    const float x = static_cast<float>(to->origin_x), y = static_cast<float>(to->origin_y);
    Quad(c, x, y, x + static_cast<float>(to->width), y + static_cast<float>(to->height), s0, t0, s1, t1);
    c.unbind_surface(from, 0);
    c.PopSurface();
    c.set_gstate(c.gstate->parent);
    c.draw_state = saved;
}

} // namespace Glassier::Render
