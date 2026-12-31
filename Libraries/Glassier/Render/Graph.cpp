#include "Render/Graph.h"

#include <Glassier/Material/HighlightGroup.h>
#include <Glassier/Render/Context.h>
#include <Glassier/Render/Frame.h>
#include "Material/Tint/TintDraw.h"

#include <Glassier/Material/SdfElementGroup.h>

#include <algorithm>
#include <bit>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <string>
#include <utility>

// The build and the regions of interest; what draws is Nodes.cpp.

namespace Glassier::Render {

namespace F = Material::Filter;

namespace {

constexpr std::uint64_t kColourOne = 0x3C003C003C003C00ull;
// CA::RectTraits<int>::infinity.
constexpr Bounds kInfinite {-0x40000000, -0x40000000, 0x7FFFFFFF, 0x7FFFFFFF};

//@own: whether two integer rectangles share a pixel (prepare_layer's strict test of the renderer's rectangle)
bool Meets(const Bounds& a, const Bounds& b) {
    if (std::min(a.w, b.w) <= 0 || std::min(a.h, b.h) <= 0) return false;
    return std::min(std::int64_t {a.x} + a.w, std::int64_t {b.x} + b.w) > std::max(a.x, b.x) &&
           std::min(std::int64_t {a.y} + a.h, std::int64_t {b.y} + b.h) > std::max(a.y, b.y);
}

//@own: the intersection, its sides 0 when they miss
Bounds Meet(const Bounds& a, const Bounds& b) {
    if (!Meets(a, b)) return {a.x, a.y, 0, 0};
    const std::int32_t x = std::max(a.x, b.x), y = std::max(a.y, b.y);
    return {x, y, static_cast<std::int32_t>(std::min(std::int64_t {a.x} + a.w, std::int64_t {b.x} + b.w) - x),
            static_cast<std::int32_t>(std::min(std::int64_t {a.y} + a.h, std::int64_t {b.y} + b.h) - y)};
}

//@own: the bounding rectangle of two, an empty one left out (the union compute_dod and add_roi make)
Bounds Unite(const Bounds& a, const Bounds& b) {
    if (b.w <= 0 || b.h <= 0) return a;
    if (a.w <= 0 || a.h <= 0) return b;
    const std::int32_t x = std::min(a.x, b.x), y = std::min(a.y, b.y);
    return {x, y, static_cast<std::int32_t>(std::max(std::int64_t {a.x} + a.w, std::int64_t {b.x} + b.w) - x),
            static_cast<std::int32_t>(std::max(std::int64_t {a.y} + a.h, std::int64_t {b.y} + b.h) - y)};
}

//@own: a 2D matrix that keeps rectangles rectangles (CA::mat4_is_rectilinear)
bool Rectilinear(const double* m) { return (m[1] == 0.0 && m[4] == 0.0) || (m[0] == 0.0 && m[5] == 0.0); }

//@own: whether a transform carries a matrix that is not rectilinear
bool Turns(const F::Transform& t) { return (t.flags & F::Transform::kMatrix) != 0 && !Rectilinear(t.m); }

//@own: a float from a half
float FloatOf(std::uint16_t h) {
    const int exponent = (h >> 10) & 0x1F, mantissa = h & 0x3FF;
    const float v = exponent == 0 ? std::ldexp(static_cast<float>(mantissa), -24)
                                  : std::ldexp(static_cast<float>(mantissa | 0x400), exponent - 25);
    return (h & 0x8000) != 0 ? -v : v;
}

//@own: a half from a float of [0, 1], rounded to nearest even (FCVT)
std::uint16_t HalfOf(float value) {
    const auto f = std::bit_cast<std::uint32_t>(value);
    if (f < 0x38800000u) return static_cast<std::uint16_t>(std::nearbyint(std::ldexp(value, 24)));
    const std::uint32_t biased = f - 0x38000000u, kept = biased >> 13, rest = biased & 0x1FFFu;
    return static_cast<std::uint16_t>(kept + ((rest > 0x1000u || (rest == 0x1000u && (kept & 1u) != 0)) ? 1u : 0u));
}

// The tree node's colour word times the inherited colour: each byte times 1/255 (0x3B808081), the top byte half 0.
//@re D QuartzCore __ZN2CA3OGL19prepare_layer_imageERNS0_8RendererEPNS0_5LayerERKNS0_6GstateE
std::uint64_t Coloured(std::uint32_t word, std::uint64_t inherited) {
    if (word == 0xFFFFFFFFu) return inherited;
    std::uint64_t out = 0;
    for (int i = 0; i < 4; ++i) {
        const std::uint16_t h = HalfOf(static_cast<float>((word >> (24 - 8 * i)) & 0xFF) * std::bit_cast<float>(0x3B808081u));
        const auto under = static_cast<std::uint16_t>(inherited >> (16 * i));
        out |= std::uint64_t {inherited == kColourOne ? h : HalfOf(FloatOf(h) * FloatOf(under))} << (16 * i);
    }
    return out;
}

// The transform to the target: the frame transform, then the parent's (maybe_concatenate, or the parent's translated).
//@re D QuartzCore __ZN2CA3OGL19prepare_layer_imageERNS0_8RendererEPNS0_5LayerERKNS0_6GstateE
F::Transform ToTarget(const TreeNode& tree, const F::Transform& parent) {
    if (tree.matrix) return ConcatLeft(parent, tree.matrix->data());
    const double frame[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, tree.translation[0], tree.translation[1], 0, 1};
    return ConcatLeft(parent, frame);
}

//@own: a layer's bounds on the target
Rect OnTarget(const GraphLayer& layer) {
    Rect r = layer.fields->bounds;
    r.apply_transform(layer.transform);
    return r;
}

//@own: whether a domain is CA::RectTraits<int>::infinity's (a side of 0x3FFFFFFF or more)
bool Infinite(const Bounds& b) { return std::max(b.w, b.h) >= 0x3FFFFFFF; }

//@own: Context::raster_round_rect on a Metal context, the destination upright
Bounds Raster(const Rect& r) { return Material::SdfEffect::RasterRoundRect(r, Material::SdfEffect::kMetalRasterBias, false); }

// ShadowNode::map_bounds: the bounds in the layer's space (unapply_transform), outset by 2.8 x shadowRadius on every side when they are
// finite and not empty (empty when that leaves a side of 0 or less), moved by the shadow's offset forward (+1) or backward (-1), back to the
// target (apply_transform) and rounded out as FilterNode's are.
//@re D QuartzCore __ZN2CA3OGL10ShadowNode10map_boundsERNS_6BoundsEb
Bounds ShadowMapBounds(const LayerFields& f, const F::Transform& t, const Bounds& b, bool forward) {
    Rect r = std::max(b.w, b.h) < 0x3FFFFFFF ? Rect {double(b.x), double(b.y), double(b.w), double(b.h)}
                                              : Rect {-8.988465674311579e307, -8.988465674311579e307, std::numeric_limits<double>::max(),
                                                      std::numeric_limits<double>::max()};
    r.unapply_transform(t);
    const double reach = f.shadowRadius * -2.8;
    if (std::max(r.w, r.h) < std::numeric_limits<double>::max() && std::min(r.w, r.h) > 0.0) {
        r.x += reach, r.y += reach;
        r.w -= 2.0 * reach, r.h -= 2.0 * reach;
        if (r.w <= 0.0 || r.h <= 0.0) r.w = r.h = 0.0;
    }
    const float sign = forward ? 1.0f : -1.0f;
    r.x += static_cast<float>(f.shadowOffset[0] * sign), r.y += static_cast<float>(f.shadowOffset[1] * sign);
    r.apply_transform(t);
    if (r.w == 0.0 || r.h == 0.0 || std::isnan(r.w) || std::isnan(r.h)) return {};
    return RoundOut(r);
}

// The largest radius MaskCorners takes: the short side, half of a side where two masked corners share it.
//@re D QuartzCore __ZN2CA3OGL13prepare_layerERNS0_8RendererEPNS_6Render9LayerNodeERNS0_5LayerERKNS0_6GstateEyb
double LongestRadius(const LayerFields& f) {
    const unsigned m = f.maskedCorners & 0xFu;
    double side = std::min(f.bounds.w, f.bounds.h);
    if (m == 15 || m == 9 || m == 6) return side * 0.5;
    if ((m & 0xC) == 0xC || (m & 0x3) == 0x3) side = std::min(side, f.bounds.w * 0.5);
    if ((m & 0xA) == 0xA || (m & 0x5) == 0x5) side = std::min(side, f.bounds.h * 0.5);
    return side;
}

// What the layer itself covers: its contents, and its bounds under a background.
//@re D QuartzCore __ZN2CA3OGL9LayerNode11compute_dodERNS_6BoundsE
Bounds OwnDod(const GraphLayer& layer) {
    Bounds dod {};
    if ((layer.flags & kContents) != 0) dod = GeometryOf(PaintOf(layer), ContentsOf(layer)).destination;
    if ((layer.flags & (kBackground | kBackdropBounds | kBorder | kShadow)) != 0) {
        Rect r = (layer.flags & (kBackground | kBackdropBounds | kBorder)) != 0 ? layer.fields->bounds : Rect {};
        // Flag 0x80: the bounds outset by a positive borderOffset (a zero side leaves them be).
        const float offset = layer.fields->borderOffset;
        if ((layer.flags & kBorder) != 0 && offset > 0.0f && std::max(r.w, r.h) < std::numeric_limits<double>::max() &&
            std::min(r.w, r.h) > 0.0) {
            const double grow = static_cast<double>(offset);
            r.x -= grow, r.y -= grow;
            r.w += grow * 2.0, r.h += grow * 2.0;
            if (r.w <= 0.0 || r.h <= 0.0) r = Rect {};
        }
        // L flag 0x1000: the shadow's reach, united in the layer's space.
        if ((layer.flags & kShadow) != 0) {
            const Rect s = ShadowExtent(*layer.fields);
            if (std::min(r.w, r.h) <= 0.0) {
                r = s;
            } else if (std::min(s.w, s.h) > 0.0) {
                const double x1 = std::max(r.x + r.w, s.x + s.w), y1 = std::max(r.y + r.h, s.y + s.h);
                r.x = std::min(r.x, s.x), r.y = std::min(r.y, s.y);
                r.w = x1 - r.x, r.h = y1 - r.y;
            }
        }
        r.apply_transform(layer.transform);
        if ((layer.edgeMask & 0xF) != 0) {
            const Bounds out = IntegerBounds(r);
            r = {double(out.x), double(out.y), double(out.w), double(out.h)};
        }
        dod = Unite(dod, Raster(r));
    }
    return dod;
}

//@re D QuartzCore __ZN2CA3OGL11CombineNode13propagate_roiERKNS_6BoundsE
void AskMemoryless(Node& source) {
    if ((source.marks & (Node::kKeepsTarget | 0x10000000u)) == 0) source.requests |= Node::kMemoryless;
}

// Where a layer's clip is 1: its bounds less the radius at the top and the bottom, on the target.
//@re D QuartzCore __ZN2CA3OGL8MaskNode13propagate_roiERKNS_6BoundsE
Rect InsideOfClip(const GraphLayer& layer, const F::Transform& transform) {
    Rect inside = layer.fields->bounds;
    if (layer.radius > 0.0f && std::min(inside.w, inside.h) > 0.0) {
        const double reach = (layer.fields->cornerCurve & 3) != 0 ? layer.radius * ContinuousReach() : layer.radius;
        inside.y += reach;
        inside.h -= reach + reach;
        if (inside.h <= 0.0) return {};
    }
    inside.apply_transform(transform);
    return inside;
}

} // namespace

// Floor of the origin, ceiling of the end, clamped to [-(2^29 - 1), 2^29]; empty for a zero or NaN side.
//@re D QuartzCore __ZN2CA3OGL10FilterNode13propagate_roiERKNS_6BoundsE
Bounds RoundOut(const Rect& r) {
    if (!(r.w > 0.0) || !(r.h > 0.0)) return {};
    if (std::max(r.w, r.h) >= std::numeric_limits<double>::max()) return kInfinite;
    const auto clamp = [](double v) { return std::clamp(v, -536870911.0, 536870912.0); };
    const double x0 = clamp(std::floor(r.x)), y0 = clamp(std::floor(r.y)), x1 = clamp(std::ceil(r.x + r.w)), y1 = clamp(std::ceil(r.y + r.h));
    return {static_cast<std::int32_t>(x0), static_cast<std::int32_t>(y0), static_cast<std::int32_t>(x1 - x0), static_cast<std::int32_t>(y1 - y0)};
}

//@own: LayerPaint's fields from the records (render_solid_background reads them there)
LayerPaint PaintOf(const GraphLayer& layer) {
    LayerPaint p;
    p.bounds = layer.fields->bounds;
    p.transform = layer.layerNode->state.transform;
    p.gstateColor = layer.layerNode->state.colour;
    p.edgeMask = layer.edgeMask;
    std::copy(layer.fields->backgroundColor, layer.fields->backgroundColor + 4, p.backgroundColor);
    p.hasBackground = (layer.flags & kBackground) != 0;
    p.cornerRadius = layer.radius;
    p.maskedCorners = layer.fields->maskedCorners;
    p.cornerCurve = layer.fields->cornerCurve;
    p.cornersCutByMaskCorners = (layer.top->marks & Node::kCutsCorners) != 0;
    p.borderWidth = layer.fields->borderWidth;
    std::copy(layer.fields->borderColor, layer.fields->borderColor + 4, p.borderColor);
    p.borderOffset = layer.fields->borderOffset;
    p.borderOutset = (layer.flags & kNeedsClipMask) != 0 || p.cornersCutByMaskCorners;
    if ((layer.flags & kShadow) != 0) {
        p.shadow = layer.shadow.texture;
        p.shadowProfile = layer.shadow.profile ? &*layer.shadow.profile : nullptr;
        p.shadowRect = layer.shadow.rect;
        std::copy(layer.fields->shadowColor, layer.fields->shadowColor + 4, p.shadowColor);
        p.shadowOffset[0] = layer.fields->shadowOffset[0], p.shadowOffset[1] = layer.fields->shadowOffset[1];
        p.shadowOpacity = layer.fields->shadowOpacity;
    }
    return p;
}

// A texture's row 0 is the top of the contents: the image's flag 0x800 with the geometry's flip clear.
// ImageFilter (the layer's minification and magnification filters) to the TextureFilter bind_surface takes
// (texture_filter(ImageFilter)::filters, 0x18e1039c8: 00 01 02 03 0b 00 05 06 08 0a 09; 1 above 10).
//@re D QuartzCore __ZN2CA3OGL19prepare_layer_imageERNS0_8RendererEPNS0_5LayerERKNS0_6GstateE
std::uint8_t TextureFilterOf(unsigned imageFilter) {
    constexpr std::uint8_t kFilters[11] = {0x00, 0x01, 0x02, 0x03, 0x0B, 0x00, 0x05, 0x06, 0x08, 0x0A, 0x09};
    return imageFilter > 10 ? std::uint8_t {1} : kFilters[imageFilter];
}

//@own: ContentsPaint's fields from the records (ContentsGeometry reads them there)
ContentsPaint ContentsOf(const GraphLayer& layer) {
    const LayerFields& f = *layer.fields;
    ContentsPaint p;
    p.texture = layer.tree->contents;
    p.width = f.contentsWidth, p.height = f.contentsHeight;
    p.contentsScale = f.contentsScale;
    std::copy(f.contentsRect, f.contentsRect + 4, p.contentsRect);
    p.hasContentsRect = f.contentsRect[0] != 0.0 || f.contentsRect[1] != 0.0 || f.contentsRect[2] != 1.0 || f.contentsRect[3] != 1.0;
    p.gravity = static_cast<std::uint8_t>(f.contentsGravity);
    p.contentsOpaque = f.contentsOpaque;
    p.alignsToPixels = f.contentsAlignsToPixels;
    p.masksToBounds = f.masksToBounds;
    p.roundedImageFlags = (layer.flags & 0x8300007FE0ull) == kContents;
    p.minificationFilter = TextureFilterOf(static_cast<unsigned>(f.minificationFilter));
    p.magnificationFilter = TextureFilterOf(static_cast<unsigned>(f.magnificationFilter));
    p.lodBias = f.minificationFilterBias;
    p.hasContentsCenter = f.hasContentsCenter;
    std::copy(f.contentsCenter, f.contentsCenter + 4, p.contentsCenter);
    p.literalContentsCenter = f.literalContentsCenter;
    std::copy(f.contentsMultiplyColor, f.contentsMultiplyColor + 4, p.multiplyColor);
    p.imageFlag800 = true;
    return p;
}

// The root gstate Renderer::render makes: the identity, colour 1 (0x3C003C003C003C00 at 0x18de05d1c), the clip, and word
// 0x503 (0x18de05d58): blend 3, 0x100 (the opaque layers in front cut the clip behind) and 0x400 (a draw whose blend
// leaves what lies outside its quad clears it).
//@re D QuartzCore __ZN2CA3OGL8Renderer6renderEPKNS_6Render6UpdateEmPNS_13CASharedEventE
void Graph::Prepare(std::span<TreeNode* const> roots, const Region& clip) {
    identity_ = {};
    identity_.m[0] = identity_.m[5] = identity_.m[10] = identity_.m[15] = 1.0;
    NodeState state;
    state.transform = device_ != nullptr ? device_ : &identity_;   // Renderer + 0x38 (0x18de05d44)
    state.clip = clip;
    state.clipSet = true;
    state.word = 0x503;
    roots_ = PrepareLayersRoi(PrepareLayers(roots, nullptr, state), state);
}

//@re D QuartzCore __ZN2CA3OGL8Renderer11alloc_layerEPNS_6Render9LayerNodeERNS0_5LayerERKNS0_6GstateE
GraphLayer* Graph::AllocLayer(TreeNode& tree, GraphLayer* parent, const NodeState& state) {
    GraphLayer& layer = layers_.emplace_back();
    layer.parent = parent;
    layer.tree = &tree;
    layer.fields = &tree.layer->fields;
    layer.edgeMask = layer.fields->allowsEdgeAntialiasing && (tree.flags & 0x100) == 0 ? 0xFF : 0;
    if (parent != nullptr) {
        layer.inner = parent->inner, layer.outer = parent->outer;
        layer.owner = parent->owner;
    }
    if (layer.owner != nullptr) layer.flags = kNoFilters;
    Node& node = nodes_.emplace_back();
    node.kind = NodeKind::Layer;
    node.layer = &layer;
    // ImagingNode::ImagingNode (0x18dfb9a60): RGBA16Float (0x1F) for a layer with an owner.
    if (layer.owner != nullptr) node.requests = 0x1F;
    node.state.colour = state.colour;
    node.state.word = (state.word & 0x500u) | 3u;
    layer.layerNode = layer.top = &node;
    return &layer;
}

// A node over others: the parent state's transform, colour 1, blend 1. Its clip is its first ROI (init_roi clears it).
//@re D QuartzCore __ZN2CA3OGL12combine_nodeERNS0_8RendererEPNS0_5LayerENS0_15TextureFunctionENS_4Vec4IfEEPKNS0_6GstateEPNS0_11ImagingNodeESC_
Node* Graph::AllocNode(NodeKind kind, GraphLayer* layer, const NodeState& parent) {
    Node& node = nodes_.emplace_back();
    node.kind = kind;
    node.layer = layer;
    node.state.transform = parent.transform;
    node.state.word = (parent.word & 0x500u) | 1u;
    return &node;
}

//@re D QuartzCore __ZN2CA3OGL12combine_nodeERNS0_8RendererEPNS0_5LayerENS0_15TextureFunctionENS_4Vec4IfEEPKNS0_6GstateEPNS0_11ImagingNodeESC_
Node* Graph::CombineOf(GraphLayer* layer, std::uint8_t function, const NodeState& parent, Node* first, Node* second) {
    if (function == 6) {
        const Bounds& dod = DodOf(*second);
        if (std::min(dod.w, dod.h) <= 0) function = 3, second = nullptr;
    }
    Node* node = AllocNode(NodeKind::Combine, layer, parent);
    node->sources[0] = first, node->sources[1] = second;
    node->function = function;
    node->marks |= Node::kKeepsTarget;
    return node;
}

// The list comes front to back: each layer is linked before the ones prepared ahead of it.
//@re D QuartzCore __ZN2CA3OGL14prepare_layersERNS0_8RendererERNS0_5LayerERK13x_link_structRKNS0_6GstateEbRbSB_
std::vector<GraphLayer*> Graph::PrepareLayers(std::span<TreeNode* const> trees, GraphLayer* parent, const NodeState& state) {
    std::vector<GraphLayer*> out;
    for (TreeNode* tree : trees)
        if (GraphLayer* layer = PrepareLayer(*tree, parent, state)) out.push_back(layer);
    std::reverse(out.begin(), out.end());
    return out;
}

//@re D QuartzCore __ZN2CA3OGL13prepare_layerERNS0_8RendererEPNS_6Render9LayerNodeERNS0_5LayerERKNS0_6GstateEyb
GraphLayer* Graph::PrepareLayer(TreeNode& tree, GraphLayer* parent, const NodeState& state) {
    if (!tree.layer) return nullptr;
    if ((tree.flags & 0x18) != 0 && (tree.flags & 0x1000) == 0) return nullptr;
    if ((tree.flags & 0x81000) == 0 && !Meets(renderer_, tree.boundsOnTarget)) return nullptr;
    GraphLayer* layer = AllocLayer(tree, parent, state);
    PrepareLayerImage(*layer, state);
    PrepareClip(*layer, state);
    if ((layer->flags & (kNeedsClipMask | kHasMaskLayer)) != 0) PrepareMask(*layer, state);
    // ~835: background filters or a Core Image blend, or a blend reading the destination under a mask: the backdrop
    // path, whose BlendNode keeps the blend it was made with.
    if ((layer->flags & (kBackgroundFilters | kCiBlend)) != 0 || ((layer->flags & kReadsDestination) != 0 && tree.mask != nullptr)) {
        PrepareBackdropBlend(*layer, state);
        return layer;
    }
    layer->top->state.word = (layer->top->state.word & ~0xFFu) | layer->blend;
    layer->top->state.blendRecord = layer->blendRecord;
    return layer;
}

// The L flags, the transform, the group and the colours.
//@re D QuartzCore __ZN2CA3OGL19prepare_layer_imageERNS0_8RendererEPNS0_5LayerERKNS0_6GstateE
void Graph::PrepareLayerImage(GraphLayer& layer, const NodeState& parent) {
    const TreeNode& tree = *layer.tree;
    const LayerFields& f = *layer.fields;
    layer.transform = ToTarget(tree, *parent.transform);
    layer.layerNode->state.transform = &layer.transform;
    const bool zero = (parent.colour == 0 || tree.colour == 0) && (tree.flags >> 42 & 1) == 0;
    if (zero) {
        layer.flags |= kNothingDrawn;
    } else {
        if ((tree.colour & 0xFF) != 0xFF) layer.flags |= kTranslucent, layer.ownOpacity = true;
        if (static_cast<std::uint16_t>(parent.colour >> 48) != 0x3C00) {
            layer.flags |= kTranslucent;
            layer.parentPassedOpacity = layer.parent != nullptr && layer.parent->passesOpacity;
        }
    }
    // The subclass visitors: SDFElementLayer (0x18de37e28) and SDFLayer (0x18de37d4c).
    if (f.subclass == kSubclassSdfElement) {
        layer.flags |= kSdfElement | kSdfSubclass;
    } else if (f.subclass == kSubclassSdfLayer) {
        const F::SdfLayer& sdf = f.sdf;
        if (sdf.effect_type != F::SdfLayer::kOutput && sdf.effect_type != F::SdfLayer::kKeyFillHighlight &&
            sdf.effect_type != F::SdfLayer::kFill && sdf.effect_type != F::SdfLayer::kGradient &&
            sdf.effect_type != F::SdfLayer::kGradientContour && sdf.effect_type != F::SdfLayer::kShadow &&
            sdf.effect_type != F::SdfLayer::kGlassHighlight)
            throw std::logic_error("NOT VERIFIED: an SDF layer of effect " + std::to_string(sdf.effect_type) + " (an SDFNode) is not built");
        if (sdf.gaussian_radius > 0.0f) throw std::logic_error("NOT VERIFIED: an SDF layer's gaussianRadius (SDFGaussianNode) is not built");
        if (f.mergeElements || f.experimentalCulling)
            throw std::logic_error("NOT VERIFIED: merge_sdf_element_layers and cull_contained are not ported");
        layer.flags |= kSdfLayer;
        if (sdf.effect_type == F::SdfLayer::kOutput) layer.flags |= kNoFilters;
        const F::SdfPadding padding = F::sdf_padding(sdf);
        layer.inner = padding.inner, layer.outer = padding.outer;
        layer.owner = &layer;
        if (sdf.effect_type == F::SdfLayer::kOutput) {
            layer.layerNode->requests |= 0x10;   // ~1878: the Output layer's field is RGBA16Float
        } else {
            // ~1890-1902: the other effects' SDFNode over the LayerNode, its marks (x & 0xFFDE0000) + 0x204000.
            Node* node = AllocNode(NodeKind::Sdf, &layer, layer.top->state);
            node->sources[0] = layer.top;
            node->marks = (node->marks & 0xFFDE0000u) + 0x204000u;
            layer.top = node;
        }
    }
    layer.edgeMask &= static_cast<std::uint8_t>(0xF0u | (f.edgeAntialiasingMask & 0xFu));
    layer.radius =
        std::isnan(f.cornerRadius) ? static_cast<float>(std::min(f.bounds.w, f.bounds.h) * 0.5) : static_cast<float>(f.cornerRadius);
    if (layer.radius > 0.001f && (f.maskedCorners & 0xF) != 0) layer.flags |= kRounded;
    if (!zero) {
        const float* bg = f.backgroundColor;
        if (bg[0] != 0.0f || bg[1] != 0.0f || bg[2] != 0.0f || bg[3] != 0.0f) layer.flags |= kBackground;
        // An SDF element's contents are its field, drawn by the element branch (LayerNode::apply), not a part of the layer.
        if (tree.contents != nullptr && (tree.flags >> 24 & 2) == 0 && f.subclass != kSubclassSdfElement) layer.flags |= kContents;
        // prepare_layer_image ~735: a border with a width over 0.001 and a colour that is not all 0; the bounds path (0x80) when
        // borderPathIsBounds, else the silhouette through a ShadowNode (0x40).
        if (f.borderWidth > 0.001f && (f.borderColor[0] != 0.0f || f.borderColor[1] != 0.0f || f.borderColor[2] != 0.0f || f.borderColor[3] != 0.0f)) {
            if (!f.borderPathIsBounds)
                throw std::logic_error("NOT VERIFIED: a border drawn from the content silhouette (ShadowNode, flag 0x40), R3 LayerShadow26B131.md");
            layer.flags |= kBorder;
        }
        // ~1211-1260: a shadow, 0x1000 when its shape is known; with filters it follows the silhouette (0x800, a ShadowNode).
        if (HasShadow(f) && !f.shadowPathIsBounds) {
            layer.flags |= kSilhouetteShadow;
        } else if (HasShadow(f)) {
            if (shadows_ == nullptr) throw std::logic_error("Graph: a layer with a shadow and no ShadowCache");
            layer.shadow = shadows_->Of(f);
            layer.flags |= kShadow;
        }
        for (const TreeNode* sub : tree.sublayers) {
            if ((sub->flags & 0x2000000018ull) != 0 && (sub->flags & 0x1000) == 0) continue;
            if ((layer.flags & kSublayer) != 0) {
                layer.flags |= kSublayers;
                break;
            }
            layer.flags |= kSublayer;
        }
        // The BackdropLayer visitor (0x18de37c20): with a state whose integer bounds have both sides at least 1, an enabled
        // backdrop layer's own bounds are its node's domain (BackdropRegion26B131.md).
        // L+40 bit 3 when the record has enabled or tracksLuma (+12 & 0x500).
        if (tree.backdrop && tree.backdrop->rect.w >= 1 && tree.backdrop->rect.h >= 1) {
            if ((f.backdrop.flags & BackdropRecord::kEnabled) != 0) layer.flags |= kBackdropBounds;
            if ((f.backdrop.flags & (BackdropRecord::kEnabled | BackdropRecord::kTracksLuma)) != 0) layer.backdrop = true;
        }
        const std::uint64_t parts = layer.flags & kContentParts;
        if (parts != 0) layer.flags |= kPart;
        if ((parts & (parts - 1)) != 0) layer.flags |= kParts;
    }

    if (f.shouldRasterize) PrepareRasterization(layer);
    ReduceVibrancy(layer);
    PrepareCompositingFilter(layer);
    // A backdrop layer's blur is its group's: filter_backdrop draws the filters on the capture, and the layer draws what they leave.
    layer.filteredBackdrop = layer.backdrop && FiltersBackdrop(f);
    if (!f.filters.empty() && !layer.filteredBackdrop && (layer.flags & kNoFilters) == 0) PrepareFilterNodes(layer, parent);
    if ((layer.flags & kSilhouetteShadow) != 0) PrepareShadowNode(layer);
    // ~2028: a known shape's shadow follows the silhouette once the layer has filter records (a reduced matrix leaves none).
    if ((layer.flags & (kShadow | kFilters)) == (kShadow | kFilters))
        throw std::logic_error("NOT VERIFIED: a shadow under filters (0x1000 becomes 0x800, a ShadowNode), LayerShadow26B131.md");
    // ~2181-2202: the background filters of a layer with a parent and no 0x6000000, prepare_filters with background
    // true; any record gives 0x80000, the flag prepare_layer takes the backdrop path for (BlendAndSdfNodes26B131.md R11).
    if ((layer.flags & 0x6000000ull) == 0 && layer.parent != nullptr && !f.backgroundFilters.empty()) {
        PreparedFilters p = PrepareFilters(f.backgroundFilters, kColourOne, true);
        if (!TestSourceRequirement(p.requirement, layer.transform))
            throw std::logic_error("NOT VERIFIED: background filters in a space of their own");
        if (!p.records.empty()) {
            layer.backgroundFilters = std::move(p.records);
            layer.flags |= kBackgroundFilters;
        }
    }

    // An opacity the parent handed down, or the layer's own with allowsGroupOpacity.
    const bool groups = layer.parentPassedOpacity || (layer.ownOpacity && f.allowsGroupOpacity && (tree.flags & 0x80) == 0);
    if ((layer.flags & (kTranslucent | kParts)) == (kTranslucent | kParts) && (tree.flags >> 16 & 0x10) == 0 && groups) {
        layer.flags |= kGroup;
        layer.groupFlags |= kGroupOpacity;
    }
    // ~2237-2248: a child's blend mode (the node's 0x4000) under allowsGroupBlending (needs_destination_group is 0 on
    // Metal): the layer is a group, so the mode reaches only what is in it.
    if ((tree.flags & 0x4000) != 0 && f.allowsGroupBlending) {
        layer.flags |= kGroup;
        layer.groupFlags |= kGroupBlendModes;
    }
    // ~2273 (QuadNode26B131.md R2, the L flag 0x40000000): an opacity below 1 over a filter that does not commute with it makes the
    // layer a group, so the opacity acts after the filter; the group flag 0x400000.
    if ((~layer.flags & (kNotOpacityCommutative | kTranslucent)) == 0) {
        layer.flags |= kGroup;
        layer.groupFlags |= kGroupOpacityFilters;
    } else if ((layer.flags & kNotDiagonal) != 0) {
        // ~2279: a second test, L flag 0x400000000 with a gstate colour whose four halves are not all equal, also makes the
        // group. Which colour it reads is not settled (the parent's handed down, or the layer's own): both are checked here and
        // a colour that is not uniform in either is open.
        const auto uniform = [](std::uint64_t c) {
            return static_cast<std::uint16_t>(c) == static_cast<std::uint16_t>(c >> 16) && static_cast<std::uint16_t>(c) == static_cast<std::uint16_t>(c >> 32) &&
                   static_cast<std::uint16_t>(c) == static_cast<std::uint16_t>(c >> 48);
        };
        if (!uniform(parent.colour) || !uniform(layer.layerNode->state.colour))
            throw std::logic_error(
                "NOT VERIFIED: the colour the L flag 0x400000000 group test (prepare_layer_image ~2279) reads, QuadNode26B131.md R2 Open");
    }
    if (f.createsCompositingGroup) layer.flags |= kGroup;   // before the sover test, which keeps a group's blend
    if ((layer.flags & kPendingBlend) != 0) SoverTest(layer);
    if ((layer.flags & kGroup) != 0 && layer.rasterized) {
        RasterizeGroup(layer, parent);
    } else if ((layer.flags & kGroup) != 0) {
        Node* under = layer.top;
        Node* combine = CombineOf(&layer, 3, under->state, under, nullptr);
        combine->marks = (combine->marks & 0xFFFE0000u) | Node::kReasonGroup;
        combine->state.colour = under->state.colour;
        under->state.colour = kColourOne;
        layer.top = combine;
    } else if ((layer.flags & kTranslucent) != 0 && groups) {
        layer.passesOpacity = true;
    }
    layer.top->state.colour = Coloured(tree.colour, layer.top->state.colour);
}

// The rasterization of a shouldRasterize layer (~1436-1464 and ~1540-1625): the group flag 0x1000000, L flag 0x800000, and the
// layer's own space: its LayerNode draws under the identity (gstate word bit 8 cleared, bit 9 set) and the transform it had
// goes to the QuadNode (v189, L.kept). Only the group at rasterizationScale 1, in its own space, with nothing of the layer's
// own clip, mask, filters or subclass over it; the rest is an open seam.
//@re D QuartzCore __ZN2CA3OGL19prepare_layer_imageERNS0_8RendererEPNS0_5LayerERKNS0_6GstateE
void Graph::PrepareRasterization(GraphLayer& layer) {
    const LayerFields& f = *layer.fields;
    if (f.rasterizationPrefersDisplayCompositing)
        throw std::logic_error(
            "NOT VERIFIED: rasterizationPrefersDisplayCompositing needs update+312 / (update+196 * update+192), unread (RenderLayerGraph26B131.md "
            "group flag 0x1000000)");
    if (f.rasterizeInParentSpace)
        throw std::logic_error("NOT VERIFIED: rasterizeInParentSpace (the cache in the parent's space, prepare_layer_image ~1540-1620), RenderUpdate26B131.md Cached surfaces");
    if (f.preloadsCache)
        throw std::logic_error("NOT VERIFIED: preloadsCache (CacheNode+244 bit 0: grow_roi's whole domain, compute_dod's empty item), RenderUpdate26B131.md Cached surfaces");
    if (f.rasterizationScale != 1.0f)
        throw std::logic_error("NOT VERIFIED: a rasterizationScale other than 1 (the scaled QuadNode and the downsample filters), R7");
    if (f.masksToBounds || layer.tree->mask != nullptr || !f.filters.empty() || !f.backgroundFilters.empty() || f.compositingFilter ||
        f.subclass != 0)
        throw std::logic_error(
            "NOT VERIFIED: a rasterized layer with masksToBounds, a mask, filters, background filters, a compositing filter or a subclass "
            "(prepare_layer's clip, mask and blend steps over the group's own space), RenderUpdate26B131.md Cached surfaces");
    layer.rasterized = true;
    layer.groupFlags |= 0x1000000u;
    layer.flags |= kGroup;
    layer.kept = layer.transform;
    layer.transform = F::Transform {};
    layer.transform.m[0] = layer.transform.m[5] = layer.transform.m[10] = layer.transform.m[15] = 1.0;
    layer.layerNode->state.word = (layer.layerNode->state.word & 0xFCFFu) | 0x200u;
}

// The group of a rasterized layer (~2447-2510, ~2586-2600, ~2715): the CacheNode over the chain, keyed by the handle's number
// (a new one the first time) and seed, then the QuadNode with the transform the layer had and its two filters. The layer's
// colour moves to the QuadNode and the LayerNode draws at 1. Without a handle there is no CacheNode.
//@re D QuartzCore __ZN2CA3OGL19prepare_layer_imageERNS0_8RendererEPNS0_5LayerERKNS0_6GstateE
void Graph::RasterizeGroup(GraphLayer& layer, const NodeState& parent) {
    Node* source = layer.top;
    Node* chain = source;
    if (Handle* handle = layer.tree->handle; handle != nullptr) {
        if (handle->cacheNumber == 0) handle->cacheNumber = NextCacheId();
        Node* cache = AllocNode(NodeKind::Cache, &layer, source->state);
        cache->state = source->state;
        cache->sources[0] = source;
        cache->cacheId = {handle->cacheNumber, handle->cacheSeed};
        cache->scale = 1.0f;
        source->marks |= 0x800000u;
        cache->marks = (cache->marks & 0xFF9E0000u) | (source->marks & 0x400000u) | 0x201000u;
        chain = cache;
    }
    const LayerFields& f = *layer.fields;
    const std::uint8_t minification = TextureFilterOf(static_cast<unsigned>(f.minificationFilter));
    const std::uint8_t magnification = TextureFilterOf(static_cast<unsigned>(f.magnificationFilter));
    if (minification > 1 || magnification > 1)
        throw std::logic_error("NOT VERIFIED: a rasterized group's QuadNode under a texture filter other than nearest and linear (its sampler), QuadNode26B131.md");
    Node* quad = AllocNode(NodeKind::Quad, &layer, parent);
    quad->sources[0] = chain;
    quad->minification = minification;
    quad->magnification = magnification;
    quad->edgeMask = layer.edgeMask;
    quad->lodBias = f.minificationFilterBias;
    quad->state.transform = &layer.kept;
    // quad_node: word (word & 0xF800) | 0x401, then bit 8 from the parent gstate unless L flag 0x1000000 (never set here).
    quad->state.word = 0x401u | (parent.word & 0x100u);
    quad->marks = (quad->marks & 0xFFFE0000u) | 0x200080u;
    // ~2715: the colour of the LayerNode moves to the new top node, which draws at the opacity.
    quad->state.colour = layer.layerNode->state.colour;
    layer.layerNode->state.colour = kColourOne;
    // L flag bit 42 is toggled here (EOR #0x40000000000 at 0x18dd87ef4); nothing built reads it.
    layer.flags ^= 0x40000000000ull;
    layer.top = quad;
}

//@own: a vibrantColorMatrix filter's inputs read from its keys
Material::SdfEffect::VibrantColorMatrixFilter VibrantMatrixOf(const Filter& filter) {
    namespace S = Material::SdfEffect;
    S::VibrantColorMatrixFilter matrix;
    std::array<double, 20> numbers {};
    float floats[20];
    if (filter.values.get_floats_key("inputColorMatrix", 20, floats)) {
        for (int i = 0; i < 20; ++i) numbers[i] = floats[i];
        matrix.matrix = S::FilterColorMatrix(numbers);
    } else {
        matrix.matrix = S::FilterColorMatrix(std::nullopt);
    }
    const double clamp = filter.values.get_float_key("inputClamp", std::numeric_limits<double>::quiet_NaN());
    if (!std::isnan(clamp)) matrix.clamp = static_cast<float>(clamp);
    matrix.clampPreservesHue = filter.values.get_int_key("inputClampPreserveHue", 0) != 0;
    matrix.backdropAware = filter.values.get_int_key("inputBackdropAware", 0) != 0;
    return matrix;
}

// vibrancy_strength_reduction, inlined in prepare_layer_image before the filters (KeyFillHighlightLayer26B131.md): a lone
// enabled vibrantColorMatrix on a layer of at most one sublayer and no compositing filter becomes compositing filter 780
// (blend 43, the L+88 record), and the layer has no FilterNode (0x8000).
//@re D QuartzCore __ZN2CA3OGL19prepare_layer_imageERNS0_8RendererEPNS0_5LayerERKNS0_6GstateE
void Graph::ReduceVibrancy(GraphLayer& layer) {
    namespace S = Material::SdfEffect;
    const LayerFields& f = *layer.fields;
    if (f.filters.size() != 1 || !f.filters[0] || f.filters[0]->type != Filter::kVibrantColorMatrix) return;
    if (f.compositingFilter) throw std::logic_error("NOT VERIFIED: the vibrancy reduction under a compositing filter");
    if (f.gain < 1.0f) throw std::logic_error("NOT VERIFIED: a gain below 1 (the layer's colour scaled by it)");
    const Filter& filter = *f.filters[0];
    const S::VibrantColorMatrixFilter matrix = VibrantMatrixOf(filter);
    S::VibrancyReductionInputs inputs;
    inputs.filterCount = 1;
    inputs.sublayersAtMostOne = layer.tree->sublayers.size() <= 1;
    inputs.filterEnabled = (filter.flags & Filter::kEnabled) != 0;
    // The probe's top nodes (prepare_layers' a7): none of 0x600000 or 0x10000000, which come from masksToBounds with
    // rounded corners and shared-event contents.
    for (const TreeNode* sub : layer.tree->sublayers) {
        if (sub->layer && (sub->layer->fields.masksToBounds || sub->contents != nullptr))
            throw std::logic_error("NOT VERIFIED: the backdrop-aware reduction's probe over a clipping or drawn sublayer");
        inputs.sublayerNodeFlags.push_back(0u);
    }
    const S::VibrancyReduction reduction = S::VibrancyStrengthReduction(inputs, matrix);
    if (!reduction.filtersDropped) return;
    // The layer's gain also scales its colour, by (min(gain, limit) / 1)^(1 / gamma) (~2763-2800): 1 for a gain above 1 where the display's
    // limit is 1, which is every display Glassier draws for. A backdrop-aware matrix becomes filter 61 (blend 42),
    // prepare_compositing_filter's LABEL_90 as for 780 (TintGroup26B131.md).
    const S::CompositingVibrantColorMatrix compositing =
        reduction.compositingFilterType == std::optional<std::uint32_t> {61u}
            ? Material::Tint::PrepareCompositingBackdropAwareVibrantColorMatrix(matrix, f.gain, S::kContextGamma)
            : S::PrepareCompositingVibrantColorMatrix(matrix, f.gain, S::kContextGamma);
    layer.blend = compositing.blend;
    layer.blendRecordStorage = compositing.record;
    layer.blendRecord = layer.blendRecordStorage.data();
    layer.flags |= kNoFilters | compositing.layerFlags;
}

// prepare_compositing_filter (0x18deb7314) for the layer's enabled compositing filter (ext +88): kCAFilterDestIn (189)
// gives blend 8 (LABEL_154) and the flags 0x200000 and 0x100000 (LABEL_155, LABEL_167; TintGroup26B131.md R12); kCAFilterDestOut (191)
// blend 9 and the 0x100000 alone (DestOutCompositing26B131.md).
//@re D QuartzCore __ZN2CA3OGL26prepare_compositing_filterERNS0_5LayerEPKNS_6Render6FilterEb
void Graph::PrepareCompositingFilter(GraphLayer& layer) {
    const std::shared_ptr<const Filter>& filter = layer.fields->compositingFilter;
    if (!filter || (filter->flags & Filter::kEnabled) == 0) return;
    if (filter->type == Filter::kBackdropAwareVibrantColorMatrix)
        throw std::logic_error("NOT VERIFIED: a compositing filter 61's own values (the matrix keys of LABEL_90), TintGroup26B131.md R4");
    if (!Filter::IsBlendMode(filter->type)) throw std::logic_error("NOT VERIFIED: a compositing filter whose blend is not read");
    if (layer.blend != 1 && layer.blend != 3) throw std::logic_error("NOT VERIFIED: a compositing filter over a reduced blend");
    if (filter->type == Filter::kPlusL || filter->type == Filter::kPlusLIgnoreAlpha) {
        // 0x18deb78c8..0x18deb7930: plusL 12, then 61 while CA_DISABLE_PLUSL_CLAMP is off unless the node has extended range below
        // (node+25 bit 4, which no layer here has); plusLIgnoreAlpha 22 with Renderer+238 at 1 (its constructor's). 0x100000 alone.
        layer.blend = filter->type == Filter::kPlusL ? 61 : 22;
        layer.flags |= kPendingBlend;
        return;
    }
    if (filter->type == Filter::kDestOut) {
        layer.blend = 9;
        layer.flags |= kPendingBlend;
        return;
    }
    if (filter->type != Filter::kDestIn) {
        // LABEL_162: function 26, 30 for darken, 31 for lighten, 53 for clearIcon, 16 for screen; no destination copy and no record. The rewrite to 3 under Layer+35 & 0x20 (LABEL_163) is open.
        switch (filter->type) {
        case Filter::kPlusD: layer.blend = 26; break;
        case Filter::kDarkenBlendMode: layer.blend = 30; break;
        case Filter::kClearIconBlendMode: layer.blend = 53; break;
        case Filter::kScreenBlendMode: layer.blend = 16; break;
        case Filter::kSourceAtop: layer.blend = 6; break;
        case Filter::kDestOver: layer.blend = 7; break;
        case Filter::kExclusionBlendMode: layer.blend = 20; break;
        case Filter::kMultiplyBlendMode: layer.blend = 28; break;
        case Filter::kOverlayBlendMode: layer.blend = 29; break;
        case Filter::kColorDodgeBlendMode: layer.blend = 32; break;
        case Filter::kColorBurnBlendMode: layer.blend = 33; break;
        case Filter::kSoftLightBlendMode: layer.blend = 34; break;
        case Filter::kHardLightBlendMode: layer.blend = 35; break;
        case Filter::kDifferenceBlendMode: layer.blend = 36; break;
        case Filter::kHueBlendMode: layer.blend = 54; break;
        case Filter::kSaturationBlendMode: layer.blend = 55; break;
        case Filter::kColorBlendMode: layer.blend = 56; break;
        case Filter::kLuminosityBlendMode: layer.blend = 57; break;
        default: layer.blend = 31; break;
        }
        layer.flags |= kPendingBlend;
        return;
    }
    layer.blend = Material::Tint::kDestInBlend;
    layer.flags |= kReadsDestination | kPendingBlend;
}

// The sover test (prepare_layer_image ~2321-2446, TintGroup26B131.md R12) of a layer with a pending blend: it becomes a
// group, keeps the blend on its node, or has it cancelled to 3.
//@re D QuartzCore __ZN2CA3OGL19prepare_layer_imageERNS0_8RendererEPNS0_5LayerERKNS0_6GstateE
void Graph::SoverTest(GraphLayer& layer) {
    const TreeNode& tree = *layer.tree;
    // v70: the one sublayer that counts (the loop that sets 0x200 and 0x400).
    const TreeNode* only = nullptr;
    if ((layer.flags & (kSublayer | kSublayers)) == kSublayer)
        for (const TreeNode* sub : tree.sublayers)
            if ((sub->flags & 0x2000000018ull) == 0 || (sub->flags & 0x1000) != 0) {
                only = sub;
                break;
            }
    // v309: the child composes source-over: it has no mask, and its compositing filter, if enabled, takes no pending blend.
    bool sover = false;
    if (only != nullptr && only->layer && only->mask == nullptr) {
        const std::shared_ptr<const Filter>& c = only->layer->fields.compositingFilter;
        if (c && (c->flags & Filter::kEnabled) != 0) {
            if (!Filter::IsBlendMode(c->type) || c->type == Filter::kBackdropAwareVibrantColorMatrix)
                throw std::logic_error("NOT VERIFIED: the sover test over a child's compositing filter");
            sover = false;   // each of them takes 0x100000
        } else {
            sover = true;
        }
    }
    const std::uint64_t flags = layer.flags;
    const auto group = [&] {
        layer.flags |= kGroup;
        layer.groupFlags |= kGroupSover;
    };
    if ((flags & 0x80820000ull) != 0) return group();
    if ((flags & kReadsDestination) != 0 && !layer.backdrop) {
        // In place only with its one part, a background, contents or an SDF subclass, and more read below; else a group.
        if ((flags & kPart) == 0 || (flags & 0x6120) == 0) return group();
        throw std::logic_error("NOT VERIFIED: a destination-reading blend drawn in place (the clip-covering test)");
    }
    if ((flags & kSublayer) == 0 || sover) {
        const bool keep = !sover || (flags & 0x4000040000ull) != 0;
        if (!keep) {
            layer.blend = 3;
            layer.blendRecord = nullptr;
            layer.flags &= ~0x4000240000ull;
        }
        return;
    }
    group();
}

// The rows' first two over m[15], as each reader of them has it. In perspective those also count how far the layer is from the target's corner, which is
// taken out here: without it a blur would be another size at another place.
//@own: what a step along each axis at the layer's origin is on the target
std::array<double, 4> AxesAtOrigin(const F::Transform& t) {
    std::array<double, 4> axes{t.m[0], t.m[1], t.m[4], t.m[5]};
    if (t.m[15] != 1.0)
        for (double& each : axes) each /= t.m[15];
    if (t.m[3] != 0.0 || t.m[7] != 0.0) {
        const double over = 1.0 / (t.m[15] * t.m[15]);
        axes[0] -= t.m[12] * t.m[3] * over, axes[1] -= t.m[13] * t.m[3] * over, axes[2] -= t.m[12] * t.m[7] * over, axes[3] -= t.m[13] * t.m[7] * over;
    }
    return axes;
}

// The space of its own (prepare_layer_image ~1953-2006): the scale s the layer's transform has, rounded to 1/65536 (r = FRINTA(s *
// 65536)), is taken out of the LayerNode's transform (the identity scaled by r * 2^-16) and put back on the kept one
// (the old one scaled by 65536 / r through CA::Transform::scale_2d, 0x18ddb23c8: a matrix's first eight doubles, or the scale
// and the first two entries of each column). A matrix's s is the mean of its columns' lengths (each over m[15] when that is not
// 1), exactly 1 when both are exactly 1. Requirement 8 asks the identity: nothing is scaled.
//@re D QuartzCore __ZN2CA3OGL19prepare_layer_imageERNS0_8RendererEPNS0_5LayerERKNS0_6GstateE
OwnSpace OwnSpaceOf(const F::Transform& old, int requirement) {
    OwnSpace out;
    out.fresh.m[0] = out.fresh.m[5] = out.fresh.m[10] = out.fresh.m[15] = 1.0;
    out.kept = old;
    if (requirement == 8) return out;
    double s;
    if ((old.flags & F::Transform::kMatrix) != 0) {
        const std::array<double, 4> axes = AxesAtOrigin(old);
        const double l0 = axes[0] * axes[0] + axes[1] * axes[1], l1 = axes[2] * axes[2] + axes[3] * axes[3];
        s = (l0 == 1.0 && l1 == 1.0) ? 1.0 : (std::sqrt(l0) + std::sqrt(l1)) * 0.5;
    } else {
        s = old.scale;
    }
    const double r = std::round(s * 65536.0);
    const auto scale2d = [](F::Transform& t, double a) {
        if ((t.flags & F::Transform::kMatrix) != 0) {
            for (int i = 0; i < 8; ++i) t.m[i] *= a;
            return;
        }
        t.scale *= a;
        t.scale_recip /= a;
        t.flags = static_cast<std::uint8_t>((t.flags & 0xE7u) | (t.scale != 1.0 ? F::Transform::kScale : 0u));
        t.m[0] *= a, t.m[1] *= a, t.m[4] *= a, t.m[5] *= a;
    };
    scale2d(out.fresh, r * 0.0000152587890625);
    scale2d(out.kept, 65536.0 / r);
    return out;
}

// Step 4: one FilterNode a record over the chain so far, the colour folds into the node below them.
//@re D QuartzCore __ZN2CA3OGL19prepare_layer_imageERNS0_8RendererEPNS0_5LayerERKNS0_6GstateE
void Graph::PrepareFilterNodes(GraphLayer& layer, const NodeState& parent) {
    PreparedFilters p = PrepareFilters(layer.fields->filters, layer.top->state.colour, false);
    layer.top->state.colour = p.colour;
    if (p.translucentFold) layer.flags |= kTranslucent, layer.ownOpacity = true;
    const int requirement = p.requirement;
    const bool ownSpace = !TestSourceRequirement(requirement, layer.transform);
    if (ownSpace && (layer.fields->masksToBounds || layer.tree->mask != nullptr))
        throw std::logic_error(
            "NOT VERIFIED: a layer in a space of its own under masksToBounds or a mask (prepare_layer reads the gstate transform first), R2 (v72 & 1) QuadNode26B131.md");
    if (p.records.empty()) return;
    if (ownSpace) {
        // The LayerNode and its filters draw under the fresh transform; the QuadNode (below, after the filters) takes the kept one.
        OwnSpace space = OwnSpaceOf(layer.transform, requirement);
        layer.kept = space.kept;
        layer.transform = space.fresh;
        layer.ownSpace = true;
    }
    layer.filters = std::move(p.records);
    layer.flags |= kFilters;
    if (layer.filters[0].cacheId != 0) throw std::logic_error("NOT VERIFIED: cached filters (CacheNode) are not built");
    bool inPlace = true;
    for (const FilterRecord& record : layer.filters) inPlace = inPlace && CanFilterInPlace(record);
    if (!inPlace) layer.flags |= kFiltersApart;
    for (std::size_t i = 0; i < layer.filters.size(); ++i) {
        const FilterRecord& record = layer.filters[i];
        const float* m = record.matrix;
        const bool alphaIdentity = m[3] == 0.0f && m[8] == 0.0f && m[13] == 0.0f && m[15] == 0.0f && m[16] == 0.0f &&
                                   m[17] == 0.0f && m[18] == 1.0f && m[19] == 0.0f;   // is_alpha_identity (0x18dd921d4)
        bool diagonal = true;
        for (int k = 0; k < 20; ++k)
            if (k != 0 && k != 6 && k != 12 && k != 18 && m[k] != 0.0f) diagonal = false;
        if (record.filter != nullptr) {
            // The subclasses' is_opacity_commutative: BlurFilter's is inputNormalizeEdges 0 (0x18deb7f90).
            const bool commutes = record.filter->type == Filter::kGaussianBlur || record.filter->type == Filter::kVariableBlur
                                      ? record.filter->values.get_int_key("inputNormalizeEdges", 0) == 0
                                      : false;
            if (!commutes || (record.hasMatrix && !alphaIdentity)) layer.flags |= kNotOpacityCommutative;
            layer.flags |= kNotDiagonal;
        } else {
            if (!alphaIdentity) layer.flags |= kNotOpacityCommutative;
            if (!diagonal) layer.flags |= kNotDiagonal;
        }
        inPlace = inPlace && i + 1 < layer.filters.size();
        Node* node = AllocNode(NodeKind::Filter, &layer, layer.top->state);
        node->sources[0] = layer.top;
        node->record = &record;
        node->inPlace = inPlace;
        node->marks = (node->marks & 0xFFDE0000u) | 0x200040u;
        layer.top = node;
    }
    if (!layer.ownSpace) return;
    // ~2165-2174: the QuadNode (linear, linear, edge 0, bias 0) over the top of the filters, under the kept transform. The
    // LayerNode's word loses bit 8 and gains bit 9 (the identity-scaled space); the QuadNode's takes 0x100 when it had bit 8, else
    // 0x200. Its colour is the LayerNode's, which draws at 1.
    Node* layerNode = layer.layerNode;
    const std::uint32_t had = (layerNode->state.word & 0x100u) != 0 ? 0x100u : 0x200u;
    layerNode->state.word = (layerNode->state.word & 0xFCFFu) | 0x200u;
    Node* quad = AllocNode(NodeKind::Quad, &layer, parent);
    quad->sources[0] = layer.top;
    quad->minification = 1;
    quad->magnification = 1;
    quad->edgeMask = 0;
    quad->lodBias = 0.0f;
    quad->state.transform = &layer.kept;
    quad->state.word = (0x401u & 0xFCFFu) | had;
    quad->marks = (quad->marks & 0xFFFE0000u) | 0x200080u;
    quad->state.colour = layerNode->state.colour;
    layerNode->state.colour = kColourOne;
    layer.top = quad;
}

// Step 5 of the chain (LayerSilhouetteShadow26B131.md section 1): a ShadowNode over the layer's content and its filters, below the
// group, the mask and the final quad. The gstate colour is the node's: set_shadow_color multiplies the shadow by it and the content is
// combined under it, so the content's own node draws at 1 into the source surface. A layer in a space of its own (its filters' QuadNode
// already on top) is not built.
//@re D QuartzCore __ZN2CA3OGL19prepare_layer_imageERNS0_8RendererEPNS0_5LayerERKNS0_6GstateE
void Graph::PrepareShadowNode(GraphLayer& layer) {
    if (layer.ownSpace) throw std::logic_error("NOT VERIFIED: a silhouette shadow over filters in a space of their own, LayerSilhouetteShadow26B131.md");
    if ((layer.fields->shadowPathIsBounds) || layer.fields->shadowRadius < 0.0f)
        throw std::logic_error("NOT VERIFIED: a ShadowNode of a known shape");
    Node* node = AllocNode(NodeKind::Shadow, &layer, layer.top->state);
    node->sources[0] = layer.top;
    node->marks = (node->marks & 0xFFDE0000u) | 0x200040u;
    node->state.colour = layer.top->state.colour;
    layer.top->state.colour = kColourOne;
    layer.top = node;
}

// prepare_layer's backdrop path (~880-1025, BlendAndSdfNodes26B131.md "When it is made", R11): the layer's BackdropNode
// (+240 |= 0x1000000), one FilterNode a background filter over it (none in place), then, unless dropped, a BlendNode of
// (the backdrop chain, the layer chain) under the layer's blend, its marks (x & 0xFFFE0000) | 0x200040. Dropped when the
// layer chain's domain has a side of 0 or less and the blend leaves the destination as it is over nothing (from 16 up,
// or a bit of 0x3ACC): the backdrop chain is the top node. The blend handed down (L+43) is 3 here (no node hands one).
//@re D QuartzCore __ZN2CA3OGL13prepare_layerERNS0_8RendererEPNS_6Render9LayerNodeERNS0_5LayerERKNS0_6GstateEyb
void Graph::PrepareBackdropBlend(GraphLayer& layer, const NodeState& parent) {
    if (layer.tree->mask != nullptr) throw std::logic_error("NOT VERIFIED: the backdrop path under a mask (CombineNodes 5, 6, 10)");
    if ((layer.flags & kCiBlend) != 0) throw std::logic_error("NOT VERIFIED: a Core Image blend (CompositeNode)");
    Node* backdrop = AllocNode(NodeKind::Backdrop, &layer, parent);
    backdrop->marks |= 0x1000000u;
    layer.backdropNode = backdrop;
    Node* chain = backdrop;
    for (const FilterRecord& record : layer.backgroundFilters) {
        Node* node = AllocNode(NodeKind::Filter, &layer, parent);
        node->sources[0] = chain;
        node->record = &record;
        node->inPlace = false;
        node->marks = (node->marks & 0xFFDE0000u) | 0x200040u;
        chain = node;
    }
    const Bounds& dod = DodOf(*layer.top);
    const std::uint32_t blend = layer.blend;
    if (std::min(dod.w, dod.h) <= 0 && (blend >= 16 || ((0x3ACCu >> (blend & 31)) & 1) != 0)) {
        layer.top = chain;
        return;
    }
    // The blend's two colours (L+64, L+72) reach blends 44..49, 58, 59 and 62 only; none is set here.
    if ((blend >= 44 && blend <= 49) || blend == 58 || blend == 59 || blend == 62)
        throw std::logic_error("NOT VERIFIED: a BlendNode under a blend that reads the layer's blend colours");
    Node* node = AllocNode(NodeKind::Blend, &layer, parent);
    node->sources[0] = chain;
    node->sources[1] = layer.top;
    node->state.word = (node->state.word & ~0xFFu) | blend;
    node->state.blendRecord = layer.blendRecord;
    node->marks = (node->marks & 0xFFFE0000u) | 0x200040u;
    layer.top = node;
}

// Which clip the layer takes beyond its rectangle: none, MaskCorners, or a mask image (flag 0x1).
//@re D QuartzCore __ZN2CA3OGL13prepare_layerERNS0_8RendererEPNS_6Render9LayerNodeERNS0_5LayerERKNS0_6GstateEyb
void Graph::PrepareClip(GraphLayer& layer, const NodeState& parent) {
    const TreeNode& tree = *layer.tree;
    const LayerFields& f = *layer.fields;
    if (tree.mask != nullptr) {
        layer.flags |= kHasMaskLayer;
    } else if (f.masksToBounds && (layer.flags & 0x2C0000ull) == 0) {
        // Only for what its own drawing does not round: an image the rounded form does not take, sublayers. Filters
        // (0x40000), background filters (0x80000) and a blend that reaches beyond the content (0x200000) always look.
        if ((layer.flags & kContentParts) == kContents && (layer.flags & kRounded) != 0) {
            if (GeometryOf(PaintOf(layer), ContentsOf(layer)).rounded) return;
        } else if ((layer.flags & 0x300003F40ull) == 0) {
            return;
        }
    }
    if (!f.masksToBounds) return;

    const bool turned = (tree.matrix && !Rectilinear(tree.matrix->data())) || Turns(*parent.transform);
    const bool placedContents = (layer.flags & kContents) != 0 && f.contentsGravity != 9 && f.contentsGravity != 10;
    // Without edge antialiasing Core Animation cuts by four clip planes (0x8000000); the hard-edged mask covers the same
    // pixel centres.
    if (turned && ((layer.flags & 0x300007AE0ull) != 0 || placedContents)) layer.flags |= kNeedsClipMask;
    if ((layer.edgeMask & 0xF) != 0 && (layer.flags & kNeedsClipMask) == 0) {
        const Rect r = OnTarget(layer);
        const double off = std::fabs(r.x - std::round(r.x)) + std::fabs(r.y - std::round(r.y)) + std::fabs(r.w - std::round(r.w)) +
                           std::fabs(r.h - std::round(r.h));
        if (off >= 3.9999999999999998e-06) layer.flags |= kNeedsClipMask;   // 0x18e116cf8
    }
    if ((layer.flags & (kRounded | kNeedsClipMask)) != kRounded) return;
    const F::Transform& t = *layer.top->state.transform;
    const bool projective = (t.flags & F::Transform::kMatrix) != 0 && (t.m[3] != 0.0 || t.m[7] != 0.0);
    if ((layer.flags & 0x1480002ull) != 0 || layer.top->kind != NodeKind::Layer || projective ||
        layer.radius > LongestRadius(f) * 1.00001) {
        layer.flags |= kNeedsClipMask;
    } else {
        layer.top->marks |= Node::kCutsCorners;
    }
}

// The MaskNode: the chain its own source when only the bounds' shape cuts it, else under CombineNode(5), 6 for invertsMask.
//@re D QuartzCore __ZN2CA3OGL13prepare_layerERNS0_8RendererEPNS_6Render9LayerNodeERNS0_5LayerERKNS0_6GstateEyb
void Graph::PrepareMask(GraphLayer& layer, const NodeState& parent) {
    // prepare_layer's QuadNode around the MaskNode (0x18de34538) is made only when maybe_concatenate (0x18dd8b2b0) of the layer's
    // matrix and the gstate's returns 0: two full matrices, neither affine, nor affine with a z translate, nor fixed z.
    const auto notAffine = [](const double* m) {
        return !F::Mat4Impl::mat4_is_affine(m) && !F::Mat4Impl::mat4_is_affine_with_z_translate(m) &&
               !F::Mat4Impl::mat4_is_fixed_z_with_z_translate(m);
    };
    if (layer.tree->matrix && (parent.transform->flags & F::Transform::kMatrix) != 0 && notAffine(layer.tree->matrix->data()) &&
        notAffine(parent.transform->m))
        throw std::logic_error(
            "NOT VERIFIED: maybe_concatenate of two projective matrices returns 0 and prepare_layer makes a QuadNode around the MaskNode, "
            "QuadNode26B131.md R2");
    Node* mask = AllocNode(NodeKind::Mask, &layer, parent);
    const bool both = (layer.flags & (kNeedsClipMask | kHasMaskLayer)) == (kNeedsClipMask | kHasMaskLayer);
    mask->state.word = (parent.word & 0x100u) | 0x400u | (both ? 4u : 1u);
    mask->state.transform = &layer.transform;
    mask->marks |= Node::kReasonMask;
    if ((layer.flags & kHasMaskLayer) == 0) {
        mask->sources[0] = layer.top;
        mask->marks |= Node::kKeepsTarget;
        layer.top = mask;
        return;
    }
    Node* combine = CombineOf(&layer, layer.fields->invertsMask ? 6 : 5, parent, layer.top, mask);
    combine->marks = (combine->marks & 0xFFFE0000u) | Node::kReasonMask;
    layer.top = combine;
}

// A MaskNode's one layer is the mask, prepared the same way under its state.
//@re D QuartzCore __ZN2CA3OGL9LayerNode27prepare_sublayers_if_neededEv
void Graph::PrepareSublayers(Node& node) {
    if (node.layersPrepared) return;
    node.layersPrepared = true;
    if (node.kind == NodeKind::Layer) {
        node.layers = PrepareLayers(node.layer->tree->sublayers, node.layer, node.state);
        GraphLayer& owner = *node.layer;
        if ((owner.flags & 0x84000000000ull) == kSdfLayer) {
            // contains_multiple_sdf_elements_helper (0x18dfbd64c) and try_inline_sdf_element_layer (0x18dfbd180) walk the
            // whole prepared subtree (an element under the subset layer SwiftUI puts between): a lone element is inlined, a
            // second clears it. Children are prepared before their parent's walk.
            int elements = 0;
            const auto walk = [&](this const auto& self, Node& under) -> void {
                for (GraphLayer* sub : under.layers) {
                    // try_inline_sdf_element_layer takes an element in the bounds mode under union alone (record +16 and +17 both 0).
                    if ((sub->flags & kSdfElement) != 0) {
                        ++elements;
                        if (sub->fields->element.mode == 0 && sub->fields->element.operation == 0) owner.inlined = sub;
                    }
                    if (sub->layerNode != nullptr && sub->layerNode->kind == NodeKind::Layer) {
                        PrepareSublayers(*sub->layerNode);
                        self(*sub->layerNode);
                    }
                }
            };
            walk(node);
            if (elements >= 2) owner.flags |= kSdfMultipleElements, owner.inlined = nullptr;
            // A shadow is drawn over the field itself, whatever its elements (SDFNode::apply, effect 5).
            if (elements == 0 || owner.fields->sdf.effect_type == F::SdfLayer::kShadow) owner.inlined = nullptr;
        }
    } else if (GraphLayer* mask = PrepareLayer(*node.layer->tree->mask, node.layer, node.state)) {
        node.layers = {mask};
    }
}

//@re D QuartzCore __ZN2CA3OGL9LayerNode31prepare_sublayers_roi_if_neededEv
const std::vector<GraphLayer*>& Graph::SublayersOf(Node& node) {
    PrepareSublayers(node);
    if (!node.layersRoi) {
        node.layersRoi = true;
        node.layers = PrepareLayersRoi(node.layers, node.state);
        // prepare_layers_roi's a4 (SdfOnTree26B131.md 4): a sublayer whose tree node has bit 37 goes on the source list
        // at +256, not on the list the layer draws.
        if (node.kind == NodeKind::Layer) {
            std::erase_if(node.layers, [&](GraphLayer* sub) {
                if (sub->tree == nullptr || (sub->tree->flags & kNodeFilterSource) == 0) return false;
                node.filterSources.push_back(sub);
                return true;
            });
        }
        // prepare_sublayers_sdf_blending (0x18dfbd22c) under an SDF layer: every layer of the subtree after its own
        // sublayers (post-order), one running union: the first that covers a pixel copies, the next blend with the union
        // where they meet it.
        if ((node.kind == NodeKind::Layer) && (node.layer->flags & 0x84000000000ull) == kSdfLayer) {
            std::vector<GraphLayer*> order;
            const auto walk = [&](this const auto& self, const std::vector<GraphLayer*>& list) -> void {
                for (GraphLayer* sub : list) {
                    if (sub->layerNode != nullptr && sub->layerNode->kind == NodeKind::Layer) self(SublayersOf(*sub->layerNode));
                    order.push_back(sub);
                }
            };
            walk(node.layers);
            std::vector<Material::SdfEffect::SdfElementLayer> elements;
            for (const GraphLayer* sub : order) elements.push_back({sub->tree->chainBounds, sub->inner, sub->sdfBlend});
            Material::SdfEffect::PrepareSublayersSdfBlending(elements);
            for (std::size_t i = 0; i < order.size(); ++i) order[i]->sdfBlend = elements[i].flags40;
        }
    }
    return node.layers;
}

//@own: a node's domain, computed when first asked (node+152 is negative until then)
const Bounds& Graph::DodOf(Node& node) {
    if (!node.dodKnown) {
        ComputeDod(node);
        node.dodKnown = true;
    }
    return node.dod;
}

// LayerNode: what it and its sublayers cover; CombineNode: its sources' domains by its function; MaskNode: everything,
// cut by the mask layer's content, the layer's bounds and its source.
//@re D QuartzCore __ZN2CA3OGL9LayerNode11compute_dodERNS_6BoundsE
void Graph::ComputeDod(Node& node) {
    const GraphLayer& layer = *node.layer;
    if (node.kind == NodeKind::Layer) {
        node.dod = {};
        if ((layer.flags & kNothingDrawn) != 0) return;
        Bounds dod = OwnDod(layer);
        if ((layer.flags & (kSdfElement | kSdfSubclass)) == (kSdfElement | kSdfSubclass) && layer.owner != nullptr) {
            const F::Transform& o = layer.owner->transform;
            dod = Material::SdfEffect::SdfElementDod(OnTarget(layer), std::hypot(o.m[0], o.m[1]), std::hypot(o.m[4], o.m[5]),
                                                     layer.inner, (layer.edgeMask & 0xF) != 0, Material::SdfEffect::kMetalRasterBias);
        }
        if ((layer.flags & kSublayer) != 0) {
            PrepareSublayers(node);
            for (const GraphLayer* sub : node.layers) {
                Bounds d = DodOf(*sub->top);
                if ((sub->flags & (kNeedsClipMask | kHasMaskLayer)) == 0 && sub->fields->masksToBounds)
                    d = Meet(d, IntegerBounds(OnTarget(*sub)));
                dod = Unite(dod, d);
            }
        }
        node.dod = dod;
    } else if (node.kind == NodeKind::Filter) {
        // FilterNode::compute_dod (0x18dd92254): the source's, through a subclass's DOD in the layer's space.
        node.dod = DodOf(*node.sources[0]);
        if (FilterMapsRegions(*node.record)) {
            Rect r = Infinite(node.dod) ? Rect {0, 0, std::numeric_limits<double>::max(), std::numeric_limits<double>::max()}
                                        : Rect {double(node.dod.x), double(node.dod.y), double(node.dod.w), double(node.dod.h)};
            r.unapply_transform(*node.state.transform);
            r = FilterDod(*node.record, *node.layer->fields, r);
            r.apply_transform(*node.state.transform);
            node.dod = Raster(r);
        }
    } else if (node.kind == NodeKind::Shadow) {
        // ShadowNode::compute_dod (0x18ddb08dc): the source's domain mapped forward (map_bounds) and united with it.
        const Bounds source = DodOf(*node.sources[0]);
        node.dod = Unite(source, ShadowMapBounds(*node.layer->fields, *node.state.transform, source, true));
    } else if (node.kind == NodeKind::Backdrop) {
        // BackdropNode::compute_dod (0x18dfbd9e4): the infinite rectangle.
        node.dod = kInfinite;
    } else if (node.kind == NodeKind::Blend) {
        // BlendNode::compute_dod (0x18dfc05f8): the union of its sources' domains, an empty one adding nothing.
        const Bounds a = DodOf(*node.sources[0]), b = DodOf(*node.sources[1]);
        const bool ea = a.w <= 0 || a.h <= 0, eb = b.w <= 0 || b.h <= 0;
        if (ea) node.dod = eb ? Bounds {} : b;
        else if (eb) node.dod = a;
        else {
            const int x0 = std::min(a.x, b.x), y0 = std::min(a.y, b.y);
            const int x1 = std::max(a.x + a.w, b.x + b.w), y1 = std::max(a.y + a.h, b.y + b.h);
            node.dod = {x0, y0, x1 - x0, y1 - y0};
        }
    } else if (node.kind == NodeKind::Sdf) {
        // SDFNode::compute_dod (0x18dfc1694): its source's, the SDF layer's (FieldRegion26B131.md).
        node.dod = DodOf(*node.sources[0]);
    } else if (node.kind == NodeKind::Combine) {
        node.dod = DodOf(*node.sources[0]);
        if (node.function == 5) node.dod = Meet(node.dod, DodOf(*node.sources[1]));
    } else if (node.kind == NodeKind::Cache) {
        // CacheNode::compute_dod (0x18dfbda18): the item's rectangle (+28), which is the source's domain stored there when the
        // item's was infinite (a new item, or another seed) or empty under preloadsCache; the source's when there is no item.
        // The scale (+248) other than 1 divides it: unported, a layer of that scale throws before.
        if (context_ == nullptr) throw std::logic_error("Graph: a CacheNode needs the context its items live in (SetContext)");
        CacheItem* item = context_->CacheFetch(node.cacheId);
        if (item == nullptr) {
            node.dod = DodOf(*node.sources[0]);
        } else {
            Bounds& rect = context_->CacheRect(item);
            if (std::max(rect.w, rect.h) > 1073741822 || (std::min(rect.w, rect.h) <= 0 && node.preloads)) rect = DodOf(*node.sources[0]);
            node.dod = rect;
        }
    } else if (node.kind == NodeKind::Quad) {
        // QuadNode::compute_dod (0x18dfbf89c): the source's domain through the node's transform, rounded out.
        const Bounds& source = DodOf(*node.sources[0]);
        Rect r = Infinite(source) ? Rect {-8.988465674311579e307, -8.988465674311579e307, std::numeric_limits<double>::max(),
                                          std::numeric_limits<double>::max()}
                                  : Rect {double(source.x), double(source.y), double(source.w), double(source.h)};
        r.apply_transform(*node.state.transform);
        node.dod = RoundOut(r);
    } else {
        Bounds dod = kInfinite;
        if ((layer.flags & kHasMaskLayer) != 0) {
            PrepareSublayers(node);
            if (node.layers.empty()) dod = {};
            else if (!layer.fields->invertsMask) dod = DodOf(*node.layers[0]->layerNode);
        }
        if ((layer.flags & kNeedsClipMask) != 0) dod = Meet(dod, IntegerBounds(OnTarget(layer)));
        if (node.sources[0] != nullptr) dod = Meet(dod, DodOf(*node.sources[0]));
        node.dod = dod;
    }
}

// The node's clip is its ROI: one shape (+160, which +64 points at).
//@re D QuartzCore __ZN2CA3OGL11ImagingNode7add_roiERKNS_6BoundsE
void Graph::AddRoi(Node& node, const Bounds& roi) {
    node.roi = node.state.clipSet ? Unite(node.roi, roi) : roi;
    node.state.clip = Region(node.roi);
    node.state.clipSet = true;
}

// CombineNode: the ROI to its sources as it is; MaskNode: to its source, which is drawn in its place when the ROI lies
// where the mask is 1.
//@re D QuartzCore __ZN2CA3OGL8MaskNode13propagate_roiERKNS_6BoundsE
void Graph::PropagateRoi(Node& node, const Bounds& roi) {
    if (node.sources[0] == nullptr) return;
    Node& first = *node.sources[0];
    if (node.kind == NodeKind::Filter) {
        // FilterNode::propagate_roi (0x18dd92628). The renderer's clamp (+236, +212) and the padding (filter_alignment,
        // 0 without Context::get(34)) are not taken.
        const FilterRecord& record = *node.record;
        Bounds region = roi;
        if (FilterMapsRegions(record)) {
            Rect r {double(roi.x), double(roi.y), double(roi.w), double(roi.h)};
            r.unapply_transform(*node.state.transform);
            r = FilterRoi(record, *node.layer->fields, r);
            r.apply_transform(*node.state.transform);
            region = RoundOut(r);
        } else if (record.filter != nullptr && record.filter->type == Filter::kAlphaThreshold && std::min(roi.w, roi.h) >= 1 &&
                   std::max(roi.w, roi.h) <= 1073741822) {
            region = {roi.x - 1, roi.y - 1, roi.w + 2, roi.h + 2};
        }
        AddRoi(first, region);
        const std::uint32_t flags = FilterFlags(record);
        if ((flags & 0x1) != 0) first.grows = true;
        if ((flags & 0x2) != 0) first.marks |= 0x2000000u;
        if ((flags & 0x20) != 0) throw std::logic_error("NOT VERIFIED: a filter's source with mip levels (filter_flags bit 5)");
        if ((flags & 0x4) != 0) node.marks |= 0x4000000u;
        if (CanFilterInPlace(record)) AskMemoryless(first);
        if (node.inPlace) node.marks |= 0x800000u;
        return;
    }
    if (node.kind == NodeKind::Shadow) {
        // ShadowNode::propagate_roi (0x18ddb100c): the ROI mapped backward (map_bounds) and united with it, to the source, which grows
        // by a pixel (+232 |= 0x200). The padding of Context::get(34) (filter_alignment) is not taken, as for the filters.
        AddRoi(first, Unite(roi, ShadowMapBounds(*node.layer->fields, *node.state.transform, roi, false)));
        first.grows = true;
        return;
    }
    if (node.kind == NodeKind::Blend) {
        // BlendNode::propagate_roi (0x18dfc06f8): the ROI to both sources.
        AddRoi(first, roi);
        if (node.sources[1] != nullptr) AddRoi(*node.sources[1], roi);
        return;
    }
    if (node.kind == NodeKind::Sdf) {
        // SDFNode::propagate_roi (0x18dfc17fc) for effects other than 1, 7, 5: the ROI as it is, RGBA16Float, memoryless
        // when the source's +242 & 0x1020 is 0, and 0x200 (grown by a pixel) (FieldRegion26B131.md 2).
        AddRoi(first, roi);
        first.requests |= 0x10;
        AskMemoryless(first);
        first.grows = true;
        return;
    }
    if (node.kind == NodeKind::Cache) {
        // CacheNode::propagate_roi (0x18dfbde8c): the ROI (times the scale, 1 here) to the source, whose request flags become the
        // node's with 0x400 (persistent), its growth the node's (the padding bits 10..13 are 0).
        AddRoi(first, roi);
        first.requests = (node.requests & 0x7FFFFFFu) | 0x400u;
        first.grows = node.grows;
        return;
    }
    if (node.kind == NodeKind::Quad) {
        // QuadNode::propagate_roi (0x18dfbf9d8): the ROI through the inverse of the node's transform, rounded out, to the
        // source, which grows by a pixel; trilinear asks it for mip levels.
        Rect r = std::max(roi.w, roi.h) >= 0x3FFFFFFF
                     ? Rect {-8.988465674311579e307, -8.988465674311579e307, std::numeric_limits<double>::max(), std::numeric_limits<double>::max()}
                     : Rect {double(roi.x), double(roi.y), double(roi.w), double(roi.h)};
        r.unapply_transform(*node.state.transform);
        AddRoi(first, RoundOut(r));
        first.grows = true;
        if (node.minification == 2) throw std::logic_error("NOT VERIFIED: a QuadNode's source with mip levels (request flag 0x40, filter 2)");
        return;
    }
    if (node.kind == NodeKind::Combine) {
        AddRoi(first, roi);
        if (node.sources[1] == nullptr) return AskMemoryless(first);
        Node& second = *node.sources[1];
        AddRoi(second, roi);
        if (node.function == 5) {
            first.marks |= Node::kSourcesFirst, second.marks |= Node::kSourcesFirst;
            AskMemoryless(second);
        } else {
            first.grows = second.grows = true;
        }
        return;
    }
    if ((node.state.transform->flags & F::Transform::kMatrix) == 0 && (first.marks & Node::kKeepsTarget) == 0) {
        const Rect inside = InsideOfClip(*node.layer, *node.state.transform);
        if (inside.w > 0.0 && inside.h > 0.0 && roi.w >= 0 && roi.h >= 0 && inside.x <= roi.x && inside.y <= roi.y &&
            inside.x + inside.w >= double(roi.x) + roi.w && inside.y + inside.h >= double(roi.y) + roi.h) {
            node.passedThrough = true;
            first.state.word = (first.state.word & ~0xFFu) | (node.state.word & 0xFFu);
        }
    }
    AddRoi(first, roi);
    first.grows = true;
}

// CacheNode::grow_roi (0x18dfbdc24): each axis of the ROI is rounded out to tiles of 256, or of 1024 when the item holds a
// surface that does not contain it, and an axis whose domain is at most one tile longer than the ROI takes the whole domain.
// (Skipped under the context's feature byte +1025 bit 4, which nothing here sets; preloadsCache's whole-domain branch throws
// with the layer.)
//@re D QuartzCore __ZN2CA3OGL9CacheNode8grow_roiERNS_6BoundsE
void Graph::GrowRoi(Node& node, Bounds& roi) {
    if (context_ == nullptr) throw std::logic_error("Graph: a CacheNode needs the context its items live in (SetContext)");
    CacheItem* item = context_->CacheFetch(node.cacheId);
    std::int32_t tile = 256;
    if (item != nullptr) {
        if (const Surface* held = context_->CacheSurfaceOf(item); held != nullptr) {
            const Bounds& b = held->bounds;
            tile = 1024;
            if (b.w > 0 && b.h > 0 && roi.w >= 0 && roi.h >= 0) {
                const bool outside = b.x > roi.x || b.y > roi.y || roi.x + roi.w > b.x + b.w || roi.y + roi.h > b.y + b.h;
                tile = outside ? 1024 : 256;
            }
        }
    }
    const Bounds& dod = DodOf(node);
    const auto axis = [&](std::int32_t& origin, std::int32_t& size, std::int32_t domainOrigin, std::int32_t domainSize) {
        if (domainSize - size <= tile) {
            origin = domainOrigin;
            size = domainSize;
        } else {
            const std::int32_t low = origin & -tile;
            size = ((tile + size + origin - 1) & -tile) - low;
            origin = low;
        }
    };
    axis(roi.x, roi.w, dod.x, dod.w);
    axis(roi.y, roi.h, dod.y, dod.h);
}

// One node's ROI met with its domain, grown when asked, then its sources'. The top node's own stays as it was added.
//@re D QuartzCore __ZN2CA3OGL18prepare_layers_roiERNS0_8RendererEPNS0_5LayerERKNS0_6GstateEPS4_
void Graph::PrepareNodeRoi(Node& node, bool top) {
    Bounds roi = node.roi;
    // A node below its layer's top: grow_roi (vtable +56) before the domain is met.
    if (!top && node.kind == NodeKind::Cache) GrowRoi(node, roi);
    roi = Meet(roi, DodOf(node));
    if (!top) {
        if (node.grows && std::min(roi.w, roi.h) >= 1 && std::max(roi.w, roi.h) <= 1073741822)
            roi = {roi.x - 1, roi.y - 1, roi.w + 2, roi.h + 2};
        node.roi = roi;
        // The pixel it grew by is drawn too: the effects over it take its slope there (FieldRegion26B131.md 1).
        node.state.clip = Region(roi);
    }
    PropagateRoi(node, roi);
    for (Node* source : node.sources)
        if (source != nullptr) PrepareNodeRoi(*source, false);
}

// What the filters of the parent that read this layer need of its clip: the clip's bounds through each filter's ROI in turn, in
// the space of the layer's top node. (accumulate_sdf_element_bounds, which narrows the parent's clip there, is not taken.)
//@re D QuartzCore __ZN2CA3OGL18prepare_layers_roiERNS0_8RendererEPNS0_5LayerERKNS0_6GstateEPS4_
Bounds Graph::FilterSourceClip(const GraphLayer& layer) const {
    const Bounds clip = layer.clip.GetBounds();
    Rect r {double(clip.x), double(clip.y), double(clip.w), double(clip.h)};
    if (std::max(clip.w, clip.h) >= 0x3FFFFFFF) {
        constexpr double kMost = std::numeric_limits<double>::max();
        r = {-kMost, -kMost, kMost, kMost};
    }
    const auto& transform = *layer.top->state.transform;
    for (const std::shared_ptr<const Filter>& filter : layer.parent->fields->filters) {
        if ((filter->flags & Filter::kSourceSublayer) == 0 || filter->sourceSublayerName != layer.fields->name) continue;
        FilterRecord record;
        record.filter = filter.get();
        if (!FilterMapsRegions(record)) continue;
        r.unapply_transform(transform);
        r = FilterRoi(record, *layer.fields, r);
        r.apply_transform(transform);
    }
    return RoundOut(r);
}

// Front to back: each layer takes the clip the opaque ones in front leave, met with what its subtree covers and with its
// masksToBounds rectangle; the list comes back rear to front.
//@re D QuartzCore __ZN2CA3OGL18prepare_layers_roiERNS0_8RendererEPNS0_5LayerERKNS0_6GstateEPS4_
std::vector<GraphLayer*> Graph::PrepareLayersRoi(const std::vector<GraphLayer*>& frontToBack, const NodeState& state) {
    Region clip = state.clip;
    const bool cut = (state.word & 0x100) != 0;
    // v170: no subtraction at a fractional device scale (Renderer+208 == 0).
    bool subtracts = cut && integral_ != 0;
    // The update's bounds and shapes are in layer units: under +212 moved by the origin (+216, +220) = (0, 0) and scaled by +208, each
    // axis only while its side is at most 1073741822 (0x18de350fc ~280-296, ~876-881).
    const auto device = [&](const Bounds& b) {
        if (!integralAboveOne_) return b;
        Bounds out = b;
        if (out.w <= 1073741822) out.x *= integral_, out.w *= integral_;
        if (out.h <= 1073741822) out.y *= integral_, out.h *= integral_;
        return out;
    };
    std::vector<GraphLayer*> out;
    for (GraphLayer* layer : frontToBack) {
        const TreeNode& tree = *layer->tree;
        // The stale captures under opaque layers in front given back (update+600): the entry of the records made before the
        // node was prepared, met with the gstate's clip, united into the clip this layer and those behind take. Not for the first.
        if (subtracts && !out.empty() && backdropClips_ != nullptr && tree.order != 0 && !backdropClips_->empty()) {
            const std::size_t k = std::min<std::size_t>(tree.order, backdropClips_->size());
            const Region& given = (*backdropClips_)[k - 1];
            if (!given.Empty()) {
                Region back;
                for (const Bounds& r : given.Rects()) back.Unite(device(r));
                back.Intersect(state.clip);
                clip.Unite(back);
            }
        }
        layer->clip = clip;
        if (cut && integral_ != 0 && tree.handle != nullptr && (tree.flags >> 24 & 4) == 0) layer->clip.Intersect(device(tree.handle->lastBounds));
        if (layer->fields->masksToBounds) {
            const Rect r = OnTarget(*layer);
            layer->clip.Intersect((layer->flags & kNeedsClipMask) != 0 ? IntegerBounds(r) : Raster(r));
        }
        if (layer->clip.Empty() && (tree.flags & 0x4001000) == 0) continue;
        // A layer that a filter of its parent reads (bit 37): what that filter needs of the clip is united into the layer's own
        // and into the one those behind take.
        if ((tree.flags & kNodeFilterSource) != 0 && layer->parent != nullptr) {
            const Bounds needed = FilterSourceClip(*layer);
            layer->clip.Unite(needed);
            clip.Unite(needed);
        }
        AddRoi(*layer->top, layer->clip.GetBounds());
        PrepareNodeRoi(*layer->top, true);
        // The layer's own region, not its bounds, clips what is drawn into the parent's surface.
        for (Node* node = layer->top;; node = node->sources[0]) {
            node->state.clip = layer->clip;
            if (!node->passedThrough) break;
        }
        out.push_back(layer);
        if (subtracts && !tree.opaque.Empty()) {
            if (integralAboveOne_) {
                Region opaque;
                for (const Bounds& r : tree.opaque.Rects()) opaque.Unite(device(r));
                clip.Subtract(opaque);
            } else {
                clip.Subtract(tree.opaque);
            }
            // A shape whose count word (+4) is above 64 ends the subtraction.
            if (clip.Count() > 64) subtracts = false;
        }
    }
    std::reverse(out.begin(), out.end());
    return out;
}

} // namespace Glassier::Render
