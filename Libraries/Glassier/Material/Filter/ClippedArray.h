#pragma once

// QuartzCore's walk over the clip's rectangles and the graphics-state switch it depends on, as 26B131 has them
// (Glassier-Evidence Notes/QuartzCore/GlassDrawSeams.md, "ClippedArray and set_gstate"): CA::OGL::Context::ClippedArray::start
// (0x18dd5d424), ClippedArray::next_rect (0x18dd5d5d0) and Context::set_gstate (0x18dd48708), on a GlassDrawContext. A
// backend's clipped_array_start, clipped_array_next_rect and set_gstate call these.

#include <Glassier/Material/GlassDrawContext.h>

namespace Glassier::Material::Filter {

// CA::RectTraits<int>::infinity: what next_rect yields once when the walk does not clip.
inline constexpr Bounds kInfiniteBounds {-0x40000000, -0x40000000, 0x7FFFFFFF, 0x7FFFFFFF};

// ClippedArray::start: the walk over the current clip (Context+0x2D8 -> +8), whether it clips (the clip does not contain the
// limit), whether one pass covers it (no scissor per rectangle), the array rewound for a walk that flushes per rectangle
// (flag 0x100), and the scissor set from the clip's bounds when set_gstate marked it stale.
void context_clipped_array_start(GlassDrawContext& context, ClippedArray& array);

// ClippedArray::next_rect: the next rectangle the caller draws for; false when the walk is done (after its last flush).
bool context_clipped_array_next_rect(GlassDrawContext& context, ClippedArray& array, Bounds& rect);

// Context::set_gstate: `state` becomes the current state (an unchanged state returns at once); the blend byte and the blend's
// record (the state's +0x38) go to the draw record, a rectangle clip marks the scissor (Context+0x631 bits 0x18), and the
// scissor is switched off (Context+0x40).
// Returns the state that was. A null state (Glassier's pop to no state) is only made current.
Gstate* context_set_gstate(GlassDrawContext& context, Gstate* state);

} // namespace Glassier::Material::Filter
