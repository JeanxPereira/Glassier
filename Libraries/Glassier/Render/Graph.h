#pragma once

// The image graph of a frame (port map G1-G3, G6-G10; Glassier-Evidence Notes/QuartzCore/RenderLayerGraph26B131.md): for
// each tree node drawn a `GraphLayer` (CA::OGL::Layer) and a chain of `Node`s (CA::OGL::ImagingNode). Most layers are one
// LayerNode drawn into their parent's surface; a group is a CombineNode over it, a mask a MaskNode. The records live as
// long as the Graph, which is one frame.
//
// Read and not built here: cached filters, filters in place, a space of its own for filters, shadows, rims, rasterization in the parent's space or
// at another scale, flattening, meshes, transitions, SDF Gaussians. (Built: a rasterized group's CacheNode and QuadNode, Task 5 of stage 4.) A layer whose masksToBounds cuts a rotated rectangle with no edge antialiasing takes
// clip planes in Core Animation; here the same pixels come from a mask drawn with hard edges.

#include <Glassier/Material/Transform.h>
#include <Glassier/Material/HighlightGroup.h>
#include <Glassier/Render/Backdrop.h>
#include <Glassier/Render/DrawRecords.h>
#include <Glassier/Render/Filter.h>
#include "Render/Primitives.h"
#include <Glassier/Render/Region.h>
#include "Render/Shadow.h"
#include "Render/Tree.h"
#include <Glassier/Render/Types.h>

#include <cstdint>
#include <deque>
#include <span>
#include <array>
#include <string>
#include <vector>

namespace Glassier::Render {

class Context;
class Frame;
struct GraphLayer;
class ShadowCache;
struct Surface;

// The L flags (L+32).
enum GraphFlag : std::uint64_t {
    kNeedsClipMask = 0x1,
    kHasMaskLayer = 0x2,
    kTranslucent = 0x4,
    kNothingDrawn = 0x8,
    kRounded = 0x10,
    kBackground = 0x20,
    kBorder = 0x80,               // a border drawn from the bounds (borderPathIsBounds or a pattern)
    kContents = 0x100,
    kSublayer = 0x200,
    kSublayers = 0x400,
    kPart = 0x10000,
    kParts = 0x20000,
    kNoFilters = 0x8000,          // an SDF Output layer, or a layer with an owner
    kShadow = 0x1000,             // a shadow of a known shape (shadowPathIsBounds)
    kSilhouetteShadow = 0x800,    // a shadow of the content's silhouette (a ShadowNode)
    kSdfSubclass = 0x2000,
    kBackdropBounds = 0x4000,     // an enabled backdrop layer whose state has bounds: its own bounds are its domain
    kFilters = 0x40000,
    kNotOpacityCommutative = 0x40000000,
    kNotDiagonal = 0x400000000,
    kFiltersApart = 0x1000000000,
    kGroup = 0x800000,
    kBackgroundFilters = 0x80000, // prepare_filters made records of the background filters (L+224)
    kCiBlend = 0x400000,          // a Core Image blend (a CompositeNode)
    kPendingBlend = 0x100000,     // a blend byte other than 3 from the compositing filter
    kReadsDestination = 0x200000, // a compositing blend that needs the destination (destIn)
    kSdfLayer = 0x4000000000,
    kSdfElement = 0x8000000000,
    kSdfMultipleElements = 0x100000000000,
    kContentParts = 0x300007FE0,
};

// The group flags (L+388) this build sets.
inline constexpr std::uint32_t kGroupOpacity = 0x200000;
inline constexpr std::uint32_t kGroupBlendModes = 0x100000;   // a child's blend mode under allowsGroupBlending
inline constexpr std::uint32_t kGroupOpacityFilters = 0x400000;   // a filter that does not commute with the opacity
inline constexpr std::uint32_t kGroupSover = 0x800000;        // the sover test made the layer a group

enum class NodeKind : std::uint8_t { Layer, Combine, Mask, Filter, Sdf, Backdrop, Blend, Cache, Quad, Shadow };

// What a node keeps of CA::OGL::Gstate (node+56).
// FilterNode::propagate_roi's rounding: floor of the origin, ceiling of the end, clamped to [-(2^29 - 1), 2^29].
Bounds RoundOut(const Material::Filter::Rect& r);

struct NodeState {
    Region clip;                                       // +8
    bool clipSet = false;                              // the clip is not null
    const Material::Filter::Transform* transform = nullptr;   // +24
    std::uint64_t colour = 0x3C003C003C003C00ull;      // +32: four halves
    const float* blendRecord = nullptr;                // +56: the blend's record (L+88), 24 floats
    std::uint32_t word = 1;                            // +80: the blend; 0x100 opaque layers cut those behind; 0x400
};

// CA::OGL::ImagingNode and its subclasses.
struct Node {
    // +240: the reasons its sources are retained with, and the marks.
    static constexpr std::uint32_t kReasonGroup = 0x200, kReasonMask = 0x100;
    static constexpr std::uint32_t kKeepsTarget = 0x200000, kCutsCorners = 0x400000, kSourcesFirst = 0x2000000;
    // +232 >> 32: the request flags of its surface.
    static constexpr std::uint32_t kMemoryless = 0x800;

