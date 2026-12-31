#pragma once

// A layer's own drawing as 26B131 has it (Glassier-Evidence Notes/QuartzCore/RenderLayerGraph26B131.md §Layer
// primitives, NinePartRect26B131.md, ContentsGeometry26B131.md): rounded and continuous corners as coverage functions of
// the uber fragment, the background colour, and a contents image placed by gravity, contentsRect and contentsScale,
// clipped to the corners by the rounded-image form. Everything draws into the frame's current surface.

#include "Material/Filter/OnePartRect.h"
#include <Glassier/Material/Transform.h>

#include <cstdint>

namespace Glassier::Render {

namespace F = Material::Filter;

class Frame;
class Texture;
struct ShadowProfile;

// The continuous corner's reach over its radius: 1.528665 (0x3FF875696E58A32F).
double ContinuousReach();
// A supercircle's parameter for one axis: clamp(2.8915570351735034 - 1.4457785175867517 * side / reach, 0, 1).
float SupercircleParameter(double side, double reach);

// fill_round_rect: the rectangle with corners of radius (rx, ry), those of `mask` rounded (1 min-x min-y, 2 max-x
// min-y, 4 min-x max-y, 8 max-x max-y), `curve` 0 circular, 1 continuous, 2 and 3 the ID0 and ID1 supercircles.
void FillRoundRect(Frame& frame, const F::RectState& state, double rx, double ry, unsigned mask, unsigned curve);

// stroke_round_rect: the rectangle's border of `width` inside its edge, corners of `radius` (`mask`, `curve` as above).
void StrokeRoundRect(Frame& frame, const F::RectState& state, double radius, double width, unsigned mask, unsigned curve);

// fill_round_rect_tex: the texture bound on unit 0 through the same corners, `q` its coordinates; `rect`, when given,
// the rectangle the grid is cut to (clip_nine_part_rect).
void FillRoundRectTex(Frame& frame, const F::RectState& state, double rx, double ry, const float q[4], unsigned mask,
                      unsigned curve, const F::Rect* rect);

// clip_nine_part_rect: the grid cut to `rect`, its coordinates moved in proportion; false when they miss.
bool ClipNinePartRect(double xs[4], double ys[4], float* s, float* t, float* u, float* v, const F::Rect& rect);

// What the primitives read of the frame's L record, its layer and its gstate.
struct LayerPaint {
    F::Rect bounds;                        // Layer+72
    const F::Transform* transform = nullptr;   // the gstate's transform
    std::uint64_t gstateColor = 0x3C003C003C003C00ull;   // gstate+32: four halves, the opacity in it
    std::uint8_t edgeMask = 0;             // L+41
    float backgroundColor[4] {};           // Layer+16..+28, premultiplied
    bool hasBackground = false;            // L flag 0x20
    float cornerRadius = 0.0f;             // Ext+256; the NaN 0x7FE00000 is half the shorter side
    std::uint8_t maskedCorners = 15;       // Layer+42 & 0xF
    std::uint8_t cornerCurve = 0;          // Layer+44 & 3
    bool cornersCutByMaskCorners = false;  // the top node's +242 & 0x40
    float borderWidth = 0.0f;              // Ext+264
    float borderColor[4] {};               // Ext+268..+283, premultiplied
    float borderOffset = 0.0f;             // Ext+260
    bool borderOutset = false;             // L flag 0x1, a separated layer, or the top node cutting corners: grown by 1
    bool borderPattern = false;            // Ext+128
    Texture* shadow = nullptr;             // the image of its shadow (L flag 0x1000), over `shadowRect` before the offset
    F::Rect shadowRect;
    const ShadowProfile* shadowProfile = nullptr;   // instead of an image, the shape large beside its blur
    float shadowColor[4] {};               // Ext+224..+239
    float shadowOffset[2] {};              // Ext+244
    std::uint8_t shadowOpacity = 0;        // Layer+37
};

// render_background's colour step (render_solid_background): the colour, the cull, the blend bit, the rect state and
// the rounded draw. The gstate's clip is the frame's.
void RenderSolidBackground(Frame& frame, const LayerPaint& layer);

// render_shadow_path for a shadow of a known shape, before the background colour: its image (Shadow.h) over its rectangle moved by
// the offset, linear, in the shadow's colour times its opacity and the gstate's.
void RenderShadowPath(Frame& frame, const LayerPaint& layer);

// render_border: the border over the sublayers (render_solid_background's head, the outset and the offset, the cull,
// stroke_round_rect). The gstate's clip is the frame's.
void RenderBorder(Frame& frame, const LayerPaint& layer);

// What ContentsGeometry reads for a plain contents image.
struct ContentsPaint {
    Texture* texture = nullptr;
    int width = 0, height = 0;             // the texture's size in texels
    double contentsScale = 1.0;            // Ext+328
    bool hasContentsRect = false;
    double contentsRect[4] {0, 0, 1, 1};   // Ext+40: (minX, minY, maxX, maxY)
    std::uint8_t gravity = 9;              // flags A bits 12..15
    bool contentsOpaque = false;           // flags A bit 52
    bool alignsToPixels = false;           // flags A bit 51
    bool masksToBounds = false;            // flags A bit 40
    bool roundedImageFlags = false;        // the L flags & 0x8300007FE0 are 0x100
    std::uint8_t minificationFilter = 1, magnificationFilter = 1;   // flags A bits 0..3, 4..7
    float lodBias = 0.0f;                  // Ext+336
    float multiplyColor[4] {1, 1, 1, 1};   // Ext+308
    // bind_image_impl's out pair is flipped in t when the geometry's 0x200 (Context+1024 bit 1, tree node +24 bit 0)
    // being clear differs from the retained image's flag 0x800.
    bool flipBit = false;
    bool imageFlag800 = false;
    // contentsCenter (Ext+48, flags B bit 19): (minX, minY, maxX, maxY) in the unit square, and contentsScaling repeat (flags A bit 50).
    bool hasContentsCenter = false;
    double contentsCenter[4] {0, 0, 1, 1};
    bool literalContentsCenter = false;
    bool repeat = false;
};

// CA::OGL::ContentsGeometry: where a contents image lands and the part of it drawn.
struct ContentsGeometry {
    F::Rect source, keptSource;            // in contents points: what is drawn, and the whole image
    F::Bounds destination;                 // the image on the target, rounded out (compute_contents_dod)
    F::Transform placed;                   // from contents points to the target
    std::uint32_t flags = 0;               // the rect state's bits, 0x80 opaque, 0x100 a contentsRect, 0x200 the flip
    bool coordinatesSet = false;
    float coordinates[4] {0, 0, 1, 1};
    bool rounded = false;                  // +490 bit 0: the rounded-image form, `unit` and `radius` its own
    float unit[4] {};
    double radius[2] {};
    // +337 contentsCenter applies, +344 and +360 the lower and upper edges in points, +376 the centre in the unit square.
    bool hasCenter = false;
    double centerLow[2] {}, centerHigh[2] {};
    float center[4] {};
};
ContentsGeometry GeometryOf(const LayerPaint& layer, const ContentsPaint& contents);

// A rectangle rounded out to the grid, its edges clamped as CA::Bounds::set_exterior clamps them; empty for a side that
// is zero or NaN.
F::Bounds IntegerBounds(const F::Rect& rect);

// color_matrix_function (0x18e00dff4): the texture function (`draw_state.fragment_shader`) a 4 x 5 matrix (rows R, G, B, A of
// five) is drawn with, its arguments packed at Context+176 (the frame's FunctionArguments()[0]) and, for 3 and 20, the draw
// state's colour. `a4` is the surface's opaque bit, `unpremultiplied` picks 21 over 22; `a3` (functions 4, 23, 24, 25) throws.
void ColorMatrixFunction(Frame& frame, const float matrix[20], bool a3, bool a4, bool unpremultiplied);

// concat_left: the point through `c` (row vectors, translation at 12 and 13) first, then through `a`.
F::Transform ConcatLeft(const F::Transform& a, const double c[16]);

// render_contents_background's contents: ContentsGeometry, bind_image, fill_and_unbind's plain path and the
// rounded-image form.
void RenderContents(Frame& frame, const LayerPaint& layer, const ContentsPaint& contents);
// LayerNode::apply's element branch for an element in the contents mode: the image over ContentsGeometry's quad through image
// function 46, whose float4 is (one - zero, zero, n, g) for the element's two distances. The blend is the caller's.
void RenderSdfContents(Frame& frame, const LayerPaint& layer, const ContentsPaint& contents, float zeroValueDistance, float oneValueDistance);

// The contents' rectangle in the layer's space (the source's size placed by the gravity).
F::Rect ContentsPlacement(const F::Rect& bounds, int width, int height, double contentsScale, const double contentsRect[4],
                          unsigned gravity);

} // namespace Glassier::Render
