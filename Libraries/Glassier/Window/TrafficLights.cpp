#include <Glassier/Asset/Catalog.h>
#include <Glassier/Asset/Locations.h>
#include <Glassier/Window/TrafficLights.h>

#include "Material/ImageOps.h"
#include <Glassier/Window/Metrics.h>
#include <Glassier/Window/SharingButton.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <vector>

namespace Glassier::Window {

namespace {

// Own call: the facets of the four bodies under WindowControlBodies/
// (DesignLibrary\WindowControl.md Body images: Close, Minimize, Expand, Inactive).
constexpr const char* BodyNames[4] = {"Close", "Minimize", "Expand", "Inactive"};

// Own call: the facets of the six regular-size glyphs under WindowControls/, in the order of enum Glyph
// (DesignLibrary\WindowControl.md Glyph images).
constexpr const char* GlyphNames[GlyphCount] = {"Close", "CloseUnsaved", "Minimize", "Zoom", "FullScreenEnter", "FullScreenExit"};

// DesignLibrary\WindowControl.md, Glyph foreground style: sRGB components, light then dark, applied
// with `.opacity(0.7)`; components not listed are zero.
struct Rgb {
    float r, g, b;
};

//@re D DesignLibrary sub_195E3C790
constexpr Rgb CloseGlyph[2] = {{0.639f, 0.0f, 0.0f}, {0.55f, 0.0f, 0.0f}};
//@re D DesignLibrary sub_195E3C790
constexpr Rgb MinimizeGlyph[2] = {{0.756f, 0.27f, 0.0f}, {0.65f, 0.228f, 0.0f}};
//@re D DesignLibrary sub_195E3C790
constexpr Rgb ExpandGlyph[2] = {{0.213f, 0.533f, 0.0f}, {0.18f, 0.45f, 0.0f}};
//@re D DesignLibrary sub_195E3C790
constexpr Rgb GraphiteGlyph = {0.38f, 0.42f, 0.459f};
//@re D DesignLibrary sub_195E3C790
constexpr float GlyphStyleOpacity = 0.7f;
//@re D DesignLibrary sub_195E3C790
constexpr float InactiveGlyphBlackOpacity = 0.4f;

// The press capsule's fill: Color(.sRGB, white: 64/255, opacity: 1) (sub_195E3B728).
//@re D DesignLibrary sub_195E3B728
constexpr float PressWhite = 64.0f / 255.0f;

// Show Borders' stroke: its width, and its colour, black or white mixed by half with the button's base in the perceptual space (the table of
// WindowControlOpen26B131.md, section 2: encoded sRGB, extended), light then dark.
//@re D DesignLibrary sub_195E3BCAC
constexpr double BorderWidth = 0.75;
//@re D DesignLibrary sub_195E3D38C
constexpr Rgb BorderColors[3][2] = {{{0.3886f, 0.0084f, 0.0f}, {1.0459f, 0.6356f, 0.5704f}},
                                    {{0.3886f, 0.2006f, 0.0f}, {1.0164f, 0.7859f, 0.6090f}},
                                    {{0.0669f, 0.2666f, 0.0f}, {0.6477f, 0.8623f, 0.5955f}}};
//@re D DesignLibrary sub_195E3D38C
constexpr Rgb GraphiteBorder[2] = {{0.0753f, 0.0867f, 0.0985f}, {0.6060f, 0.6215f, 0.6376f}};
//@re D DesignLibrary sub_195E3D38C
constexpr Rgb InactiveBorder[2] = {{0.3309f, 0.3309f, 0.3309f}, {0.5349f, 0.5349f, 0.5349f}};

// The catalog's appearance: Aqua 0, DarkAqua 1, and with increased contrast the accessibility ones, which the inactive bodies lack.
//@re D DesignLibrary sub_195E3A48C
std::uint16_t BodyAppearance(Appearance appearance, const TrafficLightStyle& style, bool inactive) {
    const bool dark = appearance == Appearance::Dark;
    if (style.increasedContrast && !inactive) return dark ? 6 : 3;
    return dark ? 1 : 0;
}

//@own: one picture of DesignLibrary's catalog at the asked scale, resampled when the scale is neither 1 nor 2
bool LoadSized(const std::wstring& appleDir, const std::string& facet, std::uint16_t appearance, int expectedSize, double scale, const char* what,
               Image* out, std::string* error) {
    std::string loadError;
    const Asset::Catalog* catalog = Asset::SharedCatalog(Asset::DesignLibraryCatalog(appleDir), &loadError);
    Image image = catalog != nullptr ? Asset::FacetImage(*catalog, facet, appearance, scale == 1.0 ? 1 : 2, &loadError) : Image{};
    if (image.width == 0 || image.height == 0) {
        if (error != nullptr) *error = std::string("cannot load the traffic-light ") + what + " " + facet + ": " + loadError;
        return false;
    }
    if (image.width != expectedSize || image.height != expectedSize) {
        if (error != nullptr) {
            *error = std::string("traffic-light ") + what + " has size " +
                     std::to_string(image.width) + " x " + std::to_string(image.height) +
                     ", expected " + std::to_string(expectedSize) + " x " +
                     std::to_string(expectedSize);
        }
        return false;
    }
    if (scale != 1.0 && scale != 2.0) {
        image = ResizeBilinear(image, scale / 2.0);
    }
    *out = std::move(image);
    return true;
}

// The two blend operators below follow CA::OGL::SW::Blend (Notes\QuartzCore\BlendModes.md, "Software
// blend"): premultiplied pixels, source S and destination D, the result written over D. The note
// reads them on 8 bit channels with shift approximations of the products; here the same
// expressions run on the float channels of Image, where those products are exact. What stays
// unread, and is the one limitation of both functions: the window-control draw path is probably the
// GPU one (Metal uber shader), so this arithmetic is the evidence of the operators and not proof of
// the executed pixels, and the colour space the blend runs in is not read either (the pixels are
// blended in the space they are stored in).

//@re D QuartzCore CA::OGL::SW::Blend::Mode<PlusD,true>
void BlendPlusDarker(float* dst, const float* source) {
    const float sa = source[3], da = dst[3];
    const float outAlpha = std::min(1.0f, sa + da);
    for (int c = 0; c < 3; ++c) {
        dst[c] = outAlpha - std::clamp(sa + da - source[c] - dst[c], 0.0f, 1.0f);
    }
    dst[3] = outAlpha;
}

//@own: source-over of a premultiplied pixel
void BlendOver(float* dst, const float* source) {
    for (int c = 0; c < 4; ++c) dst[c] = source[c] + dst[c] * (1.0f - source[3]);
}

//@re D QuartzCore CA::OGL::SW::Blend::Mode<Add,true>
void BlendPlusLighter(float* dst, const float* source) {
    // A saturating add of all four channels, alpha included (vqaddq_u8).
    for (int c = 0; c < 4; ++c) dst[c] = std::min(1.0f, dst[c] + source[c]);
}

//@re D QuartzCore CA::OGL::SW::Blend::Mode<ColorDodge,false>::blend
void BlendColorDodge(float* dst, const float* source) {
    const float sa = source[3], da = dst[3];
    const float outAlpha = sa + da - sa * da;
    for (int c = 0; c < 3; ++c) {
        const float sc = source[c], dc = dst[c];
        // Sa - Sc != 0 and Sa >= Sc: min(Sa, Dc Sa^2 / (Sa - Sc)), the note's 255 * ((Dc + Dc * (Sa (Sa + 1) >> 8)) >> 8) / (Sa - Sc) with the products exact; else Sa.
        float term = sa;
        if (sa - sc != 0.0f && sa >= sc) {
            term = std::min(sa, dc * sa * sa / (sa - sc));
        }
        dst[c] = std::min(outAlpha, term + (1.0f - da) * sc + (1.0f - sa) * dc);
    }
    dst[3] = outAlpha;
}

// The alpha of a layer: a colour's own opacity and the layer's opacity are two multipliers that
// multiply (BlendModes.md, "Opacity of a Color": `_OpacityShapeStyle._apply` scales the colour's alpha
// component, and the layer opacity is applied separately when the layer composites).
//@re D SwiftUICore _OpacityShapeStyle._apply
float OpacityProduct(float colorAlpha, float layerOpacity) { return colorAlpha * layerOpacity; }

// Whether an image draws as a template: an explicit rendering mode (raw 2 means none) falls back to
// DefaultRenderingModeKey (default raw 1, original) and the result is mode == 0.
//@re D SwiftUICore EnvironmentValues.imageIsTemplate(renderingMode:)
constexpr bool ImageIsTemplate(int explicitRenderingMode) {
    constexpr int kNone = 2;
    constexpr int kDefaultRenderingModeKey = 1;
    const int mode = explicitRenderingMode == kNone ? kDefaultRenderingModeKey : explicitRenderingMode;
    return mode == 0;
}

// The catalog image carries renditionFlags 0x10c, bit 3 set: CoreUI's template mode 1, which
// NamedImage.BitmapKey.loadBitmapInfo maps to the byte 0 (WindowControl.md, "Template status"), the
// explicit mode ImageIsTemplate reads as a template.
//@re D SwiftUICore NamedImage.BitmapKey.loadBitmapInfo
constexpr int kGlyphRenderingMode = 0;

static_assert(ImageIsTemplate(kGlyphRenderingMode),
              "the glyph is painted as a template: its alpha is the mask, tinted by the foreground style");

// The template glyph's coverage: the rendition's alpha (the foreground style tints, the asset's gray is
// not used), placed at a whole pixel without resampling.
//@re D SwiftUICore GraphicsImage.isTemplate
float GlyphCoverage(const float* glyphPixel) { return glyphPixel[3]; }

// A corner of the continuous rounded rectangle as RenderBox builds it, three cubics from the vertical edge to the horizontal one, in radii:
// `along` and `across` are how much straight edge there is beside it (0 none, 1 all the curve asks for) down the vertical edge and along
// the horizontal one. The points are distances in from the two edges.
//@re D RenderBox RB::Path::Mapper::add_rounded_rect
std::vector<Point> ContinuousCorner(double along, double across) {
    constexpr Point kFirst{0.0749114, 0.631494}, kFirstOut{0.169060, 0.372824};
    const auto reach = [](double t) { return 1.0 + 0.528664947 * t; };
    const auto near = [](double t) { return 0.96 + 0.128489 * t; };
    const auto far = [](double t) { return 0.82 + 0.048407 * t; };
    const Point cubics[3][4] = {{{0.0, reach(along)}, {0.0, near(along)}, {0.0, far(along)}, kFirst},
                                {kFirst, kFirstOut, {kFirstOut.y, kFirstOut.x}, {kFirst.y, kFirst.x}},
                                {{kFirst.y, kFirst.x}, {far(across), 0.0}, {near(across), 0.0}, {reach(across), 0.0}}};
    constexpr int kSteps = 12;
    std::vector<Point> points{cubics[0][0]};
    for (const Point (&c)[4] : cubics)
        for (int i = 1; i <= kSteps; ++i) {
            const double t = static_cast<double>(i) / kSteps, u = 1.0 - t;
            const double w[4] = {u * u * u, 3.0 * u * u * t, 3.0 * u * t * t, t * t * t};
            points.push_back({w[0] * c[0].x + w[1] * c[1].x + w[2] * c[2].x + w[3] * c[3].x, w[0] * c[0].y + w[1] * c[1].y + w[2] * c[2].y + w[3] * c[3].y});
        }
    return points;
}

// Capsule(style: .continuous) in a rectangle: the rounded rectangle whose radius is half its short side.
class ContinuousCapsule {
public:
    //@re D SwiftUICore Capsule.path(in:)
    explicit ContinuousCapsule(const Rect& rect) : rect_(rect), radius_(std::min(rect.width, rect.height) / 2.0) {
        const auto room = [this](double side) { return std::clamp((side - 2.0 * radius_) / (2.0 * radius_ * 0.528664947), 0.0, 1.0); };
        corner_ = ContinuousCorner(room(rect.height), room(rect.width));
        for (Point& p : corner_) p.x *= radius_, p.y *= radius_;
    }

