#include <Glassier/Icon/IconRendering.h>

#include <Glassier/Material/ContinuousCorner.h>
#include "Symbol/CentreFit.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>

namespace Glassier::Icon {

// The automatic gradient's defaults (ICRRenderingParameters, sub_1CFD87B98): saturation 0.2; brightening by luma band dim
// 0.04 (<= 0.25), midDim 0.08 (<= 0.5), midBright 0.15 (<= 0.75), bright -0.05 (above). L is Rec.709 luma of the encoded
// components; c' = c - saturation (L - c); c'' = c' + (1 - c') d, clamped; c'' is the first stop and the colour the second.
//@re D IconRendering sub_1CFD2C2A8
std::optional<AutomaticGradientStops> AutomaticGradient(Color color) {
    const double luma = 0.2126 * color.r + 0.7152 * color.g + 0.0722 * color.b;
    const double d = luma <= 0.25 ? 0.04 : luma <= 0.5 ? 0.08 : luma <= 0.75 ? 0.15 : -0.05;
    if (d <= 0.0) return std::nullopt;
    const auto lift = [&](float c) {
        const double saturated = c - 0.2 * (luma - c);
        return static_cast<float>(std::clamp(saturated + (1.0 - saturated) * d, 0.0, 1.0));
    };
    return AutomaticGradientStops {{lift(color.r), lift(color.g), lift(color.b), color.a}, color};
}

// The macOS icon specification's relative inset, 100 of 1024 per side snapped to whole points (sub_1CFD6BE14); the default
// shape's corner radius 264.32 of the 1024 canvas (DefaultIconShape, device class 7); the size class from the chiclet's side
// against 25, 60 and 256 (sub_1CFD6C4A8).
//@re D IconRendering sub_1CFD6C4A8
IconGeometry IconGeometryFor(double side) {
    const double inset = std::floor(side * (100.0 / 1024.0));
    const double chiclet = side - 2.0 * inset;
    const double scale = chiclet / 1024.0;
    const int sizeClass = chiclet < 25.0 ? 0 : chiclet < 60.0 ? 1 : chiclet < 256.0 ? 2 : 3;
    return {{inset, inset, chiclet, chiclet}, 264.32 * scale, scale, sizeClass};
}

// ChicletShadow's size-based values (ICRRenderingParameters.default, sub_1CFD87B98), stored from the largest class down: opacity
// {.25, .25, .25, .35}, radius {20, 25, 40, 50}, offset y {10, 15, 25, 25}, black.
//@re D IconRendering sub_1CFD87B98
ChicletShadow ChicletShadowAt(int sizeClass) {
    static constexpr std::array<double, 4> kOpacity{0.25, 0.25, 0.25, 0.35}, kRadius{20, 25, 40, 50}, kOffsetY{10, 15, 25, 25};
    const std::size_t at = static_cast<std::size_t>(3 - std::clamp(sizeClass, 0, 3));
    return {kOpacity[at], kRadius[at], 0.0, kOffsetY[at]};
}

// sub_1CFD8CD9C's stores for the default set (bright and dim identical in these entries): brightness, opacity, distance, minimum
// pixels, the curvature that is the mask's gain (sub_1CFD59270), spread, bias, angle.
//@re D IconRendering sub_1CFD8CD9C
std::span<const HighlightEntry> ChicletHighlights() {
    constexpr double kDegree = std::numbers::pi / 180.0;
    static const HighlightEntry kEntries[] = {
        {1.1, 0.2, 10, 0, 0.75, 120 * kDegree, 0.5, 0.0},
        {1.1, 0.5, 40, 0, 1.0, 90 * kDegree, 0.08, 0.0},
        {1.1, 0.2, 10, 0, 0.75, 120 * kDegree, 0.5, std::numbers::pi},
        {1.1, 0.25, 40, 0, 1.0, 90 * kDegree, 0.08, std::numbers::pi},
        {0.0, 0.2, 10, 0, 0.75, 60 * kDegree, 0.5, std::numbers::pi / 2},
        {0.0, 0.2, 10, 0, 0.75, 60 * kDegree, 0.5, -std::numbers::pi / 2},
        {1.0, 0.0, 10, 0, 0.75, std::numbers::pi, 1.0, 0.0},
    };
    return kEntries;
}

namespace {

//@own: a cubic flattened to line segments for the kernel's distances
void AppendCubic(Outline& out, Point a, Point b, Point c, Point d) {
    constexpr int kSteps = 16;
    for (int i = 1; i <= kSteps; ++i) {
        const double t = static_cast<double>(i) / kSteps, s = 1.0 - t;
        out.push_back({s * s * s * a.x + 3 * s * s * t * b.x + 3 * s * t * t * c.x + t * t * t * d.x,
                       s * s * s * a.y + 3 * s * s * t * b.y + 3 * s * t * t * c.y + t * t * t * d.y});
    }
}

//@own: an outline's segments, in pixels, appended to the uniforms
void AppendSegments(std::vector<float>& u, const Outline& outline, double scale) {
    for (std::size_t i = 0; i < outline.size(); ++i) {
        const Point a = outline[i], b = outline[(i + 1) % outline.size()];
        for (const double v : {a.x, a.y, b.x, b.y}) u.push_back(static_cast<float>(v * scale));
    }
}

} // namespace

//@own: a continuous rounded rect (setRoundedRect:cornerRadius:cornerStyle: 1) as one closed outline
Outline ContinuousOutline(const Rect& frame, double radius) {
    Outline out;
    Point at{};
    for (const Material::PathSegment& segment : Material::ContinuousRoundedRect(frame, radius)) {
        switch (segment.kind) {
        case Material::PathSegment::Kind::Move: out.push_back(at = segment.p[0]); break;
        case Material::PathSegment::Kind::Line: out.push_back(at = segment.p[0]); break;
        case Material::PathSegment::Kind::Cubic: AppendCubic(out, at, segment.p[0], segment.p[1], segment.p[2]); at = segment.p[2]; break;
        }
    }
    return out;
}

//@re D CoreUI sub_18F3038B8
double GlyphLayerTranslucency(double side) {
    return side >= 48.0 ? 0.3 : 0.1;
}

namespace {

//@own: a glyph path's subpaths flattened, each point mapped by `map`
template <typename Map>
std::vector<Outline> FlattenPath(const Symbol::GlyphPath& path, Map map) {
    std::vector<Outline> outlines;
    std::size_t at = 0;
    Point current{};
    for (const Symbol::ElementKind kind : path.kinds) {
        switch (kind) {
        case Symbol::ElementKind::Move:
            outlines.emplace_back();
            current = path.points[at++];
            outlines.back().push_back(map(current));
            break;
        case Symbol::ElementKind::Line:
            current = path.points[at++];
            if (!outlines.empty()) outlines.back().push_back(map(current));
            break;
        case Symbol::ElementKind::Quad: {
            const Point c = path.points[at], e = path.points[at + 1];
            at += 2;
            for (int i = 1; i <= 16; ++i) {
                const double t = i / 16.0, s = 1.0 - t;
                if (!outlines.empty())
                    outlines.back().push_back(map({s * s * current.x + 2 * s * t * c.x + t * t * e.x, s * s * current.y + 2 * s * t * c.y + t * t * e.y}));
            }
            current = e;
            break;
        }
        case Symbol::ElementKind::Cubic: {
            const Point b = path.points[at], c = path.points[at + 1], e = path.points[at + 2];
            at += 3;
            Outline cubic;
            AppendCubic(cubic, current, b, c, e);
            for (const Point& p : cubic)
                if (!outlines.empty()) outlines.back().push_back(map(p));
            current = e;
            break;
        }
        case Symbol::ElementKind::Close: break;
        }
    }
    return outlines;
}

} // namespace

// The metric centre (-[CUINamedVectorGlyph metricCenter] 0x18f237954): across, the centre of the alignment rect with its insets
// ((left + width + right) / 2 - left); up, half the cap height above the baseline; both times the requested point size ratio. The
// icon stack's options keep imageScaling 3 (nothing on IconFoundation's path sets it), so the automatic centring adjusts both axes
// and the size (sub_18F303178: sizeAdjustment 2): the glyph at the stack's height / 1.2 and continuous size 1.0 (the caller mixes it
// so), its metric centre on the rect's centre, fitted in the stack's rounded rect (defaultRoundedRectCornerRadius, width x 0.26)
// and scaled about that centre through its continuous size (sub_18F2F552C).
//@re D CoreUI sub_18F2F552C
std::vector<GlyphLayerOutlines> PlaceGraphicSymbol(const Symbol::MixedGlyph& glyph, double side, double pointSize) {
    const double r = pointSize / glyph.referencePointSize;
    const Point metric {r * ((glyph.insetLeft + glyph.canvasWidth + glyph.insetRight) / 2.0 - glyph.insetLeft),
                        r * (glyph.canvasHeight - (glyph.baseline + glyph.capline / 2.0))};
    const Point centre {side / 2.0, side / 2.0};
    const auto inStack = [&](Point p) { return Point {p.x * r + centre.x - metric.x, p.y * r + centre.y - metric.y}; };
    std::vector<Point> visible;
    for (const Symbol::GlyphLayer& layer : glyph.layers) {
        if (layer.opacity <= 0.0) continue;
        for (const Outline& outline : FlattenPath(layer.path, inStack)) visible.insert(visible.end(), outline.begin(), outline.end());
    }
    const Symbol::EncapsulationFit fit = Symbol::FitEncapsulated(visible, {0.0, 0.0, side, side}, side * 0.26, side);
    const IconGeometry geometry = IconGeometryFor(side);
    const double k = geometry.chiclet.width / side;
    const auto inIcon = [&](Point p) {
        const Point q = inStack(p);
        const Point placed {centre.x + (q.x - centre.x) * fit.scale + fit.offset.x, centre.y + (q.y - centre.y) * fit.scale + fit.offset.y};
        return Point {geometry.chiclet.x + placed.x * k, geometry.chiclet.y + placed.y * k};
    };
    std::vector<GlyphLayerOutlines> layers;
    for (const Symbol::GlyphLayer& layer : glyph.layers) layers.push_back({FlattenPath(layer.path, inIcon), layer.clearBehind, layer.opacity});
    return layers;
}

// RenderBox's distance table (distance_data at 0x196bdb6c8): 16 x 16 halves, the edge's sub-pixel offset by coverage (across)
// and by the gradient's aspect min / max (down, 0 a straight edge, 15 the diagonal).
//@re D RenderBox RB::Device::distance_values
std::span<const float, 256> DistanceTable() {
    static constexpr float kTable[256] = {
    0.468505859375f, 0.406005859375f, 0.343505859375f, 0.281005859375f, 0.2186279296875f, 0.1561279296875f, 0.09368896484375f, 0.0312347412109375f, -0.0312347412109375f, -0.09368896484375f, -0.1561279296875f, -0.2186279296875f, -0.281005859375f, -0.343505859375f, -0.406005859375f, -0.468505859375f,
    0.46826171875f, 0.404541015625f, 0.34228515625f, 0.280029296875f, 0.2177734375f, 0.155517578125f, 0.09332275390625f, 0.0311126708984375f, -0.0311126708984375f, -0.09332275390625f, -0.155517578125f, -0.2177734375f, -0.280029296875f, -0.34228515625f, -0.404541015625f, -0.46826171875f,
    0.4736328125f, 0.4013671875f, 0.339599609375f, 0.27783203125f, 0.2161865234375f, 0.1544189453125f, 0.0926513671875f, 0.0308685302734375f, -0.0308685302734375f, -0.0926513671875f, -0.1544189453125f, -0.2161865234375f, -0.27783203125f, -0.339599609375f, -0.4013671875f, -0.4736328125f,
    0.48095703125f, 0.3974609375f, 0.335693359375f, 0.274658203125f, 0.2137451171875f, 0.152587890625f, 0.09161376953125f, 0.0305328369140625f, -0.0305328369140625f, -0.09161376953125f, -0.152587890625f, -0.2137451171875f, -0.274658203125f, -0.335693359375f, -0.3974609375f, -0.48095703125f,
    0.489013671875f, 0.395751953125f, 0.330810546875f, 0.270751953125f, 0.2105712890625f, 0.150390625f, 0.09027099609375f, 0.0300750732421875f, -0.03009033203125f, -0.09027099609375f, -0.150390625f, -0.2105712890625f, -0.270751953125f, -0.330810546875f, -0.395751953125f, -0.489013671875f,
    0.496826171875f, 0.395263671875f, 0.325439453125f, 0.265869140625f, 0.2069091796875f, 0.147705078125f, 0.08868408203125f, 0.0295562744140625f, -0.0295562744140625f, -0.08868408203125f, -0.147705078125f, -0.2069091796875f, -0.265869140625f, -0.325439453125f, -0.395263671875f, -0.496826171875f,
    0.50390625f, 0.395751953125f, 0.3212890625f, 0.260498046875f, 0.20263671875f, 0.144775390625f, 0.08685302734375f, 0.0289459228515625f, -0.0289459228515625f, -0.08685302734375f, -0.144775390625f, -0.20263671875f, -0.260498046875f, -0.3212890625f, -0.395751953125f, -0.50390625f,
    0.509765625f, 0.396484375f, 0.318359375f, 0.2548828125f, 0.1981201171875f, 0.1414794921875f, 0.08489990234375f, 0.028289794921875f, -0.028289794921875f, -0.08489990234375f, -0.1414794921875f, -0.1981201171875f, -0.2548828125f, -0.318359375f, -0.396484375f, -0.509765625f,
    0.51513671875f, 0.3974609375f, 0.31640625f, 0.25048828125f, 0.1932373046875f, 0.137939453125f, 0.082763671875f, 0.0276031494140625f, -0.0276031494140625f, -0.082763671875f, -0.137939453125f, -0.1932373046875f, -0.25048828125f, -0.31640625f, -0.3974609375f, -0.51513671875f,
    0.51953125f, 0.398193359375f, 0.314697265625f, 0.2469482421875f, 0.188232421875f, 0.1343994140625f, 0.08062744140625f, 0.0268707275390625f, -0.0268707275390625f, -0.08062744140625f, -0.1343994140625f, -0.188232421875f, -0.2469482421875f, -0.314697265625f, -0.398193359375f, -0.51953125f,
    0.52294921875f, 0.399169921875f, 0.313720703125f, 0.244384765625f, 0.1844482421875f, 0.130615234375f, 0.078369140625f, 0.026123046875f, -0.026123046875f, -0.078369140625f, -0.130615234375f, -0.1844482421875f, -0.244384765625f, -0.313720703125f, -0.399169921875f, -0.52294921875f,
    0.52587890625f, 0.399658203125f, 0.31298828125f, 0.242431640625f, 0.1815185546875f, 0.1270751953125f, 0.07611083984375f, 0.0253753662109375f, -0.0253753662109375f, -0.07611083984375f, -0.1270751953125f, -0.1815185546875f, -0.242431640625f, -0.31298828125f, -0.399658203125f, -0.52587890625f,
    0.52783203125f, 0.400146484375f, 0.3125f, 0.2410888671875f, 0.179443359375f, 0.12432861328125f, 0.0738525390625f, 0.024627685546875f, -0.024627685546875f, -0.0738525390625f, -0.12432861328125f, -0.179443359375f, -0.2410888671875f, -0.3125f, -0.400146484375f, -0.52783203125f,
    0.529296875f, 0.400634765625f, 0.31201171875f, 0.240234375f, 0.1781005859375f, 0.12249755859375f, 0.07177734375f, 0.0238800048828125f, -0.0238800048828125f, -0.07177734375f, -0.12249755859375f, -0.1781005859375f, -0.240234375f, -0.31201171875f, -0.400634765625f, -0.529296875f,
    0.52978515625f, 0.40087890625f, 0.31201171875f, 0.2396240234375f, 0.17724609375f, 0.121337890625f, 0.0704345703125f, 0.023162841796875f, -0.023162841796875f, -0.0704345703125f, -0.121337890625f, -0.17724609375f, -0.2396240234375f, -0.31201171875f, -0.40087890625f, -0.52978515625f,
    0.5302734375f, 0.40087890625f, 0.311767578125f, 0.2393798828125f, 0.1768798828125f, 0.120849609375f, 0.06982421875f, 0.0225372314453125f, -0.0225372314453125f, -0.06982421875f, -0.120849609375f, -0.1768798828125f, -0.2393798828125f, -0.311767578125f, -0.40087890625f, -0.5302734375f,
    };
    return std::span<const float, 256>(kTable);
}

namespace {

//@own: the sRGB transfer function, sign preserving (extended), shared by sRGB and Display P3
double Decode(double v) {
    const double a = std::abs(v), l = a <= 0.04045 ? a / 12.92 : std::pow((a + 0.055) / 1.055, 2.4);
    return std::copysign(l, v);
}

//@own: the sRGB transfer function's inverse, sign preserving (extended)
double Encode(double v) {
    const double a = std::abs(v), e = a <= 0.0031308 ? a * 12.92 : 1.055 * std::pow(a, 1.0 / 2.4) - 0.055;
    return std::copysign(e, v);
}

//@own: a colour's linear components through a 3 x 3 matrix, encoded again; alpha kept
Color Convert(Color c, const double (&m)[3][3]) {
    const double l[3] = {Decode(c.r), Decode(c.g), Decode(c.b)};
    double o[3];
    for (int i = 0; i < 3; ++i) o[i] = Encode(m[i][0] * l[0] + m[i][1] * l[1] + m[i][2] * l[2]);
    return {static_cast<float>(o[0]), static_cast<float>(o[1]), static_cast<float>(o[2]), c.a};
}

} // namespace

// Linear sRGB to linear Display P3 (both D65; CoreGraphics' kCGColorSpaceDisplayP3 primaries).
//@own: the standard conversion between the two colour spaces' primaries
Color DisplayP3FromSRGB(Color srgb) {
    static constexpr double kM[3][3] = {{0.8224621, 0.1775380, 0.0}, {0.0331941, 0.9668058, 0.0}, {0.0170827, 0.0723974, 0.9105199}};
    return Convert(srgb, kM);
}

//@own: the standard conversion between the two colour spaces' primaries
Color SRGBFromDisplayP3(Color p3) {
    static constexpr double kM[3][3] = {{1.2249401, -0.2249404, 0.0}, {-0.0420569, 1.0420571, 0.0}, {-0.0196376, -0.0786361, 1.0982735}};
    return Convert(p3, kM);
}

// The order of sub_1CFD6CE14 as the IconRender kernel draws it; a highlight's lobe points along the light (0, 1) turned by its
// angle, its distance max(distance, minDistancePixels in canvas units), PlusLighter when its brightness is at least 0.5 and
// PlusDarker below (sub_1CFD7603C), its colour (I, I, I) and drawn at its opacity (a dark entry's brightness is 0, so the
// opacity cannot be brightness x opacity there).
//@re D IconRendering sub_1CFD7603C
std::vector<float> IconUniforms(const IconDrawing& drawing) {
    const IconGeometry geometry = IconGeometryFor(drawing.side);
    const double px = drawing.scale, canvasPx = geometry.canvasScale * px;
    const Outline chiclet = ContinuousOutline(geometry.chiclet, geometry.cornerRadius);
    constexpr std::size_t kEntries = 26, kEntryFloats = 10, kMaxEntries = 8;
    constexpr std::size_t kLayers = kEntries + kEntryFloats * kMaxEntries, kLayerFloats = 3, kMaxLayers = 8;
    std::vector<float> u(kLayers + kLayerFloats * kMaxLayers, 0.0f);
    const auto put = [&](std::size_t at, double v) { u[at] = static_cast<float>(v); };
    const std::size_t entries = std::min(drawing.highlights.size(), kMaxEntries);
    put(0, static_cast<double>(chiclet.size()));
    const std::size_t layers = std::min(drawing.glyph.size(), kMaxLayers);
    put(1, static_cast<double>(layers));
    put(2, static_cast<double>(entries));
    put(3, geometry.chiclet.y * px);
    put(4, (geometry.chiclet.y + geometry.chiclet.height) * px);
    put(5, (geometry.chiclet.x + geometry.chiclet.width / 2) * px);
    put(6, (geometry.chiclet.y + geometry.chiclet.height / 2) * px);
    // The stops are Display P3 (colour space 3); RenderBox converts them to the pass's space and interpolates there
    // (set_gradient_color 0x196b0c908, flags 0): Glassier's pass is the window's gamma-encoded sRGB.
    const Color stops[2] = {SRGBFromDisplayP3(drawing.fill.top), SRGBFromDisplayP3(drawing.fill.bottom)};
    for (std::size_t s = 0; s < 2; ++s)
        for (std::size_t c = 0; c < 4; ++c) put(7 + 4 * s + c, (&stops[s].r)[c]);
    const ChicletShadow shadow = ChicletShadowAt(geometry.sizeClass);
    put(15, shadow.radius * canvasPx);
    put(16, shadow.offsetX * canvasPx);
    put(17, shadow.offsetY * canvasPx);
    put(18, shadow.opacity);
    for (std::size_t c = 0; c < 4; ++c) put(19 + c, (&drawing.glyphColor.r)[c]);
    // TranslucencyEffect (renderer +800): strength 1.0 at every class, the mask's top 1.0 and its bottom 1 - (1 - 0) x strength x
    // the layer's translucency (sub_1CFD37554).
    put(23, 1.0 - drawing.glyphTranslucency);
    // The glyph's overdraw (sub_1CFD74EEC's tail, sub_1CFD740E8 with 1; ICRRenderingParameters.Shadow at class 0): for shadow style
    // 3 the glyph image tinted black, alpha shadowOpacity 0.5 x neutralOpacity 0.375 x the layer's opacity (1, as the glyph layer
    // is drawn whole), blend overdrawBlendMode 2 (table entry 1, Multiply), over the glyph's content inside a clip of the glyph
    // shape at maxNeutralOverdrawOpacity 0.2 x clamp(translucency / translucencyForMaxOverdraw 0.3, 0, 1).
    put(24, 0.5 * 0.375);
    put(25, 0.2 * std::clamp(drawing.glyphTranslucency / 0.3, 0.0, 1.0));
    for (std::size_t i = 0; i < entries; ++i) {
        const HighlightEntry& e = drawing.highlights[i];
        const std::size_t at = kEntries + kEntryFloats * i;
        const double direction = std::numbers::pi / 2 + e.angle;
        put(at + 0, e.brightness);
        put(at + 1, e.opacity);
        put(at + 2, std::max(e.distance * canvasPx, e.minDistancePixels));
        put(at + 3, e.gain);
        put(at + 4, std::cos(e.spread));
        put(at + 5, 1.0 / e.bias - 2.0);
        put(at + 6, std::cos(direction));
        put(at + 7, std::sin(direction));
        put(at + 8, e.brightness >= 0.5 ? 1.0 : 0.0);
    }
    AppendSegments(u, chiclet, px);
    for (std::size_t l = 0; l < layers; ++l) {
        const GlyphLayerOutlines& layer = drawing.glyph[l];
        std::size_t count = 0;
        for (const Outline& outline : layer.outlines) count += outline.size(), AppendSegments(u, outline, px);
        put(kLayers + kLayerFloats * l, static_cast<double>(count));
        put(kLayers + kLayerFloats * l + 1, layer.clearBehind ? 1.0 : 0.0);
        put(kLayers + kLayerFloats * l + 2, layer.opacity);
    }
    // RenderBox's distance filter works in place: its table, then room for the chiclet's 8-bit coverage and the padded
    // (width + 2)^2 field of half4 (as four floats), which the kernel writes.
    const std::span<const float, 256> table = DistanceTable();
    u.insert(u.end(), table.begin(), table.end());
    const std::size_t pixels = static_cast<std::size_t>(std::lround(drawing.side * drawing.scale));
    u.resize(u.size() + pixels * pixels + 4 * (pixels + 2) * (pixels + 2), 0.0f);
    return u;
}

} // namespace Glassier::Icon
