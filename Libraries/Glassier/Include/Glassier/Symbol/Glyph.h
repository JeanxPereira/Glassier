#pragma once

#include <Glassier/Symbol/Outline.h>
#include <Glassier/Symbol/StrokeClip.h>
#include <Glassier/Types.h>

#include <limits>
#include <optional>
#include <span>
#include <string>
#include <vector>

// A system symbol as CoreUI hands it to SwiftUI: the three masters mixed to one weight and size
// (CUIVectorGlyphMutator), the Image.LayoutMetrics derived from the mixed metrics, and the layers
// filled into pixels. Notes: CoreUI\SymbolGlyph.md, SwiftUICore\ImageLayout.md.
namespace Glassier::Symbol {

// A CGPath as the mutator mixes it: the elements in order and the points they consume (move 1, line 1,
// quad 2, cubic 3, close 0), in canvas units, y down.
enum class ElementKind : char { Move, Line, Quad, Cubic, Close };

struct GlyphPath {
    std::vector<ElementKind> kinds;
    std::vector<Point> points;
};

// The mutator's scalars for one (size, weight) request: the continuous size that scales every point and
// the weights of the ultralight and black masters in the mix.
struct GlyphScalars {
    double size{};
    double ultralight{};
    double black{};
    bool operator==(const GlyphScalars&) const = default;
};

// Large (glyph size 3, continuous size 1.647) and medium (glyph size 2, continuous size 1.276) at regular weight (0.0): the
// rows of the mutator's table this build reads (CoreUI SymbolGlyph.md, "Mutator scalars").
//@re D CoreUI +[CUIVectorGlyphMutator _interpolationData]
inline constexpr GlyphScalars LargeRegularScalars{1.647, 0.3697913043478261, 0.0};
// Large at medium weight (0.23): the 1.647 dictionary's fifth entry (0x18f263518).
//@re D CoreUI +[CUIVectorGlyphMutator _interpolationData]
inline constexpr GlyphScalars LargeMediumScalars{1.647, 0.30034952162225337, 0.13072859799999997};
// Large at semibold weight (0.3): the 1.647 dictionary's sixth entry.
//@re D CoreUI +[CUIVectorGlyphMutator _interpolationData]
inline constexpr GlyphScalars LargeSemiboldScalars{1.647, 0.24711082153264766, 0.2309538564666666};
//@re D CoreUI +[CUIVectorGlyphMutator _interpolationData]
inline constexpr GlyphScalars MediumRegularScalars{1.276, 0.18209370032725572, 0.0};
// Medium (continuous size 1.276) at medium weight (0.23): the row the toolbar search field's symbols take
// (valueWithDeltaScalars: in the 1.276 dictionary of 0x18f262cb8).
//@re D CoreUI +[CUIVectorGlyphMutator _interpolationData]
inline constexpr GlyphScalars MediumMediumScalars{1.276, 0.14843750853532175, 0.1649529780564263};

// Medium at light weight (-0.4): the 1.276 dictionary's third entry (0x18f327cb0).
//@re D CoreUI +[CUIVectorGlyphMutator _interpolationData]
inline constexpr GlyphScalars MediumLightScalars{1.276, 0.47740059163160353, 0.0};
// The rest of the 1.276 and 1.0 rows a control's symbols take: semibold (0.3), bold (0.4) and heavy (0.56) at medium, semibold at small.
//@re D CoreUI +[CUIVectorGlyphMutator _interpolationData]
inline constexpr GlyphScalars MediumSemiboldScalars{1.276, 0.12263442816150573, 0.29141692789968648};
//@re D CoreUI +[CUIVectorGlyphMutator _interpolationData]
inline constexpr GlyphScalars MediumBoldScalars{1.276, 0.088604278682994767, 0.45820271682340646};
//@re D CoreUI +[CUIVectorGlyphMutator _interpolationData]
inline constexpr GlyphScalars MediumHeavyScalars{1.276, 0.039241864054824986, 0.70013375130616506};
//@re D CoreUI +[CUIVectorGlyphMutator _interpolationData]
inline constexpr GlyphScalars SmallSemiboldScalars{1.0, 0.0, 0.318};
// Small at regular weight is the regular master itself.
//@re D CoreUI +[CUIVectorGlyphMutator _interpolationData]
inline constexpr GlyphScalars SmallRegularScalars{1.0, 0.0, 0.0};

// The point count and kinds of a path of the SVG commands of a master, as CGPath would hold it:
// S as C with the mirrored control, T as Q likewise, H and V as lines. A letter that is not an SVG command
// leaves *error set and returns false.
bool Normalize(const OutlinePath& path, GlyphPath* normalized, std::string* error);

// P' = scale * (P_reg + sU * (P_ul - P_reg) + sB * (P_bk - P_reg)) for every point. False, with the reason,
// when the three paths do not agree in element kinds.
bool Mix(const GlyphPath& regular, const GlyphPath& ultralight, const GlyphPath& black, const GlyphScalars& scalars,
         GlyphPath* mixed, std::string* error);

struct GlyphLayer {
    GlyphPath path;
    // `-sfsymbols-clear-behind`: the layer erases what is drawn under it.
    bool clearBehind{};
    // The SVG `opacity` the layer's classes declare (square.and.arrow.up's layer 1: 0, an eraser that draws nothing).
    double opacity = 1.0;
    // `-sfsymbols-variable-threshold`: the layer is lit by a variable value above it, always without one.
    double threshold = -std::numeric_limits<double>::infinity();
    // Its hierarchical level: 0 primary, 1 secondary, 2 tertiary, 3 quaternary.
    int level = 0;
    // `-sfsymbols-motion-group`: the layers of one number move together.
    int motionGroup = 0;
    // `-sfsymbols-layer-tags`: what the layer is of the symbol, `_slash` and `_badge` among them.
    std::vector<std::string> tags;
    // How it is drawn as a stroke; empty for one that is not, or when MixGlyph was not asked for it.
    std::vector<StrokeKeyframe> stroke;
};

// The glyph at one (size, weight): its layers and the mixed metrics, before any rounding to a scale.
struct MixedGlyph {
    std::vector<GlyphLayer> layers;
    double canvasWidth{}, canvasHeight{};
    double insetLeft{}, insetBottom{}, insetRight{}, insetTop{};
    double baseline{};          // the interpolated baseline, size offset applied, before the requested-size ratio
    double capline{};
    double referencePointSize{};
    Point metricCenter;         // what a layer scales about, in the canvas, y down
};

// Mixes the ultralight (glyphWeight 1), regular (4) and black (9) masters of `outline`; `strokes`: their stroke keyframes too, which only an
// animation needs.
bool MixGlyph(const SymbolOutline& outline, const GlyphScalars& scalars, MixedGlyph* glyph, std::string* error, bool strokes = false);

// Image.LayoutMetrics of the glyph at a display scale (device pixels per point), newest semantics, no flip:
// baseline and cap height rounded to the pixel, the alignment rect and the content bounds.
struct GlyphLayout {
    double baselineOffset{}, capHeight{};
    Size content;
    Point alignmentOrigin;
    Size alignmentSize;
    // Where the canvas (the viewBox, scaled) sits in the content box, y down.
    Point canvasOrigin;
    double pointSizeRatio = 1.0;   // the scale of the glyph's layers
};

// `pointSizeRatio` is the requested point size over the reference point size.
GlyphLayout LayoutGlyph(const MixedGlyph& glyph, double scale, double pointSizeRatio);

// The opacity a hierarchical level takes of the colour, RenderBox's when nobody sets them.
double HierarchicalSymbolOpacity(int level);

// What an animation has made of a layer: its opacity, its scale about the metric centre, another about the middle of the content bounds, and
// the part of its stroke that is there.
struct LayerState {
    double opacity = 1.0;
    double scale = 1.0;
    double contentScale = 1.0;
    double strokeBegin = 0.0, strokeEnd = 1.0;
};

// The layers filled (non-zero winding, coverage antialiased) into the content box at `scale`: layers in order, a
// clear-behind layer first erasing what lies under its coverage. Premultiplied, `color` straight alpha. `states`: one a layer, or none.
Image RasterizeGlyph(const MixedGlyph& glyph, const GlyphLayout& layout, double scale, const Color& color, std::span<const LayerState> states = {});

// A layer of one glyph on its way to be one of another: both filled as one, each by its weight. A layer that has no pair is `from` alone.
struct LayerMix {
    struct Side {
        const MixedGlyph* glyph = nullptr;
        std::size_t layer = 0;
        Point canvas;   // where the glyph's canvas begins in the picture, points
        LayerState state;
        double weight = 1.0;
    };
    Side from;
    std::optional<Side> to;
};
// The same picture of layers of several glyphs, `size` in points, their paths at `pointSizeRatio`.
Image RasterizeLayers(std::span<const LayerMix> layers, Size size, double pointSizeRatio, double scale, const Color& color);

} // namespace Glassier::Symbol