    //@own: whether a point is inside the outline
    bool Contains(double x, double y) const {
        const Point p = In(x, y);
        if (p.x < 0.0 || p.y < 0.0) return false;
        if (p.x >= corner_.back().x || p.y >= corner_.front().y) return true;
        for (std::size_t i = 1; i < corner_.size(); ++i) {
            const Point &a = corner_[i - 1], &b = corner_[i];
            if (p.x <= b.x) return p.y >= a.y + (b.y - a.y) * (b.x > a.x ? (p.x - a.x) / (b.x - a.x) : 1.0);
        }
        return true;
    }

    //@own: how far a point is from the outline
    double Distance(double x, double y) const {
        const Point p = In(x, y);
        double best = 1e300;
        const auto segment = [&](const Point& a, const Point& b) {
            const double dx = b.x - a.x, dy = b.y - a.y, length = dx * dx + dy * dy;
            const double t = length > 0.0 ? std::clamp(((p.x - a.x) * dx + (p.y - a.y) * dy) / length, 0.0, 1.0) : 0.0;
            best = std::min(best, std::hypot(p.x - a.x - t * dx, p.y - a.y - t * dy));
        };
        segment({0.0, rect_.height / 2.0}, corner_.front());
        for (std::size_t i = 1; i < corner_.size(); ++i) segment(corner_[i - 1], corner_[i]);
        segment(corner_.back(), {rect_.width / 2.0, 0.0});
        return best;
    }

private:
    //@own: a point's distances in from the nearest vertical and horizontal edges: the outline is the same in its four quarters
    Point In(double x, double y) const {
        return {rect_.width / 2.0 - std::abs(x - rect_.x - rect_.width / 2.0), rect_.height / 2.0 - std::abs(y - rect_.y - rect_.height / 2.0)};
    }

