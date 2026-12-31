#include "Material/WindowRim.h"

#include <Glassier/Window/Metrics.h>

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace Glassier::Material {

namespace {

//@own: clamp helper, no Apple counterpart
double Saturate(double v) {
    return std::clamp(v, 0.0, 1.0);
}

enum class Primitive { None, CornerPatch, Strip };

struct RimGeometry {
    double x0, y0, x1, y1; // body edges in points
    double R;              // corner radius times the continuous factor, in points
    double w;              // rim width in points
};

//@own: the texture coordinate of one axis from the plan's p rule; the six-column grid is linear on each side
double AxisCoordinate(double v, double lo, double hi, double R) {
    if (v <= lo + R) {
        return (v - lo) / R - 1.0;
    }
    if (v >= hi - R) {
        return (v - (hi - R)) / R;
    }
    return 0.0;
}

//@own: which of the two draws covers a pixel centre (corner patches first, strips second)
Primitive Classify(const RimGeometry& g, double x, double y) {
    const bool leftPatch = x >= g.x0 - g.w && x < g.x0 + g.R;
    const bool rightPatch = x > g.x1 - g.R && x <= g.x1 + g.w;
    const bool topPatch = y >= g.y0 - g.w && y < g.y0 + g.R;
    const bool bottomPatch = y > g.y1 - g.R && y <= g.y1 + g.w;
    if ((leftPatch || rightPatch) && (topPatch || bottomPatch)) {
        return Primitive::CornerPatch;
    }
    const bool midX = x >= g.x0 + g.R && x <= g.x1 - g.R;
    const bool midY = y >= g.y0 + g.R && y <= g.y1 - g.R;
    if (midX && ((y >= g.y0 - g.w && y < g.y0) || (y > g.y1 && y <= g.y1 + g.w))) {
        return Primitive::Strip;
    }
    if (midY && ((x >= g.x0 - g.w && x < g.x0) || (x > g.x1 && x <= g.x1 + g.w))) {
        return Primitive::Strip;
    }
    return Primitive::None;
}

//@own: the image stage of one draw, the supercircle field on a corner patch and rect_field_image on a strip
double StageField(const RimGeometry& g, Primitive primitive, double x, double y) {
    const Point p{AxisCoordinate(x, g.x0, g.x1, g.R), AxisCoordinate(y, g.y0, g.y1, g.R)};
    if (primitive == Primitive::CornerPatch) {
        return SupercircleField(p);
    }
    return std::max(std::abs(p.x), std::abs(p.y)) - 1.0;
}

// Blend 3, premultiplied source-over: alloc_layer stores 3 in the layer's blend bytes, prepare_layer copies it into the node's
// Gstate, and the rim and border are drawn under that Gstate (Notes: SkyLight\WindowShadowRendering.md).
//@re D QuartzCore CA::OGL::Renderer::alloc_layer
void BlendPremultipliedSourceOver(float* destination, const double (&source)[4]) {
    const double inverse = 1.0 - source[3];
    for (int c = 0; c < 4; ++c) {
        destination[c] = static_cast<float>(source[c] + inverse * destination[c]);
    }
}

} // namespace

//@re D QuartzCore UberShader::supercircle_field_image
double SupercircleField(Point p) {
    const double a = std::abs(p.x);
    const double b = std::abs(p.y);
    const double r = std::sqrt(a * a + b * b);
    const double larger = std::max(a, b);
    const double t = larger == 0.0 ? 0.0 : Saturate(std::min(a, b) / larger);
    const double q = t * t * (0.268531 + t * (1.26803 + t * (-3.64122 + t * (3.15601 - 0.926054 * t))));
    const double A = (r + 1.0) - 1.0 / (1.0 - q);
    return A - 1.0;
}

//@re D QuartzCore UberShader::sdf_rim
double RimCoverage(double d, double W, double fw, bool soft) {
    fw = std::max(fw, 1.0e-4);
    double cov = Saturate((W - d) / fw + 0.5) * Saturate(d / fw + 0.5);
    if (soft) {
        const double s = Saturate((d - fw / 4.0) / W);
        const double x = 4.0 * Saturate(s / 2.0 + 0.5) - 2.0;
        const double x2 = x * x;
        cov = cov * 2.0 *
              (0.5 + x * (-0.560546 +
                          x2 * (0.168213 + x2 * (-0.0344543 + x2 * 0.00295448))));
    }
    return cov;
}

//@re D QuartzCore CA::OGL::emit_rim_rounded_rect
void PaintRim(Image& target, Rect bodyPx, const ShadowLayerProperties& properties, double scale) {
    RimGeometry g{};
    g.R = properties.cornerRadius * Window::ContinuousCornerFactor;
    g.w = properties.rimWidth;
    g.x0 = bodyPx.x / scale;
    g.y0 = bodyPx.y / scale;
    g.x1 = (bodyPx.x + bodyPx.width) / scale;
    g.y1 = (bodyPx.y + bodyPx.height) / scale;
    if (std::min(g.x1 - g.x0, g.y1 - g.y0) / g.R < 2.0) {
        throw std::runtime_error(
            "NOT VERIFIED: window rim for a body with min(width, height) / R below 2, "
            "the field's second branch (s above 0) is unread");
    }

    // Colour handed to the draw: rimColor with every component, alpha included, scaled by rimOpacity.
    const double channel = (properties.rimWhite ? 1.0 : 0.0) * properties.rimOpacity;
    const double V[4] = {channel, channel, channel, properties.rimOpacity};
    const double W = g.w / g.R;

    const int xBegin = std::max(0, static_cast<int>(std::floor((g.x0 - g.w) * scale)) - 1);
    const int xEnd = std::min(target.width, static_cast<int>(std::ceil((g.x1 + g.w) * scale)) + 1);
    const int yBegin = std::max(0, static_cast<int>(std::floor((g.y0 - g.w) * scale)) - 1);
    const int yEnd = std::min(target.height, static_cast<int>(std::ceil((g.y1 + g.w) * scale)) + 1);
    const double pixel = 1.0 / scale;

    for (int py = yBegin; py < yEnd; ++py) {
        for (int px = xBegin; px < xEnd; ++px) {
            const double x = (px + 0.5) * pixel;
            const double y = (py + 0.5) * pixel;
            const Primitive primitive = Classify(g, x, y);
            if (primitive == Primitive::None) {
                continue;
            }
            const double d = StageField(g, primitive, x, y);
            //@own: fwidth as the central differences with the neighbouring pixels, O17
            const double fw = [&] {
                const double dx = StageField(g, primitive, x + pixel, y) - StageField(g, primitive, x - pixel, y);
                const double dy = StageField(g, primitive, x, y + pixel) - StageField(g, primitive, x, y - pixel);
                return (std::abs(dx) + std::abs(dy)) / 2.0;
            }();
            const double cov = RimCoverage(d, W, fw, properties.softRim);
            const double S[4] = {cov * V[0], cov * V[1], cov * V[2], cov * V[3]};
            BlendPremultipliedSourceOver(target.Pixel(px, py), S);
        }
    }
}

} // namespace Glassier::Material
