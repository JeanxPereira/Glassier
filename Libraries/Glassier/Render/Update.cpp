#include "Render/Tree.h"
#include "Render/Update.h"
#include "Updater.h"

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace Glassier::Render {

namespace {

std::uint32_t gUpdateCounter = 0;

} // namespace

// The constructor: the bounds, the damage empty, the seed given or the counter's next value.
//@re D QuartzCore __ZN2CA6Render6UpdateC2EPvmdPK11CVTimeStampjjjRKNS_6BoundsEj
Update::Update(const Bounds& bounds, std::uint32_t seed) : bounds_(bounds), seed_(seed != 0 ? seed : ++gUpdateCounter) {}

//@own: the update holds no node (the nodes are the handles')
Update::~Update() = default;

//@own: the passes run by the Updater over the context's committed tree
void Update::AddContext(LayerContext& context) { Updater(*this, context).AddContext(); }

// added_all_contexts: the damage met with the update's bounds.
//@re D QuartzCore __ZN2CA6Render6Update18added_all_contextsEb
void Update::AddedAllContexts() {
    AddBackdropInvalidations();
    FinalizeBackdropInvalidations();
    damage_.Intersect(bounds_);
}

// A rectangle met with each record's state rectangle and grown by ceil(0.5 / scale) for a scale not 1; an unstamped
// state notes the miss and brings the next time to its interval's end; a stamped one takes it into the record's bounds
// (enabled) and the entry's shape. Skipped: a record of the layer's own state. Fulfilled records (fullfill_backdrops,
// an opaque layer in front covering the backdrop) are not tracked: none is skipped for it, which invalidates more.
//@re D QuartzCore __ZN2CA6Render6Update20invalidate_backdropsERKNS_6BoundsEPNS0_13BackdropStateEjm
void Update::InvalidateBackdrops(const Bounds& rect, const BackdropState* own) {
    for (BackdropEntry& e : backdrops_) {
        BackdropState& st = *e.node->backdrop;
        if (&st == own) continue;
        Region r(rect);
        r.Intersect(st.rect);
        if (r.Empty()) continue;
        Bounds b = r.GetBounds();
        if (e.scale != 1.0f) {
            const int g = static_cast<int>(std::ceil(0.5 / static_cast<double>(e.scale)));
            b = {b.x - g, b.y - g, b.w + 2 * g, b.h + 2 * g};
        }
        if (st.stamp != seed_) {
            st.missed = true;
            nextTime_ = std::min(nextTime_, st.lastCapture + static_cast<double>(e.interval));
            continue;
        }
        if (e.enabled) {
            Region u(e.invalid);
            u.Unite(b);
            e.invalid = u.GetBounds();
        }
        e.shape.Unite(b);
    }
}

// invalidate_backdrops(Shape, from): the shape met with each record's rectangle, from the record given to the oldest,
// as the rectangle form does; a captureOnly record is skipped.
//@re D QuartzCore __ZN2CA6Render6Update20invalidate_backdropsEPKNS_5ShapeEPNS1_8BackdropEbb
void Update::InvalidateBackdrops(const Region& shape, std::size_t from) {
    for (std::size_t i = from + 1; i-- > 0;) {
        BackdropEntry& e = backdrops_[i];
        if (e.captureOnly) continue;
        BackdropState& st = *e.node->backdrop;
        Region r = shape;
        r.Intersect(st.rect);
        if (r.Empty()) continue;
        if (st.stamp != seed_) {
            st.missed = true;
            nextTime_ = std::min(nextTime_, st.lastCapture + static_cast<double>(e.interval));
            continue;
        }
        if (e.enabled) {
            Region u(e.invalid);
            u.Unite(r);
            e.invalid = u.GetBounds();
        }
        e.shape.Unite(r);
    }
}

//@own: a change behind all the records made: only a backdrop shows it
void Update::InvalidateUnder(const Region& shape) {
    if (!backdrops_.empty() && !shape.Empty()) InvalidateBackdrops(shape, backdrops_.size() - 1);
}

// After the second pass, newest record first: a stamped state that missed an invalidation, a group whose rectangle
// changed (or was never prepared), each take the whole rectangle into the damage and the records' invalidations; then
// the record's own bounds join the damage and invalidate the records before it; the entry's shape joins the group's
// invalid shape. finalize_backdrop_invalidations (the opaque shapes' update+600) is not taken.
//@re D QuartzCore __ZN2CA6Render6Update26add_backdrop_invalidationsEv
void Update::AddBackdropInvalidations() {
    for (std::size_t i = backdrops_.size(); i-- > 0;) {
        BackdropEntry& e = backdrops_[i];
        BackdropState& st = *e.node->backdrop;
        if (st.stamp == seed_ && st.missed) {
            InvalidateBackdrops(Region(st.rect), i);
            damage_.Unite(st.rect);
        }
        const bool moved = !st.prepared || st.groupRect.x != st.rect.x || st.groupRect.y != st.rect.y || st.groupRect.w != st.rect.w ||
                           st.groupRect.h != st.rect.h;
        if (moved) {
            st.groupRect = st.rect;
            st.prepared = true;
            st.invalid = Region(st.rect);
            damage_.Unite(st.rect);
        }
        if (e.invalid.w > 0 && e.invalid.h > 0) {
            if (e.zoom != 0.0f) throw std::logic_error("NOT VERIFIED: a zoomed backdrop's invalid bounds");
            // apply_shapes_ops over the record's chain (R12): the bounds through the layer's FilterOps, united with
            // themselves, met with the backdrop's rectangle and the update's bounds. The capture rectangle (state+112)
            // the binary meets it with as well is not kept here; the backdrop's rectangle (+128) holds it.
            Region damaged(e.invalid);
            if (e.mapInvalid) damaged.Unite(e.mapInvalid(e.invalid));
            damaged.Intersect(st.rect);
            damaged.Intersect(bounds_);
            if (!damaged.Empty()) {
                damage_.Unite(damaged);
                if (!e.captureOnly && i > 0) InvalidateBackdrops(damaged, i - 1);
            }
        }
    }
    for (BackdropEntry& e : backdrops_) e.node->backdrop->invalid.Unite(e.shape);
}

// finalize_backdrop_invalidations(false): for each record, its group's invalid shape (group+720) met with the record's opaque
// shape (+40), the whole invalid shape for a windowServerAware record, nothing for a group with none; each entry then united
// with those of the older records before it (update+600).
//@re D QuartzCore __ZN2CA6Render6Update31finalize_backdrop_invalidationsEb
void Update::FinalizeBackdropInvalidations() {
    backdropClips_.assign(backdrops_.size(), Region());
    for (std::size_t i = 0; i < backdrops_.size(); ++i) {
        const BackdropEntry& e = backdrops_[i];
        Region entry = e.node->backdrop->invalid;
        if (!e.windowServerAware) entry.Intersect(e.opaque);
        if (i > 0) entry.Unite(backdropClips_[i - 1]);
        backdropClips_[i] = std::move(entry);
    }
}

// -[CARenderer addUpdateRect:]: the rectangle united into the damage.
//@re D QuartzCore __ZN2CA6Render6Update10invalidateERKNS_6BoundsEb
void Update::Invalidate(const Bounds& rect) { damage_.Unite(rect); }

} // namespace Glassier::Render
