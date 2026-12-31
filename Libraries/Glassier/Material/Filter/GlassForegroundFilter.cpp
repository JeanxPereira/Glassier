#include "Material/Filter/GlassFilters.h"
#include "Material/Filter/SdfBounds.h"

#include <cmath>
#include <cstddef>
#include <cstdint>

// The foreground filter's render as 26A434 has it: same arithmetic, same order, same float and double types.

namespace Glassier::Material::Filter {

namespace {

//@own: a filter with no key array answers every default (find_named_object_ on no entries)
const KeyValueArray& keys_of(const Filter& filter) {
    static const KeyValueArray none;
    return filter.values != nullptr ? *filter.values : none;
}

//@re D QuartzCore CA::OGL::GlassForegroundFilter::render
float f(double d) {
    return static_cast<float>(d);
}

// An edge opacity: below 0 it is 0, above 1 it is 1 (both compared as doubles), otherwise the value as a float.
//@re D QuartzCore CA::OGL::GlassForegroundFilter::render
float edge_opacity(double x) {
    const bool below = x < 0.0;
    const bool above = x > 1.0;
    if (below || above) {
        return (below && !above) ? 0.0f : 1.0f;
    }
    return f(x);
}

} // namespace

//@re D QuartzCore CA::OGL::GlassForegroundFilter::render
void GlassForegroundFilter::render(const Filter* a2, const Layer* a3, GlassDrawContext& a4, float a5, Surface** a6,
                                   float* a7, const Layer* a8, const ColorMatrix* a9) const {
    (void)a3;
    (void)a9;
    Surface* v10 = a6[0];
    if (v10 == nullptr) {
        return;
    }
    Surface* v11 = a6[1];
    if (a8 == nullptr && v11 == nullptr) {
        return;
    }
    const Layer* v14 = (a8 != nullptr) ? a8->sdf_layer : nullptr;
    if (v11 == nullptr && v14 == nullptr) {
        return;
    }

    const KeyValueArray& v15 = keys_of(*a2);
    const float v9 = a7[0];
    const float v75 = a7[1];

    const Transform& transform = *a4.gstate->transform;
    const float size_w = static_cast<float>(v10->width);
    const float size_h = static_cast<float>(v10->height);

    // The transform's 2x2 as (m0, m4, m1, m5): scaled by the scale and divided by the surface size, plus a zero term
    // that carries a NaN or infinity through.
    const float v17[4] = {f(transform.m[0]), f(transform.m[4]), f(transform.m[1]), f(transform.m[5])};
    const float zeroed[4] = {v17[0] * 0.0f, v17[1] * 0.0f, v17[2] * 0.0f, v17[3] * 0.0f};
    const float v82[4] = {zeroed[2], zeroed[3], zeroed[0], zeroed[1]};
    const float divisor[4] = {size_w, size_w, size_h, size_h};
    float v80[4];
    for (int i = 0; i < 4; ++i) {
        v80[i] = (v17[i] * v9) / divisor[i];
    }

    const double refraction_amount = v15.get_float_key("inputRefractionAmount", -150.0);
    const double inverse_refraction_height = 1.0 / v15.get_float_key("inputRefractionHeight", 100.0);
    const double refraction_offset = v15.get_float_key("inputRefractionOffset", -10.0);
    const double aberration_amount = v15.get_float_key("inputAberrationAmount", -15.0);
    const double inverse_aberration_height = 1.0 / v15.get_float_key("inputAberrationHeight", 20.0);
    const double aberration_offset = v15.get_float_key("inputAberrationOffset", 0.0);
    const float aberration_angle = f(v15.get_float_key("inputAberrationAngle", 0.0));
    const float aberration_sin = std::sin(aberration_angle);
    const float aberration_cos = std::cos(aberration_angle);
    const double edge_start = v15.get_float_key("inputEdgeStart", -4.5);
    const double edge_end = v15.get_float_key("inputEdgeEnd", -3.0);
    const double edge_opacity_start = v15.get_float_key("inputEdgeOpacityStart", 0.0);
    const double edge_opacity_end = v15.get_float_key("inputEdgeOpacityEnd", 1.0);
    const float refraction_angle = f(v15.get_float_key("inputRefractionAngle", 0.0));
    const float refraction_sin = std::sin(refraction_angle);
    const float refraction_cos = std::cos(refraction_angle);

    if (a4.render_target == v10) {
        a4.draw_state.vertex_shader = kVertexShaderSourceQuad;
    } else {
        a4.bind_surface(v10, 0, 0, 0, 0.0f);
    }

    GlassForegroundUniforms u;
    u.displacement_mat = {v80[0] + v82[0], v80[1] + v82[1], v80[2] + v82[2], v80[3] + v82[3]};
    u.refraction_amount = f(refraction_amount);
    u.inv_refraction_height = f(inverse_refraction_height);
    u.refraction_offset = f(refraction_offset);
    u.aberration_amount = f(aberration_amount);
    u.inv_aberration_height = f(inverse_aberration_height);
    u.aberration_offset = f(aberration_offset);
    u.aberration_dir = {aberration_cos, aberration_sin};
    u.edge_start = f(edge_start);
    u.edge_end = f(edge_end);
    u.edge_opacity_start = edge_opacity(edge_opacity_start);
    u.edge_opacity_end = edge_opacity(edge_opacity_end);
    u.refraction_dir = {refraction_cos, refraction_sin};

    if (v14 != nullptr) {
        a4.draw_state.fragment_shader = kShaderGlassForegroundSdf;
        a4.glass_foreground_uniforms = u;
        emit_sdf_bounds(a4, v14, v10, false, 0.0f, v9, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f);
    } else {
        const float v50 = a5 / v9;
        a4.draw_state.fragment_shader = kShaderGlassForeground;
        a4.bind_surface(v11, 1, 1, 1, 0.0f);
        a4.glass_foreground_uniforms = u;

        const std::int32_t v51 = v10->origin_x;
        const std::int32_t v52 = v10->origin_y;
        const std::int32_t v53 = v10->extent_w;
        const std::int32_t v54 = v10->extent_h;
        const float v55 = static_cast<float>(v51);
        const float quad_x0 = v50 * v55;
        const float v56 = static_cast<float>(v52);
        const float quad_y0 = v50 * v56;
        const float right = static_cast<float>(v53 + v51);
        const float quad_x1 = v50 * right;
        const float bottom = static_cast<float>(v54 + v52);
        const float quad_y1 = v50 * bottom;
        const float v59 = v75 / v9;
        const float sample_x = static_cast<float>(v11->origin_x);
        const float sample_y = static_cast<float>(v11->origin_y);

        ClippedArray quads;
        quads.context = &a4;
        quads.clip = a4.gstate->clip;
        quads.flags = 0x100;   // WORD4(v95) = 256: the walk flushes the array as it ends
        a4.clipped_array_start(quads);
        const float v62 = static_cast<float>(v53);
        const float v63 = static_cast<float>(v54);
        const float v64 = std::fmaf(v59, v55, -sample_x);
        const float v65 = std::fmaf(v59, v56, -sample_y);
        const float v66 = std::fmaf(v59, right, -sample_x);
        const float v67 = std::fmaf(v59, bottom, -sample_y);
        Bounds rect;
        while (a4.clipped_array_next_rect(quads, rect)) {
            const std::size_t needed = (a4.array.indexed != 0) ? 6 : 4;
            if (a4.array.vertex_count + 4 > a4.array.vertex_capacity ||
                (a4.array.index_capacity != 0 && a4.array.index_count + needed > a4.array.index_capacity)) {
                a4.array.dirty = static_cast<std::uint16_t>(a4.array.dirty | ArrayState::kFlushed);
                a4.array_flush();
                a4.array.vertex_count = 0;
                a4.array.index_cursor = a4.array.index_storage;
                a4.array.index_count = 0;
                a4.array.index_capacity = ArrayState::kIndexCapacityAfterFlush;
            }
            a4.array_rect(quad_x0, quad_y0, quad_x1, quad_y1);
            Vertex* v = a4.array.vertices + a4.array.vertex_count - 4;
            v[0].s0 = 0.0f;
            v[0].t0 = 0.0f;
            v[1].s0 = v62;
            v[1].t0 = 0.0f;
            v[2].s0 = v62;
            v[2].t0 = v63;
            v[3].s0 = 0.0f;
            v[3].t0 = v63;
            v[0].s1 = v64;
            v[0].t1 = v65;
            v[1].s1 = v66;
            v[1].t1 = v65;
            v[2].s1 = v66;
            v[2].t1 = v67;
            v[3].s1 = v64;
            v[3].t1 = v67;
        }
        a4.unbind_surface(v11, 1);
    }

    if (a4.render_target != v10) {
        a4.unbind_surface(v10, 0);
    }
    a4.draw_state.fragment_shader = 0;
    a4.draw_state.state_13 = 0;
}

} // namespace Glassier::Material::Filter
