#pragma once

// The layer tree (port map rows L1-L6, M1, M2, M4, U5, K1). Two sides, as Core Animation has them:
// - `Layer` is the client's layer (CA::Layer): set on the window's thread, each setter ORs its property's group into the
//   dirty mask and marks the layer and its ancestors (CA::Layer::property_did_change, CA::Layer::mark).
// - `LayerContext::Commit` is the transaction's walk (CA::Layer::commit_if_needed) and, in process, the render side's
//   `set_object` for each layer it visits: a whole `RenderLayer` (CA::Render::Layer) whose groups named by the commit
//   flags are filled, completed from the one it replaces, put on the layer's `Handle`.

#include <Glassier/Material/SdfPadding.h>
#include <Glassier/Material/Transform.h>
#include <Glassier/Material/ColorMap.h>
#include <Glassier/Render/Filter.h>
#include <Glassier/Render/DrawRecords.h>
#include <Glassier/Render/Region.h>

#include <array>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <unordered_map>
#include <vector>

namespace Glassier::Render {

class Texture;
struct TreeNode;
struct Handle;
class LayerContext;

using Material::Filter::Rect;

// The groups of a layer's fields (UP §The property switch; RU §Commit to render, copy_properties).
enum LayerGroup : std::uint32_t {
    kGroupContents = 0x1,
    kGroupSublayers = 0x2,
    kGroupMask = 0x4,
    kGroupPosition = 0x8,        // opacity, hidden, position
    kGroupBounds = 0x10,         // bounds, contentsScale, anchorPoint, masksToBounds, contentsOpaque
    kGroupTransform = 0x20,
    kGroupContentsRect = 0x100,
    kGroupContentsCenter = 0x20000,   // contentsCenter (Ext+48)
    kGroupFilters = 0x200,
    kGroupBackgroundFilters = 0x400,
    kGroupCompositingFilter = 0x800,
    kGroupSubclass = 0x10000,    // the subclass's record (CASDFLayer, CASDFElementLayer)
    kGroupShadowFields = 0x2000, // borderPathIsBounds and the shadow and rim fields
    kGroupStyle = 0x8000,        // backgroundColor, the corners, edge antialiasing, group flags, contents drawing
    kGroupNotSeparated = 0x2000000,   // every property but the nine geometric ones
    kGroupDescendant = 0x20000000,    // commit flag: a descendant changed
    kGroupVisible = 0x200000,         // commit flag: the layer is in a tree a context shows
};

// CA::Render::SDFElementLayer (0x28 bytes, type 48): CASDFElementLayer's properties.
struct SdfElement {
    std::uint8_t mode = 0;               // +16: "bounds" 0, "contents" 1
    std::uint8_t operation = 0;          // +17: "union" 0, "subtraction" 1
    float zeroValueDistance = 0.0f;      // +20
    float oneValueDistance = 1.0f;       // +24
    float gradientOvalization = 0.0f;    // +28
};

inline constexpr std::uint8_t kSubclassBackdrop = 3, kSubclassSdfElement = 48, kSubclassSdfLayer = 49;

// CA::Render::BackdropLayer, the record -[CABackdropLayer _copyRenderLayer:] builds (BackdropCapture26B131.md, the
// subclass): the flag word is the client's `f`, stored at +12 shifted by 8.
struct BackdropRecord {
    enum Flag : std::uint32_t {
        kEnabled = 0x1,
        kAllowsInPlaceFiltering = 0x2,
        kTracksLuma = 0x4,
        kWindowServerAware = 0x8,
        kCaptureOnly = 0x10,
        kReducesCaptureBitDepth = 0x20,
        kInverseMeshed = 0x40,
        kAllowsSubstituteColor = 0x80,
        kIgnoresScreenClip = 0x100,
        kPreallocatesScreenArea = 0x200,
        kAllowsFilteredLuma = 0x400,
        kTracksLumaWhileHidden = 0x800,
        kDisableFilterCache = 0x1000,
        kSourceSublayerDefinesBounds = 0x2000,
    };
    float scale = 1.0f;          // +32
    float zoom = 0.0f;           // +40
    double lumaUpdateRate = 0.25;  // +48
    float marginWidth = 0.0f;    // +36
    Rect backdropRect {};        // +96..+127
    float updateRate = 0.0f;     // +88
    std::uint32_t flags = 0;     // +12 >> 8
    std::string groupName;       // the group the backdrops of one name share
};

// The fields of a layer, by group. Defaults are CA::Render::Layer's for a layer whose group was never set.
struct LayerFields {
    // kGroupContents (+104)
    Texture* contents = nullptr;
    int contentsWidth = 0, contentsHeight = 0;   // the texture's size in texels
    std::vector<Bounds> contentsDirty;           // Texture+48: the texture's dirty shape in texels, carried by the commit
    // kGroupPosition
    std::uint8_t opacity = 255;                  // +36: a byte (L1)
    bool hidden = false;                         // flags A bit 43
    double position[2] {0.0, 0.0};               // +56
    // kGroupBounds
    Rect bounds;                                 // +72..+103
    double anchorPoint[2] {0.5, 0.5};            // Ext+192, or (0.5, 0.5) with no extension
    double contentsScale = 1.0;                  // +38 / Ext+328
    bool masksToBounds = false;                  // flags A bit 40
    bool contentsOpaque = false;                 // flags A bit 52
    // kGroupTransform (Ext+16): 16 doubles in the row-vector order compute_frame_transform reads (translation 12, 13)
    std::array<double, 16> transform {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
    // kGroupContentsRect
    double contentsRect[4] {0.0, 0.0, 1.0, 1.0};
    // kGroupStyle
    float backgroundColor[5] {0.0f, 0.0f, 0.0f, 0.0f, 1.0f};   // +16..+35: r, g, b, a, headroom
    double cornerRadius = 0.0;                   // Ext+256; NaN is the capsule
    std::uint8_t maskedCorners = 15;
    std::uint8_t cornerCurve = 0;                // 0 circular, 1 continuous
    std::uint8_t edgeAntialiasingMask = 15;      // flags A bits 8..11
    bool allowsEdgeAntialiasing = false;         // flags A bit 63
    bool allowsGroupOpacity = true;
    bool createsCompositingGroup = false;
    bool allowsGroupBlending = false;            // +48 bit 5 (updateSDFEffects sets it on every group it makes)
    float gain = 1.0f;                           // Ext+340
    int contentsGravity = 9;                     // resize
    int minificationFilter = 1, magnificationFilter = 1;   // linear
    float minificationFilterBias = 0.0f;
    float contentsMultiplyColor[4] {1.0f, 1.0f, 1.0f, 1.0f};
    bool contentsAlignsToPixels = false;
    float borderWidth = 0.0f;                    // Ext+264
    float borderColor[4] {0.0f, 0.0f, 0.0f, 0.0f};   // Ext+268..+283, premultiplied
    float borderOffset = 0.0f;                   // Ext+260
    // kGroupShadowFields
    std::uint8_t shadowOpacity = 0;              // +37: a byte
    float shadowColor[4] {0.0f, 0.0f, 0.0f, 1.0f};   // Ext+224..+239
    float shadowOffset[2] {0.0f, -3.0f};         // Ext+244
    float shadowRadius = 3.0f;                   // Ext+252: the Gaussian's sigma, in layer units
    bool shadowPathIsBounds = false;             // +48 bit 11
    bool borderPathIsBounds = true;              // flags B bit 16 (printed false when clear; the default is read as set)
    bool literalContentsCenter = false;          // flags B bit 19
    // Layer+40 bits 53 (shouldRasterize), 57 (rasterizeInParentSpace), 58 (rasterizationPrefersDisplayCompositing), 60 (preloadsCache),
    // and Ext+332 (rasterizationScale; the byte +39 while there is no extension): the style group.
    bool shouldRasterize = false;
    bool rasterizeInParentSpace = false;
    bool rasterizationPrefersDisplayCompositing = false;
    bool preloadsCache = false;
    float rasterizationScale = 1.0f;
    // kGroupContentsCenter (Ext+48): (minX, minY, maxX, maxY), as contentsRect
    bool hasContentsCenter = false;
    double contentsCenter[4] {0.0, 0.0, 1.0, 1.0};
    // kGroupFilters (Ext+96)
    FilterList filters;
    // kGroupBackgroundFilters (Ext+104), kGroupCompositingFilter (Ext+88)
    FilterList backgroundFilters;
    std::shared_ptr<const Filter> compositingFilter;
    // name (atom 561, the style group): Layer+0x80, a Render::String
    std::string name;
    // kGroupMask
    bool invertsMask = false;                    // flags A bit 41
    // kGroupSubclass: the record's type byte (+12) is the class, 49 an SDF layer, 48 an SDF element.
    std::uint8_t subclass = 0;
    Material::Filter::SdfLayer sdf;              // CA::Render::SDFLayer from +0x18
    std::shared_ptr<const struct SdfGradientRecord> gradient;   // a gradient effect's Gradient, at sdf +0x18
    bool mergeElements = false;                  // SDFLayer +168
    bool experimentalCulling = false;            // SDFLayer +169
    SdfElement element;                          // CA::Render::SDFElementLayer
    BackdropRecord backdrop;                     // CA::Render::BackdropLayer
};

// CA::Render::Gradient as -[CASDFGradientEffect configureLayer:transaction:] makes it: the stops and their locations, and the
// view sdf_padding reads (count, locations, five floats a stop).
struct SdfGradientRecord {
    Material::Tint::Gradient gradient;
    std::vector<float> locations, colours;
    Material::Filter::SdfGradient view;
};

// CA::Render::Layer: one committed state of a layer. Sublayers and mask are handles (the ids set_object resolves).
struct RenderLayer {
    LayerFields fields;
    std::vector<Handle*> sublayers;   // +112
    Handle* mask = nullptr;           // +120
};

// CA::Render::Handle (0xC0 bytes): what a layer id resolves to; it outlives the layers committed under that id.
struct Handle {
    std::shared_ptr<const RenderLayer> current;   // +16
    LayerContext* context = nullptr;              // +24
    Handle* parent = nullptr;                     // +32: the parent's id, resolved
    TreeNode* node = nullptr;                     // +40: its tree node, kept between updates
    std::uint32_t cacheNumber = 0, cacheSeed = 0; // +80 / +84: the rasterization's CacheId
    std::uint32_t visitedSeed = 0;                // +96: the seed of the update that last visited it
    std::uint64_t flags[2] {};                    // +128 / +136: the update flags
    std::uint64_t flagsAtVisit[2] {};             // +144 / +152
    Bounds lastBounds;                            // +160: the bounds its subtree covered on the target
    Bounds reached;                               // the same with what the filters and the shadows of the layers around it make of them
};

// The client's layer (CA::Layer).
class Layer {
public:
    Layer();
    ~Layer();
    Layer(const Layer&) = delete;
    Layer& operator=(const Layer&) = delete;

