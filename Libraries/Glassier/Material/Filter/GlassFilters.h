#pragma once

// The CPU half of QuartzCore's two glass filters (`glassBackground`, `glassForeground`): render reads the filter's
// keys, fills the constants the kernel reads (GlassUniforms.h), picks the kernel and draws through GlassDrawContext.

#include <Glassier/Material/GlassDrawContext.h>
#include <Glassier/Material/KeyValueArray.h>

namespace Glassier::Material::Filter {

struct ColorMatrix;

// CA::Render::Filter: render reads the filter's key-value array (Filter+0x38). A filter with no array answers every
// key's default.
struct Filter {
    const KeyValueArray* values = nullptr;
};

// CA::OGL::gaussian_expansion_factor: the factor a Gaussian shadow's bounds grow by for an opacity.
double gaussian_expansion_factor(double a1);

class GlassBackgroundFilter {
public:
    // `a2` carries the keys, `a3` is the layer the filter is on, `a5` the scale of the target, `a6` the two surfaces
    // (the render target, then the source: the source may be absent when `a8` carries a field), `a7` the two
    // scales, `a8` the layer that carries the field. The colour matrix `a9` is not read.
    void render(const Filter* a2, const Layer* a3, GlassDrawContext& a4, float a5, Surface** a6, float* a7,
                const Layer* a8, const ColorMatrix* a9) const;
};

class GlassForegroundFilter {
public:
    // The parameters are GlassBackgroundFilter::render's; the layer `a3` and the colour matrix `a9` are not read.
    void render(const Filter* a2, const Layer* a3, GlassDrawContext& a4, float a5, Surface** a6, float* a7,
                const Layer* a8, const ColorMatrix* a9) const;
};

} // namespace Glassier::Material::Filter
