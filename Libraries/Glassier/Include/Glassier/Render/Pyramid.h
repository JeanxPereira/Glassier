#pragma once

// The blur pyramid of a backdrop (create_variable_blur_mip_surface): the request prepare_blur_mipmap makes, the
// surface's shape and its passes on a Render::Frame. The tree's capture_backdrop draws it.

#include <Glassier/Material/BlurPyramid.h>
#include <Glassier/Material/GlassDrawContext.h>

#include <cstdint>

namespace Glassier::Render {

class Frame;
struct Surface;

// VarBlurEdgeMode, the two its callers pass: past the source the pyramid is transparent (variable_blur_surface), or mirrors it
// (prepare_blur_mipmap).
enum class PyramidEdge : std::uint8_t { Transparent = 0, Mirror = 2 };

inline constexpr std::uint8_t kTextureFunctionPyramidCopy = 1;
inline constexpr std::uint8_t kTextureFunctionVariableBlurDownsample = 39;
inline constexpr std::uint8_t kTextureFunctionVariableBlurClampDownsample = 40;

// create_variable_blur_mip_surface's arguments as prepare_blur_mipmap passes them.
struct PyramidRequest {
    Material::Filter::Bounds bounds;   // a3
    double rect[4] = {};               // a9..a12
    std::uint32_t firstLevel = 0;      // a5
    std::uint32_t levelCount = 0;      // a6
    float sourceScale = 1.0f;          // buffer +0x1C
};
PyramidRequest PyramidRequestOf(const Material::VariableBlurParameters& parameters, float sourceScale);

// The pyramid surface's bounds and level count for a request (one level fewer and half the bounds when the first level
// is skipped); levels 0 is a request of none.
struct PyramidShape {
    Material::Filter::Bounds bounds;
    unsigned levels = 0;
    bool baseSkipped = false;
};
PyramidShape PyramidShapeOf(const PyramidRequest& request);

// The pyramid surface's marks as create_variable_blur_mip_surface leaves them before its passes: long-lived, the skip
// mark, and the source scale prepare_blur_mipmap reads after the call.
void MarkPyramidSurface(Surface* pyramid, const PyramidRequest& request);

// The passes into `pyramid` (made with PyramidShapeOf's bounds and levels) from `source`: the first level copied or
// clamp-downsampled, each next level downsampled from the one before; the surface's marks set as the function leaves
// them. Runs inside the frame's current pass state, which it restores.
void DrawPyramidPasses(Frame& c, Surface* source, Surface* pyramid, const PyramidRequest& request, PyramidEdge edge = PyramidEdge::Mirror);

} // namespace Glassier::Render
