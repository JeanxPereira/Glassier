#pragma once

// The damage a buffer swap adds to a frame (Glassier-Evidence Notes/QuartzCore/RenderUpdate26B131.md, The driver's damage
// at a swap): CAView keeps a pending damage per drawable (drawable+48), the shape that changed since that drawable was
// last drawn. A new drawable unites the infinite shape into every drawable's; a frame's own damage is united into every
// drawable's, and the drawable the frame draws into hands its pending shape to the update and empties it. The reading
// has at most three drawables; the count is the caller's.

#include <Glassier/Render/DrawRecords.h>
#include <Glassier/Render/Region.h>

#include <vector>

namespace Glassier::Render {

class Swap {
public:
    explicit Swap(int buffers);

    // view_draw's steps for the frame that draws into `buffer`: a new buffer (`isNew`) first takes the infinite shape in
    // every buffer's pending damage; `updateDamage` (what changed since the previous frame) is united into every buffer's;
    // the buffer's own pending shape is returned, met with `bounds`, and emptied. The bounds of `updateDamage` are what
    // Presented answers (drawable+56). The caller sets the update's damage to the shape returned.
    Region Begin(int buffer, bool isNew, const Region& updateDamage, const Bounds& bounds);
    // drawable+56: the bounds of the update's own damage in the frame begun last.
    Bounds Presented() const { return presented_; }
    // drawable+48 of a buffer: what it owes at its next use.
    const Region& Pending(int buffer) const { return pending_.at(static_cast<std::size_t>(buffer)); }
    int Buffers() const { return static_cast<int>(pending_.size()); }

private:
    std::vector<Region> pending_;   // drawable+48 of each buffer; the empty shape at creation
    Bounds presented_;
};

} // namespace Glassier::Render
