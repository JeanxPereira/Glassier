#include <Glassier/Render/Frame.h>
#include <Glassier/Render/Pyramid.h>

#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>

namespace Glassier::Render {

namespace F = Glassier::Material::Filter;

// prepare_blur_mipmap's call: the parameters' bounds, rectangle and levels, the buffer's scale.
//@re D QuartzCore __ZN2CA3OGL12_GLOBAL__N_119prepare_blur_mipmapERNS0_8RendererEPNS_6Render13BackdropGroupEPKNS4_13BackdropLayerEPNS0_14BackdropBufferE
PyramidRequest PyramidRequestOf(const Material::VariableBlurParameters& parameters, float sourceScale) {
    PyramidRequest request;
    request.bounds = {parameters.bounds.x, parameters.bounds.y, parameters.bounds.w, parameters.bounds.h};
    for (int i = 0; i < 4; ++i) request.rect[i] = parameters.rect[i];
    request.firstLevel = parameters.firstLevel;
    request.levelCount = parameters.levelCount;
    request.sourceScale = sourceScale;
    return request;
}

// The surface create_variable_blur_mip_surface makes: a3 with its height through a13 (0), all levels from the first;
// a skipped first level halves the bounds and drops one level.
//@re D QuartzCore __ZN2CA3OGL7Context32create_variable_blur_mip_surfaceEPNS0_7SurfaceENS_6BoundsENS_4RectEjjfbNS0_15VarBlurEdgeModeEbbbb
PyramidShape PyramidShapeOf(const PyramidRequest& request) {
    constexpr float a13 = 0.0f;
    PyramidShape shape;
    if (request.levelCount == 0) return shape;
    shape.levels = request.levelCount;
    shape.bounds = request.bounds;
    shape.bounds.h = static_cast<std::int32_t>(static_cast<float>(a13 + static_cast<float>(request.bounds.h)));
    shape.baseSkipped = request.firstLevel != 0;
    if (shape.baseSkipped) {
        shape.levels = request.levelCount - 1;
        shape.bounds = F::Bounds {shape.bounds.x / 2, shape.bounds.y / 2, shape.bounds.w / 2, shape.bounds.h / 2};
    }
    return shape;
}

// +156 |= 0x20 (40 collects in the recycle list); +0x9C bit 0x80 for a skipped first level; the halved source scale.
//@re D QuartzCore __ZN2CA3OGL7Context32create_variable_blur_mip_surfaceEPNS0_7SurfaceENS_6BoundsENS_4RectEjjfbNS0_15VarBlurEdgeModeEbbbb
void MarkPyramidSurface(Surface* pyramid, const PyramidRequest& request) {
    pyramid->marks |= kLongLived;
    pyramid->baseSkipped = request.firstLevel != 0;
    pyramid->sampleScale = Material::PrepareBlurMipmapSourceScale(request.sourceScale, pyramid->baseSkipped);
}

// create_variable_blur_mip_surface's passes (a8 2: the first quad over the pyramid's own extent; 0: over the source's).
//@re D QuartzCore __ZN2CA3OGL7Context32create_variable_blur_mip_surfaceEPNS0_7SurfaceENS_6BoundsENS_4RectEjjfbNS0_15VarBlurEdgeModeEbbbb
void DrawPyramidPasses(Frame& c, Surface* a2, Surface* v28, const PyramidRequest& request, PyramidEdge edge) {
    constexpr double kDoubleMax = std::numeric_limits<double>::max();
    const int a8 = static_cast<int>(edge);
    // Apple clears every level; a mirrored one is covered whole.
    const bool clear = edge == PyramidEdge::Transparent;
    const F::Bounds a3 = request.bounds;
    const PyramidShape shape = PyramidShapeOf(request);
    if (shape.baseSkipped && a8 != 2) throw std::logic_error("create_variable_blur_mip_surface: edge_mode == kVarBlurEdgeMirror");
    const unsigned v18 = shape.levels;
    const F::Bounds v104 = shape.bounds;
    const bool v23 = !shape.baseSkipped;
    double v97 = request.rect[0];
    double v98 = request.rect[1];
    if (!v23) {
        if (request.rect[2] < kDoubleMax) v97 = request.rect[0] * 0.5;
        if (request.rect[3] < kDoubleMax) v98 = request.rect[1] * 0.5;
    }
    double v99x, v99y, v34, v33;
    if (std::max(a2->extent_w, a2->extent_h) <= 1073741822) {
        v99x = static_cast<double>(a2->origin_x);
        v99y = static_cast<double>(a2->origin_y);
        v34 = static_cast<double>(a2->extent_w);
        v33 = static_cast<double>(a2->extent_h);
    } else {
        v99x = v99y = -kDoubleMax;
        v33 = v34 = kDoubleMax;
    }

    const Render::Frame::Guard guard(c);
    const F::DrawState saved = c.draw_state;
    F::Transform identity;
    identity.m[0] = identity.m[5] = identity.m[10] = identity.m[15] = 1.0;
    // The state create_variable_blur_mip_surface pushes: blend 1, the parent's 0x500 bits kept, 0x401 with no current state.
    F::Gstate v105;
    v105.transform = &identity;
    v105.flags = c.gstate != nullptr ? ((c.gstate->flags & 0x500u) | 1u) : 0x401u;
    v105.parent = c.set_gstate(&v105);

    c.PushSurface(v28, clear, 0, 0);
    c.bind_surface(a2, 0, 1, 1, 0.0f);
    const float v41x = c.draw_state.state_60[0];
    const float v41y = c.draw_state.state_60[1];
    const double v49x = (static_cast<double>(a2->extent_w) + -0.5) * static_cast<double>(v41x);
    const double v49y = (static_cast<double>(a2->extent_h) + -0.5) * static_cast<double>(v41y);
    c.ArrayStartChecked();
    const float v51x = v41x * 0.5f, v51y = v41y * 0.5f;
    const float v52x = static_cast<float>(v49x), v52y = static_cast<float>(v49y);
    double v57, v59, v60, v67;
    if (v23) {
        c.draw_state.fragment_shader = kTextureFunctionPyramidCopy;
        c.draw_state.state_13 = 5;
        c.CoordFunctionArguments()[0] = v51x;
        c.CoordFunctionArguments()[1] = v51y;
        c.CoordFunctionArguments()[2] = v52x;
        c.CoordFunctionArguments()[3] = v52y;
        if (a8 == 0) {
            c.array_rect(static_cast<float>(v99x), static_cast<float>(v99y), static_cast<float>(v34 + v99x),
                         static_cast<float>(v33 + v99y));
            v57 = 0.0, v59 = 0.0, v60 = v34, v67 = v33;
        } else {
            const std::int32_t v54 = v28->width;
            const std::int32_t v55 = v28->height;
            c.array_rect(static_cast<float>(v104.x), static_cast<float>(v104.y), static_cast<float>(v104.x + v54),
                         static_cast<float>(v104.y + v55));
            const double v56 = static_cast<double>(v104.x) - v99x;
            v57 = static_cast<float>(v56);
            const double v58 = static_cast<double>(v104.y) - v99y;
            v59 = static_cast<float>(v58);
            v60 = v56 + static_cast<double>(v54);
            v67 = v58 + static_cast<double>(v55);
        }
    } else {
        const std::int32_t v63 = v28->width;
        const std::int32_t v62 = v28->height;
        c.draw_state.fragment_shader = kTextureFunctionVariableBlurClampDownsample;
        c.draw_state.state_13 = 0;
        c.FunctionArguments()[0][0] = 0.0f;
        c.FunctionArguments()[0][1] = 1.0f / static_cast<float>(a2->width);
        c.FunctionArguments()[0][2] = 1.0f / static_cast<float>(a2->height);
        c.FunctionArguments()[0][3] = 0.0f;
        c.FunctionArguments()[1][0] = v51x;
        c.FunctionArguments()[1][1] = v51y;
        c.FunctionArguments()[1][2] = v52x;
        c.FunctionArguments()[1][3] = v52y;
        c.array_rect(static_cast<float>(v104.x), static_cast<float>(v104.y), static_cast<float>(v104.x + v63),
                     static_cast<float>(v104.y + v62));
        const double v66 = static_cast<double>(a3.x) - v99x;
        v57 = static_cast<float>(v66);
        const double v58 = static_cast<double>(a3.y) - v99y;
        v59 = static_cast<float>(v58);
        v60 = v66 + static_cast<double>(2 * v63);
        v67 = v58 + static_cast<double>(2 * v62);
    }
    // The quad's first texture coordinates, corner by corner.
    F::Vertex* v = c.array.vertices + c.array.vertex_count - 4;
    v[0].s0 = static_cast<float>(v57), v[0].t0 = static_cast<float>(v59);
    v[1].s0 = static_cast<float>(v60), v[1].t0 = static_cast<float>(v59);
    v[2].s0 = static_cast<float>(v60), v[2].t0 = static_cast<float>(v67);
    v[3].s0 = static_cast<float>(v57), v[3].t0 = static_cast<float>(v67);
    c.array_flush();
    c.unbind_surface(a2, 0);
    c.PopSurface();

    c.draw_state.state_13 = 0;
    c.draw_state.fragment_shader = kTextureFunctionVariableBlurDownsample;
    c.bind_surface(v28, 0, 1, 1, 0.0f);
    if (v18 >= 2) {
        float v78x = static_cast<float>(v28->width);
        float v78y = static_cast<float>(v28->height);
        for (unsigned v81 = 1; v81 != v18; ++v81) {
            const float v100x = v78x, v100y = v78y;
            const float v83x = 1.0f / v100x, v83y = 1.0f / v100y;
            const std::int32_t v85 = v28->width;
            const std::int32_t v84 = v28->height;
            c.PushSurface(v28, clear, 0, v81);
            c.FunctionArguments()[0][0] = static_cast<float>(v81 - 1);
            c.FunctionArguments()[0][1] = v83x;
            c.FunctionArguments()[0][2] = v83y;
            c.FunctionArguments()[0][3] = 0.0f;
            c.FunctionArguments()[1][0] = 0.0f;   // xmmword_18E118260: (0, 0, 1, 1)
            c.FunctionArguments()[1][1] = 0.0f;
            c.FunctionArguments()[1][2] = 1.0f;
            c.FunctionArguments()[1][3] = 1.0f;
            c.ArrayStartChecked();
            const float v86x = v100x * 0.5f, v86y = v100y * 0.5f;
            const float v101x = std::fmax(std::floor(v86x), 1.0f);
            const float v101y = std::fmax(std::floor(v86y), 1.0f);
            const float v87 = static_cast<float>(v97 + static_cast<double>((static_cast<float>(v85) * v86x) / v101x));
            const float v88 = static_cast<float>(v98 + static_cast<double>((static_cast<float>(v84) * v86y) / v101y));
            c.array_rect(static_cast<float>(v97), static_cast<float>(v98), v87, v88);
            F::Vertex* q = c.array.vertices + c.array.vertex_count - 4;
            const float s1 = static_cast<float>(v28->width), t1 = static_cast<float>(v28->height);
            q[0].s0 = 0.0f, q[0].t0 = 0.0f;
            q[1].s0 = s1, q[1].t0 = 0.0f;
            q[2].s0 = s1, q[2].t0 = t1;
            q[3].s0 = 0.0f, q[3].t0 = t1;
            c.array_flush();
            c.PopSurface();
            v78x = v101x;
            v78y = v101y;
        }
    }
    c.unbind_surface(v28, 0);
    // At the end: +0x9C |= 2, byte +0x68 = filled - 1 (the max mip level).
    v28->marks |= 0x2u;
    v28->highestLevelFilled = static_cast<std::uint8_t>(v18 - 1);
    c.set_gstate(c.gstate->parent);
    c.draw_state = saved;
}

} // namespace Glassier::Render
