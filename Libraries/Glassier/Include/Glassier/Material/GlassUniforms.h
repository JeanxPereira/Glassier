#pragma once

// The buffers QuartzCore's glass kernels read, byte for byte: every struct, field name, type and offset is the
// `air.struct_type_info` of the kernel's own argument in default.metallib
// (GlassBackgroundRender.md checks the background block field by field against the 26B131 stores). The CPU side
// (GlassFilters.h) writes these bytes; Material/Kernels reads the same bytes. `Half4` is four IEEE half bit patterns.

#include <cstddef>
#include <cstdint>

namespace Glassier::Material::Filter {

struct alignas(16) Float4 {
    float x = 0, y = 0, z = 0, w = 0;
};

struct alignas(8) Float2 {
    float x = 0, y = 0;
};

struct alignas(8) Half4 {
    std::uint16_t x = 0, y = 0, z = 0, w = 0;
};

// `GlassBackgroundUniforms` as render writes it: the 320 bytes at Context+0xB0 (texture kernels) or +0x100 (field
// kernels). The kernels take the first 160 bytes as they are and the 40 floats from offset 160 as halves; that
// conversion is the backend's, not render's.
struct GlassBackgroundUniforms {
    Float4 displacement_mat;
    float inner_refraction_amount = 0;
    float inner_refraction_inv_height = 0;
    float outer_refraction_amount = 0;
    float outer_refraction_inv_height = 0;
    float refraction_threshold0 = 0;
    float refraction_threshold1 = 0;
    float blur_radius = 0;
    float edge_bleed_blur_radius = 0;
    float edge_bleed_amount = 0;
    float edge_bleed_inv_height = 0;
    float shadow_amount = 0;
    float shadow_inv_height = 0;
    Float2 shadow_offset;
    float shadow_blur_radius = 0;
    float shadow_inv_radius = 0;
    Half4 face_cm0, face_cm1, face_cm2;
    Half4 bleed_cm0, bleed_cm1, bleed_cm2;
    Half4 shadow_cm0, shadow_cm1, shadow_cm2;
    float shadow_contribution = 0;
    float shadow_face_opacity = 0;
    float blur_alpha0 = 0, blur_alpha1 = 0, blur_alpha2 = 0, blur_alpha3 = 0;
    float blur_dist0 = 0, blur_dist1 = 0, blur_dist2 = 0, blur_dist3 = 0;
    float edge_bleed_dist0 = 0, edge_bleed_dist1 = 0;
    float edge_bleed_opacity = 0;
    float face_opacity = 0;
    Float2 bleed_darken;
    float shadow_dist_offset = 0;
    float shadow_opacity = 0;
    float refraction_opacity = 0;
    float holding_tone_opacity = 0;
    float sdr_shadow_dist0 = 0;
    float sdr_shadow_inv = 0;
    Float2 ring_shadow_offset;
    float ring_shadow_stroke_width = 0;
    float ring_shadow_radius = 0;
    float ring_shadow_opacity = 0;
    float ring_shadow_mask = 0;
    Float2 key_fill_highlight_dir;
    float key_fill_highlight_height = 0;
    float key_fill_highlight_spread = 0;
    float key_fill_highlight_amount = 0;
    float key_fill_highlight_effect_offset = 0;
    float key_fill_highlight_color_bias = 0;
    float blur_fill_blur_radius = 0;
    float blur_fill_lighten_opacity = 0;
    float blur_fill_darken_opacity = 0;
    float blur_fill_normal_opacity = 0;
    float aberration_amount = 0;
    Float2 aberration_dir;
};

// `GlassBackgroundUniformsExt`, the 28-byte side buffer (argument `u_ext`); bytes 25..27 are not written.
struct GlassBackgroundUniformsExt {
    float inv_aberration_height = 0;
    float aberration_offset = 0;
    float sdr_white_value = 0;
    float clamp_limit = 0;
    float face_color_matrix_max_luma_complement = 0;
    bool preserve_hue = false;
    bool blur_fill_enabled = false;
    bool stroke_mode = false;
    bool highlight_extension = false;
    bool wants_highlight_bias_correction = false;
};

// `GlassForegroundUniforms`, argument `u` of glass_foreground_lph (80 bytes).
struct GlassForegroundUniforms {
    Float4 displacement_mat;
    float refraction_amount = 0;
    float inv_refraction_height = 0;
    float refraction_offset = 0;
    float aberration_amount = 0;
    float inv_aberration_height = 0;
    float aberration_offset = 0;
    Float2 aberration_dir;
    float edge_start = 0;
    float edge_end = 0;
    float edge_opacity_start = 0;
    float edge_opacity_end = 0;
    Float2 refraction_dir;
};

// `SdfFragmentUniforms`: the 48 bytes in front of a field kernel's uniforms (the `sdf` member of the argument of
// glass_background_sdf_*_lph and glass_foreground_sdf_lph). emit_sdf_bounds_internal stores them at Context+0xB0 (the
// field kernel's own uniforms then start at +0x100), or in the draw record at +0x190 when it is asked for a vertex shader.
struct SdfFragmentUniforms {
    Float4 arg;    // the half size less the inset (x, y), the shape mode (z), the gradient ovalization (w)
    Float4 tr;     // the 2x2 the gradient is taken through
    Float4 arg2;   // the corner radii, or (blend x, blend y, radius, 0) in mode 4
};

static_assert(sizeof(SdfFragmentUniforms) == 48);
static_assert(sizeof(GlassBackgroundUniforms) == 320);
static_assert(offsetof(GlassBackgroundUniforms, inner_refraction_amount) == 16);
static_assert(offsetof(GlassBackgroundUniforms, blur_radius) == 40);
static_assert(offsetof(GlassBackgroundUniforms, shadow_offset) == 64);
static_assert(offsetof(GlassBackgroundUniforms, shadow_inv_radius) == 76);
static_assert(offsetof(GlassBackgroundUniforms, face_cm0) == 80);
static_assert(offsetof(GlassBackgroundUniforms, shadow_cm2) == 144);
static_assert(offsetof(GlassBackgroundUniforms, shadow_contribution) == 152);
static_assert(offsetof(GlassBackgroundUniforms, blur_alpha0) == 160);
static_assert(offsetof(GlassBackgroundUniforms, blur_dist0) == 176);
static_assert(offsetof(GlassBackgroundUniforms, edge_bleed_dist0) == 192);
static_assert(offsetof(GlassBackgroundUniforms, face_opacity) == 204);
static_assert(offsetof(GlassBackgroundUniforms, bleed_darken) == 208);
static_assert(offsetof(GlassBackgroundUniforms, shadow_dist_offset) == 216);
static_assert(offsetof(GlassBackgroundUniforms, holding_tone_opacity) == 228);
static_assert(offsetof(GlassBackgroundUniforms, ring_shadow_offset) == 240);
static_assert(offsetof(GlassBackgroundUniforms, ring_shadow_mask) == 260);
static_assert(offsetof(GlassBackgroundUniforms, key_fill_highlight_dir) == 264);
static_assert(offsetof(GlassBackgroundUniforms, key_fill_highlight_height) == 272);
static_assert(offsetof(GlassBackgroundUniforms, key_fill_highlight_color_bias) == 288);
static_assert(offsetof(GlassBackgroundUniforms, blur_fill_blur_radius) == 292);
static_assert(offsetof(GlassBackgroundUniforms, aberration_amount) == 308);
static_assert(offsetof(GlassBackgroundUniforms, aberration_dir) == 312);
static_assert(sizeof(GlassBackgroundUniformsExt) == 28);
static_assert(offsetof(GlassBackgroundUniformsExt, face_color_matrix_max_luma_complement) == 16);
static_assert(offsetof(GlassBackgroundUniformsExt, preserve_hue) == 20);
static_assert(offsetof(GlassBackgroundUniformsExt, wants_highlight_bias_correction) == 24);
static_assert(sizeof(GlassForegroundUniforms) == 80);
static_assert(offsetof(GlassForegroundUniforms, refraction_amount) == 16);
static_assert(offsetof(GlassForegroundUniforms, aberration_dir) == 40);
static_assert(offsetof(GlassForegroundUniforms, edge_start) == 48);
static_assert(offsetof(GlassForegroundUniforms, refraction_dir) == 64);

} // namespace Glassier::Material::Filter
