// The members of `GlassBackgroundUniforms` as the `lph` kernels of default.metallib take it (240 bytes; the
// `air.struct_type_info` of glass_background_all_lph): the first 160 bytes are floats and nine `half4` colour matrices, the
// last 80 are halves (`encode_uniform_function_args` converts the context's floats to halves there). Apple's field names at
// Apple's offsets, with the types the metallib gives them (float16_t is `half`), as the body of a std430 buffer block. The
// includer opens the block and defines GLASS_BASE, the byte offset of the struct inside it: 0 for glass_background_*_lph, 48
// for glass_background_sdf_*_lph (`GlassBackgroundUniformsSdf` puts `SdfFragmentUniforms` first). No include guard: it
// belongs inside exactly one block. TestKernelParity judges these offsets against Apple's kernel.

layout(offset = GLASS_BASE + 0) vec4 displacement_mat;
layout(offset = GLASS_BASE + 16) float inner_refraction_amount;
layout(offset = GLASS_BASE + 20) float inner_refraction_inv_height;
layout(offset = GLASS_BASE + 24) float outer_refraction_amount;
layout(offset = GLASS_BASE + 28) float outer_refraction_inv_height;
layout(offset = GLASS_BASE + 32) float refraction_threshold0;
layout(offset = GLASS_BASE + 36) float refraction_threshold1;
layout(offset = GLASS_BASE + 40) float blur_radius;
layout(offset = GLASS_BASE + 44) float edge_bleed_blur_radius;
layout(offset = GLASS_BASE + 48) float edge_bleed_amount;
layout(offset = GLASS_BASE + 52) float edge_bleed_inv_height;
layout(offset = GLASS_BASE + 56) float shadow_amount;
layout(offset = GLASS_BASE + 60) float shadow_inv_height;
layout(offset = GLASS_BASE + 64) vec2 shadow_offset;
layout(offset = GLASS_BASE + 72) float shadow_blur_radius;
layout(offset = GLASS_BASE + 76) float shadow_inv_radius;
layout(offset = GLASS_BASE + 80) f16vec4 face_cm0;
layout(offset = GLASS_BASE + 88) f16vec4 face_cm1;
layout(offset = GLASS_BASE + 96) f16vec4 face_cm2;
layout(offset = GLASS_BASE + 104) f16vec4 bleed_cm0;
layout(offset = GLASS_BASE + 112) f16vec4 bleed_cm1;
layout(offset = GLASS_BASE + 120) f16vec4 bleed_cm2;
layout(offset = GLASS_BASE + 128) f16vec4 shadow_cm0;
layout(offset = GLASS_BASE + 136) f16vec4 shadow_cm1;
layout(offset = GLASS_BASE + 144) f16vec4 shadow_cm2;
layout(offset = GLASS_BASE + 152) float shadow_contribution;
layout(offset = GLASS_BASE + 156) float shadow_face_opacity;
layout(offset = GLASS_BASE + 160) float16_t blur_alpha0;
layout(offset = GLASS_BASE + 162) float16_t blur_alpha1;
layout(offset = GLASS_BASE + 164) float16_t blur_alpha2;
layout(offset = GLASS_BASE + 166) float16_t blur_alpha3;
layout(offset = GLASS_BASE + 168) float16_t blur_dist0;
layout(offset = GLASS_BASE + 170) float16_t blur_dist1;
layout(offset = GLASS_BASE + 172) float16_t blur_dist2;
layout(offset = GLASS_BASE + 174) float16_t blur_dist3;
layout(offset = GLASS_BASE + 176) float16_t edge_bleed_dist0;
layout(offset = GLASS_BASE + 178) float16_t edge_bleed_dist1;
layout(offset = GLASS_BASE + 180) float16_t edge_bleed_opacity;
layout(offset = GLASS_BASE + 182) float16_t face_opacity;
layout(offset = GLASS_BASE + 184) f16vec2 bleed_darken;
layout(offset = GLASS_BASE + 188) float16_t shadow_dist_offset;
layout(offset = GLASS_BASE + 190) float16_t shadow_opacity;
layout(offset = GLASS_BASE + 192) float16_t refraction_opacity;
layout(offset = GLASS_BASE + 194) float16_t holding_tone_opacity;
layout(offset = GLASS_BASE + 196) float16_t sdr_shadow_dist0;
layout(offset = GLASS_BASE + 198) float16_t sdr_shadow_inv;
layout(offset = GLASS_BASE + 200) f16vec2 ring_shadow_offset;
layout(offset = GLASS_BASE + 204) float16_t ring_shadow_stroke_width;
layout(offset = GLASS_BASE + 206) float16_t ring_shadow_radius;
layout(offset = GLASS_BASE + 208) float16_t ring_shadow_opacity;
layout(offset = GLASS_BASE + 210) float16_t ring_shadow_mask;
layout(offset = GLASS_BASE + 212) f16vec2 key_fill_highlight_dir;
layout(offset = GLASS_BASE + 216) float16_t key_fill_highlight_height;
layout(offset = GLASS_BASE + 218) float16_t key_fill_highlight_spread;
layout(offset = GLASS_BASE + 220) float16_t key_fill_highlight_amount;
layout(offset = GLASS_BASE + 222) float16_t key_fill_highlight_effect_offset;
layout(offset = GLASS_BASE + 224) float16_t key_fill_highlight_color_bias;
layout(offset = GLASS_BASE + 226) float16_t blur_fill_blur_radius;
layout(offset = GLASS_BASE + 228) float16_t blur_fill_lighten_opacity;
layout(offset = GLASS_BASE + 230) float16_t blur_fill_darken_opacity;
layout(offset = GLASS_BASE + 232) float16_t blur_fill_normal_opacity;
layout(offset = GLASS_BASE + 234) float16_t aberration_amount;
layout(offset = GLASS_BASE + 236) f16vec2 aberration_dir;
