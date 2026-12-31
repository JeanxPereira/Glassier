#pragma once

// The draw records of the render context, moved from Material/Filter/GlassDrawContext.h (which keeps aliases): the
// slice of QuartzCore's CA::OGL::Context records the glass filters and the context read. Their comments name the Apple
// offset each field was read at.

#include <Glassier/Material/GlassUniforms.h>
#include <Glassier/Material/Transform.h>

#include <cstddef>
#include <cstdint>

namespace Glassier::Material::Filter {
struct Shape;
class GlassDrawContext;
} // namespace Glassier::Material::Filter

namespace Glassier::Render {

using Material::Filter::Shape;
using Material::Filter::GlassDrawContext;
using Material::Filter::SdfFragmentUniforms;
using Material::Filter::Transform;

// CA::Bounds: an integer rectangle, written by the clipped-array walk.
struct Bounds {
    std::int32_t x = 0, y = 0, w = 0, h = 0;
};

// The 48-byte vertex array_rect appends four of. array_rect writes the position; render the texture coordinates.
struct Vertex {
    float x = 0, y = 0, z = 0, w = 0;   // +0x00
    float s0 = 0, t0 = 0;               // +0x10: the target's coordinates
    float s1 = 0, t1 = 0;               // +0x18: the source's coordinates
    float tail[4] {};                   // +0x20
};
static_assert(sizeof(Vertex) == 48);

// The draw-state record Context+0x10 points at: byte +0x10 the fragment kernel, +0x11 the vertex kernel, +0x13 a
// state byte render clears.
struct DrawState {
    // +0x08: the word emit_quad and emit_one_part_rect copy to every vertex's +0x20 (what writes it is not read; no
    // kernel Glassier draws reads the vertices' +0x20).
    std::uint64_t vertex_word = 0;
    std::uint8_t fragment_shader = 0;   // +0x10
    std::uint8_t vertex_shader = 0;     // +0x11
    std::uint8_t byte_12 = 0;           // +0x12
    std::uint8_t state_13 = 0;          // +0x13
    float state_60[4] {};               // +0x60: emit_sdf_bounds_internal stores (1, 1, 0, 0) (0x18dfc96f0)
    SdfFragmentUniforms sdf_uniforms;   // +0x190: the field's uniforms when emit_sdf_bounds is asked for a vertex shader
    std::uint8_t blend = 0;             // +0x1F0: the blend, set_gstate's copy of the state's +0x50 low byte
    // +0x1F1 bit 0: the blend is kept (SDFNode::apply and FilterNode::apply set it); without it get_pipeline_spec makes
    // any blend of an uber function 63, none.
    std::uint8_t blend_flags = 0;
    // +0x118: set_gstate's copy of the state's +0x38, the blend's record (encode_uniform_blend_arg reads it).
    const float* blend_record = nullptr;
    // +0x120: eight floats encode_uniform_blend_arg reads for blend_function_info flags 2 (all) and 4 (the first);
    // LayerNode::apply splats an SDF element's smoothness over the first four.
    float blend_state[8] {};
    // +0x190 + 48 * unit + 32: the coverage function's two parameters as (p0, p1, p0, p1), bind_supercircle's (zero for the
    // others), which encode_uniform_image_arg sends as image_arg[3 * unit].
    // rr_gaussian_image's seven numbers take the same place.
    float image_args[2][8] {};
    // Own: the draw is the layer graph's, drawn by the uber function with +0x11 and +0x12 as units 0's and 1's image
    // functions (state+17+unit, LG §Rounded and continuous corners); the glass's draws keep their own kernels.
    bool uber_fixed = false;
};

// The draw-array state (Context+0x74..+0xA0, +0x631): render flushes the array when a quad does not fit, asks the
// context for the quad (array_rect) and writes the texture coordinates of its four vertices.
struct ArrayState {
    std::uint32_t indexed = 0;          // +0x74: non-zero, a quad takes six indices
    void* index_cursor = nullptr;       // +0x78: a flush rewinds it to `index_storage`
    void* index_storage = nullptr;      // Context+0x678
    std::size_t index_count = 0;        // +0x80
    std::size_t index_capacity = 0;     // +0x88: emit_quad_indices flushes when a quad's indices would pass it
    Vertex* vertices = nullptr;         // +0x90
    std::size_t vertex_count = 0;       // +0x98
    std::size_t vertex_capacity = 0;    // +0xA0
    // +0x631: bit 0x20 is set by a flush; set_gstate sets 0x08 (the clip is a rectangle the scissor carries) and 0x10 (the
    // scissor is to be set from it) for a rectangle clip; ClippedArray::start keeps in 0x40 whether its walk clips.
    std::uint16_t dirty = 0;
    static constexpr std::uint16_t kFlushed = 0x20;
    static constexpr std::size_t kIndexCapacityAfterFlush = 0x200;
};

// CA::OGL::Gstate: what render reads of the graphics state on top of the context's stack.
struct Gstate {
    Gstate* parent = nullptr;                 // +0x00: the state below; emit_sdf_bounds sets it as it pushes
    const Shape* clip = nullptr;              // +0x08: the clip the clipped-array walk goes over
    const Transform* transform = nullptr;     // +0x18: the current transform
    const float* blend_record = nullptr;      // +0x38: the blend's record (Layer+88 for a compositing filter), 24 floats
    std::uint32_t flags = 0;                  // +0x50: the low byte is the blend
};

// CA::OGL::Context::ClippedArray: the walk over the clip's rectangles.
struct ClippedArray {
    GlassDrawContext* context = nullptr;      // +0x00
    const Shape* clip = nullptr;              // +0x08
    std::uint16_t flags = 0;                  // +0x20: emit_quad_indices sets 0x100 (0x18dd911f8)
    const Bounds* limit = nullptr;            // +0x28: a rectangle the walk stays inside, none when null
    bool started = false;                     // +0x30: the first rectangle was asked for
    bool clipping = false;                    // +0x31: the clip does not contain the limit
    bool no_scissor = false;                  // +0x32: one pass covers the clip, no rectangle goes to the scissor
    std::uint32_t position = 0;               // the iterator's place among the clip's rectangles
};

} // namespace Glassier::Render
