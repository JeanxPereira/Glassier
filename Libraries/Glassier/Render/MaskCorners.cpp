#include "Render/MaskCorners.h"

#include "Material/Filter/SdfBounds.h"
#include "Render/Combine.h"
#include <Glassier/Render/Context.h>
#include <Glassier/Render/Frame.h>
#include "Render/Primitives.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <stdexcept>
#include <string>

namespace Glassier::Render {

namespace F = Material::Filter;

namespace {

constexpr std::uint64_t kColorOne = 0x3C003C003C003C00ull;

// Whether the four corners of the corner's square cut to the clip all lie within 0.9 radius^2 of the curve's centre.
//@re D QuartzCore __ZN2CA3OGL11MaskCorners5beginEPNS0_11ImagingNodeEb
bool InsideCurve(int i, const F::Rect& bounds, double reach, const F::Rect& clip) {
    const double x = (i & 1) != 0 ? bounds.x + bounds.w - reach : bounds.x;
    const double y = i >= 2 ? bounds.y + bounds.h - reach : bounds.y;
    const double cx = (i & 1) != 0 ? x : x + reach, cy = i >= 2 ? y : y + reach;
    const double xs[2] = {std::max(x, clip.x), std::min(x + reach, clip.x + clip.w)};
    const double ys[2] = {std::max(y, clip.y), std::min(y + reach, clip.y + clip.h)};
    for (const double px : xs)
        for (const double py : ys)
            if (!((px - cx) * (px - cx) + (py - cy) * (py - cy) < 0.9 * (reach * reach))) return false;
    return true;
}

// The clip's bounds in the layer's space: the bounding box of its corners through the inverse of a 2D affine matrix.
//@re D QuartzCore __ZN2CA3OGL11MaskCorners5beginEPNS0_11ImagingNodeEb
F::Rect Unapply(const Bounds& b, const F::Transform& t) {
    const double infinity = std::numeric_limits<double>::infinity();
    if (std::max(b.w, b.h) >= 0x3FFFFFFF) return {-std::numeric_limits<double>::max() / 2, -std::numeric_limits<double>::max() / 2,
                                                  std::numeric_limits<double>::max(), std::numeric_limits<double>::max()};
    const double* m = t.m;
    const double determinant = m[0] * m[5] - m[1] * m[4];
    double lo[2] = {infinity, infinity}, hi[2] = {-infinity, -infinity};
    for (int k = 0; k < 4; ++k) {
        const double x = ((k & 1) != 0 ? b.x + b.w : b.x) - m[12], y = (k >= 2 ? b.y + b.h : b.y) - m[13];
        const double p[2] = {(x * m[5] - y * m[4]) / determinant, (y * m[0] - x * m[1]) / determinant};
        for (int a = 0; a < 2; ++a) lo[a] = std::min(lo[a], p[a]), hi[a] = std::max(hi[a], p[a]);
    }
    return {lo[0], lo[1], hi[0] - lo[0], hi[1] - lo[1]};
}

} // namespace

//@re D QuartzCore __ZN2CA3OGL11MaskCorners5beginEPNS0_11ImagingNodeEb
void MaskCorners::Begin(const RoundedClip& clip) {
    std::fill(std::begin(skipped_), std::end(skipped_), true);
    // get_clip_bounds: the gstate's clip met with the target's bounds.
    Region visible(clip.clip);
    visible.Intersect(static_cast<const Surface*>(frame_.render_target)->bounds);
    if (visible.Empty()) return;
    const Bounds shown = visible.GetBounds();
    const F::Rect& b = clip.bounds;
    const double* m = clip.transform->m;
    curve_ = clip.curve;
    const double reach = clip.curve != 0 ? clip.radius * ContinuousReach() : clip.radius;
    const double side[2] = {b.w, b.h};
    float r[2];
    for (int a = 0; a < 2; ++a) {
        parameters_[a] = SupercircleParameter(side[a], reach);
        const double cut = std::min(std::fma(side[a], 0.5, 0.5), reach);
        r[a] = static_cast<float>(cut);
        share_[a] = static_cast<float>(cut / reach);
    }
    const auto k = static_cast<double>(static_cast<float>(1.0 / m[15]));
    float least[2] = {std::numeric_limits<float>::infinity(), std::numeric_limits<float>::infinity()};
    float most[2] = {-least[0], -least[1]};
    for (int c = 0; c < 4; ++c) {
        const double dx = c == 1 || c == 2 ? r[0] : 0.0, dy = c >= 2 ? r[1] : 0.0;
        for (int a = 0; a < 2; ++a) {
            offsets_[c][a] = static_cast<float>((m[a] * dx + m[4 + a] * dy) * k);
            least[a] = std::min(least[a], offsets_[c][a]);
            most[a] = std::max(most[a], offsets_[c][a]);
        }
    }
    for (int a = 0; a < 2; ++a) size_[a] = static_cast<std::int32_t>(std::ceil(most[a]) - std::floor(least[a]));
    const F::Rect local = Unapply(shown, *clip.transform);
    bool any = false;
    for (int i = 0; i < 4; ++i) {
        const double cx = (i & 1) != 0 ? b.x + b.w - r[0] : b.x, cy = i >= 2 ? b.y + b.h - r[1] : b.y;
        for (int a = 0; a < 2; ++a)
            origins_[i][a] = static_cast<float>(std::fma(m[4 + a], cy, std::fma(m[a], cx, m[12 + a])) * k);
        boxes_[i] = {static_cast<std::int32_t>(std::floor(least[0] + origins_[i][0])),
                     static_cast<std::int32_t>(std::floor(least[1] + origins_[i][1])), size_[0], size_[1]};
        if ((clip.maskedCorners >> i & 1) == 0 || !visible.Intersects(boxes_[i])) continue;
        skipped_[i] = InsideCurve(i, b, reach, local);
        any = any || !skipped_[i];
    }
    if (!any) return;
    std::string error;
    saved_ = frame_.GetContext().CreateSurface({0, 0, 2 * size_[0] + 4, 2 * size_[1] + 4}, 0x180F | kExactSize, {},
                                               "MaskCornersBegin", &error);
    if (saved_ == nullptr) throw std::runtime_error("MaskCornersBegin: " + error);
    Bounds rects[4], places[4];
    std::size_t count = 0;
    for (int i = 0; i < 4; ++i) {
        if (skipped_[i]) continue;
        rects[count] = {boxes_[i].x - 1, boxes_[i].y - 1, size_[0] + 2, size_[1] + 2};
        places[count++] = {(i & 1) != 0 ? size_[0] + 2 : 0, i >= 2 ? size_[1] + 2 : 0, 0, 0};
    }
    CopyDestination(frame_, saved_, {rects, count}, {places, count});
}

// The one-pass path: texture function 15, the coverage on unit 0 and the saved surface on unit 1.
//@re D QuartzCore __ZN2CA3OGL11MaskCorners6finishEPNS0_11ImagingNodeE
void MaskCorners::Finish(const Region& clip) {
    if (saved_ == nullptr) return;
    Frame& c = frame_;
    F::DrawState& d = c.draw_state;
    d.fragment_shader = 15;
    d.byte_12 = 0;
    float range[2];
    const int pixels = std::max(size_[0], size_[1]);
    if (curve_ == 0) c.BindCircle(0, pixels, range);
    else c.BindSupercircle(0, pixels, range, curve_, parameters_);
    c.bind_surface(saved_, 1, 0, 0, 0.0f);
    const std::uint8_t blend = static_cast<std::uint8_t>(c.gstate->flags);
    Region visible = clip;
    visible.Intersect(static_cast<const Surface*>(c.render_target)->bounds);
    for (const Bounds& piece : visible.Rects()) {
        F::Gstate state = *c.gstate;
        state.parent = c.gstate;
        state.clip = F::shape_from_rect(piece.x, piece.y, piece.w, piece.h);
        state.flags = (state.flags & ~0xFFu) | 63u;
        F::Gstate* before = c.set_gstate(&state);
        F::ClippedArray walk;
        walk.context = &c;
        walk.flags = 0x100;
        c.clipped_array_start(walk);
        Bounds rect;
        while (c.clipped_array_next_rect(walk, rect)) {
            for (int i = 0; i < 4; ++i) {
                if (skipped_[i]) continue;
                // corner_circle_texcoord: -1 at the layer's corner, r / reach of the way to the centre at the far side.
                const float h = (range[1] - range[0]) * 0.5f;
                float near[2] = {range[0], range[0]}, far[2] = {range[0] + share_[0] * h, range[0] + share_[1] * h};
                if ((i & 1) != 0) std::swap(near[0], far[0]);
                if (i >= 2) std::swap(near[1], far[1]);
                const float margin[2] = {static_cast<float>((i & 1) != 0 ? size_[0] + 3 : 1), static_cast<float>(i >= 2 ? size_[1] + 3 : 1)};
                c.MakeRoom();
                F::Vertex* v = c.array.vertices + c.array.vertex_count;
                c.array_rect(0, 0, 0, 0);
                for (int k = 0; k < 4; ++k) {
                    v[k].x = origins_[i][0] + offsets_[k][0];
                    v[k].y = origins_[i][1] + offsets_[k][1];
                    const float t[4] = {k == 1 || k == 2 ? far[0] : near[0], k >= 2 ? far[1] : near[1],
                                        offsets_[k][0] + origins_[i][0] + margin[0] - static_cast<float>(boxes_[i].x),
                                        offsets_[k][1] + origins_[i][1] + margin[1] - static_cast<float>(boxes_[i].y)};
                    std::memcpy(reinterpret_cast<std::byte*>(v + k) + 16, t, sizeof t);
                    std::memcpy(reinterpret_cast<std::byte*>(v + k) + 32, &kColorOne, sizeof kColorOne);
                }
                // quad_inner_vertex_index (0x18e10d3b0): the vertex at the curve's centre becomes the next one, a triangle.
                constexpr int kInner[4] = {2, 3, 1, 0};
                v[kInner[i]] = v[(kInner[i] + 1) & 3];
            }
        }
        // The indices with the vertices: a flush between this and the next draw would draw them over vertices that are gone.
        c.ArrayStart();
        c.set_gstate(before);
    }
    c.unbind_surface(saved_, 1);
    d.vertex_shader = 0;
    d.blend_flags = static_cast<std::uint8_t>(d.blend_flags & ~1u);
    d.blend = blend;
    d.fragment_shader = 0;
    c.GetContext().ReleaseSurface(saved_);
    saved_ = nullptr;
}

} // namespace Glassier::Render
