#include <Glassier/Material/RoundedCorners.h>

#include <algorithm>
#include <stdexcept>

namespace Glassier::Material::SdfEffect {

//@re D SwiftUICore $sSo7CALayerC7SwiftUIE17setRoundedCorners4fromyAC05FixedE4RectV_tF
LayerCorners SetRoundedCorners(const FixedRoundedRect& rect) {
    LayerCorners corners;
    // Kind 1 (a corner size, not one radius): clampedCornerSize into RectangleCornerInsets, then setCornerRadii; kind 2
    // (four radii): clampedCornerRadii, then setCornerRadii.
    if (rect.kind == 1) throw std::logic_error("SetRoundedCorners: FixedRoundedRect kind 1 (clampedCornerSize) is not read");
    if (rect.kind == 2) throw std::logic_error("SetRoundedCorners: FixedRoundedRect kind 2 (clampedCornerRadii) is not read");
    if (rect.kind == 0) {
        // min(CGRectGetWidth, CGRectGetHeight) * 0.5, then the smaller of that and the corner width (+32).
        const double half = std::min(rect.width, rect.height) * 0.5;
        corners.cornerRadius = half >= rect.cornerWidth ? rect.cornerWidth : half;
    }
    // Any other kind: CACornerRadiiZero, or setCornerRadius: 0.
    // kCACornerCurveContinuous when the style byte (+49) is 1, else kCACornerCurveCircular.
    corners.curve = rect.style == 1 ? CornerCurve::Continuous : CornerCurve::Circular;
    return corners;
}

//@re D QuartzCore -[CALayer _copyRenderLayer:layerFlags:commitFlags:]
RenderLayerCorners CopyRenderLayerCorners(const LayerCorners& corners) {
    RenderLayerCorners render;
    // cornerRadius 0 is skipped (the extension keeps 0); otherwise narrowed to a float, a negative one 0 (0x18dd1cbf0..c20).
    if (corners.cornerRadius != 0.0) {
        const float radius = static_cast<float>(corners.cornerRadius);
        render.cornerRadius = radius >= 0.0f ? radius : 0.0f;
    }
    // UBFX W8, W8, #1, #2 of the layer's flags, BFI into the render layer's +0x28 word at bit 32 (0x18dd1ccb0..0x18dd1ccc0).
    render.cornerCurve = static_cast<std::uint32_t>(corners.curve) & 3u;
    return render;
}

} // namespace Glassier::Material::SdfEffect
