// The members of `GlassForegroundUniforms` (80 bytes) with Apple's
// field names at Apple's offsets, as the body of a std430 buffer block. The `lph` kernels take the
// same struct as the `lpf` ones, all floats (the `air.struct_type_info` of glass_foreground_lph is
// this list). The includer opens the block and defines GLASS_BASE, the
// byte offset of the struct inside it: 0 for glass_foreground_lph, 48 for glass_foreground_sdf_lph
// (`GlassForegroundSdfUniforms` puts `SdfFragmentUniforms` first). No include guard: it belongs
// inside exactly one block.

layout(offset = GLASS_BASE + 0)  vec4  displacement_mat;
layout(offset = GLASS_BASE + 16) float refraction_amount;
layout(offset = GLASS_BASE + 20) float inv_refraction_height;
layout(offset = GLASS_BASE + 24) float refraction_offset;
layout(offset = GLASS_BASE + 28) float aberration_amount;
layout(offset = GLASS_BASE + 32) float inv_aberration_height;
layout(offset = GLASS_BASE + 36) float aberration_offset;
layout(offset = GLASS_BASE + 40) vec2  aberration_dir;
layout(offset = GLASS_BASE + 48) float edge_start;
layout(offset = GLASS_BASE + 52) float edge_end;
layout(offset = GLASS_BASE + 56) float edge_opacity_start;
layout(offset = GLASS_BASE + 60) float edge_opacity_end;
layout(offset = GLASS_BASE + 64) vec2  refraction_dir;
