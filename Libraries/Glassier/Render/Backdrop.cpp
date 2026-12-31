#include <Glassier/Render/Backdrop.h>
#include "Render/Blur.h"
#include "Render/Combine.h"
#include <Glassier/Render/Context.h>
#include <Glassier/Render/Filter.h>
#include <Glassier/Render/Frame.h>
#include <Glassier/Render/Layer.h>
#include "Render/Tree.h"

#include <Glassier/Material/BlurPyramid.h>
#include "Material/Filter/SdfBounds.h"

#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <string>
#include <vector>

namespace Glassier::Render {

namespace F = Material::Filter;

//@own: the buffer of a state, made empty on first use
BackdropBuffer& BackdropStore::Of(const std::shared_ptr<BackdropState>& state) {
    Entry& e = entries_[state.get()];
    e.state = state;
    return e.buffer;
}

//@own: the buffer of a state, or none
const BackdropBuffer* BackdropStore::Find(const BackdropState* state) const {
    const auto it = entries_.find(state);
    return it == entries_.end() ? nullptr : &it->second.buffer;
}

//@own: the buffers of the states that died (or all) give their surfaces back to the context
void BackdropStore::Sweep(Context& context, bool all) {
    for (auto it = entries_.begin(); it != entries_.end();) {
        if (all || it->second.state.expired()) {
            if (it->second.buffer.capture != nullptr) context.ReleaseSurface(it->second.buffer.capture);
            if (it->second.buffer.pyramid != nullptr) context.ReleaseSurface(it->second.buffer.pyramid);
            if (it->second.buffer.filtered != nullptr) context.ReleaseSurface(it->second.buffer.filtered);
            if (it->second.buffer.reduced != nullptr) context.ReleaseSurface(it->second.buffer.reduced);
            it = entries_.erase(it);
        } else {
            ++it;
        }
    }
}

// The group's rectangle met with the clip; round_inwards_clamped (0x18dfd1988): a side under 2 keeps the pixel its
// origin falls in, else ceil of the origin to floor of the far edge.
//@re D QuartzCore __ZN2CA4Rect21round_inwards_clampedEv
Bounds CaptureRegion(const F::Rect& r, const Bounds& clip) {
    if (!(r.w > 0.0) || !(r.h > 0.0) || clip.w <= 0 || clip.h <= 0) return {};
    const double x0 = std::max(r.x, double(clip.x)), y0 = std::max(r.y, double(clip.y));
    const double x1 = std::min(r.x + r.w, double(clip.x + clip.w)), y1 = std::min(r.y + r.h, double(clip.y + clip.h));
    if (!(x1 > x0) || !(y1 > y0)) return {};
    const auto inwards = [](double origin, double size, double& from, double& to) {
        if (size < 2.0) {
            from = std::floor(origin), to = from + 1.0;
        } else {
            from = std::ceil(origin), to = std::floor(origin + size);
        }
    };
    double rx0, rx1, ry0, ry1;
    inwards(x0, x1 - x0, rx0, rx1);
    inwards(y0, y1 - y0, ry0, ry1);
    if (!(rx1 > rx0) || !(ry1 > ry0)) return {};
    return {int(rx0), int(ry0), int(rx1 - rx0), int(ry1 - ry0)};
}

// The invalid shape under a renderer scale other than 1: scaled by Renderer+208 (its translation +216, +220 is 0), met with the region. At a
// fractional scale, which no Mac's display has, it is rounded outward as the clip is: the whole region would take what the damage did not
// draw again, the glass itself among it.
//@re D QuartzCore __ZN2CA3OGL16capture_backdropERNS0_8RendererEPKNS0_5LayerE
static Region InvalidOnTarget(const Region& invalid, const Bounds& region, int integral, double scale) {
    Region out;
    for (const Bounds& b : invalid.Rects()) {
        if (integral != 0) {
            out.Unite(Bounds {b.x * integral, b.y * integral, b.w * integral, b.h * integral});
            continue;
        }
        const int x0 = static_cast<int>(std::floor(b.x * scale)), y0 = static_cast<int>(std::floor(b.y * scale));
        const int x1 = static_cast<int>(std::ceil((b.x + b.w) * scale)), y1 = static_cast<int>(std::ceil((b.y + b.h) * scale));
        out.Unite(Bounds {x0, y0, x1 - x0, y1 - y0});
    }
    out.Intersect(region);
    return out;
}

// Not stamped, or captured in this update: kept. No surface, another size or another origin: whole. Else partial over
// the group's invalid shape, nothing when it is empty.
//@re D QuartzCore __ZN2CA3OGL16capture_backdropERNS0_8RendererEPKNS0_5LayerE
CaptureCase CaptureCaseOf(const BackdropBuffer& buffer, const BackdropState& state, const Bounds& region, std::uint32_t seed, int integral, double scale) {
    if (state.stamp != seed || buffer.seed == seed) return CaptureCase::Kept;
    const Surface* s = buffer.capture;
    if (s == nullptr || s->bounds.w != region.w || s->bounds.h != region.h || s->bounds.x != region.x || s->bounds.y != region.y)
        return CaptureCase::Whole;
    Region invalid = InvalidOnTarget(state.invalid, region, integral, scale);
    return invalid.Empty() ? CaptureCase::Nothing : CaptureCase::Partial;
}

//@own: the group filters' case of capture_backdrop and filter_backdrop, by the layer's list
bool FiltersBackdrop(const LayerFields& layer) {
    // Without a filter a reduced capture is the same buffer: what the reduction left, drawn up.
    if (layer.filters.empty()) return layer.backdrop.scale != 1.0f;
    bool blur = false;
    for (const std::shared_ptr<const Filter>& f : layer.filters) {
        if ((f->flags & 0x40100u) != 0x100u) continue;
        if (f->type == Filter::kGlassBackground || f->type == Filter::kGlassForeground || f->type == Filter::kVariableBlur) return false;
        blur = blur || f->type == Filter::kGaussianBlur;
    }
    return blur || layer.backdrop.scale != 1.0f;
}

// The capture's rectangle without a filter that displaces (capture_backdrop ~1090-1370): raster_round_rect on the target, the scale,
// set_exterior, and a pixel on each side for the blur's normalized edges.
//@re D QuartzCore __ZN2CA3OGL16capture_backdropERNS0_8RendererEPKNS0_5LayerE
static Bounds ScaledRegion(const F::Rect& r, double scale) {
    constexpr double kBias = 0.498046875;   // Context+0x61C on Metal
    const auto side = [&](double origin, double size, int& at, int& length) {
        const double from = std::floor(kBias + origin) * scale, to = std::floor(kBias + origin + size) * scale;
        at = static_cast<int>(std::floor(from)) - 1, length = static_cast<int>(std::ceil(to)) + 1 - at;
    };
    Bounds out {};
    side(r.x, r.w, out.x, out.w);
    side(r.y, r.h, out.y, out.h);
    return out;
}

// collect_surfaces with a4 false (capture_backdrop ~1015), outermost first: from the current target up the parents, a
// surface drawn into but not begun from a clear (+152 in 0x80000000..0x9FFFFFFF: an offscreen group's own surface is not
// one), so what a group draws over the glass's backdrop is not the backdrop. The window's own surface is the outermost; before it
// comes what the display's capture_detached draws first (the window server's layers under the window), when there is something under it.
//@re D QuartzCore sub_18E076B04
static std::vector<Surface*> CollectSurfaces(Frame& frame) {
    std::vector<Surface*> chain {static_cast<Surface*>(frame.render_target)};
    for (Surface* s : frame.ParentSurfaces()) chain.push_back(s);
    std::vector<Surface*> out;
    if (frame.Under() != nullptr) out.push_back(frame.Under());
    out.push_back(chain.back());
    for (std::size_t i = chain.size() - 1; i-- > 0;) {
        const std::uint32_t state = chain[i]->state;
        if ((state & kHasContents) != 0 && (state & (kClean | kClearPending)) == 0) out.push_back(chain[i]);
    }
    return out;
}

// filter_backdrop (0x18e078030) for a colour matrix, a gaussianBlur under inputNormalizeEdges or both: the target under the capture, averaged four
// by four (texture function 27, whose four taps are a box at 0.25) or from a half up drawn down by one bilinear copy (1), the matrix over the capture, the blur of the capture. The last of
// its passes stays at the blur's own size and the layer draws it up. Of the target only the group's invalid shape is copied, by whole texels of the
// capture: past the damage the target has the layer itself, and what is in front of it. The filters are over the whole capture again (Apple
// filters the region the shape reaches: the same pixels).
//@re D QuartzCore sub_18E078030
static CaptureCase CaptureFiltered(Frame& frame, BackdropBuffer& buffer, BackdropState& state, const LayerFields& layer, const F::Transform& toTarget, const Bounds& clip,
                                   std::uint32_t seed, double time, int integral, double scale) {
    const double s0 = std::max(std::min(static_cast<double>(layer.backdrop.scale), 1.0), 0.01);
    // capture_backdrop's reduction: a box of 4 (texture function 27) at a quarter, below it one pass of 16 taps (29, downsample_8_frag) a texel
    // and three texels off the capture pixel's middle: c = (1 + sqrt(min(2 - 8 s0, 1))) / 2 is 1 from an eighth down.
    const bool copied = s0 >= 0.5;
    const int box = copied ? 1 : static_cast<int>(std::lround(1.0 / s0));
    if (!copied && ((s0 != 0.25 && s0 > 0.125) || std::fabs(box * s0 - 1.0) > 1e-6))
        throw std::logic_error("NOT VERIFIED: a filtered backdrop captured at a scale other than a half or more, a quarter, or one over a whole number from an eighth down");
    if ((toTarget.flags & F::Transform::kMatrix) != 0 && (toTarget.m[1] != 0.0 || toTarget.m[4] != 0.0))
        throw std::logic_error("NOT VERIFIED: a filtered backdrop under a turned transform");
    PreparedFilters prepared = PrepareFilters(layer.filters, 0x3C003C003C003C00ull, true);
    std::vector<FilterRecord>& records = prepared.records;
    // A matrix record alone or before the blur, or the blur holding a matrix appended after it (add_color_matrix: the saturate after a blur is the
    // blur's, applied on its last pass's result), or both, one on each side of it.
    if (records.size() > 2 || (records.size() == 2 && (records[0].filter != nullptr || records[1].filter == nullptr)))
        throw std::logic_error("NOT VERIFIED: a filtered backdrop's records other than a matrix, a blur and the blur's own matrix");
    const Filter* const blur = records.empty() ? nullptr : records.back().filter;
    if (blur != nullptr && blur->values.get_int_key("inputNormalizeEdges", 0) == 0) throw std::logic_error("NOT VERIFIED: a backdrop's blur without inputNormalizeEdges");

    F::Rect onTarget = BackdropBounds(layer);
    onTarget.apply_transform(toTarget);
    if (!(onTarget.w > 0.0) || !(onTarget.h > 0.0)) return CaptureCase::Kept;
    const Bounds region = ScaledRegion(onTarget, s0);
    if (state.stamp != seed || buffer.seed == seed) return CaptureCase::Kept;
    buffer.seed = seed;
    const Bounds& had = buffer.filteredRegion;
    const bool placed = buffer.filtered != nullptr && had.x == region.x && had.y == region.y && had.w == region.w && had.h == region.h;
    if (placed && state.invalid.Empty()) return CaptureCase::Nothing;
    const bool partial = placed && buffer.reduced != nullptr && buffer.scale == static_cast<float>(s0);
    Region texels(region);
    if (partial) {
        // The texels whose pixels changed; one copied bilinearly reads the pixel beside its own.
        texels = Region();
        const double toPixels = integral != 0 ? integral : scale, beside = copied ? 1.0 : 0.0;
        for (const Bounds& b : state.invalid.Rects()) {
            int x0 = static_cast<int>(std::floor((b.x * toPixels - beside) * s0)), y0 = static_cast<int>(std::floor((b.y * toPixels - beside) * s0));
            int x1 = static_cast<int>(std::ceil(((b.x + b.w) * toPixels + beside) * s0)), y1 = static_cast<int>(std::ceil(((b.y + b.h) * toPixels + beside) * s0));
            // The capture is a texel or two larger than the layer on each side, and the invalid shape is met with the layer: what reaches its edge goes on.
            if (x0 <= region.x + 2) x0 = region.x;
            if (y0 <= region.y + 2) y0 = region.y;
            if (x1 >= region.x + region.w - 2) x1 = region.x + region.w;
            if (y1 >= region.y + region.h - 2) y1 = region.y + region.h;
            texels.Unite(Bounds {x0, y0, x1 - x0, y1 - y0});
        }
        texels.Intersect(region);
        if (texels.Empty()) {
            state.missed = false, state.lastCapture = time, state.invalid = Region();
            return CaptureCase::Nothing;
        }
    }
    // What is drawn: the texels' bounds and one more around them, whose edges are then not the capture's.
    const Bounds changed = texels.GetBounds();
    Region drawn(Bounds {changed.x - 1, changed.y - 1, changed.w + 2, changed.h + 2});
    drawn.Intersect(region);
    const Bounds part = drawn.GetBounds();

    Context& context = frame.GetContext();
    std::vector<Surface*> made;
    const auto surface = [&](int w, int h, bool clear, bool kept = false) {
        std::string error;
        Surface* const s = context.CreateSurface({0, 0, w, h}, kGaussianBlurSurfaceFlags | kExactSize | (kept ? kPersistent : 0u), {}, "ImageFilterBackdrop", &error);
        if (s == nullptr) {
            for (Surface* m : made) context.ReleaseSurface(m);
            throw std::runtime_error("ImageFilterBackdrop: " + error);
        }
        made.push_back(s);
        if (clear) frame.PushSurface(s, true, 0), frame.PopSurface();
        return s;
    };
    Bounds full {part.x * box, part.y * box, part.w * box, part.h * box};
    if (copied) {
        full.x = static_cast<int>(std::floor(part.x / s0)), full.y = static_cast<int>(std::floor(part.y / s0));
        full.w = static_cast<int>(std::ceil((part.x + part.w) / s0)) - full.x, full.h = static_cast<int>(std::ceil((part.y + part.h) / s0)) - full.y;
    }
    Surface* const under = surface(full.w, full.h, true);
    Surface* const fresh = surface(part.w, part.h, true, !partial);
    Surface* const reduced = partial ? buffer.reduced : fresh;
    Region held(full);
    held.Intersect(clip);
    const std::vector<Bounds> rects(held.Rects().begin(), held.Rects().end());
    std::vector<Bounds> origins;
    for (const Bounds& r : rects) origins.push_back({r.x - full.x, r.y - full.y, 0, 0});
    F::Transform rootTransform;
    rootTransform.m[0] = rootTransform.m[5] = rootTransform.m[10] = rootTransform.m[15] = 1.0;
    F::Gstate root;
    root.transform = &rootTransform;
    root.clip = F::shape_from_rect(clip.x, clip.y, clip.w, clip.h);
    root.flags = 1;
    root.parent = frame.set_gstate(&root);
    if (!rects.empty()) {
        if (frame.Under() == nullptr) CopyDestination(frame, under, rects, origins);
        else CopyCollected(frame, under, CollectSurfaces(frame), rects, origins);
    }
    // The passes are on surfaces of their own: no clip of the target's.
    frame.set_gstate(root.parent);
    F::Gstate passes;
    passes.transform = &rootTransform;
    passes.flags = 0x401;
    passes.parent = frame.set_gstate(&passes);

    const bool uber = frame.State().uber_fixed;
    frame.State().uber_fixed = false;
    if (copied) {
        const auto from = [&](int at, int origin) { return static_cast<float>(at / s0 - origin); };
        DrawBilinearCopy(frame, under, fresh, from(part.x, full.x), from(part.y, full.y), from(part.x + part.w, full.x), from(part.y + part.h, full.y));
    } else {
        Material::Blur::GaussianBlurPlan down;
        down.steps.resize(1);
        down.steps[0].kind = box == 4 ? Material::Blur::GaussianBlurStep::Kind::DownsampleBox4 : Material::Blur::GaussianBlurStep::Kind::DownsampleBox8;
        down.steps[0].factorX = down.steps[0].factorY = down.factorX = down.factorY = box;
        Surface* const captured[] = {fresh};
        DrawGaussianBlurSteps(frame, under, down, 0, surface(full.w, full.h, true), captured);
    }
    // The texels of one capture onto another's, each on its own.
    const auto copy = [&](Surface* source, const Bounds& at, Surface* to, const Region& shape) {
        std::vector<Bounds> taken, put;
        for (const Bounds& r : shape.Rects()) taken.push_back({r.x - at.x, r.y - at.y, r.w, r.h}), put.push_back({r.x - region.x, r.y - region.y, 0, 0});
        frame.ArrayStart();   // the pass before left its quad, already drawn
        frame.State().uber_fixed = uber;
        Surface* const sources[] = {source};
        CopyCollected(frame, to, sources, taken, put);
        frame.State().uber_fixed = false;
    };
    if (partial) copy(fresh, part, reduced, texels);
    Surface* capture = reduced;
    if (blur == nullptr || records[0].filter == nullptr) {
        capture = surface(region.w, region.h, true, blur == nullptr);
        copy(reduced, region, capture, Region(region));
        if (!records.empty() && records[0].filter == nullptr) DrawBlurColorMatrix(frame, capture, records[0].matrix);
    }
    const auto finish = [&](Surface* last, int pad, int factorX, int factorY) {
        // The last pass's quad is drawn: left in the array, the next flush would draw it on the target.
        frame.ArrayStart();
        frame.set_gstate(passes.parent);
        frame.State().uber_fixed = uber;
        if (buffer.filtered != nullptr) context.ReleaseSurface(buffer.filtered);
        buffer.filtered = last;
        if (!partial && buffer.reduced != nullptr) context.ReleaseSurface(buffer.reduced);
        buffer.reduced = reduced;
        for (Surface* m : made)
            if (m != last && m != reduced) context.ReleaseSurface(m);
        buffer.filteredRegion = region, buffer.scale = static_cast<float>(s0);
        buffer.filteredOffset[0] = pad - region.x, buffer.filteredOffset[1] = pad - region.y;
        buffer.filteredFactor[0] = factorX, buffer.filteredFactor[1] = factorY;
        state.missed = false, state.lastCapture = time, state.invalid = Region();
        return partial ? CaptureCase::Partial : CaptureCase::Whole;
    };
    if (blur == nullptr) return finish(capture, 0, 1, 1);

    double sx = toTarget.scale, sy = toTarget.scale;
    if ((toTarget.flags & F::Transform::kMatrix) != 0) sx = std::fabs(toTarget.m[0] / toTarget.m[15]), sy = std::fabs(toTarget.m[5] / toTarget.m[15]);
    const double radius = BlurRadius(*blur), deviationX = sx * s0 * radius, deviationY = sy * s0 * radius;
    const auto plan = Material::Blur::PlanGaussianBlur(static_cast<float>(deviationX), static_cast<float>(deviationY));
    if (!plan.seams.empty()) throw std::logic_error("NOT VERIFIED: " + plan.seams.front());
    if (plan.steps.empty()) throw std::logic_error("NOT VERIFIED: a blur of no step");
    // The margin holds what the passes read past the capture, transparent, by whole texels of the last surface.
    const auto roundUp = [](int value, int factor) { return (value + factor - 1) / factor * factor; };
    const int factor = std::max(plan.factorX, plan.factorY);
    const int pad = roundUp(static_cast<int>(std::ceil(2.8 * std::max(deviationX, deviationY))), factor);
    int width = roundUp(region.w + 2 * pad, plan.factorX), height = roundUp(region.h + 2 * pad, plan.factorY);
    Surface* const padded = surface(width, height, true);
    std::vector<Surface*> targets;
    for (const Material::Blur::GaussianBlurStep& step : plan.steps) {
        width /= step.factorX, height /= step.factorY;
        targets.push_back(surface(width, height, false, targets.size() + 1 == plan.steps.size()));
    }
    Surface* const last = DrawGaussianBlurSteps(frame, capture, plan, pad, padded, targets, true);
    // The blur's own matrix, on its last pass's result (BlurState::in_place_color_matrix at the final sites).
    if (records.back().hasMatrix) DrawBlurColorMatrix(frame, last, records.back().matrix);
    return finish(last, pad, plan.factorX, plan.factorY);
}

// capture_backdrop under the renderer's root gstate (bit 0x100: the clip is the update's bounds, the copy the group's
// whole or invalid shape). The shape, at the buffer's scale (1) dilated by 1, met with the capture rectangle, is copied
// from the target; the state's miss is cleared and its time set; the invalid shape released; then prepare_blur_mipmap
// makes a new pyramid from the whole capture and releases the old. A backdrop with neither a glassBackground nor a variableBlur and a scale
// other than 1 are unread.
//@re D QuartzCore __ZN2CA3OGL16capture_backdropERNS0_8RendererEPKNS0_5LayerE
CaptureCase CaptureBackdrop(Frame& frame, BackdropBuffer& buffer, BackdropState& state, const LayerFields& layer,
                            const F::Transform& toTarget, const F::Transform& scope, const Bounds& clip, std::uint32_t seed,
                            double time, int integral) {
    if (FiltersBackdrop(layer)) return CaptureFiltered(frame, buffer, state, layer, toTarget, clip, seed, time, integral, scope.scale);
    const Filter* glass = nullptr;
    bool variable = false;   // its get_edge_info returns 0 (0x18deb8d10): the region as it is, and no pyramid: the filter makes its own
    bool foreground = false;   // the base class's get_edge_info, 0 too (0x18de92f70); it reads the capture itself
    for (const std::shared_ptr<const Filter>& f : layer.filters) {
        if (f->type == Filter::kGlassBackground) glass = f.get();
        variable = variable || f->type == Filter::kVariableBlur;
        foreground = foreground || f->type == Filter::kGlassForeground;
    }
    // A layer without filters draws the capture itself: no edge either.
    if (glass == nullptr && !variable && !foreground && !layer.filters.empty()) throw std::logic_error("NOT VERIFIED: capture_backdrop's region without a displacing glass filter");
    if (layer.backdrop.scale != 1.0f) throw std::logic_error("NOT VERIFIED: a backdrop captured at a scale other than 1");

    F::Rect onTarget = BackdropBounds(layer);
    onTarget.apply_transform(toTarget);
    const Bounds region = CaptureRegion(onTarget, clip);
    if (region.w <= 0 || region.h <= 0) return CaptureCase::Kept;
    const CaptureCase how = CaptureCaseOf(buffer, state, region, seed, integral, scope.scale);
    if (how == CaptureCase::Kept) return how;
    buffer.seed = seed;

    Context& context = frame.GetContext();
    std::string error;
    if (how == CaptureCase::Whole) {
        // Another size, or the same at a new origin (~1520-1536: the surface takes it, and the copy is whole): made again.
        if (buffer.capture != nullptr) {
            context.ReleaseSurface(buffer.capture);
            buffer.capture = nullptr;
        }
        buffer.capture = context.CreateSurface(region, kCaptureSurfaceFlags | kExactSize | kPersistent, {}, "image-capture-backdrop", &error);
        if (buffer.capture == nullptr) throw std::runtime_error("image-capture-backdrop: " + error);
        if (buffer.filtered == nullptr) buffer.filteredOffset[0] = -region.x, buffer.filteredOffset[1] = -region.y, buffer.filteredFactor[0] = buffer.filteredFactor[1] = 1;
    }
    state.missed = false;
    state.lastCapture = time;
    // +0xE0 bit 1 (BC R4): a whole copy with v676, has_consistent_background_color (true for the group of one item this
    // port keeps) and no background of the layer's own (Layer+32 & 0x20 clear).
    if (how == CaptureCase::Whole && !(layer.backgroundColor[0] != 0.0f || layer.backgroundColor[1] != 0.0f || layer.backgroundColor[2] != 0.0f || layer.backgroundColor[3] != 0.0f)) buffer.flags |= 2;
    if (how == CaptureCase::Nothing) return how;
    ++buffer.count;

    // The shape copied: the whole rectangle, or the invalid shape dilated by 1, met with the region.
    Region shape;
    if (how == CaptureCase::Whole) {
        shape = Region(region);
    } else {
        for (const Bounds& b : InvalidOnTarget(state.invalid, region, integral, scope.scale).Rects()) shape.Unite(Bounds {b.x - 1, b.y - 1, b.w + 2, b.h + 2});
        shape.Intersect(region);
    }
    state.invalid = Region();
    std::vector<Bounds> rects(shape.Rects().begin(), shape.Rects().end());
    std::vector<Bounds> origins;
    origins.reserve(rects.size());
    for (const Bounds& r : rects) origins.push_back({r.x, r.y, 0, 0});
    // The copy runs under the root's gstate (the update's bounds as its clip, the identity, blend 1): between two layers
    // of the walk no gstate is set here.
    F::Transform rootTransform;
    rootTransform.m[0] = rootTransform.m[5] = rootTransform.m[10] = rootTransform.m[15] = 1.0;
    F::Gstate root;
    root.transform = &rootTransform;
    root.clip = F::shape_from_rect(clip.x, clip.y, clip.w, clip.h);
    root.flags = 1;
    root.parent = frame.set_gstate(&root);
    const std::vector<Surface*> collected = CollectSurfaces(frame);
    if (collected.size() == 1 && collected[0] == frame.render_target) CopyDestination(frame, buffer.capture, rects, origins);
    else CopyCollected(frame, buffer.capture, collected, rects, origins);
    frame.set_gstate(root.parent);

    // prepare_blur_mipmap: the group's blur from its glass filter, the pyramid of the whole capture at its scale under the
    // root gstate's transform (the Renderer's device scale, Renderer+56).
    Material::BackdropGroupBlur group;
    if (glass != nullptr) Material::AccumulateGlassBackgroundBlur(group, glass->values);
    const F::Surface source {region.w, region.h, region.x, region.y, region.w, region.h};
    const std::optional<Material::VariableBlurParameters> parameters = Material::PrepareBlurMipmap(group, source, scope, buffer.scale);
    if (buffer.pyramid != nullptr) {
        context.ReleaseSurface(buffer.pyramid);
        buffer.pyramid = nullptr;
    }
    if (!parameters) {
        frame.ArrayStart();
        buffer.sampleScale = 1.0f;
        buffer.baseSkipped = false;
        buffer.flags &= ~4u;
        return how;
    }
    buffer.request = PyramidRequestOf(*parameters, buffer.scale);
    const PyramidShape pyramid = PyramidShapeOf(buffer.request);
    buffer.pyramid = context.CreateSurface(pyramid.bounds, kPyramidSurfaceFlags | kExactSize | kPersistent | (pyramid.levels > 1 ? kMipLevels : 0u),
                                           {pyramid.levels}, "variable-blur-mip", &error);
    if (buffer.pyramid == nullptr) throw std::runtime_error("variable-blur-mip: " + error);
    MarkPyramidSurface(buffer.pyramid, buffer.request);
    // The pyramid's passes keep their kernels (texture functions 1, 39, 40), as the glass's own draws do.
    const bool uber = frame.State().uber_fixed;
    frame.State().uber_fixed = false;
    DrawPyramidPasses(frame, buffer.capture, buffer.pyramid, buffer.request);
    // The last pass's quad is drawn: a glass cut whole draws nothing after its capture, and the next layer's flush would draw it on the target.
    frame.ArrayStart();
    frame.State().uber_fixed = uber;
    buffer.sampleScale = buffer.pyramid->sampleScale;
    buffer.baseSkipped = buffer.pyramid->baseSkipped;
    buffer.flags |= 4;
    return how;
}

} // namespace Glassier::Render