    Rect rect_;
    double radius_;
    std::vector<Point> corner_;
};

// Whether RenderBox fills a lone rounded rectangle by this path or by a shader of its own is not read: the path is sampled.
//@own: the share of a pixel's 8 x 8 samples that `in` takes
template <class In>
float SampledCoverage(int x, int y, const In& in) {
    constexpr int grid = 8;
    int hits = 0;
    for (int sy = 0; sy < grid; ++sy)
        for (int sx = 0; sx < grid; ++sx) hits += in(x + (sx + 0.5) / grid, y + (sy + 0.5) / grid) ? 1 : 0;
    return static_cast<float>(hits) / (grid * grid);
}

using BlendFunction = void (*)(float*, const float*);

// Blends a layer of straight colour `source` at `sourceAlpha` into the premultiplied pixel `dst` with
// the software operator `blend`, which takes the source premultiplied.
//@own: premultiplies the layer and calls the operator; the pixel is left alone for a layer of no alpha
void CompositeBlended(float* dst, const Rgb& source, float sourceAlpha, BlendFunction blend) {
    if (sourceAlpha <= 0.0f) {
        return;
    }
    const float premultiplied[4] = {source.r * sourceAlpha, source.g * sourceAlpha, source.b * sourceAlpha, sourceAlpha};
    blend(dst, premultiplied);
}

//@re D DesignLibrary sub_195E3A48C
Glyph GlyphOf(int index, const TrafficLightWindowState& window) {
    if (index == 0) {
        return window.edited ? Glyph::CloseUnsaved : Glyph::Close;
    }
    if (index == 1) {
        return Glyph::Minimize;
    }
    switch (window.zoom) {
    case ZoomVariant::FullScreenEnter:
        return Glyph::FullScreenEnter;
    case ZoomVariant::FullScreenExit:
        return Glyph::FullScreenExit;
    case ZoomVariant::Expand:
        break;
    }
    return Glyph::Zoom;
}

// The foreground style of the glyph: white with increased contrast; else the inactive style, black 0.4 x 0.7; else graphite's or the
// variant's colour at 0.7. The rest of the table (sharing, recording, closeHUD) is out of scope.
struct GlyphStyle {
    Rgb color;
    float alpha;
    bool darkens = true;   // plusDarker; increased contrast's white has no blend
};

//@re D DesignLibrary sub_195E3C790
GlyphStyle GlyphForegroundStyle(int index, bool inactive, Appearance appearance, const TrafficLightStyle& settings) {
    if (settings.increasedContrast) return {{1.0f, 1.0f, 1.0f}, 1.0f, false};
    if (inactive) {
        return {{0.0f, 0.0f, 0.0f}, InactiveGlyphBlackOpacity * GlyphStyleOpacity};
    }
    if (settings.graphite) return {GraphiteGlyph, GlyphStyleOpacity};
    const int scheme = appearance == Appearance::Dark ? 1 : 0;
    const Rgb color = index == 0 ? CloseGlyph[scheme]
                      : index == 1 ? MinimizeGlyph[scheme]
                                   : ExpandGlyph[scheme];
    return {color, GlyphStyleOpacity};
}

//@own: opacity clamped to 0..1, the range a layer opacity takes
float Opacity(double value) { return static_cast<float>(std::clamp(value, 0.0, 1.0)); }

//@own: the glyph layer, centered on the button's frame in pixels
void PaintGlyph(Image& body, const Image& glyph, const Rect& frame, const GlyphStyle& style,
                float opacity) {
    if (glyph.width == 0 || opacity <= 0.0f) {
        return;
    }
    const int x0 = static_cast<int>(std::lround(frame.x + (frame.width - glyph.width) / 2.0));
    const int y0 = static_cast<int>(std::lround(frame.y + (frame.height - glyph.height) / 2.0));
    for (int y = 0; y < glyph.height; ++y) {
        for (int x = 0; x < glyph.width; ++x) {
            const int dx = x0 + x;
            const int dy = y0 + y;
            if (dx < 0 || dy < 0 || dx >= body.width || dy >= body.height) {
                continue;
            }
            const float alpha = GlyphCoverage(glyph.Pixel(x, y)) * OpacityProduct(style.alpha, opacity);
            CompositeBlended(body.Pixel(dx, dy), style.color, alpha, style.darkens ? BlendPlusDarker : BlendOver);
        }
    }
}

//@own: the press capsule layer over the button's frame in pixels
void PaintPress(Image& body, const Rect& frame, float opacity) {
    if (opacity <= 0.0f) {
        return;
    }
    const int xMin = static_cast<int>(std::floor(frame.x));
    const int yMin = static_cast<int>(std::floor(frame.y));
    const int xMax = static_cast<int>(std::ceil(frame.x + frame.width));
    const int yMax = static_cast<int>(std::ceil(frame.y + frame.height));
    const Rgb white = {PressWhite, PressWhite, PressWhite};
    const ContinuousCapsule capsule(frame);
    const auto in = [&](double px, double py) { return capsule.Contains(px, py); };
    for (int y = std::max(0, yMin); y < std::min(body.height, yMax); ++y) {
        for (int x = std::max(0, xMin); x < std::min(body.width, xMax); ++x) {
            CompositeBlended(body.Pixel(x, y), white, SampledCoverage(x, y, in) * OpacityProduct(1.0f, opacity),
                             BlendColorDodge);
        }
    }
}

// Over everything else of the button, its middle on the outline.
//@re D DesignLibrary sub_195E3BCAC
void PaintBorder(Image& body, const Rect& frame, int index, bool inactive, Appearance appearance, bool graphite, double scale) {
    const int scheme = appearance == Appearance::Dark ? 1 : 0;
    const Rgb& color = inactive ? InactiveBorder[scheme] : graphite ? GraphiteBorder[scheme] : BorderColors[index][scheme];
    const double half = BorderWidth * scale / 2.0;
    const ContinuousCapsule capsule(frame);
    const auto in = [&](double px, double py) { return capsule.Distance(px, py) <= half; };
    const int xMax = std::min(body.width, static_cast<int>(std::ceil(frame.x + frame.width + half)));
    const int yMax = std::min(body.height, static_cast<int>(std::ceil(frame.y + frame.height + half)));
    for (int y = std::max(0, static_cast<int>(std::floor(frame.y - half))); y < yMax; ++y)
        for (int x = std::max(0, static_cast<int>(std::floor(frame.x - half))); x < xMax; ++x)
            CompositeBlended(body.Pixel(x, y), color, SampledCoverage(x, y, in), BlendOver);
}

// The sharing and recording glyphs' style for the host role: Color.white.opacity(0.7), plusLighter.
//@re D DesignLibrary sub_195E3C790
constexpr float SharingGlyphOpacity = 0.7f;

} // namespace

//@re D DesignLibrary sub_195E39790
Image PaintSharingButton(const Image& body, const Image& glyph, float pressOpacity, double scale) {
    Image layer = Image::Make(body.width, body.height);
    CompositeOver(layer, body, 0, 0);
    // The frame in the bitmap's pixels: the body is centred on it.
    const Rect frame = {(SharingBodyWidth - SharingButtonWidth) / 2.0 * scale, (SharingBodyHeight - SharingButtonHeight) / 2.0 * scale,
                        SharingButtonWidth * scale, SharingButtonHeight * scale};
    if (glyph.width > 0) {
        const int x0 = static_cast<int>(std::lround(frame.x + (frame.width - glyph.width) / 2.0));
        const int y0 = static_cast<int>(std::lround(frame.y + (frame.height - glyph.height) / 2.0));
        const Rgb white = {1.0f, 1.0f, 1.0f};
        for (int y = 0; y < glyph.height; ++y)
            for (int x = 0; x < glyph.width; ++x) {
                const int dx = x0 + x, dy = y0 + y;
                if (dx < 0 || dy < 0 || dx >= layer.width || dy >= layer.height) continue;
                CompositeBlended(layer.Pixel(dx, dy), white, GlyphCoverage(glyph.Pixel(x, y)) * SharingGlyphOpacity, BlendPlusLighter);
            }
    }
    PaintPress(layer, frame, Opacity(pressOpacity));
    return layer;
}

// A utility window's buttons (controlSize .small) take the Small bodies, 18 x 18, and the same glyphs, resizable(capInsets: .stretch) over the
// 10 x 10 frame: stretched here by 10 / 14, bilinear without mipmaps (RenderBox's sampler state 2).
//@own: loads DesignLibrary's window-control pictures and resamples them at fractional scales (O20)
bool LoadTrafficLightAssets(const std::wstring& appleDir, Appearance appearance, double scale,
                            TrafficLightAssets* out, std::string* error, bool small, const TrafficLightStyle& style) {
    const int assetScale = (scale == 1.0) ? 1 : 2;
    const int expectedSize = static_cast<int>(small ? SmallBodyBitmapSize : BodyBitmapSize) * assetScale;
    const std::string suffix = small ? "Small" : "";
    TrafficLightAssets assets;
    assets.style = style;
    for (int i = 0; i < 4; ++i) {
        Image image;
        const std::string name = !style.graphite ? BodyNames[i] : i < 3 ? "GraphiteActive" : "GraphiteInactive";
        if (!LoadSized(appleDir, "WindowControlBodies/" + name + suffix, BodyAppearance(appearance, style, i == 3), expectedSize, scale, "body", &image, error)) {
            return false;
        }
        if (i < 3) {
            assets.active[static_cast<std::size_t>(i)] = std::move(image);
        } else {
            assets.inactive = std::move(image);
        }
    }
    // The glyphs have the light appearance only in the catalog.
    const int glyphSize = static_cast<int>(TrafficLightSize) * assetScale;
    for (std::size_t i = 0; i < GlyphCount; ++i) {
        if (!LoadSized(appleDir, std::string("WindowControls/") + GlyphNames[i], 0, glyphSize, scale, "glyph", &assets.glyphs[i], error)) {
            return false;
        }
        if (small) assets.glyphs[i] = ResizeBilinear(assets.glyphs[i], UtilityTrafficLightSize / TrafficLightSize);
    }
    *out = std::move(assets);
    return true;
}

//@re D DesignLibrary MacWindowControlElement.body
std::array<Rect, 3> TrafficLightBitmapRectsPx(double scale, const TitlebarToolbar& toolbar) {
    std::array<Rect, 3> rects{};
    for (int i = 0; i < 3; ++i) {
        const Rect frame = TrafficLightBodyBitmapFrame(i, toolbar);
        rects[static_cast<std::size_t>(i)] = {frame.x * scale, frame.y * scale,
                                              frame.width * scale, frame.height * scale};
    }
    return rects;
}

//@re D DesignLibrary sub_195E3A120
bool TrafficLightInactive(int interactionState, ActiveState active) {
    return interactionState == 1 || (interactionState == 0 && active == ActiveState::Inactive);
}

//@re D DesignLibrary sub_195E3AD5C
bool TrafficLightGlyphHidden(int index, bool edited, int interactionState) {
    if (index == 0 && edited) {
        return false;
    }
    return interactionState < 2;
}

//@re D DesignLibrary sub_195E39790
Image PaintTrafficLightButton(const TrafficLightAssets& assets, const TrafficLightWindowState& window, const TrafficLightVisual& button,
                              int index, double scale) {
    const std::array<Rect, 3> rects = TrafficLightBitmapRectsPx(scale, window.toolbar);
    const std::array<Rect, 3> frames = TrafficLightFrames(window.toolbar);
    const std::size_t i = static_cast<std::size_t>(index);
    const bool inactive = TrafficLightInactive(button.interactionState, window.active);
    const Image& image = inactive ? assets.inactive : assets.active[i];
    const int originX = static_cast<int>(std::lround(rects[i].x));
    const int originY = static_cast<int>(std::lround(rects[i].y));
    const Rect frame = {frames[i].x * scale, frames[i].y * scale, frames[i].width * scale, frames[i].height * scale};
    const Glyph glyph = GlyphOf(index, window);
    const GlyphStyle style = GlyphForegroundStyle(index, inactive, window.appearance, assets.style);
    Image layer = Image::Make(image.width, image.height);
    CompositeOver(layer, image, 0, 0);
    const Rect local = {frame.x - originX, frame.y - originY, frame.width, frame.height};
    PaintGlyph(layer, assets.glyphs[static_cast<std::size_t>(glyph)], local, style, Opacity(button.glyphOpacity));
    PaintPress(layer, local, Opacity(button.pressOpacity));
    if (assets.style.borders) PaintBorder(layer, local, index, inactive, window.appearance, assets.style.graphite, scale);
    return layer;
}

} // namespace Glassier::Window
