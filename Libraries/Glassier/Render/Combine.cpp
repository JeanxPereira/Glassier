#include "Render/Combine.h"

#include "Material/Filter/OnePartRect.h"
#include "Material/Filter/SdfBounds.h"
#include <Glassier/Render/Frame.h>

#include <algorithm>
#include <cstring>
#include <stdexcept>
#include <string>

namespace Glassier::Render {

namespace F = Material::Filter;

namespace {

constexpr std::uint64_t kColorOne = 0x3C003C003C003C00ull;

//@own: the array drawn and rewound, so what it held is drawn once and a later flush draws none of it again
void FlushArray(Frame& c) {
    if (c.array.vertex_count != 0 || c.array.index_count != 0) c.array_flush();
    c.array.vertex_count = 0;
    c.array.index_cursor = c.array.index_storage;
    c.array.index_count = 0;
    c.array.index_capacity = F::ArrayState::kIndexCapacityAfterFlush;
}

// One rectangle: the four vertices' positions and colour, and its coordinates in each surface given.
//@re D QuartzCore __ZN2CA3OGL12emit_combineERNS0_7ContextENS0_15TextureFunctionEPNS0_7SurfaceEiS5_iPKNS_5ShapeERKNS_4Vec4IfEE
void Quad(Frame& c, const Bounds& r, std::uint64_t colour, const Surface* first, const Surface* second) {
    c.MakeRoom();
    const std::size_t at = c.array.vertex_count;
    c.array_rect(static_cast<float>(r.x), static_cast<float>(r.y), static_cast<float>(r.x + r.w), static_cast<float>(r.y + r.h));
    F::Vertex* v = c.array.vertices + at;
    for (int k = 0; k < 4; ++k) {
        std::memcpy(reinterpret_cast<std::byte*>(v + k) + 32, &colour, sizeof colour);
        const int x = k == 1 || k == 2 ? r.x + r.w : r.x, y = k >= 2 ? r.y + r.h : r.y;
        for (int unit = 0; unit < 2; ++unit) {
            const Surface* s = unit == 0 ? first : second;
            if (s == nullptr) continue;
            const float t[2] = {static_cast<float>(x - s->bounds.x), static_cast<float>(y - s->bounds.y)};
            std::memcpy(reinterpret_cast<std::byte*>(v + k) + 16 + 8 * unit, t, sizeof t);
        }
    }
}

} // namespace

//@re D QuartzCore __ZN2CA3OGL12emit_combineERNS0_7ContextENS0_15TextureFunctionEPNS0_7SurfaceEiS5_iPKNS_5ShapeERKNS_4Vec4IfEE
void EmitCombine(Frame& c, std::uint8_t function, Surface* first, Surface* second, const Region& clip) {
    Region region = clip;
    switch (function) {
    case 1:
    case 3:
    case 6: region.Intersect(first->bounds); break;
    case 5:
        region.Intersect(first->bounds);
        region.Intersect(second->bounds);
        break;
    case 10: {
        Region both(first->bounds);
        both.Unite(second->bounds);
        region.Intersect(both);
        break;
    }
    default: throw std::logic_error("emit_combine: texture function " + std::to_string(function) + " is not asked by the graph");
    }
    FlushArray(c);
    F::DrawState& d = c.draw_state;
    d.fragment_shader = function;
    d.vertex_shader = d.byte_12 = 0;
    c.bind_surface(first, 0, 0, 0, 0.0f);
    if (second != nullptr) c.bind_surface(second, 1, 0, 0, 0.0f);
    const bool surround = F::need_transparent_source(c);
    for (const Bounds& r : region.Rects()) Quad(c, r, d.vertex_word, first, second);
    FlushArray(c);
    if (second != nullptr) c.unbind_surface(second, 1);
    c.unbind_surface(first, 0);
    d.fragment_shader = 0;
    if (surround) {
        // The rest of the clip with no texture and colour 0: the blend clears what the surfaces do not cover.
        Region rest = clip;
        rest.Subtract(region);
        for (const Bounds& r : rest.Rects()) Quad(c, r, 0, nullptr, nullptr);
        FlushArray(c);
    }
}

// The path that changes the target: the surface pushed, the old target sampled, one quad a rectangle.
//@re D QuartzCore __ZN2CA3OGL7Context16copy_destinationEiPNS0_7SurfaceEmPKNS_6BoundsEPKiRb
void CopyDestination(Frame& c, Surface* to, std::span<const Bounds> rects, std::span<const Bounds> origins) {
    auto* from = static_cast<Surface*>(c.render_target);
    if (from == nullptr || to == nullptr || rects.size() != origins.size())
        throw std::logic_error("copy_destination: no target, no surface, or rectangles without origins");
    // The current target attached first (prepare_destination_(0)): a clear its push asked for is done before it is read.
    c.AttachCurrent();
    FlushArray(c);
    F::DrawState& d = c.draw_state;
    const F::DrawState saved = d;
    F::Gstate state = *c.gstate;
    state.parent = c.gstate;
    state.clip = F::shape_from_rect(from->bounds.x, from->bounds.y, from->bounds.w, from->bounds.h);
    state.flags = (c.gstate->flags & 0x500u) | 1u;
    F::Gstate* before = c.set_gstate(&state);
    c.PushSurface(to, false, 0x8000);
    d.blend_flags = static_cast<std::uint8_t>(d.blend_flags & ~1u);
    d.fragment_shader = 1;
    d.vertex_shader = d.byte_12 = 0;
    c.bind_surface(from, 0, 0, 0, 0.0f);
    for (std::size_t i = 0; i < rects.size(); ++i) {
        // The quad at the origin, its coordinates the rectangle's in the old target.
        const std::size_t at = c.array.vertex_count;
        const Bounds placed {origins[i].x, origins[i].y, rects[i].w, rects[i].h};
        Quad(c, placed, kColorOne, nullptr, nullptr);
        for (int k = 0; k < 4; ++k) {
            const float t[2] = {static_cast<float>((k == 1 || k == 2 ? rects[i].x + rects[i].w : rects[i].x) - from->bounds.x),
                                static_cast<float>((k >= 2 ? rects[i].y + rects[i].h : rects[i].y) - from->bounds.y)};
            std::memcpy(reinterpret_cast<std::byte*>(c.array.vertices + at + k) + 16, t, sizeof t);
        }
    }
    FlushArray(c);
    c.unbind_surface(from, 0);
    c.PopSurface();
    c.set_gstate(before);
    d = saved;
}

// capture_backdrop's copy (~2062-3207): the surfaces collected, outermost first, each one's part of the rectangles (met
// with its bounds) at `origins[i]` of `to`, its texels on their pixels at scale 1 (bind filter 0); the first a copy, every
// later one over what is there (blend 3).
//@re D QuartzCore __ZN2CA3OGL16capture_backdropERNS0_8RendererEPKNS0_5LayerE
void CopyCollected(Frame& c, Surface* to, std::span<Surface* const> surfaces, std::span<const Bounds> rects, std::span<const Bounds> origins) {
    if (to == nullptr || surfaces.empty() || rects.size() != origins.size())
        throw std::logic_error("capture_backdrop: no surface, nothing collected, or rectangles without origins");
    FlushArray(c);
    F::DrawState& d = c.draw_state;
    const F::DrawState saved = d;
    F::Gstate state = *c.gstate;
    state.parent = c.gstate;
    state.clip = F::shape_from_rect(to->bounds.x, to->bounds.y, to->bounds.w, to->bounds.h);
    state.flags = (c.gstate->flags & 0x500u) | 1u;
    F::Gstate* before = c.set_gstate(&state);
    c.PushSurface(to, false, 0x8000);
    d.fragment_shader = 1;
    d.vertex_shader = d.byte_12 = 0;
    for (std::size_t n = 0; n < surfaces.size(); ++n) {
        Surface* const from = surfaces[n];
        if (n == 0) {
            d.blend_flags = static_cast<std::uint8_t>(d.blend_flags & ~1u);
        } else {
            d.blend_flags = static_cast<std::uint8_t>(d.blend_flags | 1u);
            d.blend = 3;
        }
        c.bind_surface(from, 0, 0, 0, 0.0f);
        for (std::size_t i = 0; i < rects.size(); ++i) {
            const int x0 = std::max(rects[i].x, from->bounds.x), y0 = std::max(rects[i].y, from->bounds.y);
            const int x1 = std::min(rects[i].x + rects[i].w, from->bounds.x + from->bounds.w);
            const int y1 = std::min(rects[i].y + rects[i].h, from->bounds.y + from->bounds.h);
            if (x1 <= x0 || y1 <= y0) continue;
            const std::size_t at = c.array.vertex_count;
            const Bounds placed {origins[i].x + x0 - rects[i].x, origins[i].y + y0 - rects[i].y, x1 - x0, y1 - y0};
            Quad(c, placed, kColorOne, nullptr, nullptr);
            for (int k = 0; k < 4; ++k) {
                const float t[2] = {static_cast<float>((k == 1 || k == 2 ? x1 : x0) - from->bounds.x),
                                    static_cast<float>((k >= 2 ? y1 : y0) - from->bounds.y)};
                std::memcpy(reinterpret_cast<std::byte*>(c.array.vertices + at + k) + 16, t, sizeof t);
            }
        }
        FlushArray(c);
        c.unbind_surface(from, 0);
    }
    c.PopSurface();
    c.set_gstate(before);
    d = saved;
}

} // namespace Glassier::Render