    NodeKind kind = NodeKind::Layer;
    GraphLayer* layer = nullptr;       // +16
    Node* sources[2] {};               // +24, +32
    NodeState state;                   // +56
    Bounds dod;                        // +144
    bool dodKnown = false;             // +152 not negative
    Bounds roi;                        // +160
    bool passedThrough = false;        // +232 bit 8: its source 0 is rendered in its place
    bool grows = false;                // +232 bit 9: its ROI grows by a pixel
    std::uint32_t requests = 0xF;      // +232 >> 32
    std::uint32_t marks = 0;           // +240
    std::uint8_t function = 0;         // CombineNode+244
    std::vector<GraphLayer*> layers;   // LayerNode+248: its sublayers; MaskNode+248: its mask layer
    std::vector<GraphLayer*> filterSources;   // LayerNode+256: the sublayers its filters name, kept off +248
    const FilterRecord* record = nullptr;   // FilterNode+248
    bool inPlace = false;              // FilterNode+244 bit 0
    Surface* surface = nullptr;        // BackdropNode+248: the target, set while its layer renders
    bool layersPrepared = false, layersRoi = false;   // +244 bits 0 and 1
    CacheId cacheId;                   // CacheNode+252: the handle's number and seed when the node was made
    float scale = 1.0f;                // CacheNode+248: the rasterization scale
    bool preloads = false;             // CacheNode+244 bit 0
    std::uint8_t minification = 1, magnification = 1, edgeMask = 0;   // QuadNode+244 (nibbles) and +245
    float lodBias = 0.0f;              // QuadNode+248
};

// CA::OGL::Layer: the record of a layer being drawn.
struct GraphLayer {
    GraphLayer* parent = nullptr;             // +8
    TreeNode* tree = nullptr;                 // +16
    const LayerFields* fields = nullptr;      // +24
    std::uint64_t flags = 0;                  // +32
    bool ownOpacity = false;                  // +40 bit 0
    bool parentPassedOpacity = false;         // bit 1
    bool passesOpacity = false;               // bit 2
    std::uint8_t edgeMask = 0;                // +41
    std::uint8_t blend = 3;                   // +42
    Region clip;                              // +160
    Node* layerNode = nullptr;                // +168
    std::array<float, 24> blendRecordStorage {};      // what L+88 points at for a compositing filter
    const float* blendRecord = nullptr;              // L+88
    bool filteredBackdrop = false;            // it draws its buffer's filtered surface
    bool backdrop = false;                    // L+40 bit 3: a backdrop layer with a state, enabled or tracking luma
    Node* top = nullptr;                      // +176
    Material::Filter::Transform transform;    // +232: to the target
    std::uint32_t groupFlags = 0;             // +388
    float radius = 0.0f;                      // Ext+256 resolved: the NaN is half the shorter side
    std::vector<FilterRecord> filters;        // the records its FilterNodes draw
    std::vector<FilterRecord> backgroundFilters;   // L+224: the background filters' records
    Node* backdropNode = nullptr;             // L+184: its BackdropNode
    std::uint32_t sdfBlend = 0x40;            // +40 bits 6 and 7: an element blends with the union (0x40) or copies (0x80)
    float inner = 0.0f, outer = 0.0f;         // +104 / +108: the SDF padding, copied from the parent
    GraphLayer* owner = nullptr;              // +192: the SDF layer whose field it draws into
    GraphLayer* inlined = nullptr;            // +200: a lone element, which a glass filter draws analytically
    ShadowImage shadow;                       // the image its shadow is drawn from (L flag 0x1000)
    bool rasterized = false;                  // L+388 & 0x1000000: a shouldRasterize group
    bool ownSpace = false;                    // its filters run in a space of their own: the QuadNode puts it back under `kept`
    Material::Filter::Transform kept;         // the transform the layer had before its own space: the group's QuadNode's (v189)
};

// What a step along the layer's x, then along its y, is on the target at the layer's origin.
std::array<double, 4> AxesAtOrigin(const Material::Filter::Transform& t);

// prepare_layer_image's space of its own: the transform the LayerNode and its filters draw under (the identity scaled by the
// layer's scale, rounded to 1/65536) and the one the QuadNode puts the result back under.

struct OwnSpace {
    Material::Filter::Transform fresh, kept;
};
OwnSpace OwnSpaceOf(const Material::Filter::Transform& old, int requirement);

// A vibrantColorMatrix filter's inputs.
Material::SdfEffect::VibrantColorMatrixFilter VibrantMatrixOf(const Filter& filter);

class Graph {
public:
    // `renderer` is the renderer's rectangle (Renderer+32): a layer that does not meet it is not prepared.
    explicit Graph(const Bounds& renderer) : renderer_(renderer) {}
    Graph(const Graph&) = delete;
    Graph& operator=(const Graph&) = delete;

