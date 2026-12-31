#pragma once

#include <cstdint>

// A SwiftUI rounded rectangle on the CALayer of an SDF element, and on to the render layer QuartzCore's field reads (26B131):
// SDFLayer.update(shape:) calls CALayer.setRoundedCorners(from:) (SwiftUICore 0x190899a24) on every CASDFElementLayer, and
// -[CALayer _copyRenderLayer:layerFlags:commitFlags:] commits the radius (ext +0x100) and the corner curve (+0x2C bits 0..1),
// which emit_sdf_bounds_internal reads: a continuous curve grows the corners' reach by 1.528665 and blends them by the inset
// (Material/Filter/SdfBounds.h). Notes: QuartzCore\SdfElementGroup26B131.md, "The rounded rectangle of a non-capsule element".
namespace Glassier::Material::SdfEffect {

// SwiftUI.FixedRoundedRect as setRoundedCorners(from:) reads it: the rect (+0), the corner size (+32, +40), the kind byte (+48)
// and the style byte (+49, RoundedCornerStyle: 1 continuous).
struct FixedRoundedRect {
    double x = 0.0, y = 0.0, width = 0.0, height = 0.0;
    double cornerWidth = 0.0, cornerHeight = 0.0;
    std::uint8_t kind = 0;
    std::uint8_t style = 0;
};

// CALayer.cornerCurve as the layer's flags hold it (-[CALayer cornerCurve] indexes off_1E081A740 by bits 1..2: entry 0 circular,
// entry 1 continuous).
enum class CornerCurve : std::uint8_t { Circular = 0, Continuous = 1 };

// What setRoundedCorners(from:) sets: one radius for every corner and the curve.
struct LayerCorners {
    double cornerRadius = 0.0;
    CornerCurve curve = CornerCurve::Circular;
};

// Kind 0: the radius min(min(w, h) * 0.5, cornerSize.width), set as cornerRadius, or as four equal cornerRadii when
// _CALayerUsesCornerRadii holds (unread; emit_sdf_bounds_internal reads four equal radii as the one radius). Kinds 1 and 2
// (clampedCornerSize and clampedCornerRadii into cornerRadii) are not read: std::logic_error. Any other kind has no radius. The
// curve is continuous for the style 1, circular otherwise.
LayerCorners SetRoundedCorners(const FixedRoundedRect& rect);

// The render layer's corners: the radius narrowed to a float (0 stays unset, a negative one is 0) and the curve's two bits at
// +0x2C.
struct RenderLayerCorners {
    float cornerRadius = 0.0f;
    std::uint32_t cornerCurve = 0;
};
RenderLayerCorners CopyRenderLayerCorners(const LayerCorners& corners);

} // namespace Glassier::Material::SdfEffect
