#pragma once

// The boundary of the glass filters' render functions: the slice of QuartzCore's `CA::OGL::Context` they reach,
// narrowed to exactly what they read and call. QuartzCore's context is Metal; Glassier implements this on Vulkan. The
// records (Surface, Layer, Vertex, the draw and array state) carry only the fields render reads; their comments name
// the offset they have in Apple's.

#include <Glassier/Material/GlassUniforms.h>
#include <Glassier/Material/Transform.h>
#include <Glassier/Render/DrawRecords.h>

#include <cstddef>
#include <cstdint>

namespace Glassier::Material::Filter {

// CA::Shape: the clip region. Opaque here: render hands it to the clipped-array walk, and emit_sdf_bounds asks
// shape_intersects (SdfBounds.h) whether it meets the field's bounds. A Shape pointer is a tagged word: bit 0 set, an
// inline rectangle (shape_from_rect); clear, a record whose kind word is at +4.
struct Shape;

// The records the render context owns (Render/DrawRecords.h), under the names the filters use.
using Bounds = Render::Bounds;
using Vertex = Render::Vertex;
using DrawState = Render::DrawState;
using ArrayState = Render::ArrayState;
using Gstate = Render::Gstate;
using ClippedArray = Render::ClippedArray;

// CA::OGL::Surface: what render reads of a render target or a source texture.
struct Surface {
    std::int32_t width = 0, height = 0;        // Surface+0x30: the texture's size in pixels
    std::int32_t origin_x = 0, origin_y = 0;   // Surface+0x38: where the drawn region starts
    std::int32_t extent_w = 0, extent_h = 0;   // Surface+0x40: the drawn region's size (the foreground's quad)
    // Surface+0x9B: need_transparent_source asks whether it has 0x20 or 0x40. It is the top byte of the word at +0x98
    // that create_surface_with_properties sets to (0x10000000 | count & 1 | Bpp << 16) & 0x7FE0FFFE (0x10 here: neither).
    std::uint8_t byte_9b = 0x10;
};

// The committed layer's extension (CA::Render::Layer+0x88), as far as emit_sdf_bounds reads it
// (EmitSdfBounds26B131.md, "The parameters").
struct LayerExtension {
    // +0x48: a per-corner record, or none; its doubles at +0x18, +0x28, +0x38, +0x48 are the four corners' radii (here
    // the four doubles themselves, in that order).
    const double* corner_radii = nullptr;
    // +0x100: one radius for every corner, read when there is no per-corner record. kCapsuleCornerRadius makes the
    // capsule (half the shorter side); any other NaN is 0.
    float corner_radius = 0.0f;
    // +0x00 -> the field element layer, its +0x1C: how much of the ellipse direction goes into the gradient.
    float gradient_ovalization = 0.0f;
};

// The corner radius that makes a capsule: the NaN 0x7FE00000 emit_sdf_bounds_internal compares the radius's bits with
// (`MOV W10, #0x7FE00000` at 0x18dfc9d30).
inline const float kCapsuleCornerRadius = __builtin_bit_cast(float, 0x7FE00000u);

// What render and emit_sdf_bounds read of a CA::OGL::Layer. Apple's filter layer reaches its bounds through the
// committed layer (Layer+0x18 -> CA::Render::Layer bounds); the layer that carries a field has it at Layer+0xC8; the
// field's layer has its own transform at Layer+0xE8. One record carries all of them here, the committed layer's fields
// included.
struct Layer {
    Rect bounds;                          // the committed layer's bounds, CA::Render::Layer+0x48 (the background's draw rectangle)
    const Layer* sdf_layer = nullptr;     // Layer+0xC8: the layer that carries a signed-distance field
    Transform transform;                  // Layer+0xE8: the field layer's own transform