    // The roots' graph under a gstate of the identity and `clip`, and the first ROIs.
    void Prepare(std::span<TreeNode* const> roots, const Region& clip);
    // Draws what Prepare built into the frame's current surface; once.
    void Render(Frame& frame);
    // Under the context's feature 0x400 (CAView of a window that is not opaque): `shape` of the current surface cleared to
    // (0, 0, 0, 0) with no blending, before the layers are drawn.
    void ClearShape(Frame& frame, const Region& shape);
    // The root gstate's transform (Renderer+56, the device scale): the one Prepare's root state carries. None: the identity.
    void SetDeviceTransform(const Material::Filter::Transform* transform) { device_ = transform; }
    // Renderer+208 and +212 (the integral device scale and whether it is above 1), which prepare_layers_roi reads to take the update's
    // bounds and opaque shapes, in layer units, to device pixels; +216, +220 (the origin) are 0 for every driver this port has.
    void SetIntegralScale(int scale, bool aboveOne) { integral_ = scale, integralAboveOne_ = aboveOne; }
    // The backdrops' buffers, the update's bounds (the capture's clip under the root gstate's bit 0x100), seed and time.
    // The update's backdrop clips (finalize_backdrop_invalidations' update+600), in layer units.
    void SetBackdrops(BackdropStore* store, const Bounds& updateBounds, std::uint32_t seed, double time,
                      const std::vector<Region>* backdropClips = nullptr) {
        backdrops_ = store, updateBounds_ = updateBounds, seed_ = seed, time_ = time, backdropClips_ = backdropClips;
    }

    // The images of the layers' shadows; none for a graph with no shadow.
    void SetShadows(ShadowCache* shadows) { shadows_ = shadows; }
    // The context the cache items live in (CacheNode::compute_dod, grow_roi and retain_surface fetch them); none for a graph
    // with no CacheNode.
    void SetContext(Context* context) { context_ = context; }

