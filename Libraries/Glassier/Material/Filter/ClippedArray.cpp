#include "Material/Filter/ClippedArray.h"

#include "Material/Filter/OnePartRect.h"

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <stdexcept>

// MetalContext::clipped_array_start, clipped_array_next_rect and set_gstate, the same on 26A434 and 26B131 (GlassDrawSeams.md), judged through emit_one_part_rect (OnePartRect26B131.md):
// start rewinds a flush-per-rectangle walk and sets the cut mark 0x40 to whether it clips only when no rectangle goes to the
// scissor; a walk that scissors clears 0x40 and leaves the rewind to next_rect.

namespace Glassier::Material::Filter {

namespace {

// The clip as the walk sees it: a tagged word (1 is no rectangle; otherwise x, y in the high halves, w, h below 32768), or a
// record whose kind word is at +4 (6 empty, 12 one rectangle: y0 +0x14, x0 +0x1C, x1 +0x20, y1 +0x24). A record of any other
// kind is a region of several rectangles, whose iterator is unread.
struct ClipRect {
    bool any = false;
    Bounds bounds;
};

//@own: the one rectangle of a clip Glassier makes (CA::ShapeIterator and CA::Shape::get_bounds over a region are unread)
ClipRect RectOf(const Shape* shape) {
    ClipRect r;
    const auto word = reinterpret_cast<std::uintptr_t>(shape);
    if ((word & 1) != 0) {
        if (word == 1) return r;
        r.any = true;
        r.bounds.x = static_cast<std::int32_t>(static_cast<std::int64_t>(word) >> 48);
        r.bounds.y = static_cast<std::int32_t>(static_cast<std::int16_t>(static_cast<std::uint64_t>(word) >> 32));
        r.bounds.w = static_cast<std::int32_t>(static_cast<std::uint32_t>(word) >> 17);
        r.bounds.h = static_cast<std::int32_t>((static_cast<std::uint32_t>(word) >> 2) & 0x7FFF);
        return r;
    }
    if (shape == nullptr) return r;
    std::int32_t w[10] {};
    std::memcpy(&w[1], reinterpret_cast<const unsigned char*>(shape) + 4, sizeof(std::int32_t));
    if (w[1] == 6) return r;
    if (w[1] != 12) throw std::runtime_error("NOT VERIFIED: CA::ShapeIterator over a clip of several rectangles is unread");
    std::memcpy(&w[5], reinterpret_cast<const unsigned char*>(shape) + 0x14, sizeof(std::int32_t));
    std::memcpy(&w[7], reinterpret_cast<const unsigned char*>(shape) + 0x1C, 3 * sizeof(std::int32_t));
    r.any = true;
    r.bounds = {w[7], w[5], w[8] - w[7], w[9] - w[5]};
    return r;
}

//@own: whether the clip holds the whole limit (CA::Shape::contains, for the one-rectangle clips RectOf reads)
bool Contains(const Shape* shape, const Bounds& b) {
    const ClipRect r = RectOf(shape);
    if (!r.any) return false;
    return r.bounds.x <= b.x && r.bounds.y <= b.y && r.bounds.x + r.bounds.w >= b.x + b.w && r.bounds.y + r.bounds.h >= b.y + b.h;
}

//@own: the walk's iterator over the clip's rectangles: one rectangle, then none
bool Iterate(ClippedArray& a, Bounds& rect) {
    if (a.position != 0) return false;
    a.position = 1;
    const ClipRect r = RectOf(a.clip);
    if (!r.any) return false;
    rect = r.bounds;
    return true;
}

//@re D QuartzCore __ZN2CA3OGL7Context12ClippedArray9next_rectERNS_6BoundsE
bool MeetsLimit(const ClippedArray& a, const Bounds& rect) {
    if (a.limit == nullptr) return true;
    const Bounds& l = *a.limit;
    if (std::min(rect.w, l.w) <= 0 || std::min(rect.h, l.h) <= 0) return false;
    const std::int32_t w = std::min(rect.x + rect.w, l.x + l.w) - std::max(rect.x, l.x);
    const std::int32_t h = std::min(rect.y + rect.h, l.y + l.h) - std::max(rect.y, l.y);
    return w > 0 && h > 0;
}

//@re D QuartzCore __ZN2CA3OGL7Context12ClippedArray5startEv
void Rewind(GlassDrawContext& c) {
    c.array.vertex_count = 0;
    c.array.index_cursor = c.array.index_storage;
    c.array.index_count = 0;
    c.array.index_capacity = ArrayState::kIndexCapacityAfterFlush;
    c.array.dirty = static_cast<std::uint16_t>(c.array.dirty & ~ArrayState::kFlushed);
}

} // namespace

//@re D QuartzCore __ZNK2CA3OGL7Context15get_clip_boundsERNS_6BoundsE
bool get_clip_bounds(const GlassDrawContext& c, Bounds& out) {
    out = RectOf(c.gstate->clip).bounds;
    if (out.w <= 0 || out.h <= 0) return false;
    const Surface* target = c.render_target;
    if (target == nullptr) return true;
    const std::int32_t x = std::max(out.x, target->origin_x), y = std::max(out.y, target->origin_y);
    const std::int32_t w = std::min(out.x + out.w, target->origin_x + target->extent_w) - x;
    const std::int32_t h = std::min(out.y + out.h, target->origin_y + target->extent_h) - y;
    if (target->extent_w <= 0 || target->extent_h <= 0 || w <= 0 || h <= 0) {
        out.w = out.h = 0;
        return false;
    }
    out = {x, y, w, h};
    return true;
}

//@re D QuartzCore __ZN2CA3OGL7Context12ClippedArray5startEv
void context_clipped_array_start(GlassDrawContext& c, ClippedArray& a) {
    const Shape* clip = c.gstate->clip;
    a.clip = clip;
    a.position = 0;
    bool unbounded = false;
    const auto word = reinterpret_cast<std::uintptr_t>(clip);
    if ((word & 1) == 0 && clip != nullptr) {
        std::int32_t r[10];
        std::memcpy(r, clip, sizeof r);
        if (r[1] == 12) {
            std::int32_t larger = r[8] - r[7];
            if (larger <= r[9] - r[5]) larger = r[9] - r[5];
            unbounded = larger >= 0x3FFFFFFF;
        }
    }
    if (unbounded) {
        a.clipping = false;
        a.no_scissor = true;
    } else {
        a.clipping = (a.limit != nullptr) ? !Contains(clip, *a.limit) : true;
        if ((a.flags & 1) != 0 || !a.clipping) {
            a.no_scissor = true;
        } else {
            a.no_scissor = (c.array.dirty & 8) != 0;
        }
    }
    if (a.no_scissor) {
        if ((a.flags & 0x100) != 0) Rewind(c);
        c.array.dirty = static_cast<std::uint16_t>((c.array.dirty & ~0x40) | (a.clipping ? 0x40 : 0));
    } else {
        // Each rectangle goes to the scissor: the array is not rewound here (next_rect does it per rectangle) and the
        // cut mark 0x40 is cleared (0x18dd5d424, the path that sets Context+0x40).
        c.scissor_enabled = 1;
        c.array.dirty = static_cast<std::uint16_t>(c.array.dirty & ~0x40);
    }
    if ((a.flags & 1) == 0 && a.clipping && (c.array.dirty & 0x10) != 0) {
        const ClipRect r = RectOf(clip);
        c.scissor = r.bounds;
        c.scissor_enabled = 1;
        c.array.dirty = static_cast<std::uint16_t>(c.array.dirty & ~0x10);
    }
    a.started = false;
}

//@re D QuartzCore __ZN2CA3OGL7Context12ClippedArray9next_rectERNS_6BoundsE
bool context_clipped_array_next_rect(GlassDrawContext& c, ClippedArray& a, Bounds& rect) {
    const bool flushPerRect = (a.flags & 0x100) != 0;
    if (a.started) {
        if (flushPerRect && !a.no_scissor) {
            c.array_flush();
            if ((c.array.dirty & ArrayState::kFlushed) == 0) {
                while (Iterate(a, rect)) {
                    if (!MeetsLimit(a, rect)) continue;
                    c.scissor = rect;
                    c.array_flush();
                }
            }
        }
    } else {
        a.started = true;
        if (!a.clipping) {
            rect = kInfiniteBounds;
            return true;
        }
    }
    while (a.clipping && Iterate(a, rect)) {
        if (!MeetsLimit(a, rect)) continue;
        if (!a.no_scissor) {
            c.scissor = rect;
            if (flushPerRect) Rewind(c);
        }
        return true;
    }
    if (flushPerRect && a.no_scissor) c.array_flush();
    if ((c.array.dirty & 8) == 0) c.scissor_enabled = 0;
    return false;
}

// The record's colours (+0x120, +0x130 from the halves at the state's +0x28 and +0x30) are not kept: no kernel Glassier
// draws reads them. +0x118 takes the state's +0x38, the blend's record.
//@re D QuartzCore __ZN2CA3OGL7Context10set_gstateEPKNS0_6GstateE
Gstate* context_set_gstate(GlassDrawContext& c, Gstate* state) {
    Gstate* previous = c.gstate;
    if (state == previous) return previous;
    c.gstate = state;
    if (state == nullptr) return previous;
    c.draw_state.blend = static_cast<std::uint8_t>(state->flags & 0xFF);
    c.draw_state.blend_record = state->blend_record;
    const Shape* clip = state->clip;
    const auto word = reinterpret_cast<std::uintptr_t>(clip);
    bool rectangle;
    if ((word & 1) != 0) {
        rectangle = word != 1;
    } else {
        std::int32_t kind = 0;
        if (clip != nullptr) std::memcpy(&kind, reinterpret_cast<const unsigned char*>(clip) + 4, sizeof kind);
        rectangle = kind == 12;
    }
    if (!rectangle) {
        c.array.dirty = static_cast<std::uint16_t>(c.array.dirty & ~0x18);
    } else if ((c.array.dirty & 8) == 0 || previous == nullptr || previous->clip != clip) {
        c.array.dirty = static_cast<std::uint16_t>(c.array.dirty | 0x18);
    }
    c.scissor_enabled = 0;
    return previous;
}

} // namespace Glassier::Material::Filter
