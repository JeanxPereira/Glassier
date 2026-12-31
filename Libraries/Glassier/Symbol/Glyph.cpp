#include <Glassier/Symbol/Glyph.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <sstream>
#include <utility>

#include <ft2build.h>
#include FT_FREETYPE_H
#include FT_OUTLINE_H

namespace Glassier::Symbol {

namespace {

// The size transform's offset is size * k + (-k), with this k negated (CoreUI SymbolGlyph.md, "Size transform").
//@re D CoreUI transformForGlyphContinuousSize
constexpr double SizeOffsetSlope = -0.352294921875;

//@own: the reflection of a control point about the current point, the S and T rule
Point Reflect(const Point& control, const Point& current) {
    return {2.0 * current.x - control.x, 2.0 * current.y - control.y};
}

//@own: the points of a command, pairs of its values
bool ArityMatches(const PathCommand& command, std::size_t expected) {
    return command.values.size() == expected;
}

//@own: the weighted sum of one metric over the three masters, regular + (ultralight - regular) * sU + (black - regular) * sB
double Weighted(double regular, double ultralight, double black, const GlyphScalars& scalars) {
    return regular + (ultralight - regular) * scalars.ultralight + (black - regular) * scalars.black;
}

//@own: round half away from zero to the display pixel, in points
double RoundToPixel(double points, double scale) { return std::round(points * scale) / scale; }

//@own: ceil to the display pixel, in points
double CeilToPixel(double points, double scale) { return std::ceil(points * scale) / scale; }

// The FreeType outline of a layer in device pixels: contours are the move to close runs.
struct FtOutline {
    std::vector<FT_Vector> points;
    std::vector<unsigned char> tags;
    std::vector<unsigned short> contours;
    FT_Outline outline{};