    // The layers drawn, rear to front.
    const std::vector<GraphLayer*>& Roots() const { return roots_; }
    // A LayerNode's sublayers, with their ROIs, rear to front.
    const std::vector<GraphLayer*>& SublayersOf(Node& node);
    const Bounds& DodOf(Node& node);
    // LayerNode::retain_filter_source_surface: the layer's top node drawn into a surface of its own over its ROI met with
    // `bounds`; none for a lone inlined element under a glass filter (`glass`), or when it draws nothing. The caller releases it.
    Surface* RetainFilterSourceSurface(Frame& frame, GraphLayer& layer, const Bounds& bounds, bool glass);

private:
    GraphLayer* AllocLayer(TreeNode& tree, GraphLayer* parent, const NodeState& state);
    Node* AllocNode(NodeKind kind, GraphLayer* layer, const NodeState& parent);
    Node* CombineOf(GraphLayer* layer, std::uint8_t function, const NodeState& parent, Node* first, Node* second);
    std::vector<GraphLayer*> PrepareLayers(std::span<TreeNode* const> trees, GraphLayer* parent, const NodeState& state);
    GraphLayer* PrepareLayer(TreeNode& tree, GraphLayer* parent, const NodeState& state);
    void PrepareLayerImage(GraphLayer& layer, const NodeState& parent);
    void PrepareFilterNodes(GraphLayer& layer, const NodeState& parent);
    void PrepareClip(GraphLayer& layer, const NodeState& parent);
    void PrepareMask(GraphLayer& layer, const NodeState& parent);
    std::vector<GraphLayer*> PrepareLayersRoi(const std::vector<GraphLayer*>& frontToBack, const NodeState& state);
    void PrepareSublayers(Node& node);

    void ComputeDod(Node& node);
    void AddRoi(Node& node, const Bounds& roi);
    void PropagateRoi(Node& node, const Bounds& roi);
    void PrepareNodeRoi(Node& node, bool top);
    Bounds FilterSourceClip(const GraphLayer& layer) const;

    void RenderLayers(Frame& frame, const std::vector<GraphLayer*>& rearToFront);
    void RenderNode(Frame& frame, Node& node, Surface** made);
    Surface* RetainSurface(Frame& frame, Node& node);
    Surface* RetainInPlace(Frame& frame, Node& node);
    Surface* RetainCache(Frame& frame, Node& node);
    void ApplyQuad(Frame& frame, Node& node, Surface* source);
    void GrowRoi(Node& node, Bounds& roi);
    void PrepareRasterization(GraphLayer& layer);
    void RasterizeGroup(GraphLayer& layer, const NodeState& parent);
    void ApplyLayer(Frame& frame, Node& node);
    void ApplySdfElement(Frame& frame, Node& node);
    void ApplyCombine(Frame& frame, Node& node, Surface* const surfaces[2]);
    void ApplyMask(Frame& frame, Node& node, Surface* source);
    void ApplyFilter(Frame& frame, Node& node, Surface* source);
    void ApplyVibrantFilter(Frame& frame, Node& node, Surface* source, const Region& clip);
    void PrepareShadowNode(GraphLayer& layer);
    void ApplyShadow(Frame& frame, Node& node, Surface* source);
    void ApplyGlassFilter(Frame& frame, Node& node, Surface* source);
    void ApplySdf(Frame& frame, Node& node, Surface* source);
    void ReduceVibrancy(GraphLayer& layer);
    void PrepareCompositingFilter(GraphLayer& layer);
    void SoverTest(GraphLayer& layer);
    void PrepareBackdropBlend(GraphLayer& layer, const NodeState& parent);
    void ApplyBlend(Frame& frame, Node& node, Surface* const surfaces[2]);
    Surface* ImplicitBackdrop(Frame& frame, Node& node, const std::vector<Surface*>& parents);
    void ApplyVariableBlur(Frame& frame, Node& node, Surface* source);
    GraphLayer* FilterSourceLayer(Node& layerNode, const std::string& name);

    Bounds renderer_;
    Context* context_ = nullptr;
    BackdropStore* backdrops_ = nullptr;
    ShadowCache* shadows_ = nullptr;
    Bounds updateBounds_;
    const std::vector<Region>* backdropClips_ = nullptr;
    std::uint32_t seed_ = 0;
    double time_ = 0.0;
    std::deque<GraphLayer> layers_;
    std::deque<Node> nodes_;
    Material::Filter::Transform identity_;
    const Material::Filter::Transform* device_ = nullptr;
    int integral_ = 1;
    bool integralAboveOne_ = false;
    std::vector<GraphLayer*> roots_;
};

// What the layer primitives read of a prepared layer.
LayerPaint PaintOf(const GraphLayer& layer);
ContentsPaint ContentsOf(const GraphLayer& layer);

} // namespace Glassier::Render