    const LayerFields& Fields() const { return fields_; }
    Layer* Superlayer() const { return parent_; }
    const std::vector<Layer*>& Sublayers() const { return sublayers_; }
    Layer* Mask() const { return mask_; }
    std::uint64_t Id() const { return id_; }
    std::uint32_t DirtyMask() const { return dirty_; }
    std::uint32_t ThreadFlags() const { return threadFlags_; }

    void SetBounds(const Rect& r);
    void SetPosition(double x, double y);
    void SetAnchorPoint(double x, double y);
    void SetTransform(const std::array<double, 16>& m);
    void SetOpacity(float opacity);   // stored as a byte, as read (L1)
    void SetHidden(bool hidden);
    void SetMasksToBounds(bool masks);
    void SetContentsOpaque(bool opaque);
    void SetContentsScale(double scale);
    void SetContents(Texture* texture, int width, int height);
    // With the texture's dirty shape: the rectangles of the texels that changed.
    void SetContents(Texture* texture, int width, int height, std::span<const Bounds> dirtyTexels);
    void SetContentsRect(const double rect[4]);
    void SetBackgroundColor(float r, float g, float b, float a);   // premultiplied, as the render layer keeps it
    void SetCornerRadius(double radius);
    void SetMaskedCorners(std::uint8_t mask);
    void SetCornerCurve(std::uint8_t curve);
    void SetEdgeAntialiasingMask(std::uint8_t mask);
    void SetAllowsEdgeAntialiasing(bool allows);
    void SetAllowsGroupOpacity(bool allows);
    void SetCreatesCompositingGroup(bool creates);
    void SetContentsGravity(int gravity);
    void SetContentsFilters(int minification, int magnification);
    void SetMinificationFilter(unsigned filter);
    void SetMagnificationFilter(unsigned filter);
    void SetBorderWidth(float width);
    void SetBorderColor(const float premultiplied[4]);
    void SetBorderOffset(float offset);
    void SetBorderPathIsBounds(bool isBounds);
    void SetShadowOpacity(float opacity);
    void SetShadowColor(const float premultiplied[4]);
    void SetShadowOffset(float x, float y);
    void SetShadowRadius(float radius);
    void SetShadowPathIsBounds(bool isBounds);
    // shouldRasterize, rasterizationScale, rasterizeInParentSpace, rasterizationPrefersDisplayCompositing, preloadsCache.
    void SetShouldRasterize(bool rasterize);
    void SetRasterizationScale(float scale);
    void SetRasterizeInParentSpace(bool inParentSpace);
    void SetRasterizationPrefersDisplayCompositing(bool prefers);
    void SetPreloadsCache(bool preloads);
    // contentsCenter: the unit rectangle (x, y, w, h) kept as its min and max.
    void SetContentsCenter(const Material::Filter::Rect& unit);
    void SetLiteralContentsCenter(bool literal);
    void SetFilters(FilterList filters);
    // The layer as a CASDFLayer with this record, or a CASDFElementLayer.
    void SetSdfLayer(const Material::Filter::SdfLayer& record, bool mergeElements = false, bool experimentalCulling = false);
    void SetSdfElement(const SdfElement& element);
    // The layer as a CABackdropLayer with this record.
    void SetBackdrop(const BackdropRecord& record);
    void SetName(std::string name);
    void SetBackgroundFilters(FilterList filters);
    void SetCompositingFilter(std::shared_ptr<const Filter> filter);
    void SetAllowsGroupBlending(bool allows);
    void SetGain(float gain);
    // A gradient SDF layer's Gradient (effect 3): its pointer goes at the record's +0x18. After SetSdfLayer.
    void SetSdfGradient(const Material::Tint::Gradient& gradient);
    void SetContentsMultiplyColor(float r, float g, float b, float a);
    void SetMask(Layer* mask);
    void SetInvertsMask(bool inverts);
    void AddSublayer(Layer* child);
    void InsertSublayer(Layer* child, std::size_t index);
    void RemoveFromSuperlayer();
    // The layer with every property of another's, now and as they change, until that one goes; what is under it is LayerMirror's.
    void Follow(Layer* original);

private:
    friend class LayerContext;
    void PropertyDidChange(std::uint32_t group, bool separatedDirty);
    void Mark(std::uint32_t own, std::uint32_t ancestors);