    // The field's shape (emit_sdf_bounds_internal, EmitSdfBounds26B131.md).
    std::uint64_t flags = 0;              // Layer+0x20
    static constexpr std::uint64_t kNoSdf = std::uint64_t {1} << 40;      // no field: nothing is drawn
    static constexpr std::uint64_t kMergedSdf = std::uint64_t {1} << 41;  // the rectangle and radii are the merged ones
    float padding_x = 0.0f;               // Layer+0x68: the most the element is grown by
    float padding_y = 0.0f;               // Layer+0x6C: the reach the nine-part form compares the corners with (at most 4096)
    Rect merged_rect;                     // Layer+0x70: a merged element's rectangle
    float merged_radii[4] {};             // Layer+0x90: its four radii
    const double* matrix = nullptr;       // Layer+0x10 -> +0x38: the layer's own 4x4 (doubles), or none; m[0, 1, 4, 5] are read
    std::uint32_t corner_curve = 0;       // CA::Render::Layer+0x2C: bits 0..1 non-zero, continuous corners
    const LayerExtension* extension = nullptr;  // CA::Render::Layer+0x88; emit_sdf_bounds reads through it unconditionally
};

// CA::OGL::Buffer: a data buffer the context hands out; the first word is the address of its bytes.
struct Buffer {
    void* data = nullptr;
};

// The vertex kernels emit_sdf_bounds_internal stores at +0x11 when it is asked for one (its bool a4): 0x15 for equal
// corners, 0x16 for differing ones (0x18dfc9720..0x18dfc972c), 0x14 for the nine-part form's edges (0x18dfc9bb8).
inline constexpr std::uint8_t kVertexShaderSdfNinePart = 0x14;
inline constexpr std::uint8_t kVertexShaderSdf = 0x15;
inline constexpr std::uint8_t kVertexShaderSdfCorners = 0x16;

// The vertex kernel of the quad that samples a source.
inline constexpr std::uint8_t kVertexShaderSourceQuad = 42;
// The fragment kernels (FragmentShaderTable.md): the background's base plus its variant bits E = 1, R = 2, C = 4.
inline constexpr std::uint8_t kShaderGlassBackground = 0x46;      // glass_background_minimal
inline constexpr std::uint8_t kShaderGlassBackgroundSdf = 0x4E;   // glass_background_sdf_minimal
inline constexpr std::uint8_t kShaderGlassBackgroundVariantE = 1;
inline constexpr std::uint8_t kShaderGlassBackgroundVariantR = 2;
inline constexpr std::uint8_t kShaderGlassBackgroundVariantC = 4;
inline constexpr std::uint8_t kShaderGlassForeground = 86;        // glass_foreground
inline constexpr std::uint8_t kShaderGlassForegroundSdf = 87;     // glass_foreground_sdf

// CA::OGL::TextureFilter, as bind_surface takes it.
using TextureFilter = unsigned;

class GlassDrawContext;

class GlassDrawContext {
public:
    virtual ~GlassDrawContext() = default;

    // The vtable slots +0x3B0, +0x3B8, +0x3C8: the side buffer of `size` bytes (null when there is none), its end,
    // and binding it to the next draw (null unbinds).
    virtual Buffer* create_buffer(unsigned size, unsigned alignment) = 0;
    virtual void finalize_buffer(Buffer* buffer) = 0;
    virtual void set_data_buffer(Buffer* buffer) = 0;

    // Non-virtual in Apple. Unit 0 is the target render draws into, unit 1 the source it samples.
    virtual void bind_surface(Surface* surface, int unit, unsigned a4, TextureFilter filter, float a6) = 0;
    virtual void unbind_surface(Surface* surface, int unit) = 0;
    virtual void array_flush() = 0;
    // Appends one quad's four vertices (positions only) at array.vertices + array.vertex_count, and adds 4 to it.
    virtual void array_rect(float x0, float y0, float x1, float y1) = 0;
    virtual void clipped_array_start(ClippedArray& array) = 0;
    virtual bool clipped_array_next_rect(ClippedArray& array, Bounds& rect) = 0;

    // Non-virtual in Apple (CA::OGL::Context::set_gstate): makes `state` the top of the graphics-state stack and returns
    // the one that was (ClippedArray.h has QuartzCore's). emit_sdf_bounds pushes and pops through it.
    virtual Gstate* set_gstate(Gstate* state) = 0;

    // Room for one more quad: the array drawn and begun again when its vertices or its indices would pass what it holds. array_rect does not
    // look, so whoever draws a quad for each rectangle of a clip asks first.
    void MakeRoom();
    // CA::OGL::Context::array_indices_vec: appends one quad's four indices at index_cursor + index_count: as the six
    // q0 q1 q2 q2 q3 q0 when `array.indexed` is 1, as the four q0 q1 q2 q3 when it is 0, nothing otherwise.
    void array_indices_vec(const std::uint16_t* quad);

    // CA::OGL::Context::array_indices: the quad of the four vertices from `first` on, at index_cursor + index_count: as
    // the six first, +1, +2, +2, +3, first when `array.indexed` is 1, as the four first .. +3 when it is 0, nothing
    // otherwise.
    void array_indices(unsigned first);

    DrawState draw_state;                                   // Context+0x10 -> the record
    // The constant area the next draw copies to its kernel: Context+0xB0, or +0x100 for a field kernel (the run from
    // +0xB0 then holds the field's own uniforms, emit_sdf_bounds' business).
    GlassBackgroundUniforms glass_background_uniforms;
    GlassForegroundUniforms glass_foreground_uniforms;
    SdfFragmentUniforms sdf_fragment_uniforms;              // Context+0xB0, for a field kernel
    Gstate* gstate = nullptr;                               // Context+0x2D8: the top of the graphics-state stack
    Surface* render_target = nullptr;                       // Context+0x2E8
    Bounds scissor;                                         // Context+0x20: the scissor rectangle
    std::uint8_t scissor_enabled = 0;                       // Context+0x40: the draws are clipped to `scissor`
    float gamma = 1.0f;                                     // Context+0x268: a clamp limit is raised to 1 / this
    float display_headroom = 1.0f;                          // *(Context+0x298)+0x174: the display's EDR headroom
    bool has_display = false;                               // Context+0x298 is non-null
    ArrayState array;
};

} // namespace Glassier::Material::Filter
