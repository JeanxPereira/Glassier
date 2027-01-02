#include "Render/Graph.h"

#include "Material/Filter/GlassFilters.h"
#include "Material/Filter/SdfBounds.h"
#include <Glassier/Material/HighlightGroup.h>
#include <Glassier/Material/ColorMap.h>
#include "Material/Tint/TintDraw.h"
#include <Glassier/Material/KeyFillHighlight.h>
#include "Material/SdfEffect/KeyFillHighlightLayer.h"
#include "Material/SdfEffect/ShadowAndHighlight.h"
#include <Glassier/Material/SdfElementGroup.h>
#include "Material/Filter/OnePartRect.h"
#include "Render/Blur.h"
#include "Render/Combine.h"
#include <Glassier/Render/Context.h>
#include "Render/Emitters.h"
#include <Glassier/Render/Frame.h>
#include "Render/MaskCorners.h"
#include <Glassier/Render/Pyramid.h>

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>
#include <type_traits>
#include <vector>
#include <stdexcept>
#include <string>

// What the graph draws: render_layers, ImagingNode::render and each kind's apply.

namespace Glassier::Render {

namespace F = Material::Filter;

namespace {

// A drawing under a node's state, once for each rectangle of its clip on the target. The walk over a clip of several
// rectangles (CA::ShapeIterator) is unread; they are disjoint, so the order changes no pixel.
//@own: Context::set_gstate around one rectangle of the clip at a time
template <class Body> void UnderClip(Frame& frame, const NodeState& node, const Region& clip, Body&& body) {
    Region visible = clip;
    visible.Intersect(static_cast<const Surface*>(frame.render_target)->bounds);
    for (const Bounds& piece : visible.Rects()) {
        F::Gstate state;
        state.parent = frame.gstate;
        state.transform = node.transform;
        state.clip = F::shape_from_rect(piece.x, piece.y, piece.w, piece.h);
        state.flags = node.word;
        state.blend_record = node.blendRecord;
        F::Gstate* before = frame.set_gstate(&state);
        if constexpr (std::is_invocable_v<Body, const Bounds&>) body(piece);
        else body();
        // What the body drew it flushed: the array is left empty, or the next flush, under another state, draws it again.
        frame.ArrayStart();
        frame.set_gstate(before);
    }
}

//@own: the rect state of a layer's bounds under a node's transform
F::RectState StateOf(const GraphLayer& layer, const F::Transform& transform) {
    F::RectState state;
    state.rect = &layer.fields->bounds;
    state.transform = &transform;
    state.bits = RectFilterBits(layer.fields->bounds, transform, TransformFilterBits(transform, 1, 1), 1, 1);
    state.edge_mask = layer.edgeMask;
    return state;
}

// MaskNode::MaskRectState: the rect state with the source's bounds after it (+48).
struct MaskRectState : F::RectState {
    Bounds surface;
};

// Texcoord 0 from the target pixel: the source's texel under it.
//@re D QuartzCore __ZN2CA3OGL8MaskNode13MaskRectState4map_ERKNS0_9RectStateEPNS0_6VertexEm
void MapToSource(const F::RectState& state, F::Vertex* vertices, int count) {
    const Bounds& s = static_cast<const MaskRectState&>(state).surface;
    for (int i = 0; i < count; ++i) {
        double x = vertices[i].x, y = vertices[i].y;
        if (vertices[i].w != 1.0f) {
            const double k = 1.0 / static_cast<double>(vertices[i].w);
            x *= k, y *= k;
        }
        const float t[2] = {static_cast<float>(x - s.x), static_cast<float>(y - s.y)};
        std::memcpy(reinterpret_cast<std::byte*>(vertices + i) + 16, t, sizeof t);
    }
}

// A rectangle of the target drawn with unit 0 read at the target pixel less `origin`, divided by `factor`.
//@own: one quad of a filter's draw, its texel coordinates in the bound surface's pixels
void TexQuad(Frame& c, const Bounds& r, std::uint64_t colour, double originX, double originY, double factorX, double factorY) {
    c.ArrayStartChecked();
    c.array_rect(static_cast<float>(r.x), static_cast<float>(r.y), static_cast<float>(r.x + r.w), static_cast<float>(r.y + r.h));
    F::Vertex* v = c.array.vertices + c.array.vertex_count - 4;
    for (int k = 0; k < 4; ++k) {
        const double x = k == 1 || k == 2 ? r.x + r.w : r.x, y = k >= 2 ? r.y + r.h : r.y;
        v[k].s0 = static_cast<float>((x - originX) / factorX);
        v[k].t0 = static_cast<float>((y - originY) / factorY);
        std::memcpy(reinterpret_cast<std::byte*>(v + k) + 32, &colour, sizeof colour);
    }
    c.array_flush();
}

// The rect state of a filtered backdrop's draw: where its surface is from the target (+48).
struct BackdropRectState : F::RectState {
    const BackdropBuffer* buffer = nullptr;
};

// The backdrop visitor's coordinates: the target's point times the buffer's scale, in the filtered surface's texels.
//@re D QuartzCore sub_18DD97FB8
void MapToBackdrop(const F::RectState& state, F::Vertex* vertices, int count) {
    const BackdropBuffer& b = *static_cast<const BackdropRectState&>(state).buffer;
    for (int i = 0; i < count; ++i) {
        vertices[i].s0 = static_cast<float>((static_cast<double>(vertices[i].x) * b.scale + b.filteredOffset[0]) / b.filteredFactor[0]);
        vertices[i].t0 = static_cast<float>((static_cast<double>(vertices[i].y) * b.scale + b.filteredOffset[1]) / b.filteredFactor[1]);
    }
}

//@own: a half from a float of [0, 1], rounded to nearest even (FCVT)
std::uint16_t HalfOfFloat(float value) {
    const auto f = std::bit_cast<std::uint32_t>(value);
    if (f < 0x38800000u) return static_cast<std::uint16_t>(std::nearbyint(std::ldexp(value, 24)));
    const std::uint32_t biased = f - 0x38000000u, kept = biased >> 13, rest = biased & 0x1FFFu;
    return static_cast<std::uint16_t>(kept + ((rest > 0x1000u || (rest == 0x1000u && (kept & 1u) != 0)) ? 1u : 0u));
}

//@own: a float from a half
float FloatOfHalf(std::uint16_t h) {
    const int exponent = (h >> 10) & 0x1F, mantissa = h & 0x3FF;
    const float v = exponent == 0 ? std::ldexp(static_cast<float>(mantissa), -24) : std::ldexp(static_cast<float>(mantissa | 0x400), exponent - 25);
    return (h & 0x8000) != 0 ? -v : v;
}

// The colour scale of the target transform's axes: the rows' lengths (over m[15] when it is not 1), else the uniform scale.
//@re D QuartzCore __ZNK2CA3OGL18GaussianBlurFilter6renderEPKNS_6Render6FilterEPKNS0_5LayerERNS0_7ContextEfPPNS0_7SurfaceEPfS8_bPKNS_11ColorMatrixEPKNS_5ShapeESK_SE_SD_
void AxisScales(const F::Transform& t, double& sx, double& sy) {
    if ((t.flags & F::Transform::kMatrix) != 0) {
        const std::array<double, 4> axes = AxesAtOrigin(t);
        sx = std::sqrt(axes[0] * axes[0] + axes[1] * axes[1]);
        sy = std::sqrt(axes[2] * axes[2] + axes[3] * axes[3]);
        return;
    }
    sx = sy = t.scale;
}

} // namespace

//@own: the graph's draws go through the uber function; the glass's own draws keep their kernels
void Graph::Render(Frame& frame) {
    const bool before = frame.State().uber_fixed;
    frame.State().uber_fixed = true;
    RenderLayers(frame, roots_);
    frame.State().uber_fixed = before;
}

// Renderer::render's clear step (0x18de06368): emit_shape of the shape in the colour 0, `state+497` bit 0 clear (blend 3 is
// keyed 63, no blending) and the gstate word's bit 0x400 clear, so only the shape met with the clip is drawn.
//@re D QuartzCore CA::OGL::emit_shape
void Graph::ClearShape(Frame& frame, const Region& shape) {
    const bool before = frame.State().uber_fixed;
    frame.State().uber_fixed = true;
    NodeState node;
    node.transform = &identity_;
    node.word = 1;
    for (const Bounds& piece : shape.Rects()) {
        UnderClip(frame, node, Region(piece), [&] {
            F::DrawState& d = frame.State();
            const F::Rect rect {static_cast<double>(piece.x), static_cast<double>(piece.y), static_cast<double>(piece.w),
                                static_cast<double>(piece.h)};
            F::RectState state;
            state.rect = &rect;
            state.transform = &identity_;
            const std::uint64_t savedWord = d.vertex_word;
            const std::uint8_t savedFlags = d.blend_flags;
            d.vertex_word = 0;
            d.blend_flags = static_cast<std::uint8_t>(d.blend_flags & ~1u);
            FillRect(frame, state);
            d.vertex_word = savedWord, d.blend_flags = savedFlags;
        });
    }
    frame.State().uber_fixed = before;
}

//@re D QuartzCore __ZN2CA3OGL13render_layersERNS0_8RendererEPNS0_5LayerE
void Graph::RenderLayers(Frame& frame, const std::vector<GraphLayer*>& rearToFront) {
    for (GraphLayer* layer : rearToFront) {
        // capture_backdrop for a backdrop layer, before its node draws (BackdropCapture26B131.md, Capture).
        if (backdrops_ != nullptr && layer->tree != nullptr && layer->tree->backdrop)
            CaptureBackdrop(frame, backdrops_->Of(layer->tree->backdrop), *layer->tree->backdrop, *layer->fields, layer->transform,
                            device_ != nullptr ? *device_ : identity_, updateBounds_, seed_, time_, integral_);
        // render_layers (R11): the BackdropNode's surface is the target itself, attached first, while the layer renders.
        if (layer->backdropNode != nullptr) {
            frame.AttachCurrent();
            layer->backdropNode->surface = static_cast<Surface*>(frame.render_target);
        }
        RenderNode(frame, *layer->top, nullptr);
        if (layer->backdropNode != nullptr) layer->backdropNode->surface = nullptr;
    }
}

// Into the current surface, or, with `made`, into one of its own over its ROI, cleared; none for an empty ROI.
//@re D QuartzCore __ZN2CA3OGL11ImagingNode6renderEPNS1_13RenderClosureEj
void Graph::RenderNode(Frame& frame, Node& node, Surface** made) {
    if (node.passedThrough) return RenderNode(frame, *node.sources[0], made);
    if (made != nullptr) {
        if (std::min(node.roi.w, node.roi.h) <= 0) return;
        std::string error;
        *made = frame.GetContext().CreateSurface(node.roi, node.requests | kExactSize, {}, "ImageOffscreen", &error);
        if (*made == nullptr) throw std::runtime_error("ImageOffscreen: " + error);
        frame.PushSurface(*made, true, node.marks & 0x1FFFF);
    }
    Surface* sources[2] {};
    // An SDFNode over an inlined element draws it analytically: its source is not rendered.
    const bool inlined = node.kind == NodeKind::Sdf && (SublayersOf(*node.layer->layerNode), node.layer->inlined != nullptr);
    for (int i = 0; i < 2; ++i)
        if (node.sources[i] != nullptr && !inlined) sources[i] = RetainSurface(frame, *node.sources[i]);

    // MaskCorners works over the clip's bounds once; its Finish keeps to the clip's rectangles itself.
    const bool cuts = (node.marks & Node::kCutsCorners) != 0;
    const Region whole(node.state.clip.GetBounds());
    MaskCorners corners(frame);
    if (cuts) {
        const GraphLayer& layer = *node.layer;
        RoundedClip clip;
        clip.bounds = layer.fields->bounds;
        clip.transform = node.state.transform;
        clip.radius = layer.radius;
        clip.maskedCorners = layer.fields->maskedCorners & 0xF;
        clip.curve = layer.fields->cornerCurve & 3;
        clip.clip = whole.GetBounds();
        UnderClip(frame, node.state, whole, [&] { corners.Begin(clip); });
    }
    // ImagingNode::render (~306-445) before a node under blend 42: with no parent surface (the window's own target) and no
    // detached layer the blend becomes 43; else an implicit backdrop, filled by capture_in_place_backdrop, is bound as
    // attachment 1 of the node's passes (TintGroup26B131.md).
    Surface* implicit = nullptr;
    const std::uint32_t word = node.state.word;
    if ((word & 0xFF) == Material::Tint::kBackdropAwareVibrantBlend) {
        const std::vector<Surface*> parents = frame.ParentSurfaces();
        const std::uint8_t blend = Material::Tint::ImplicitBackdropBlend(static_cast<std::uint8_t>(word & 0xFF), !parents.empty(), frame.Under() != nullptr);
        node.state.word = (word & ~0xFFu) | blend;
        if (blend == Material::Tint::kBackdropAwareVibrantBlend) implicit = ImplicitBackdrop(frame, node, parents);
    }
    switch (node.kind) {
    case NodeKind::Layer: ApplyLayer(frame, node); break;
    case NodeKind::Combine: ApplyCombine(frame, node, sources); break;
    case NodeKind::Mask: ApplyMask(frame, node, sources[0]); break;
    case NodeKind::Filter: ApplyFilter(frame, node, sources[0]); break;
    case NodeKind::Sdf: ApplySdf(frame, node, sources[0]); break;
    case NodeKind::Blend: ApplyBlend(frame, node, sources); break;
    case NodeKind::Backdrop: break;
    case NodeKind::Cache: break;   // CacheNode has no apply of its own: its surface is its retain_surface's
    case NodeKind::Quad: ApplyQuad(frame, node, sources[0]); break;
    case NodeKind::Shadow: ApplyShadow(frame, node, sources[0]); break;
    }
    if (implicit != nullptr) {
        frame.StopEncoders();
        frame.SetBorrowed(nullptr);
        frame.GetContext().ReleaseSurface(implicit);
    }
    node.state.word = word;
    if (cuts) UnderClip(frame, node.state, whole, [&] { corners.Finish(node.state.clip); });
    for (Surface* source : sources)
        if (source != nullptr) frame.GetContext().ReleaseSurface(source);
    if (made != nullptr) frame.PopSurface();
}

// collect_surfaces with a4 true (capture_in_place_backdrop), innermost first, at most 8: from the target's parent up, a surface drawn into, of
// which the first taken may have begun from a clear and no later one. The window's own surface, the outermost, always stands; last is what
// the display's capture_detached draws first (as CollectSurfaces of Backdrop.cpp). An opaque surface does not end the walk (it only saves
// drawing what it covers).
//@re D QuartzCore sub_18E076B04
static std::vector<Surface*> CollectInPlace(const std::vector<Surface*>& parents, Surface* detached) {
    std::vector<Surface*> out;
    std::uint32_t refused = kClearPending;
    for (Surface* surface : parents) {
        const bool drawn = (surface->state & kHasContents) != 0 && (surface->state & refused) == 0;
        if (!drawn && surface != parents.back()) continue;
        out.push_back(surface);
        refused = kClearPending | kClean;
        if (out.size() == 8) break;
    }
    if (detached != nullptr) out.push_back(detached);
    return out;
}

// The implicit backdrop (ImagingNode::render ~320-445): an RGBA16Float surface "implicit-backdrop-vibrant-color-matrix"
// of the target's size, over ImplicitBackdropBounds filled by capture_in_place_backdrop's path B (0x18e0790f4): cleared over its clip, then the
// surfaces from the target's parent outwards drawn outermost first, the first a copy (texture function 1, colour 1, not
// blended, nearest), the rest under blend 3. Bound as attachment 1 of the passes the node begins (Metal's memoryless
// texture, add_memoryless_textures).
//@re D QuartzCore __ZN2CA3OGL25capture_in_place_backdropERNS0_8RendererEbb
Surface* Graph::ImplicitBackdrop(Frame& frame, Node& node, const std::vector<Surface*>& parents) {
    const std::vector<Surface*> collected = CollectInPlace(parents, frame.Under());
    Surface* target = static_cast<Surface*>(frame.render_target);
    const Bounds clip = node.state.clip.GetBounds();
    const Bounds region = Material::Tint::ImplicitBackdropBounds(DodOf(node), clip, target->bounds);
    if (region.w <= 0 || region.h <= 0) return nullptr;
    std::string error;
    SurfaceProperties properties;
    properties.format = PixelFormat::Rgba16Float;
    // add_memoryless_textures: a texture of the target's size, attachment 1 of its pass; the capture fills the region.
    Surface* backdrop = frame.GetContext().CreateSurface(target->bounds, Material::Tint::kImplicitBackdropSurfaceFlags | kExactSize, properties,
                                                         "implicit-backdrop-vibrant-color-matrix", &error);
    if (backdrop == nullptr) throw std::runtime_error("implicit-backdrop-vibrant-color-matrix: " + error);
    frame.PushSurface(backdrop, true, 8);
    F::Transform identity;
    identity.m[0] = identity.m[5] = identity.m[10] = identity.m[15] = 1.0;
    F::Gstate root;
    root.transform = &identity;
    root.clip = F::shape_from_rect(region.x, region.y, region.w, region.h);
    root.flags = 1;
    root.parent = frame.set_gstate(&root);
    F::DrawState& d = frame.State();
    const F::DrawState saved = d;
    for (std::size_t s = collected.size(); s-- > 0;) {
        Surface* parent = collected[s];
        const int fx0 = std::max(region.x, parent->bounds.x), fy0 = std::max(region.y, parent->bounds.y);
        const int fx1 = std::min(region.x + region.w, parent->bounds.x + parent->bounds.w);
        const int fy1 = std::min(region.y + region.h, parent->bounds.y + parent->bounds.h);
        const Bounds from {fx0, fy0, fx1 - fx0, fy1 - fy0};
        if (from.w > 0 && from.h > 0) {
            d.vertex_word = 0x3C003C003C003C00ull;
            if (s + 1 == collected.size()) d.blend_flags = static_cast<std::uint8_t>(d.blend_flags & ~1u);
            else d.blend_flags = static_cast<std::uint8_t>(d.blend_flags | 1u), d.blend = 3;
            d.fragment_shader = 1;
            d.vertex_shader = d.byte_12 = 0;
            frame.bind_surface(parent, 0, 0u, F::TextureFilter {0}, 0.0f);
            frame.ArrayStart();
            frame.array_rect(static_cast<float>(from.x), static_cast<float>(from.y), static_cast<float>(from.x + from.w),
                             static_cast<float>(from.y + from.h));
            F::Vertex* v = frame.array.vertices + frame.array.vertex_count - 4;
            const float x0 = float(from.x - parent->bounds.x), x1 = float(from.x + from.w - parent->bounds.x);
            const float y0 = float(from.y - parent->bounds.y), y1 = float(from.y + from.h - parent->bounds.y);
            const float sx[4] = {x0, x1, x1, x0}, sy[4] = {y0, y0, y1, y1};
            constexpr std::uint64_t kOne = 0x3C003C003C003C00ull;   // the vertex colour (+32): 1
            for (int k = 0; k < 4; ++k) {
                v[k].s0 = sx[k], v[k].t0 = sy[k];
                std::memcpy(reinterpret_cast<std::byte*>(v + k) + 32, &kOne, sizeof kOne);
            }
            frame.array_flush();
            frame.unbind_surface(parent, 0);
        }
    }
    d = saved;
    frame.set_gstate(root.parent);
    frame.PopSurface();
    frame.SetBorrowed(backdrop);
    return backdrop;
}

// None for a layer that draws nothing.
//@re D QuartzCore __ZN2CA3OGL11ImagingNode14retain_surfaceERfj
Surface* Graph::RetainSurface(Frame& frame, Node& node) {
    // LayerNode::retain_surface (0x18dd8f0e8) of a backdrop layer: its buffer's pyramid, when the buffer is captured with
    // bit 1 and not a copy (flags & 0xA == 2), the layer has no corner radius, the node's colour is 1 and the scale 1
    // (BackdropCapture26B131.md R4); otherwise the layer's own node.
    if (node.kind == NodeKind::Layer && backdrops_ != nullptr && node.layer->tree != nullptr && node.layer->tree->backdrop) {
        const BackdropBuffer* b = backdrops_->Find(node.layer->tree->backdrop.get());
        // Without a blur there is no pyramid: the buffer hands on the capture itself (buffer+48 is the capture, retained). Apple
        // renders the node instead when an edge antialiased layer lies between pixels; the capture is handed on there too (seam
        // BackdropCaptureBetweenPixels).
        Surface* handed = b == nullptr ? nullptr : b->pyramid != nullptr ? b->pyramid : b->capture;
        if (handed != nullptr && (b->flags & 0xA) == 2 && node.layer->fields->cornerRadius == 0.0 &&
            node.state.colour == 0x3C003C003C003C00ull && b->scale == 1.0f) {
            frame.GetContext().RetainSurface(handed);
            return handed;
        }
    }
    // BackdropNode::retain_surface (0x18dfbd9f8): its +248, the target, with a reference; no surface is made.
    if (node.kind == NodeKind::Backdrop) {
        if (node.surface != nullptr) frame.GetContext().RetainSurface(node.surface);
        return node.surface;
    }
    if (node.kind == NodeKind::Cache) return RetainCache(frame, node);
    if (node.kind == NodeKind::Layer && (node.layer->flags & kNothingDrawn) != 0) return nullptr;
    // FilterNode::retain_surface's in-place gate: node +0xF4 bit 0, L+40 bit 3 (a backdrop layer) and L+32 bit 3 clear.
    if (node.kind == NodeKind::Filter && node.inPlace && !node.layer->backdrop && (node.layer->flags & kNothingDrawn) == 0)
        return RetainInPlace(frame, node);
    Surface* made = nullptr;
    RenderNode(frame, node, &made);
    return made;
}

// FilterNode::retain_surface in place (0x18dfc0364): the source's surface, pushed with no clear when it already holds contents
// (an empty one is cleared), the filter drawn over it by emit_filter (source and target are the one surface, so the draw reads the
// destination), popped, and the same surface returned: the node makes none of its own. A source with no surface is the base's.
//@re D QuartzCore __ZN2CA3OGL10FilterNode14retain_surfaceERfj
Surface* Graph::RetainInPlace(Frame& frame, Node& node) {
    Surface* surface = RetainSurface(frame, *node.sources[0]);
    if (surface == nullptr) {
        Surface* made = nullptr;
        RenderNode(frame, node, &made);
        return made;
    }
    frame.PushSurface(surface, (surface->state & kHasContents) == 0, 0x40);
    ApplyFilter(frame, node, surface);
    frame.PopSurface();
    return surface;
}

// CacheNode::retain_surface (0x18dfbe07c): the item of its id, none: the source's surface. The item's surface when it holds
// one that contains the node's clip bounds, with one more reference; else the source renders (at scale 1: the node's +248),
// and the surface it made is kept in the item. The surface's protection options equal the context's here, by construction.
//@re D QuartzCore __ZN2CA3OGL9CacheNode14retain_surfaceERfj
Surface* Graph::RetainCache(Frame& frame, Node& node) {
    Context& context = frame.GetContext();
    CacheItem* item = context.CacheFetch(node.cacheId);
    if (item == nullptr) return RetainSurface(frame, *node.sources[0]);
    if (Surface* held = context.CacheGetSurface(item, node.state.clip.GetBounds()); held != nullptr) {
        context.RetainSurface(held);
        return held;
    }
    Surface* made = RetainSurface(frame, *node.sources[0]);
    context.CacheSetSurface(item, made);
    return made;
}

// QuadNode::apply (0x18dfbfcb8): the source's surface, over its bounds, as one textured rectangle through the node's
// transform, in the node's colour. No source surface, nothing. Minification 10 (the asg downsample) is a seam.
//@re D QuartzCore __ZN2CA3OGL8QuadNode5applyEfPPNS0_7SurfaceEPf
void Graph::ApplyQuad(Frame& frame, Node& node, Surface* source) {
    if (source == nullptr) return;
    if (node.minification == 10)
        throw std::logic_error("NOT VERIFIED: a QuadNode under minification filter 10 (downsample_surface filter 2 asg), R7");
    if (node.minification == 2 || node.minification == 3 || node.magnification == 3)
        throw std::logic_error("NOT VERIFIED: a QuadNode under a trilinear or cubic filter (its mip levels and sampler), QuadNode26B131.md");
    const F::Transform& transform = *node.state.transform;
    F::Rect rect {double(source->bounds.x), double(source->bounds.y), double(source->bounds.w), double(source->bounds.h)};
    if (std::max(source->bounds.w, source->bounds.h) >= 0x3FFFFFFF)
        rect = {-8.988465674311579e307, -8.988465674311579e307, std::numeric_limits<double>::max(), std::numeric_limits<double>::max()};
    const float q[4] = {0.0f, 0.0f, static_cast<float>(rect.w), static_cast<float>(rect.h)};
    UnderClip(frame, node.state, node.state.clip, [&] {
        F::DrawState& d = frame.State();
        if (!(d.blend < 2 || (d.blend == 3 && (source->marks & kOpaque) != 0))) d.blend_flags = static_cast<std::uint8_t>(d.blend_flags | 1u);
        d.vertex_word = node.state.colour;
        frame.bind_surface(source, 0, node.minification, node.magnification, node.lodBias);
        F::RectState state;
        state.rect = &rect;
        state.transform = &transform;
        state.bits = RectFilterBits(rect, transform, TransformFilterBits(transform, 1, 1), 1, 1);
        state.edge_mask = node.edgeMask;
        FillRectTex(frame, state, q);
        frame.unbind_surface(source, 0);
        d.blend_flags = static_cast<std::uint8_t>(d.blend_flags & ~1u);
    });
}

// The background colour and the contents, then the sublayers over them.
//@re D QuartzCore __ZN2CA3OGL9LayerNode5applyEfPPNS0_7SurfaceEPf
void Graph::ApplyLayer(Frame& frame, Node& node) {
    const GraphLayer& layer = *node.layer;
    if ((layer.flags & kNothingDrawn) != 0) return;
    if ((layer.flags & (kSdfElement | kSdfSubclass)) == (kSdfElement | kSdfSubclass)) ApplySdfElement(frame, node);
    // The buffer's filtered surface, or the capture itself for a layer without filters and for one a variableBlur reads under an opacity, whose
    // capture is not handed on as it is (RetainSurface); nothing for a captureOnly layer (0x18dd97fb8).
    const bool read = layer.fields->filters.empty() || std::ranges::any_of(layer.fields->filters, [](const auto& f) { return f->type == Filter::kVariableBlur; });
    const bool draws = layer.backdrop && (layer.fields->backdrop.flags & BackdropRecord::kCaptureOnly) == 0 && (layer.filteredBackdrop || read);
    const BackdropBuffer* const under = draws && backdrops_ != nullptr ? backdrops_->Find(layer.tree->backdrop.get()) : nullptr;
    Surface* const drawn = under == nullptr ? nullptr : layer.filteredBackdrop ? under->filtered : under->capture;
    if ((layer.flags & (kShadow | kBackground | kContents)) != 0 || drawn != nullptr) {
        const LayerPaint paint = PaintOf(layer);
        UnderClip(frame, node.state, node.state.clip, [&] {
            RenderShadowPath(frame, paint);
            // A backdrop layer's own drawing, before its background colour: the filtered capture drawn up, linear, in the layer's corners.
            if (drawn != nullptr) {
                F::DrawState& d = frame.State();
                d.vertex_word = node.state.colour;
                if (d.blend >= 2) d.blend_flags = static_cast<std::uint8_t>(d.blend_flags | 1u);
                frame.bind_surface(drawn, 0, 1, 1, 0.0f);
                BackdropRectState state {StateOf(layer, *node.state.transform), under};
                state.finish = MapToBackdrop;
                constexpr float kWritten[4] = {0, 1, 0, 1};   // MapToBackdrop writes over it
                const double radius = paint.cornersCutByMaskCorners ? 0.0 : layer.radius;
                FillRoundRectTex(frame, state, radius, radius, kWritten, layer.fields->maskedCorners & 0xFu, layer.fields->cornerCurve & 3u, nullptr);
                frame.unbind_surface(drawn, 0);
                d.blend_flags = static_cast<std::uint8_t>(d.blend_flags & ~1u);
            }
            RenderSolidBackground(frame, paint);
            if ((layer.flags & kContents) != 0) RenderContents(frame, paint, ContentsOf(layer));
        });
    }
    if ((layer.flags & kSublayer) != 0) RenderLayers(frame, SublayersOf(node));
    // render_border: over the sublayers.
    if ((layer.flags & kBorder) != 0) {
        const LayerPaint paint = PaintOf(layer);
        UnderClip(frame, node.state, node.state.clip, [&] { RenderBorder(frame, paint); });
    }
}

// A source with no surface covers nothing: nothing is drawn of it, and an inverted mask of nothing leaves source 0 whole.
//@re D QuartzCore __ZN2CA3OGL11CombineNode5applyEfPPNS0_7SurfaceEPf
void Graph::ApplyCombine(Frame& frame, Node& node, Surface* const surfaces[2]) {
    if (surfaces[0] == nullptr || (node.function == 5 && surfaces[1] == nullptr)) return;
    const std::uint8_t function = node.function == 6 && surfaces[1] == nullptr ? 3 : node.function;
    UnderClip(frame, node.state, Region(node.state.clip.GetBounds()), [&] {
        F::DrawState& d = frame.State();
        d.vertex_word = node.state.colour;
        if (d.blend >= 2) d.blend_flags = static_cast<std::uint8_t>(d.blend_flags | 1u);
        EmitCombine(frame, function, surfaces[0], surfaces[1], node.state.clip);
        d.blend_flags = static_cast<std::uint8_t>(d.blend_flags & ~1u);
    });
}

// BlendNode::apply (0x18dfc076c): the backdrop chain's surface replaces the target (function 1, +497 bit 0 clear), then,
// unless the blend is 2, the layer chain's over it under the blend (function 1, or 3 with the node colour when it is
// not 1). The debug draw (node+242 & 0x1E) is not taken.
//@re D QuartzCore __ZN2CA3OGL9BlendNode5applyEfPPNS0_7SurfaceEPf
void Graph::ApplyBlend(Frame& frame, Node& node, Surface* const surfaces[2]) {
    UnderClip(frame, node.state, Region(node.state.clip.GetBounds()), [&] {
        F::DrawState& d = frame.State();
        // The draw state's colour (+8) is the node's, as ImagingNode::render leaves it (ApplyCombine's).
        d.vertex_word = node.state.colour;
        d.blend_flags = static_cast<std::uint8_t>(d.blend_flags & ~1u);
        if (surfaces[0] != nullptr) EmitCombine(frame, 1, surfaces[0], nullptr, node.state.clip);
        if ((node.state.word & 0xFF) == 2 || surfaces[1] == nullptr) return;
        std::uint8_t function = 1;
        if (node.state.colour != 0x3C003C003C003C00ull) {
            d.vertex_word = node.state.colour;
            function = 3;
        }
        if (d.blend >= 2) d.blend_flags = static_cast<std::uint8_t>(d.blend_flags | 1u);
        EmitCombine(frame, function, surfaces[1], nullptr, node.state.clip);
        d.blend_flags = static_cast<std::uint8_t>(d.blend_flags & ~1u);
    });
}

// With no source the mask itself: the mask layer, the bounds' shape in colour 1, or the mask layer cut by the shape
// (blend 4). With one, the source drawn through the shape.
//@re D QuartzCore __ZN2CA3OGL8MaskNode5applyEfPPNS0_7SurfaceEPf
void Graph::ApplyMask(Frame& frame, Node& node, Surface* source) {
    const GraphLayer& layer = *node.layer;
    const F::Transform& transform = *node.state.transform;
    const unsigned corners = layer.fields->maskedCorners & 0xFu, curve = layer.fields->cornerCurve & 3u;
    F::DrawState& d = frame.State();
    if (node.sources[0] != nullptr) {
        if (source == nullptr) return;
        Region clip = node.state.clip;
        clip.Intersect(source->bounds);
        UnderClip(frame, node.state, clip, [&] {
            d.vertex_word = node.state.colour;
            if (d.blend >= 2) d.blend_flags = static_cast<std::uint8_t>(d.blend_flags | 1u);
            frame.bind_surface(source, 0, 0, 0, 0.0f);
            MaskRectState state {StateOf(layer, transform), source->bounds};
            state.finish = MapToSource;
            constexpr float kIdentity[4] = {0, 1, 0, 1};   // 0x18e10d3c0; MapToSource writes over it
            FillRoundRectTex(frame, state, layer.radius, layer.radius, kIdentity, corners, curve, nullptr);
            frame.unbind_surface(source, 0);
            d.blend_flags = static_cast<std::uint8_t>(d.blend_flags & ~1u);
        });
        return;
    }
    const bool maskLayer = (layer.flags & kHasMaskLayer) != 0;
    if (maskLayer) RenderLayers(frame, SublayersOf(node));
    if ((layer.flags & kNeedsClipMask) == 0) return;
    UnderClip(frame, node.state, node.state.clip, [&] {
        if (maskLayer) d.blend_flags = static_cast<std::uint8_t>(d.blend_flags | 1u);
        d.vertex_word = 0x3C003C003C003C00ull;
        FillRoundRect(frame, StateOf(layer, transform), layer.radius, layer.radius, corners, curve);
        d.blend_flags = static_cast<std::uint8_t>(d.blend_flags & ~1u);
    });
}

// A vibrantColorMatrix that stayed a node (another filter with it): what the target holds under the source goes through the matrix, the
// source's alpha its weight, and lies over the target.
//@re D QuartzCore __ZN2CA3OGLL27render_vibrant_color_matrixERNS0_8RendererEPKNS_6Render6FilterEPNS0_7SurfaceEfRKNS0_5LayerE
void Graph::ApplyVibrantFilter(Frame& frame, Node& node, Surface* source, const Region& clip) {
    namespace S = Material::SdfEffect;
    if (source == frame.render_target) throw std::logic_error("NOT VERIFIED: a vibrantColorMatrix over the target as its own source");
    std::array<std::uint16_t, 4> colour {};
    for (int i = 0; i < 4; ++i) colour[i] = static_cast<std::uint16_t>(node.state.colour >> (16 * i));
    const S::VibrantColorMatrixDraw draw = S::VibrantColorMatrixDrawOf(VibrantMatrixOf(*node.record->filter), colour, S::kContextGamma);
    F::DrawState& d = frame.State();
    UnderClip(frame, node.state, clip, [&](const Bounds& piece) {
        if (d.blend >= 2) d.blend_flags = static_cast<std::uint8_t>(d.blend_flags | 1u);
        d.fragment_shader = draw.fragmentProgram;
        d.vertex_shader = 0, d.byte_12 = 0;
        std::copy(draw.arguments.begin(), draw.arguments.end(), frame.FunctionArguments()[0]);
        Region covered(piece);
        covered.Intersect(source->bounds);
        frame.bind_surface(source, 0, 0, 0, 0.0f);
        for (const Bounds& r : covered.Rects()) TexQuad(frame, r, node.state.colour, source->bounds.x, source->bounds.y, 1.0, 1.0);
        frame.unbind_surface(source, 0);
        d.fragment_shader = 0;
        d.blend_flags = static_cast<std::uint8_t>(d.blend_flags & ~1u);
        d.vertex_word = node.state.colour;
    });
}

// Under the node's clip met with its domain: a colour-matrix record by emit_color_matrix, a gaussianBlur by its render
// (create_blur_surface_internal's passes, then upsample_blur_surface into the target).
//@re D QuartzCore __ZN2CA3OGL10FilterNode5applyEfPPNS0_7SurfaceEPf
void Graph::ApplyFilter(Frame& frame, Node& node, Surface* source) {
    if (source == nullptr) return;
    const FilterRecord& record = *node.record;
    Region clip = node.state.clip;
    clip.Intersect(DodOf(node));
    if (clip.Empty()) return;
    F::DrawState& d = frame.State();
    const std::uint32_t flags = FilterFlags(record);
    const bool opaqueAlpha = static_cast<std::uint16_t>(node.state.colour >> 48) == 0x3C00;
    // The surface's opaque bit (+0x9C bit 4) is not kept here: every source counts as translucent.
    constexpr bool sourceOpaque = false;
    const auto blended = [&] {
        if (d.blend >= 2 && (d.blend != 3 || !opaqueAlpha || !sourceOpaque || (flags & 0x40) == 0))
            d.blend_flags = static_cast<std::uint8_t>(d.blend_flags | 1u);
    };

    if (record.filter == nullptr) {
        // emit_color_matrix (0x18e00deac): the colour folded into the matrix's rows, then color_matrix_function's texture
        // function (3 for a diagonal in [0, 1], 18 to 22 else) over the source bound at unit 0, or, when the source is the
        // target itself (bind_filter_surface's current-target path), image function 42 and nothing bound.
        float m[20];
        std::copy_n(record.matrix, 20, m);
        float c[4];
        for (int i = 0; i < 4; ++i) c[i] = FloatOfHalf(static_cast<std::uint16_t>(node.state.colour >> (16 * i)));
        if (node.state.colour != 0x3C003C003C003C00ull) {
            const float ia = c[3] > 0.0f ? 1.0f / c[3] : 0.0f;
            for (int row = 0; row < 4; ++row)
                for (int k = 0; k < 5; ++k) m[row * 5 + k] *= row == 3 ? c[3] : c[row] * ia;
        }
        const bool inPlaceDraw = source == frame.render_target;
        UnderClip(frame, node.state, clip, [&](const Bounds& piece) {
            blended();
            // emit_filter's state+8 is the gstate's colour, color_matrix_function may replace it (functions 3 and 20).
            d.vertex_word = node.state.colour;
            ColorMatrixFunction(frame, m, false, sourceOpaque, record.unpremultiplied);
            const std::uint64_t colour = d.vertex_word;
            Region covered(piece);
            covered.Intersect(source->bounds);
            Region rest(piece);
            rest.Subtract(covered);
            if (F::need_transparent_source(frame) && !rest.Empty())
                throw std::logic_error("NOT VERIFIED: what emit_color_matrix draws outside its source");
            d.vertex_shader = inPlaceDraw ? 42 : 0;
            d.byte_12 = 0;
            if (!inPlaceDraw) frame.bind_surface(source, 0, 0, 0, 0.0f);
            for (const Bounds& r : covered.Rects()) TexQuad(frame, r, colour, source->bounds.x, source->bounds.y, 1.0, 1.0);
            if (!inPlaceDraw) frame.unbind_surface(source, 0);
            d.fragment_shader = 0;
            d.vertex_shader = 0;
            d.blend_flags = static_cast<std::uint8_t>(d.blend_flags & ~1u);
            d.vertex_word = node.state.colour;
        });
        return;
    }
    if (record.filter->type == Filter::kGlassBackground || record.filter->type == Filter::kGlassForeground)
        return ApplyGlassFilter(frame, node, source);
    if (record.filter->type == Filter::kVariableBlur) return ApplyVariableBlur(frame, node, source);
    if (record.filter->type == Filter::kVibrantColorMatrix) return ApplyVibrantFilter(frame, node, source, clip);
    for (const char* key : {"inputNormalizeEdges", "inputNormalizeEdgesTransparent"})
        if (record.filter->type == Filter::kGaussianBlur && record.filter->values.get_int_key(key, 0) != 0)
            throw std::logic_error(std::string("NOT VERIFIED: a FilterNode's gaussianBlur under ") + key);
    if (record.filter->type != Filter::kGaussianBlur)
        throw std::logic_error("NOT VERIFIED: the render of filter type " + std::to_string(record.filter->type) + " as a FilterNode");

    // GaussianBlurFilter::render: the sigma per axis is the radius times the target transform's scales.
    double sx = 1.0, sy = 1.0;
    AxisScales(*node.state.transform, sx, sy);
    const double radius = BlurRadius(*record.filter);
    const auto plan = Material::Blur::PlanGaussianBlur(static_cast<float>(sx * radius), static_cast<float>(sy * radius));
    if (!plan.seams.empty()) throw std::logic_error("NOT VERIFIED: " + plan.seams.front());
    if (plan.steps.empty()) throw std::logic_error("NOT VERIFIED: a blur of no step");

    // Glassier's edges (Blur.h): the transparent margin at least the blur's reach in pixels.
    const double reach = radius * static_cast<double>(std::bit_cast<float>(0x40333333u)) * std::max(sx, sy);
    const bool hard = record.filter->values.get_int_key("inputHardEdges", 0) != 0;
    const int pad = hard ? 0 : std::max(kGaussianBlurPad, static_cast<int>(std::ceil(reach)));
    // Under inputHardEdges (BlurState's edge mode 1) there is none: the source, which the ROI made larger, is cut to the layer's rectangle
    // (BlurParams +24), and every pass reads the edge's own texels past it.
    Bounds part = source->bounds;
    if (hard) {
        Rect cut = *BlurBounds(*record.filter, *node.layer->fields);
        cut.apply_transform(*node.state.transform);
        Region kept(RoundOut(cut));
        kept.Intersect(source->bounds);
        part = kept.GetBounds();
        if (part.w <= 0 || part.h <= 0) return;
    }
    const Bounds within{part.x - source->bounds.x, part.y - source->bounds.y, part.w, part.h};
    const auto roundUp = [](int value, int factor) { return (value + factor - 1) / factor * factor; };
    int width = roundUp(part.w + 2 * pad, plan.factorX), height = roundUp(part.h + 2 * pad, plan.factorY);
    Context& context = frame.GetContext();
    std::vector<Surface*> made;
    const auto surface = [&](int w, int h) {
        std::string error;
        Surface* s = context.CreateSurface({0, 0, w, h}, kGaussianBlurSurfaceFlags | kExactSize, {}, "GaussianBlur", &error);
        if (s == nullptr) {
            for (Surface* m : made) context.ReleaseSurface(m);
            throw std::runtime_error("GaussianBlur: " + error);
        }
        made.push_back(s);
        return s;
    };
    Surface* padded = surface(width, height);
    std::vector<Surface*> targets;
    for (const Material::Blur::GaussianBlurStep& step : plan.steps) {
        width /= step.factorX, height /= step.factorY;
        targets.push_back(surface(width, height));
    }
    frame.PushSurface(padded, true, 0);
    frame.PopSurface();
    const bool uber = d.uber_fixed;
    d.uber_fixed = false;
    Surface* last = DrawGaussianBlurSteps(frame, source, plan, pad, padded, targets, false, hard ? &within : nullptr);
    // BlurParams+16: the matrix a gaussianBlur took (can_append_color_matrix) is one more pass over the blur's last surface,
    // in place, before the upsample (FilterApply26B131.md section 6.3).
    if (record.hasMatrix) DrawBlurColorMatrix(frame, last, record.matrix);
    d.uber_fixed = uber;

    // upsample_blur_surface: texture function 1, or 3 with a colour, bilinear, a quad a rectangle of the clip.
    const std::uint64_t colour = node.state.colour;
    UnderClip(frame, node.state, clip, [&](const Bounds& piece) {
        blended();
        d.fragment_shader = colour == 0x3C003C003C003C00ull ? 1 : 3;
        d.vertex_shader = d.byte_12 = 0;
        frame.bind_surface(last, 0, 1, 1, 0.0f);
        TexQuad(frame, piece, colour, double(part.x) - pad, double(part.y) - pad, plan.factorX, plan.factorY);
        frame.unbind_surface(last, 0);
        d.fragment_shader = 0;
        d.blend_flags = static_cast<std::uint8_t>(d.blend_flags & ~1u);
    });
    for (Surface* s : made) context.ReleaseSurface(s);
}

// ShadowNode::apply's silhouette path ("emit_shadow", LayerSilhouetteShadow26B131.md sections 2 to 7): the source (the layer's own
// content) blurred by Context::blur_surface with sigma shadowRadius times the transform's axis scales, drawn back with texture function 11
// (C * I0.a: only the blurred alpha) at the padded rectangle moved by the offset taken as a vector through the transform, in the shadow's
// colour times its opacity byte / 255 times the node's colour (set_shadow_color); then the content over it, source-over (emit_combine).
// The working surface's pad is ApplyFilter's (Glassier's edges, Blur.h), at least ceil(2.8 sigma).
//@re D QuartzCore __ZN2CA3OGL10ShadowNode5applyEfPPNS0_7SurfaceEPf
void Graph::ApplyShadow(Frame& frame, Node& node, Surface* source) {
    if (source == nullptr) return;
    const LayerFields& f = *node.layer->fields;
    Region clip = node.state.clip;
    clip.Intersect(DodOf(node));
    if (clip.Empty()) return;
    F::DrawState& d = frame.State();
    const F::Transform& t = *node.state.transform;
    double ox = 0.0, oy = 0.0;
    if ((t.flags & F::Transform::kMatrix) != 0) {
        const std::array<double, 4> axes = AxesAtOrigin(t);
        ox = axes[0] * f.shadowOffset[0] + axes[2] * f.shadowOffset[1];
        oy = axes[1] * f.shadowOffset[0] + axes[3] * f.shadowOffset[1];
    } else {
        if ((t.flags & (F::Transform::kFlipX | F::Transform::kFlipY | F::Transform::kRotate90)) != 0)
            throw std::logic_error("NOT VERIFIED: a silhouette shadow's offset under a flipped or turned transform without a matrix");
        const double k = (t.flags & F::Transform::kScale) != 0 ? t.scale : 1.0;
        ox = k * f.shadowOffset[0], oy = k * f.shadowOffset[1];
    }
    const auto blended = [&] {
        if (d.blend >= 2) d.blend_flags = static_cast<std::uint8_t>(d.blend_flags | 1u);
    };

    // The colour: the shadow's halves times opacity byte x 0.003921569f, times the node's colour per channel when it is not 1.
    const float op = static_cast<float>(f.shadowOpacity) * 0.003921569f;
    std::uint64_t colour = 0;
    for (int i = 0; i < 4; ++i) {
        float c = FloatOfHalf(HalfOfFloat(f.shadowColor[i])) * op;
        if (node.state.colour != 0x3C003C003C003C00ull) c *= FloatOfHalf(static_cast<std::uint16_t>(node.state.colour >> (16 * i)));
        colour |= std::uint64_t {HalfOfFloat(c)} << (16 * i);
    }

    double sx = 1.0, sy = 1.0;
    AxisScales(t, sx, sy);
    const float sigmaX = static_cast<float>(f.shadowRadius * sx), sigmaY = static_cast<float>(f.shadowRadius * sy);
    if (!(sigmaX > 0.0f) || !(sigmaY > 0.0f) || sigmaX > 1.0e4f || sigmaY > 1.0e4f)
        throw std::logic_error("NOT VERIFIED: a silhouette shadow of no blur or of a sigma over the cap");
    const auto plan = Material::Blur::PlanGaussianBlur(sigmaX, sigmaY);
    if (!plan.seams.empty()) throw std::logic_error("NOT VERIFIED: " + plan.seams.front());
    if (plan.steps.empty()) throw std::logic_error("NOT VERIFIED: a blur of no step");
    const int pad = std::max(kGaussianBlurPad, static_cast<int>(std::ceil(2.8 * std::max(sigmaX, sigmaY))));
    const auto roundUp = [](int value, int factor) { return (value + factor - 1) / factor * factor; };
    int width = roundUp(source->width + 2 * pad, plan.factorX), height = roundUp(source->height + 2 * pad, plan.factorY);
    Context& context = frame.GetContext();
    std::vector<Surface*> made;
    const auto surface = [&](int w, int h) {
        std::string error;
        Surface* s = context.CreateSurface({0, 0, w, h}, kGaussianBlurSurfaceFlags | kExactSize, {}, "Shadow", &error);
        if (s == nullptr) {
            for (Surface* m : made) context.ReleaseSurface(m);
            throw std::runtime_error("Shadow: " + error);
        }
        made.push_back(s);
        return s;
    };
    Surface* padded = surface(width, height);
    std::vector<Surface*> targets;
    for (const Material::Blur::GaussianBlurStep& step : plan.steps) {
        width /= step.factorX, height /= step.factorY;
        targets.push_back(surface(width, height));
    }
    frame.PushSurface(padded, true, 0);
    frame.PopSurface();
    const bool uber = d.uber_fixed;
    d.uber_fixed = false;
    Surface* last = DrawGaussianBlurSteps(frame, source, plan, pad, padded, targets);
    d.uber_fixed = uber;

    // The shadow: the working rectangle moved by the offset, met with the clip.
    const double x0 = double(source->bounds.x) - pad + ox, y0 = double(source->bounds.y) - pad + oy;
    Region under(Bounds {static_cast<int>(std::floor(x0)), static_cast<int>(std::floor(y0)),
                         static_cast<int>(std::ceil(x0 + source->width + 2.0 * pad) - std::floor(x0)),
                         static_cast<int>(std::ceil(y0 + source->height + 2.0 * pad) - std::floor(y0))});
    under.Intersect(clip);
    UnderClip(frame, node.state, under, [&](const Bounds& piece) {
        blended();
        d.fragment_shader = 11;
        d.vertex_shader = d.byte_12 = 0;
        frame.bind_surface(last, 0, 1, 1, 0.0f);
        TexQuad(frame, piece, colour, x0, y0, plan.factorX, plan.factorY);
        frame.unbind_surface(last, 0);
        d.fragment_shader = 0;
        d.blend_flags = static_cast<std::uint8_t>(d.blend_flags & ~1u);
    });
    for (Surface* m : made) context.ReleaseSurface(m);

    // The content over it: the source, plain source-over, in the node's colour.
    Region content = clip;
    content.Intersect(source->bounds);
    // A node that copies into a surface of its own (blend 1) has the shadow there by now.
    UnderClip(frame, node.state, content, [&](const Bounds& piece) {
        const auto copies = d.blend;
        if (copies == 1) d.blend = 3;
        blended();
        d.fragment_shader = node.state.colour == 0x3C003C003C003C00ull ? 1 : 3;
        d.vertex_shader = d.byte_12 = 0;
        frame.bind_surface(source, 0, 0, 0, 0.0f);
        TexQuad(frame, piece, node.state.colour, source->bounds.x, source->bounds.y, 1.0, 1.0);
        frame.unbind_surface(source, 0);
        d.fragment_shader = 0;
        d.blend_flags = static_cast<std::uint8_t>(d.blend_flags & ~1u);
        d.blend = copies;
    });
}

// The layer's own transform as CA::Render::Layer keeps it (+0x10 -> +0x38): a matrix only when the layer has one other than the identity,
// none otherwise; emit_sdf_bounds_internal reads its 2x2 to turn the field with the element.
//@re D QuartzCore __ZN2CA3OGLL24emit_sdf_bounds_internalERNS0_7ContextEPKNS0_5LayerEfffNS_4Vec2IfEEPNS0_7SurfaceEffbfS7_
const double* OwnMatrix(const LayerFields& f) {
    static constexpr std::array<double, 16> kIdentity {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
    return f.transform == kIdentity ? nullptr : f.transform.data();
}

// The element branch of LayerNode::apply (0x18dd8ab94): the blend prepare_sublayers_sdf_blending chose (copy, sdf_union
// 58, sdf_subtraction 59), the owner's smoothness splatted at +288, texture function 1, emit_sdf_bounds_internal over the
// element's shape. The pass ends after it so the next element reads what it wrote. The glass's kernels draw it, as
// the glass's field does, not the graph's uber function.
//@re D QuartzCore __ZN2CA3OGL9LayerNode5applyEfPPNS0_7SurfaceEPf
void Graph::ApplySdfElement(Frame& frame, Node& node) {
    const GraphLayer& layer = *node.layer;
    const LayerFields& f = *layer.fields;
    if ((f.maskedCorners & 0xF) != 0xF) throw std::logic_error("NOT VERIFIED: an SDF element with masked corners");
    const GraphLayer* owner = layer.owner;
    const Material::SdfEffect::SdfElementDraw draw =
        Material::SdfEffect::SdfElementDrawOf(layer.sdfBlend, f.element.operation == 1, owner != nullptr,
                                              owner != nullptr ? owner->fields->sdf.smoothness : 0.0f, owner != nullptr ? owner->flags : 0,
                                              layer.inner, layer.outer);
    F::LayerExtension extension;
    extension.corner_radius = std::isnan(f.cornerRadius) ? F::kCapsuleCornerRadius : static_cast<float>(f.cornerRadius);
    extension.gradient_ovalization = f.element.gradientOvalization;
    F::Layer element;
    element.transform = *node.state.transform;
    element.bounds = f.bounds;
    element.matrix = OwnMatrix(f);
    element.corner_curve = f.cornerCurve;
    element.padding_x = layer.inner;
    element.padding_y = layer.outer;
    element.extension = &extension;
    F::DrawState& d = frame.State();
    const bool uber = d.uber_fixed;
    d.uber_fixed = false;
    // Record +16 == 1, the contents mode: the image through ContentsGeometry, under the same blend and smoothness.
    if (f.element.mode == 1) {
        UnderClip(frame, node.state, node.state.clip, [&] {
            const std::uint8_t blend = d.blend;
            d.blend_flags = static_cast<std::uint8_t>(d.blend_flags | 1);
            d.blend = draw.blend;
            if (!draw.blendKept) d.blend_flags = static_cast<std::uint8_t>(d.blend_flags & ~1);
            for (int i = 0; i < 4; ++i) d.blend_state[i] = draw.smoothness;
            frame.ArrayStart();
            RenderSdfContents(frame, PaintOf(layer), ContentsOf(layer), f.element.zeroValueDistance, f.element.oneValueDistance);
            d.blend_flags = static_cast<std::uint8_t>(d.blend_flags & ~1);
            d.blend = blend;
        });
        d.uber_fixed = uber;
        return;
    }
    UnderClip(frame, node.state, node.state.clip, [&] {
        const std::uint8_t blend = d.blend;
        d.blend_flags = static_cast<std::uint8_t>(d.blend_flags | 1);
        d.blend = draw.blend;
        if (!draw.blendKept) d.blend_flags = static_cast<std::uint8_t>(d.blend_flags & ~1);
        for (int i = 0; i < 4; ++i) d.blend_state[i] = draw.smoothness;
        d.fragment_shader = 1;
        frame.ArrayStart();
        F::emit_sdf_bounds_internal(frame, &element, nullptr, true, draw.a5, draw.a6, 0.0f, 0.0f, 0.0f, 1.0f,
                                    f.element.gradientOvalization, 0.0f, F::Float2 {0.0f, 0.0f});
        // Emptied as ApplySdf's: what a one-part element and its surround flushed is not drawn again into the next target.
        frame.array.vertex_count = 0;
        frame.array.index_cursor = frame.array.index_storage;
        frame.array.index_count = 0;
        frame.array.index_capacity = F::ArrayState::kIndexCapacityAfterFlush;
        d.fragment_shader = 0;
        d.blend_flags = static_cast<std::uint8_t>(d.blend_flags & ~1);
        d.blend = blend;
    });
    d.uber_fixed = uber;
}

// LayerNode::filter_source_layer: the first layer of the source list whose name has the same bytes.
//@re D QuartzCore __ZN2CA3OGL9LayerNode19filter_source_layerEPKNS_6Render6StringE
GraphLayer* Graph::FilterSourceLayer(Node& layerNode, const std::string& name) {
    if (name.empty()) return nullptr;
    SublayersOf(layerNode);
    for (GraphLayer* sub : layerNode.filterSources)
        if (sub->fields->name == name) return sub;
    return nullptr;
}

// FilterNode::apply for glassBackground and glassForeground (FilterApply26B131.md 1): the source layer by the filter's
// key 462 and its surface over filter_source_roi (none for an inlined element, which the filter draws analytically);
// the clip the node's clip met with its DOD; the gstate's word (w & 0x500) | (w & 0xFF); the blended bit (filter_flags
// 6 has no 0x40); a8 the buffer's bit 0; then the subclass's render with the scale 1, the pyramid at its sample scale
// and the field at 1. The foreground over a field asks the base class's filter_source_roi, which returns at once.
//@re D QuartzCore __ZN2CA3OGL10FilterNode5applyEfPPNS0_7SurfaceEPf
void Graph::ApplyGlassFilter(Frame& frame, Node& node, Surface* source) {
    const FilterRecord& record = *node.record;
    const Filter& filter = *record.filter;
    GraphLayer& layer = *node.layer;
    const BackdropBuffer* buffer = backdrops_ != nullptr && layer.tree != nullptr && layer.tree->backdrop
                                       ? backdrops_->Find(layer.tree->backdrop.get())
                                       : nullptr;
    const bool fromPyramid = buffer != nullptr && source != nullptr && (source == buffer->pyramid || source == buffer->capture);
    // Out of the destination, or under a pixel of it: capture_backdrop had no region and there is nothing behind the lens to bend.
    if (filter.type == Filter::kGlassForeground && buffer != nullptr && buffer->capture == nullptr) return;
    // A backdrop layer's second glass filter takes the first's offscreen as its source (the in-place gate is shut for
    // it); how glassForeground reads that surface is not read.
    if (filter.type == Filter::kGlassForeground && !fromPyramid)
        throw std::logic_error("NOT VERIFIED: glassForeground over the offscreen of the filter before it");
    Surface* surfaces[2] {source, nullptr};
    float scales[2] {fromPyramid ? buffer->sampleScale : 1.0f, 1.0f};

    // Step 0: the source layer and its surface.
    GraphLayer* src = (filter.flags & Filter::kSourceSublayer) != 0 ? FilterSourceLayer(*layer.layerNode, filter.sourceSublayerName) : nullptr;
    if (src != nullptr && src->inlined == nullptr) {
        Rect r = std::max(node.roi.w, node.roi.h) >= 0x3FFFFFFF
                     ? Rect {-std::numeric_limits<double>::max(), -std::numeric_limits<double>::max(), std::numeric_limits<double>::max(),
                             std::numeric_limits<double>::max()}
                     : Rect {double(node.roi.x), double(node.roi.y), double(node.roi.w), double(node.roi.h)};
        r.unapply_transform(*node.state.transform);
        Bounds region = RoundOut(r);
        // The foreground's is the base class's, which leaves the region as it is (0x18de92f5c).
        if (filter.type == Filter::kGlassBackground) region = GlassBackgroundSourceRoi(filter, region);
        Rect back {double(region.x), double(region.y), double(region.w), double(region.h)};
        back.apply_transform(*node.state.transform);
        surfaces[1] = RetainFilterSourceSurface(frame, *src, RoundOut(back), true);
        if (surfaces[1] != nullptr) src = nullptr;
    }

    // Steps 1 to 3: the clip, the gstate word, the blended bit.
    Region clip = node.state.clip;
    clip.Intersect(DodOf(node));
    if (clip.Empty()) {
        if (surfaces[1] != nullptr) frame.GetContext().ReleaseSurface(surfaces[1]);
        return;
    }
    NodeState state = node.state;
    state.word = (node.state.word & 0x500u) | (node.state.word & 0xFFu);
    // Step 4: a8, the buffer's +0xE0 bit 0, when this is the backdrop layer's first filter.
    const bool a8 = buffer != nullptr && !layer.fields->filters.empty() && layer.fields->filters[0].get() == &filter && (buffer->flags & 1) != 0;
    (void)a8;

    // The analytic path's holder: the source layer with its inlined element at +0xC8.
    F::LayerExtension extension;
    F::Layer element;
    F::Layer holder;
    const F::Layer* a8Layer = nullptr;
    if (src != nullptr && src->inlined != nullptr) {
        const GraphLayer& e = *src->inlined;
        const LayerFields& ef = *e.fields;
        extension.corner_radius = std::isnan(ef.cornerRadius) ? F::kCapsuleCornerRadius : static_cast<float>(ef.cornerRadius);
        extension.gradient_ovalization = ef.element.gradientOvalization;
        element.transform = e.transform;
        element.bounds = ef.bounds;
        element.matrix = OwnMatrix(ef);
        element.corner_curve = ef.cornerCurve;
        element.padding_x = e.inner;
        element.padding_y = e.outer;
        element.extension = &extension;
        holder.sdf_layer = &element;
        a8Layer = &holder;
    }
    F::Layer self;
    self.bounds = layer.fields->bounds;
    const F::KeyValueArray& values = filter.values;
    const F::Filter keys {&values};
    F::Surface* given[2] {surfaces[0], surfaces[1]};
    F::DrawState& d = frame.State();
    const bool uber = d.uber_fixed;
    d.uber_fixed = false;
    UnderClip(frame, state, clip, [&] {
        // emit_filter: the draw state's colour is the gstate's (gstate+0x20 into state+8).
        d.vertex_word = state.colour;
        if (d.blend >= 2) d.blend_flags = static_cast<std::uint8_t>(d.blend_flags | 1u);
        if (filter.type == Filter::kGlassBackground) {
            F::GlassBackgroundFilter {}.render(&keys, &self, frame, 1.0f, given, scales, a8Layer, nullptr);
        } else {
            frame.ArrayStart();
            F::GlassForegroundFilter {}.render(&keys, &self, frame, 1.0f, given, scales, a8Layer, nullptr);
        }
        d.blend_flags = static_cast<std::uint8_t>(d.blend_flags & ~1u);
    });
    d.uber_fixed = uber;
    if (surfaces[1] != nullptr) frame.GetContext().ReleaseSurface(surfaces[1]);
}

// FilterNode::apply for variableBlur: the source layer by the filter's key 462 over the node's clip (the base class's
// filter_source_roi), then VariableBlurFilter::render (0x18deb8e9c) and Context::variable_blur_surface (0x18de2c470): a pyramid of
// the source, transparent past it, and texture function 41 over it with the mask at unit 1. The scales of both surfaces are 1 here.
//@re D QuartzCore __ZN2CA3OGL7Context21variable_blur_surfaceEfPNS0_7SurfaceEfS3_fPNS_6Render7TextureERKNS_4Mat4IdEERKNS1_10BlurParamsEPfPS3_
void Graph::ApplyVariableBlur(Frame& frame, Node& node, Surface* source) {
    const Filter& filter = *node.record->filter;
    const F::KeyValueArray& keys = filter.values;
    for (const char* key : {"inputDither", "inputNormalizeEdgesTransparent"})
        if (keys.get_float_key(key, 0.0) != 0.0) throw std::logic_error(std::string("NOT VERIFIED: a variableBlur with ") + key);
    if (node.state.colour != 0x3C003C003C003C00ull) throw std::logic_error("NOT VERIFIED: a variableBlur drawn under a colour");
    Region clip = node.state.clip;
    clip.Intersect(DodOf(node));
    // The domain is rounded out and the capture inwards (round_inwards_clamped): a row only the first holds has no source, and under
    // inputNormalizeEdges it would come out black. What Apple shows there is not read; here what is beneath stays.
    if (source != nullptr) clip.Intersect(source->bounds);
    GraphLayer* src = (filter.flags & Filter::kSourceSublayer) != 0 ? FilterSourceLayer(*node.layer->layerNode, filter.sourceSublayerName) : nullptr;
    double sx = 1.0, sy = 1.0;
    AxisScales(*node.state.transform, sx, sy);
    const float radius = static_cast<float>(sy * keys.get_float_key("inputRadius", 0.0));
    // The blur fill: its opacities held to 0..1, the darker and the lighter to 1 together.
    const auto opacity = [&](const char* key) { return static_cast<float>(std::clamp(static_cast<double>(keys.get_float_key(key, 0.0)), 0.0, 1.0)); };
    float darken = opacity("inputBlurFillDarkenOpacity"), lighten = opacity("inputBlurFillLightenOpacity");
    const float normal = opacity("inputBlurFillNormalOpacity");
    if (const float both = darken + lighten; both > 1.0f) darken /= both, lighten /= both;
    const float fill = darken > 0.0f || lighten > 0.0f || normal > 0.0f ? static_cast<float>(std::max(sx, sy) * keys.get_float_key("inputBlurFillBlurRadius", 0.0)) : 0.0f;
    if (clip.Empty() || src == nullptr || (radius == 0.0f && fill == 0.0f) || source->width <= 0 || source->height <= 0) return;
    Surface* mask = RetainFilterSourceSurface(frame, *src, node.state.clip.GetBounds(), false);
    if (mask == nullptr) return;

    const Material::VariableBlurParameters parameters = Material::ComputeVariableBlurParameters(
        static_cast<std::uint32_t>(source->width), static_cast<std::uint32_t>(source->height),
        {source->bounds.x, source->bounds.y, source->bounds.w, source->bounds.h}, 0.0f, std::max(radius, fill), 1.0f, false, keys.get_int_key("inputZeroFillEdges", 1) != 0);
    const PyramidRequest request = PyramidRequestOf(parameters, 1.0f);
    const PyramidShape shape = PyramidShapeOf(request);
    Context& context = frame.GetContext();
    std::string error;
    Surface* pyramid = context.CreateSurface(shape.bounds, kPyramidSurfaceFlags | kExactSize | (shape.levels > 1 ? kMipLevels : 0u), {shape.levels},
                                             "variable-blur-mip", &error);
    if (pyramid == nullptr) {
        context.ReleaseSurface(mask);
        throw std::runtime_error("variable-blur-mip: " + error);
    }
    F::DrawState& d = frame.State();
    const bool uber = d.uber_fixed;
    d.uber_fixed = false;
    DrawPyramidPasses(frame, source, pyramid, request, PyramidEdge::Transparent);
    const bool fade = keys.get_int_key("inputFade", 0) != 0;
    UnderClip(frame, node.state, clip, [&](const Bounds& piece) {
        if (d.blend >= 2) d.blend_flags = static_cast<std::uint8_t>(d.blend_flags | 1u);
        d.fragment_shader = 41;
        d.vertex_shader = d.byte_12 = 0;
        frame.bind_surface(pyramid, 0, 1, 1, 0.0f);
        frame.bind_surface(mask, 1, 1, 1, 0.0f);
        auto& u = frame.FunctionArguments();
        u[0][0] = radius * 1.6f, u[0][1] = 0.0f, u[0][2] = keys.get_int_key("inputNormalizeEdges", 0) != 0 ? 1.0f : 0.0f, u[0][3] = 0.0f;
        const float k = fade ? std::bit_cast<float>(1034147594) : 1.0f;
        u[1][0] = 0.25f / static_cast<float>(pyramid->width), u[1][1] = 0.25f / static_cast<float>(pyramid->height);
        u[1][2] = 1.0f / k, u[1][3] = (fade ? -0.02f : 2.0f) / k;
        u[2][0] = fill * 1.6f, u[2][1] = darken, u[2][2] = lighten, u[2][3] = normal;
        for (int i = 0; i < 4; ++i) u[3][i] = 0.0f;
        frame.ArrayStart();
        // Context::ClippedArray: the pyramid's rectangle cut to the clip's, the coordinates with it.
        const Material::Bounds& b = parameters.bounds;
        const float x0 = static_cast<float>(std::max(b.x, piece.x)), y0 = static_cast<float>(std::max(b.y, piece.y));
        const float x1 = static_cast<float>(std::min(b.x + b.w, piece.x + piece.w)), y1 = static_cast<float>(std::min(b.y + b.h, piece.y + piece.h));
        frame.array_rect(x0, y0, x1, y1);
        F::Vertex* v = frame.array.vertices + frame.array.vertex_count - 4;
        const float mx = static_cast<float>(b.x - mask->bounds.x), my = static_cast<float>(b.y - mask->bounds.y);
        const float bx = static_cast<float>(b.x), by = static_cast<float>(b.y);
        const float s[4] {x0 - bx, x1 - bx, x1 - bx, x0 - bx}, t[4] {y0 - by, y0 - by, y1 - by, y1 - by};
        for (int i = 0; i < 4; ++i) v[i].s0 = s[i], v[i].t0 = t[i], v[i].s1 = mx + s[i], v[i].t1 = my + t[i];
        frame.array_flush();
        frame.unbind_surface(mask, 1);
        frame.unbind_surface(pyramid, 0);
        d.fragment_shader = 0;
        d.blend_flags = static_cast<std::uint8_t>(d.blend_flags & ~1u);
    });
    d.uber_fixed = uber;
    context.ReleaseSurface(pyramid);
    context.ReleaseSurface(mask);
}

// SDFNode::apply (TintGroup26B131.md, KeyFillHighlightLayer26B131.md "The draw"): per draw of the effect (8 the key/fill
// highlight, 2 the fill, 3 the gradient), the draw state's +16 the texture function, Context+176.. its arguments, +497 |= 1,
// then emit_sdf_bounds(context, Layer+200, 0, 1, 4096.0, 1.0, 0, ...) over the inlined element, or one quad over the field
// surface, under the node's gstate (its blend and L+88 record).
//@re D QuartzCore __ZN2CA3OGL7SDFNode5applyEfPPNS0_7SurfaceEPf
void Graph::ApplySdf(Frame& frame, Node& node, Surface* source) {
    namespace S = Material::SdfEffect;
    namespace T = Material::Tint;
    GraphLayer& layer = *node.layer;
    const F::SdfLayer& sdf = layer.fields->sdf;
    if (source == nullptr && layer.inlined == nullptr) return;
    SublayersOf(*layer.layerNode);
    const int elements = (layer.flags & kSdfMultipleElements) != 0 ? 2 : (layer.inlined != nullptr ? 1 : 0);
    // The node colour (+80 of the tail), four halves.
    const std::uint64_t c = node.state.colour;
    const std::array<std::uint16_t, 4> halves {static_cast<std::uint16_t>(c), static_cast<std::uint16_t>(c >> 16),
                                               static_cast<std::uint16_t>(c >> 32), static_cast<std::uint16_t>(c >> 48)};
    std::vector<S::EffectDraw> draws;
    Texture* map = nullptr;
    if (sdf.effect_type == F::SdfLayer::kKeyFillHighlight) {
        // The render layer's record from +0x18: the effect run, its type, the smoothness (configureLayer's bytes).
        S::KeyFillHighlightRecord record;
        std::memcpy(record.bytes.data() + F::SdfLayer::kEffectStart, sdf.effect, sizeof sdf.effect);
        record.bytes[0x98] = sdf.effect_type;
        std::memcpy(record.bytes.data() + 0x9C, &sdf.smoothness, sizeof sdf.smoothness);
        S::KeyFillHighlightContext context;
        context.effectOffset = sdf.effect_offset;
        context.modulation = halves;
        context.drawsField = S::KeyFillDrawsField(S::SdfOwnerFlags(sdf.gaussian_radius, elements, false));
        context.colorMatch = S::ColorMatchedLayerColor;
        draws = S::KeyFillHighlightDraws(record, context);
    } else if (sdf.effect_type == F::SdfLayer::kFill) {
        // Effect 2 (~600-612): tf 60, (the effect offset +0xA4, 0, 0, 0) and the colour at +0x18 times the node colour.
        float colour[4];
        std::memcpy(colour, sdf.effect, sizeof colour);
        S::EffectDraw draw;
        draw.textureFunction = T::kSdfFillTextureFunction;
        const std::array<float, 60> arguments = T::SdfFillArguments(sdf.effect_offset, {colour[0], colour[1], colour[2], colour[3]}, halves);
        draw.arguments = arguments;
        draws.push_back(draw);
    } else if (sdf.effect_type == F::SdfLayer::kGradient) {
        // Effect 3 (~476-520): tf 61, (offset, first, last, -1 / (last - first)) and the node colour; the colour map of the
        // Gradient at +0x18, made at the first apply (cached at +0x20 there; made per draw here), bound at unit 1.
        if (!layer.fields->gradient) throw std::logic_error("NOT VERIFIED: a gradient SDF layer without its Gradient");
        const T::Gradient& gradient = layer.fields->gradient->gradient;
        const std::optional<T::ColorMap> colours = T::CreateColorMap(gradient);
        if (!colours) return;
        if (colours->headroom > 1.0f) throw std::logic_error("NOT VERIFIED: a colour map above headroom 1 (its colour space)");
        std::string error;
        TextureDescription description;
        description.width = 256, description.height = 1, description.format = PixelFormat::Rgba16Float;
        map = frame.GetContext().CreateTexture(description, &error);
        if (map == nullptr || !frame.GetContext().UpdateTexture(map, std::as_bytes(std::span(colours->texels)), 1, &error))
            throw std::runtime_error("the gradient's colour map: " + error);
        S::EffectDraw draw;
        draw.textureFunction = T::kSdfGradientTextureFunction;
        const std::array<float, 60> arguments = T::SdfGradientArguments(sdf.effect_offset, gradient.locations, halves);
        draw.arguments = arguments;
        draws.push_back(draw);
    } else if (sdf.effect_type == F::SdfLayer::kGradientContour) {
        // Effect 4 (asm 0x18dfc2634..0x18dfc2a5c): tf 62; the record from +0x18: start colour (+0), end (+0x14), angle (+0x28),
        // radius, shadow effect offset, shadow gradient start and end, shadow alpha (+0x2C..+0x3C), gradient offset (+0x40).
        // Context+176: the effect offset, -1 / radius, the shadow's (start, end, offset, alpha) by the table 0x18E1183F0, 0, the
        // gradient offset, the angle's sine and cosine (of the float), 0, 0; +256 and +336 the colours times the node colour
        // when it is not white. The quad is the layer's rect, map_ giving the second coordinate.
        const auto at = [&](std::size_t offset) {
            float value;
            std::memcpy(&value, sdf.effect + offset, sizeof value);
            return value;
        };
        // The colours times the node colour as the fill's (TintDraw.cpp SdfFillArguments, the same FCVTL and FMUL).
        const std::array<float, 60> start = T::SdfFillArguments(0.0f, {at(0x00), at(0x04), at(0x08), at(0x0C)}, halves);
        const std::array<float, 60> end = T::SdfFillArguments(0.0f, {at(0x14), at(0x18), at(0x1C), at(0x20)}, halves);
        const float angle = at(0x28);
        S::EffectDraw draw;
        draw.textureFunction = T::kSdfContourTextureFunction;
        draw.arguments = {};
        draw.arguments[0] = sdf.effect_offset;
        draw.arguments[1] = -1.0f / at(0x2C);
        draw.arguments[2] = at(0x34), draw.arguments[3] = at(0x38), draw.arguments[4] = at(0x30), draw.arguments[5] = at(0x3C);
        draw.arguments[7] = at(0x40);
        draw.arguments[8] = std::sin(angle), draw.arguments[9] = std::cos(angle);
        for (std::size_t k = 0; k < 4; ++k) draw.arguments[20 + k] = start[20 + k], draw.arguments[40 + k] = end[20 + k];
        draws.push_back(draw);
        const GraphLayer& shape = layer.inlined != nullptr ? *layer.inlined : layer;
        if ((shape.transform.flags & (F::Transform::kRotate90 | F::Transform::kFlipX | F::Transform::kFlipY)) != 0)
            throw std::logic_error("NOT VERIFIED: a contour gradient under a turned or flipped transform");
        F::Rect rect = shape.fields->bounds;
        rect.apply_transform(shape.transform);
        frame.contour_rect = std::array<double, 4>{rect.x, rect.y, rect.w, rect.h};
    } else if (sdf.effect_type == F::SdfLayer::kShadow) {
        draws.push_back(S::SdfShadowDraw(sdf, halves));
    } else if (sdf.effect_type == F::SdfLayer::kGlassHighlight) {
        const std::optional<S::EffectDraw> draw = S::SdfGlassHighlightDraw(sdf, halves);
        if (!draw) return;
        draws.push_back(*draw);
    } else {
        throw std::logic_error("NOT VERIFIED: SDFNode::apply for effect " + std::to_string(sdf.effect_type));
    }

    F::LayerExtension extension;
    F::Layer element;
    if (source == nullptr) {
        const GraphLayer& e = *layer.inlined;
        const LayerFields& ef = *e.fields;
        extension.corner_radius = std::isnan(ef.cornerRadius) ? F::kCapsuleCornerRadius : static_cast<float>(ef.cornerRadius);
        extension.gradient_ovalization = ef.element.gradientOvalization;
        element.transform = e.transform;
        element.bounds = ef.bounds;
        element.matrix = OwnMatrix(ef);
        element.corner_curve = ef.cornerCurve;
        element.padding_x = e.inner;
        element.padding_y = e.outer;
        element.extension = &extension;
    }

    F::DrawState& d = frame.State();
    const F::DrawState saved = d;
    d.uber_fixed = false;
    UnderClip(frame, node.state, node.state.clip, [&] {
        for (const S::EffectDraw& draw : draws) {
            d.fragment_shader = draw.textureFunction;
            std::memset(frame.FunctionArguments(), 0, sizeof frame.FunctionArguments());
            std::memcpy(frame.FunctionArguments(), draw.arguments.data(), sizeof(float) * draw.arguments.size());
            d.blend_flags = static_cast<std::uint8_t>(d.blend_flags | 1);
            if (map != nullptr) frame.BindTexture(map, 1, 1, 1, 0.0f);
            if (source == nullptr) {
                frame.ArrayStart();
                F::emit_sdf_bounds(frame, &element, nullptr, true, 4096.0f, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f);
                // emit_sdf_bounds flushed its draws; the array is emptied so what it holds is not drawn again into the
                // next target (an SDFNode drawing into a surface of its own, popped before its parent flushes).
                frame.array.vertex_count = 0;
                frame.array.index_cursor = frame.array.index_storage;
                frame.array.index_count = 0;
                frame.array.index_capacity = F::ArrayState::kIndexCapacityAfterFlush;
                continue;
            }
            // Over the field (~961-1029): bind_filter_surface at scale 1, a ClippedArray over the clip with flags 256, the
            // field's bounds as one quad a rectangle, its texture coordinates (FilterQuadOf).
            frame.bind_surface(source, 0, 0, 0, 0.0f);
            frame.ArrayStart();
            const S::FilterQuad quad = S::FilterQuadOf(source->origin_x, source->origin_y, source->width, source->height, 1.0f);
            F::ClippedArray quads;
            quads.context = &frame;
            quads.clip = frame.gstate->clip;
            quads.flags = 0x100;
            frame.clipped_array_start(quads);
            F::Bounds rect;
            while (frame.clipped_array_next_rect(quads, rect)) {
                const std::size_t needed = (frame.array.indexed != 0) ? 6 : 4;
                if (frame.array.vertex_count + 4 > frame.array.vertex_capacity ||
                    (frame.array.index_capacity != 0 && frame.array.index_count + needed > frame.array.index_capacity)) {
                    frame.array.dirty = static_cast<std::uint16_t>(frame.array.dirty | F::ArrayState::kFlushed);
                    frame.array_flush();
                    frame.array.vertex_count = 0;
                    frame.array.index_cursor = frame.array.index_storage;
                    frame.array.index_count = 0;
                    frame.array.index_capacity = F::ArrayState::kIndexCapacityAfterFlush;
                }
                frame.array_rect(quad.x0, quad.y0, quad.x1, quad.y1);
                F::Vertex* v = frame.array.vertices + frame.array.vertex_count - 4;
                for (std::size_t k = 0; k < 4; ++k) {
                    v[k].s0 = quad.texcoords[2 * k];
                    v[k].t0 = quad.texcoords[2 * k + 1];
                }
            }
            if (frame.render_target != source) frame.unbind_surface(source, 0);
            d.fragment_shader = 0;
        }
    });
    d = saved;
    frame.contour_rect.reset();
    if (map != nullptr) frame.GetContext().ReleaseTexture(map);
}

// ImagingNode::clip_roi (0x18dfb9ba4) on the layer's top node, then its retain_surface with the offscreen reason 0x40.
//@re D QuartzCore __ZN2CA3OGL9LayerNode28retain_filter_source_surfaceEPNS0_5LayerEPKNS0_6FilterERfNS_6BoundsEj
Surface* Graph::RetainFilterSourceSurface(Frame& frame, GraphLayer& layer, const Bounds& bounds, bool glass) {
    if (glass && layer.inlined != nullptr) return nullptr;
    Node& top = *layer.top;
    Region roi(top.roi);
    roi.Intersect(bounds);
    top.roi = roi.GetBounds();
    top.state.clip = Region(top.roi);
    if (top.kind == NodeKind::Layer && (layer.flags & kNothingDrawn) != 0) return nullptr;
    Surface* made = nullptr;
    RenderNode(frame, top, &made);
    return made;
}

} // namespace Glassier::Render