    void Close() {
        const int last = static_cast<int>(points.size()) - 1;
        if (last >= 0 && (contours.empty() || contours.back() < last)) contours.push_back(static_cast<unsigned short>(last));
    }
};

//@own: a device-pixel position to FreeType 26.6 in the flipped box
FT_Vector ToFt(const Point& pixel, double heightPx) {
    return {static_cast<FT_Pos>(std::llround(pixel.x * 64.0)), static_cast<FT_Pos>(std::llround((heightPx - pixel.y) * 64.0))};
}

//@own: builds the FreeType outline of a path mapped by `scale` and `offset` (device pixels); a path without its close is closed by the fill
void BuildOutline(const GlyphPath& path, double scale, const Point& offset, double heightPx, FtOutline* result) {
    const auto map = [&](const Point& p) { return ToFt({offset.x + p.x * scale, offset.y + p.y * scale}, heightPx); };
    std::size_t next = 0;
    bool open = false;
    for (const ElementKind kind : path.kinds) {
        switch (kind) {
            case ElementKind::Move:
                if (open) result->Close();
                result->points.push_back(map(path.points[next++]));
                result->tags.push_back(FT_CURVE_TAG_ON);
                open = true;
                break;
            case ElementKind::Line:
                result->points.push_back(map(path.points[next++]));
                result->tags.push_back(FT_CURVE_TAG_ON);
                break;
            case ElementKind::Quad:
                result->points.push_back(map(path.points[next++]));
                result->tags.push_back(FT_CURVE_TAG_CONIC);
                result->points.push_back(map(path.points[next++]));
                result->tags.push_back(FT_CURVE_TAG_ON);
                break;
            case ElementKind::Cubic:
                result->points.push_back(map(path.points[next++]));
                result->tags.push_back(FT_CURVE_TAG_CUBIC);
                result->points.push_back(map(path.points[next++]));
                result->tags.push_back(FT_CURVE_TAG_CUBIC);
                result->points.push_back(map(path.points[next++]));
                result->tags.push_back(FT_CURVE_TAG_ON);
                break;
            case ElementKind::Close:
                result->Close();
                open = false;
                break;
        }
    }
    if (open) result->Close();
    result->outline.n_contours = static_cast<short>(result->contours.size());
    result->outline.n_points = static_cast<short>(result->points.size());
    result->outline.points = result->points.data();
    result->outline.tags = result->tags.data();
    result->outline.contours = result->contours.data();
    result->outline.flags = 0;  // non-zero winding: neither FT_OUTLINE_EVEN_ODD_FILL nor any other fill flag
}

// The level its `.hierarchical-N:style` class names.
//@re D RenderBox RB::Symbol::Presentation::Symbol::make_layers
int LevelOf(const OutlinePath& path) {
    static constexpr std::array<const char*, 4> kStyles{"primary", "secondary", "tertiary", "quaternary"};
    for (const std::string& name : path.classes) {
        if (!name.starts_with(".hierarchical-")) continue;
        const auto style = std::ranges::find(kStyles, name.substr(name.find(':') + 1));
        if (style != kStyles.end()) return static_cast<int>(style - kStyles.begin());
    }
    return 0;
}

//@own: a path scaled about a point
GlyphPath Scaled(GlyphPath path, const Point& about, double by) {
    for (Point& p : path.points) p = {about.x + (p.x - about.x) * by, about.y + (p.y - about.y) * by};
    return path;
}

} // namespace

// The four bytes the animator starts with, 0x2E3F7FFF.
//@re D RenderBox RB::Symbol::Animator::Animator
double HierarchicalSymbolOpacity(int level) {
    static constexpr std::array<double, 4> kOpacities{1.0, 127.0 / 255.0, 63.0 / 255.0, 46.0 / 255.0};
    return kOpacities[static_cast<std::size_t>(std::clamp(level, 0, 3))];
}

//@own: SVG path commands to the CGPath elements the mutator mixes (S as C, T as Q, H and V as lines)
bool Normalize(const OutlinePath& path, GlyphPath* normalized, std::string* error) {
    GlyphPath result;
    Point current{}, start{}, lastCubic{}, lastQuad{};
    bool cubicBefore = false, quadBefore = false;
    for (const PathCommand& command : path.commands) {
        const std::vector<double>& v = command.values;
        bool cubic = false, quad = false;
        const auto bad = [&]() {
            if (error != nullptr) *error = std::string("path command ") + command.letter + " has " + std::to_string(v.size()) + " values";
            return false;
        };
        switch (command.letter) {
            case 'M':
                if (!ArityMatches(command, 2)) return bad();
                current = start = {v[0], v[1]};
                result.kinds.push_back(ElementKind::Move);
                result.points.push_back(current);
                break;
            case 'L':
                if (!ArityMatches(command, 2)) return bad();
                current = {v[0], v[1]};
                result.kinds.push_back(ElementKind::Line);
                result.points.push_back(current);
                break;
            case 'H':
                if (!ArityMatches(command, 1)) return bad();
                current = {v[0], current.y};
                result.kinds.push_back(ElementKind::Line);
                result.points.push_back(current);
                break;
            case 'V':
                if (!ArityMatches(command, 1)) return bad();
                current = {current.x, v[0]};
                result.kinds.push_back(ElementKind::Line);
                result.points.push_back(current);
                break;
            case 'C':
                if (!ArityMatches(command, 6)) return bad();
                result.kinds.push_back(ElementKind::Cubic);
                result.points.push_back({v[0], v[1]});
                lastCubic = {v[2], v[3]};
                result.points.push_back(lastCubic);
                current = {v[4], v[5]};
                result.points.push_back(current);
                cubic = true;
                break;
            case 'S': {
                if (!ArityMatches(command, 4)) return bad();
                result.kinds.push_back(ElementKind::Cubic);
                result.points.push_back(cubicBefore ? Reflect(lastCubic, current) : current);
                lastCubic = {v[0], v[1]};
                result.points.push_back(lastCubic);
                current = {v[2], v[3]};
                result.points.push_back(current);
                cubic = true;
                break;
            }
            case 'Q':
                if (!ArityMatches(command, 4)) return bad();
                result.kinds.push_back(ElementKind::Quad);
                lastQuad = {v[0], v[1]};
                result.points.push_back(lastQuad);
                current = {v[2], v[3]};
                result.points.push_back(current);
                quad = true;
                break;
            case 'T':
                if (!ArityMatches(command, 2)) return bad();
                result.kinds.push_back(ElementKind::Quad);
                lastQuad = quadBefore ? Reflect(lastQuad, current) : current;
                result.points.push_back(lastQuad);
                current = {v[0], v[1]};
                result.points.push_back(current);
                quad = true;
                break;
            case 'Z':
                if (!ArityMatches(command, 0)) return bad();
                result.kinds.push_back(ElementKind::Close);
                current = start;
                break;
            default:
                if (error != nullptr) *error = std::string("unknown path command ") + command.letter;
                return false;
        }
        cubicBefore = cubic;
        quadBefore = quad;
    }
    *normalized = std::move(result);
    return true;
}

//@re D CoreUI +[CUIVectorGlyphMutator pathForScalars:andTransform:]
bool Mix(const GlyphPath& regular, const GlyphPath& ultralight, const GlyphPath& black, const GlyphScalars& scalars,
         GlyphPath* mixed, std::string* error) {
    // deltaArrayFrom:to: asserts equal point counts; the elements are rebuilt from the regular path's kinds.
    if (regular.kinds != ultralight.kinds || regular.kinds != black.kinds || regular.points.size() != ultralight.points.size() ||
        regular.points.size() != black.points.size()) {
        if (error != nullptr) *error = "the masters do not agree in path elements";
        return false;
    }
    GlyphPath result;
    result.kinds = regular.kinds;
    result.points.reserve(regular.points.size());
    for (std::size_t i = 0; i < regular.points.size(); ++i) {
        const Point& r = regular.points[i];
        const Point& u = ultralight.points[i];
        const Point& b = black.points[i];
        result.points.push_back({scalars.size * Weighted(r.x, u.x, b.x, scalars), scalars.size * Weighted(r.y, u.y, b.y, scalars)});
    }
    *mixed = std::move(result);
    return true;
}

//@own: the mix of the three masters into layers and mixed metrics; the selection that picks interpolation over a stored rendition is not reproduced
bool MixGlyph(const SymbolOutline& outline, const GlyphScalars& scalars, MixedGlyph* glyph, std::string* error, bool strokes) {
    const OutlineMaster* ultralight = outline.Master(1);
    const OutlineMaster* regular = outline.Master(4);
    const OutlineMaster* black = outline.Master(9);
    if (ultralight == nullptr || regular == nullptr || black == nullptr) {
        if (error != nullptr) *error = "the outline lacks one of the ultralight, regular and black masters";
        return false;
    }
    const auto flatten = [](const OutlineMaster& master) {
        std::vector<const OutlinePath*> paths;
        for (const OutlineGroup& group : master.groups) {
            for (const OutlinePath& path : group.paths) paths.push_back(&path);
        }
        return paths;
    };
    const std::vector<const OutlinePath*> r = flatten(*regular), u = flatten(*ultralight), b = flatten(*black);
    if (r.size() != u.size() || r.size() != b.size()) {
        if (error != nullptr) *error = "the masters do not have the same number of layers";
        return false;
    }
    MixedGlyph result;
    for (std::size_t i = 0; i < r.size(); ++i) {
        GlyphPath nr, nu, nb;
        if (!Normalize(*r[i], &nr, error) || !Normalize(*u[i], &nu, error) || !Normalize(*b[i], &nb, error)) return false;
        GlyphLayer layer;
        if (!Mix(nr, nu, nb, scalars, &layer.path, error)) return false;
        for (const auto& [property, value] : r[i]->styles) {
            if (property == "-sfsymbols-clear-behind" && value == "true") layer.clearBehind = true;
            if (property == "opacity") layer.opacity = std::stod(value);
            if (property == "-sfsymbols-variable-threshold") layer.threshold = std::stod(value);
            if (property == "-sfsymbols-motion-group") layer.motionGroup = std::stoi(value);
            if (property == "-sfsymbols-layer-tags") {
                std::istringstream words(value);
                for (std::string tag; words >> tag;) layer.tags.push_back(tag);
            }
        }
        layer.level = LevelOf(*r[i]);
        std::vector<StrokeKeyframe> kr, ku, kb;
        if (strokes && ReadStrokeKeyframes(r[i]->strokeKeyframes, &kr) && ReadStrokeKeyframes(u[i]->strokeKeyframes, &ku) && ReadStrokeKeyframes(b[i]->strokeKeyframes, &kb))
            layer.stroke = MixStrokeKeyframes(kr, ku, kb, nr, nu, nb, layer.path, scalars.ultralight, scalars.black);
        result.layers.push_back(std::move(layer));
    }
    const auto mix = [&](double (*field)(const OutlineMaster&)) {
        return scalars.size * Weighted(field(*regular), field(*ultralight), field(*black), scalars);
    };
    result.canvasWidth = mix([](const OutlineMaster& m) { return m.viewBox[2]; });
    result.canvasHeight = mix([](const OutlineMaster& m) { return m.viewBox[3]; });
    result.insetLeft = mix([](const OutlineMaster& m) { return static_cast<double>(m.metrics.insetLeft); });
    result.insetBottom = mix([](const OutlineMaster& m) { return static_cast<double>(m.metrics.insetBottom); });
    result.insetRight = mix([](const OutlineMaster& m) { return static_cast<double>(m.metrics.insetRight); });
    result.insetTop = mix([](const OutlineMaster& m) { return static_cast<double>(m.metrics.insetTop); });
    result.referencePointSize = regular->metrics.standardPointSize;
    // The baseline carries the size transform's offset; the cap height is the weighted sum with no size scale.
    const double offset = scalars.size * SizeOffsetSlope - SizeOffsetSlope;
    result.baseline = mix([](const OutlineMaster& m) { return static_cast<double>(m.metrics.baseline); }) - offset * result.referencePointSize;
    result.capline = Weighted(regular->metrics.capline, ultralight->metrics.capline, black->metrics.capline, scalars);
    // -[CUINamedVectorGlyph metricCenter]: the middle of the advance and of the cap height over the baseline, mixed and scaled without the
    // baseline's offset.
    result.metricCenter = {mix([](const OutlineMaster& m) { return (m.metrics.insetRight + m.viewBox[2] - m.metrics.insetLeft) * 0.5; }),
                           result.canvasHeight - mix([](const OutlineMaster& m) { return m.metrics.capline * 0.5 + m.metrics.baseline; })};
    // NS_needsHorizontalFlipForRequestedLayoutDirection: the glyph over, its margins with it.
    if (outline.mirrored) {
        for (GlyphLayer& layer : result.layers)
            for (Point& point : layer.path.points) point.x = result.canvasWidth - point.x;
        std::swap(result.insetLeft, result.insetRight);
        result.metricCenter.x = result.canvasWidth - result.metricCenter.x;
    }
    *glyph = std::move(result);
    return true;
}

//@re D CoreUI -[CUINamedVectorGlyph contentBounds]
GlyphLayout LayoutGlyph(const MixedGlyph& glyph, double scale, double pointSizeRatio) {
    GlyphLayout layout;
    layout.pointSizeRatio = pointSizeRatio;
    layout.baselineOffset = RoundToPixel(glyph.baseline * pointSizeRatio, scale);
    layout.capHeight = RoundToPixel(glyph.capline * pointSizeRatio, scale);
    layout.alignmentOrigin = {RoundToPixel(glyph.insetLeft * pointSizeRatio, scale), RoundToPixel(glyph.insetBottom * pointSizeRatio, scale)};
    layout.alignmentSize = {CeilToPixel(glyph.canvasWidth * pointSizeRatio, scale), CeilToPixel(glyph.canvasHeight * pointSizeRatio, scale)};
    layout.content = {RoundToPixel(glyph.insetRight * pointSizeRatio, scale) + layout.alignmentSize.width +
                          RoundToPixel(glyph.insetLeft * pointSizeRatio, scale),
                      RoundToPixel(glyph.insetBottom * pointSizeRatio, scale) + layout.alignmentSize.height +
                          RoundToPixel(glyph.insetTop * pointSizeRatio, scale)};
    // The note places the canvas at (left, bottom) in the content bounds: what the rounding leaves over is above it. The menu bar's wifi and
    // switch.2 on macOS 27.0 sit there, to a twentieth of a pixel.
    layout.canvasOrigin = {layout.alignmentOrigin.x, layout.content.height - layout.alignmentOrigin.y - glyph.canvasHeight * pointSizeRatio};
    return layout;
}

//@own: filling the layers with FreeType's smooth rasterizer (non-zero winding, 256-level coverage); the antialiasing CoreGraphics applies is unread
Image RasterizeLayers(std::span<const LayerMix> layers, Size size, double pointSizeRatio, double scale, const Color& color) {
    const int width = static_cast<int>(std::lround(size.width * scale));
    const int height = static_cast<int>(std::lround(size.height * scale));
    Image image = Image::Make(width, height);
    FT_Library library = nullptr;
    if (FT_Init_FreeType(&library) != 0) return image;
    std::array<std::vector<unsigned char>, 2> coverage;
    // Whether anything of the side is there; its coverage alone, without its opacity.
    const auto cover = [&](const LayerMix::Side& side, std::vector<unsigned char>& into) {
        const LayerState& state = side.state;
        if (state.opacity <= 0.0 || side.weight <= 0.0) return false;
        const MixedGlyph& glyph = *side.glyph;
        const GlyphLayer& layer = glyph.layers[side.layer];
        const bool whole = state.scale == 1.0 && state.contentScale == 1.0 && state.strokeBegin == 0.0 && state.strokeEnd == 1.0;
        GlyphPath moved;
        if (!whole) {
            moved = Scaled(ClipStroke(layer.path, layer.stroke, state.strokeBegin, state.strokeEnd), glyph.metricCenter, state.scale);
            if (state.contentScale != 1.0) {
                const Point middle{(glyph.canvasWidth + glyph.insetRight - glyph.insetLeft) * 0.5, (glyph.canvasHeight + glyph.insetBottom - glyph.insetTop) * 0.5};
                moved = Scaled(std::move(moved), middle, state.contentScale);
            }
        }
        FtOutline outline;
        BuildOutline(whole ? layer.path : moved, scale * pointSizeRatio, {side.canvas.x * scale, side.canvas.y * scale}, height, &outline);
        into.assign(static_cast<std::size_t>(width) * height, static_cast<unsigned char>(0));
        FT_Bitmap bitmap{};
        bitmap.rows = static_cast<unsigned>(height);
        bitmap.width = static_cast<unsigned>(width);
        bitmap.pitch = width;
        bitmap.buffer = into.data();
        bitmap.num_grays = 256;
        bitmap.pixel_mode = FT_PIXEL_MODE_GRAY;
        return FT_Outline_Get_Bitmap(library, &outline.outline, &bitmap) == 0;
    };
    for (const LayerMix& mix : layers) {
        const std::array<bool, 2> there{cover(mix.from, coverage[0]), mix.to && cover(*mix.to, coverage[1])};
        if (!there[0] && !there[1]) continue;
        const auto weight = [&](std::size_t i) {
            const LayerMix::Side& side = i == 0 ? mix.from : *mix.to;
            return there[i] ? static_cast<float>(side.state.opacity * side.weight) : 0.0f;
        };
        const auto own = [&](std::size_t i) {
            const LayerMix::Side& side = i == 0 ? mix.from : *mix.to;
            return there[i] ? static_cast<float>(side.glyph->layers[side.layer].opacity) : 0.0f;
        };
        const float weights[2]{weight(0), weight(1)}, opacities[2]{own(0), own(1)};
        const bool clears = mix.from.glyph->layers[mix.from.layer].clearBehind;
        for (int y = 0; y < height; ++y) {
            for (int x = 0; x < width; ++x) {
                float taken = 0.0f, alpha = 0.0f;
                for (std::size_t i = 0; i < 2; ++i) {
                    if (!there[i]) continue;
                    const float c = coverage[i][static_cast<std::size_t>(y) * width + x] / 255.0f * weights[i];
                    taken += c, alpha += c * color.a * opacities[i];
                }
                if (taken == 0.0f) continue;
                float* pixel = image.Pixel(x, y);
                // Copy of the clear colour, weighted by the layer's coverage.
                if (clears) {
                    for (int channel = 0; channel < 4; ++channel) pixel[channel] *= 1.0f - taken;
                }
                const float inverse = 1.0f - alpha;
                pixel[0] = color.r * alpha + pixel[0] * inverse;
                pixel[1] = color.g * alpha + pixel[1] * inverse;
                pixel[2] = color.b * alpha + pixel[2] * inverse;
                pixel[3] = alpha + pixel[3] * inverse;
            }
        }
    }
    FT_Done_FreeType(library);
    return image;
}

//@own: a glyph's own layers in its content box
Image RasterizeGlyph(const MixedGlyph& glyph, const GlyphLayout& layout, double scale, const Color& color, std::span<const LayerState> states) {
    std::vector<LayerMix> layers;
    for (std::size_t i = 0; i < glyph.layers.size(); ++i) layers.push_back({{&glyph, i, layout.canvasOrigin, i < states.size() ? states[i] : LayerState{}}, {}});
    return RasterizeLayers(layers, layout.content, layout.pointSizeRatio, scale, color);
}

} // namespace Glassier::Symbol