    LayerFields fields_;
    Layer* parent_ = nullptr;
    std::vector<Layer*> sublayers_;
    Layer* mask_ = nullptr;
    Layer* maskOwner_ = nullptr;
    std::uint64_t id_ = 0;
    std::uint32_t dirty_ = 0;         // CA::Layer+40: the dirty mask
    std::uint32_t threadFlags_ = 0;   // 8 changed, 0x10 a descendant changed, 0x400 its contents changed
    bool hasSequence_ = false;        // CA::Layer+280: committed once
    Layer* original_ = nullptr;       // the one it follows
    std::vector<Layer*> followers_;
    // Where the contexts that hold a handle of it hear that it went.
    mutable std::vector<std::weak_ptr<std::vector<std::uint64_t>>> deletions_;
};

// A layer's tree drawn in another place too, in place of a CAPortalLayer over it: layers of its own that have the same properties, and the same textures.
class LayerMirror {
public:
    // The tree as it is now; what changes in a layer of it after that is the mirror's at once, and what is put in one or taken out at the next call.
    void Show(Layer& source);
    Layer* Root() const { return root_; }

private:
    Layer& Take(Layer& source);
    std::unordered_map<std::uint64_t, std::unique_ptr<Layer>> layers_, last_;   // by the id of the one each follows
    Layer* root_ = nullptr;
};

// CA::Render::Context: the committed tree of one window, its handles and its dirty shape.
class LayerContext {
public:
    LayerContext();
    ~LayerContext();
    LayerContext(const LayerContext&) = delete;
    LayerContext& operator=(const LayerContext&) = delete;

