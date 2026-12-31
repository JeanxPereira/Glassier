#pragma once

// A surface put back on the pixel grid it was drawn on, and the target saved into a surface (Glassier-Evidence
// Notes/QuartzCore/RenderLayerGraph26B131.md §CombineNode, RenderContext26B131.md §Copies are draws).

#include <Glassier/Render/Region.h>
#include <Glassier/Render/Types.h>

#include <cstdint>
#include <span>

namespace Glassier::Render {

class Frame;

// emit_combine: texture function `function` (1, 3, 5, 6 or 10) over the rectangles of `clip` met with the surfaces'
// bounds, each surface texel on its pixel, in the draw state's colour. The draw state's blend and its keep bit are the caller's.
void EmitCombine(Frame& frame, std::uint8_t function, Surface* first, Surface* second, const Region& clip);

// copy_destination: each of `rects` of the current target, in the target's space, copied to `origins[i]` of `to`.
void CopyDestination(Frame& frame, Surface* to, std::span<const Bounds> rects, std::span<const Bounds> origins);

// capture_backdrop's copy: each of `rects`, in the target's space, from `surfaces` (outermost first: the first a copy, the
// rest over it) to `origins[i]` of `to`.
void CopyCollected(Frame& frame, Surface* to, std::span<Surface* const> surfaces, std::span<const Bounds> rects, std::span<const Bounds> origins);

} // namespace Glassier::Render
