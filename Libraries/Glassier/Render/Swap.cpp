#include "Render/Swap.h"

#include <algorithm>

namespace Glassier::Render {

namespace {

// The infinite shape (Graph.cpp's kInfinite).
constexpr Bounds kInfiniteShape {-0x40000000, -0x40000000, 0x7FFFFFFF, 0x7FFFFFFF};

} // namespace

//@own: one pending shape per buffer, the empty shape at creation (allocate_drawable stores 1, the empty shape, at drawable+48)
Swap::Swap(int buffers) : pending_(static_cast<std::size_t>(std::max(buffers, 1))) {}

// view_draw: a new drawable unites the infinite shape into the pending damage of every drawable of the view, itself
// included (the loop 0x18de7fba0..0x18de7fbb0 in next_drawable); drawable+56 takes the bounds of the update's damage
// (get_bounds at 0x18de7d42c); unless that damage is empty it is united into every drawable's pending damage, the current
// one included (invalidate_shape, loop 0x18de7d450..0x18de7d468); the current drawable's pending damage is united into the
// update's (shape_union at 0x18de7d4a4) and becomes empty (0x18de7d4d8..0x18de7d4dc).
//@re D QuartzCore view_draw
Region Swap::Begin(int buffer, bool isNew, const Region& updateDamage, const Bounds& bounds) {
    if (isNew)
        for (Region& pending : pending_) pending.Unite(kInfiniteShape);
    presented_ = updateDamage.GetBounds();
    if (!updateDamage.Empty())
        for (Region& pending : pending_) pending.Unite(updateDamage);
    Region& own = pending_.at(static_cast<std::size_t>(buffer));
    Region drawn = own;
    own = Region();
    drawn.Intersect(bounds);
    return drawn;
}

} // namespace Glassier::Render