    void SetRoot(Layer* root) { root_ = root; }
    Layer* Root() const { return root_; }
    Handle* RootHandle() const;

    // The transaction's commit of every marked layer, children before parents.
    void Commit();

    Handle* HandleOf(const Layer& layer) const;
    // The handles kept: those of the layers alive, and of the ones gone since the last commit.
    std::size_t HandleCount() const { return handles_.size(); }
    // A backdrop layer's luma as its delegate is told it (backdropLayer:didChangeLuma:), and the count of the samples so far; none before
    // the first.
    std::optional<float> BackdropLuma(const Layer& layer, std::uint32_t* samples = nullptr) const;
    // Context::invalidate: a rectangle united into the dirty shape, dropped for its bounds past 64 rectangles.
    void Invalidate(const Bounds& rect);
    // copy_dirty_shape and the emptying add_context does: the dirty shape (or its bounds once collapsed), then none.
    Region TakeDirty();
    // What the sublayers a commit removed covered. set_object only dirties the context with it: no record of a backdrop exists yet, and
    // the window server hands the dirty region to the backdrops (_CARenderUpdateSetRegionAndInvalidateBackdrops), which AddContext does.
    Region TakeRemoved();
    const Region& Dirty() const { return dirty_; }
    bool Collapsed() const { return collapsed_; }

private:
    friend class Update;
    friend class Updater;
    void CommitIfNeeded(Layer& layer, bool visible);
    std::uint64_t CompareSublayers(const std::vector<Handle*>& oldList, const std::vector<Handle*>& newList);
    void SetObject(Handle& handle, std::shared_ptr<RenderLayer> object, std::uint32_t commitFlags);
    Handle& LookupHandle(const Layer& layer);
    void DeleteHandles();

    Layer* root_ = nullptr;
    std::unordered_map<std::uint64_t, std::unique_ptr<Handle>> handles_;
    std::shared_ptr<std::vector<std::uint64_t>> deleted_ = std::make_shared<std::vector<std::uint64_t>>();   // the ids of the layers gone
    Region dirty_;           // +752
    Region removed_;
    bool collapsed_ = false; // +752 is 0: the bounds beside it (+760) stand for the shape
    Bounds lastUpdateBounds_; // +744: the bounds it was last added with
};

// CA::Render::next_cache_id: the process's counter, the first number 1. A rasterized layer's handle takes one at its first
// CacheNode (Handle::cacheNumber).
std::uint32_t NextCacheId();

// Copies from `old` every group whose bit in `flags` is clear (CA::Render::Layer::copy_properties).
void CopyProperties(RenderLayer& to, const RenderLayer& old, std::uint32_t flags);

// Handle::set_update_flags: a change with no commit, handed up to every ancestor.
void SetUpdateFlags(Handle& handle, std::uint64_t flags);

// The update flags set_object gives a handle for the commit flags, before the sublayer comparison.
std::uint64_t UpdateFlagsFor(std::uint32_t commitFlags);

} // namespace Glassier::Render
