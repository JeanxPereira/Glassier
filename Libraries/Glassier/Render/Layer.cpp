#include <Glassier/Render/Layer.h>
#include "Render/Tree.h"

#include <algorithm>
#include <utility>
#include <atomic>
#include <cmath>
#include <type_traits>
#include <unordered_set>
#include <vector>

namespace Glassier::Render {

namespace {

std::atomic<std::uint64_t> gNextId {1};

//@own: a field given a value; whether it differed
template <typename T>
bool Assign(T& field, const std::type_identity_t<T>& value) {
    if (field == value) return false;
    field = value;
    return true;
}

//@own: an array field given its values; whether any differed
template <typename T, std::size_t N>
bool AssignAll(T (&field)[N], const std::type_identity_t<T>* values) {
    if (std::equal(field, field + N, values)) return false;
    std::copy(values, values + N, field);
    return true;
}

} // namespace

//@own: a layer takes a number of its own, the id its handle is looked up by (M3: handles are objects, one process)
Layer::Layer() : id_(gNextId.fetch_add(1)) {}

//@own: a layer leaves its superlayer and its sublayers when it goes (the client keeps no layer it does not own)
Layer::~Layer() {
    RemoveFromSuperlayer();
    for (Layer* child : sublayers_) child->parent_ = nullptr;
    if (mask_ != nullptr) mask_->maskOwner_ = nullptr;
    if (maskOwner_ != nullptr) maskOwner_->mask_ = nullptr;
    Follow(nullptr);
    // What one that is gone showed may be gone with it.
    for (Layer* follower : followers_) follower->original_ = nullptr, follower->SetContents(nullptr, 0, 0), follower->SetHidden(true);
    for (const auto& deletions : deletions_)
        if (const auto ids = deletions.lock()) ids->push_back(id_);
}

// The group of the property goes into the dirty mask without bit 0 (contents marks 0x408 instead), with 0x2000000 for
// any but the nine geometric properties; the layer gets thread flag 8 (0x408 for contents), its ancestors 0x10.
//@re D QuartzCore __ZN2CA5Layer19property_did_changeEPNS_11TransactionEj
void Layer::PropertyDidChange(std::uint32_t group, bool separatedDirty) {
    dirty_ |= group & 0x1FFFFFFEu;
    if (separatedDirty) dirty_ |= kGroupNotSeparated;
    Mark((group & 1u) != 0 ? 0x408u : 8u, 0x10u);
    if ((group & (kGroupSublayers | kGroupMask)) != 0) return;
    for (Layer* follower : followers_) follower->fields_ = fields_, follower->PropertyDidChange(group, separatedDirty);
}

//@own: every group is told as changed the first time
void Layer::Follow(Layer* original) {
    if (original_ == original) return;
    if (original_ != nullptr) std::erase(original_->followers_, this);
    original_ = original;
    if (original == nullptr) return;
    original->followers_.push_back(this);
    fields_ = original->fields_;
    PropertyDidChange((0x1FFFFFFFu & ~static_cast<std::uint32_t>(kGroupSublayers | kGroupMask)), true);
}

//@own: a layer for one of the source's, and for those under it
Layer& LayerMirror::Take(Layer& source) {
    std::unique_ptr<Layer>& slot = layers_[source.Id()];
    if (const auto kept = last_.find(source.Id()); kept != last_.end()) slot = std::move(kept->second);
    else slot = std::make_unique<Layer>(), slot->Follow(&source);
    Layer& own = *slot;
    std::vector<Layer*> wanted;
    for (Layer* child : source.Sublayers()) wanted.push_back(&Take(*child));
    if (!std::ranges::equal(own.Sublayers(), wanted)) {
        while (!own.Sublayers().empty()) own.Sublayers().back()->RemoveFromSuperlayer();
        for (Layer* child : wanted) own.AddSublayer(child);
    }
    own.SetMask(source.Mask() != nullptr ? &Take(*source.Mask()) : nullptr);
    return own;
}

//@own: the layers that follow, in the source's order; those of layers that left it go
void LayerMirror::Show(Layer& source) {
    last_.swap(layers_), layers_.clear();
    root_ = &Take(source);
    last_.clear();
}

//@re D QuartzCore __ZN2CA5Layer4markEPNS_11TransactionEjj
void Layer::Mark(std::uint32_t own, std::uint32_t ancestors) {
    threadFlags_ |= own;
    for (Layer* p = parent_ != nullptr ? parent_ : maskOwner_; p != nullptr; p = p->parent_ != nullptr ? p->parent_ : p->maskOwner_) {
        if ((p->threadFlags_ & ancestors) == ancestors) break;
        p->threadFlags_ |= ancestors;
    }
}

// A value set again is no change: marked, it would be damage, and the glass over the layer captured and drawn again. What a layer is
// told by reference (contents, filters, the subclass records) is marked every time: the same texture may hold another picture.
// The setters: each field with the group, the "not separated" bit and the layout bits property_did_change gives its
// atom (UP §The property switch).
//@own: bounds (atom 84): group 0x10, not one of the nine
void Layer::SetBounds(const Rect& r) {
    const Rect& b = fields_.bounds;
    if (b.x == r.x && b.y == r.y && b.w == r.w && b.h == r.h) return;
    fields_.bounds = r;
    PropertyDidChange(kGroupBounds, true);
}

//@own: position (atom 604): group 8, one of the nine
void Layer::SetPosition(double x, double y) {
    const double position[2] = {x, y};
    if (AssignAll(fields_.position, position)) PropertyDidChange(kGroupPosition, false);
}

//@own: anchorPoint (atom 34): group 0x10, one of the nine
void Layer::SetAnchorPoint(double x, double y) {
    const double anchor[2] = {x, y};
    if (AssignAll(fields_.anchorPoint, anchor)) PropertyDidChange(kGroupBounds, false);
}

//@own: transform (atom 753): group 0x20, one of the nine
void Layer::SetTransform(const std::array<double, 16>& m) {
    if (Assign(fields_.transform, m)) PropertyDidChange(kGroupTransform, false);
}

// -[CALayer setOpacity:] keeps the float; _copyRenderLayer stores it in the render layer's byte +36 (L1: quantised to
// 1/255, rounded).
//@own: opacity (atom 573): group 8, not one of the nine
void Layer::SetOpacity(float opacity) {
    const float clamped = std::clamp(opacity, 0.0f, 1.0f);
    if (Assign(fields_.opacity, static_cast<std::uint8_t>(std::lround(clamped * 255.0f)))) PropertyDidChange(kGroupPosition, true);
}

//@own: hidden (atom 308): group 8, not one of the nine
void Layer::SetHidden(bool hidden) {
    if (Assign(fields_.hidden, hidden)) PropertyDidChange(kGroupPosition, true);
}

//@own: masksToBounds (atom 540): group 0x10, one of the nine
void Layer::SetMasksToBounds(bool masks) {
    if (Assign(fields_.masksToBounds, masks)) PropertyDidChange(kGroupBounds, false);
}

//@own: contentsOpaque (atom 151): group 0x10, not one of the nine
void Layer::SetContentsOpaque(bool opaque) {
    if (Assign(fields_.contentsOpaque, opaque)) PropertyDidChange(kGroupBounds, true);
}

//@own: contentsScale (atom 153): group 0x10, not one of the nine
void Layer::SetContentsScale(double scale) {
    if (Assign(fields_.contentsScale, scale)) PropertyDidChange(kGroupBounds, true);
}

//@own: contents (atom 133): group 1, marked 0x408
void Layer::SetContents(Texture* texture, int width, int height) {
    SetContents(texture, width, height, {});
}

//@own: contents (atom 133) with the texture's dirty shape (Texture+48): group 1, marked 0x408
void Layer::SetContents(Texture* texture, int width, int height, std::span<const Bounds> dirtyTexels) {
    fields_.contents = texture;
    fields_.contentsWidth = width;
    fields_.contentsHeight = height;
    fields_.contentsDirty.assign(dirtyTexels.begin(), dirtyTexels.end());
    PropertyDidChange(kGroupContents, true);
}

//@own: contentsRect (atom 152): group 0x100
void Layer::SetContentsRect(const double rect[4]) {
    if (AssignAll(fields_.contentsRect, rect)) PropertyDidChange(kGroupContentsRect, true);
}

//@own: backgroundColor (atom 63): the style group 0x8000
void Layer::SetBackgroundColor(float r, float g, float b, float a) {
    const float color[5] = {r, g, b, a, 1.0f};   // the headroom of a colour that is not extended
    if (AssignAll(fields_.backgroundColor, color)) PropertyDidChange(kGroupStyle, true);
}

//@own: cornerRadius (atom 166): the style group, one of the nine
void Layer::SetCornerRadius(double radius) {
    if (Assign(fields_.cornerRadius, radius)) PropertyDidChange(kGroupStyle, false);
}

//@own: maskedCorners (atom 539): the style group
void Layer::SetMaskedCorners(std::uint8_t mask) {
    if (Assign(fields_.maskedCorners, mask)) PropertyDidChange(kGroupStyle, true);
}

//@own: cornerCurve (atom 164): the style group
void Layer::SetCornerCurve(std::uint8_t curve) {
    if (Assign(fields_.cornerCurve, curve)) PropertyDidChange(kGroupStyle, true);
}

//@own: edgeAntialiasingMask (atom 221): the style group
void Layer::SetEdgeAntialiasingMask(std::uint8_t mask) {
    if (Assign(fields_.edgeAntialiasingMask, mask)) PropertyDidChange(kGroupStyle, true);
}

//@own: allowsEdgeAntialiasing (atom 17): the style group
void Layer::SetAllowsEdgeAntialiasing(bool allows) {
    if (Assign(fields_.allowsEdgeAntialiasing, allows)) PropertyDidChange(kGroupStyle, true);
}

//@own: allowsGroupOpacity (atom 21): the style group
void Layer::SetAllowsGroupOpacity(bool allows) {
    if (Assign(fields_.allowsGroupOpacity, allows)) PropertyDidChange(kGroupStyle, true);
}

//@own: shouldRasterize (atom 685): the style group 0x8000 (UpdaterPasses26B131.md, the property classes)
void Layer::SetShouldRasterize(bool rasterize) {
    if (Assign(fields_.shouldRasterize, rasterize)) PropertyDidChange(kGroupStyle, true);
}

//@own: rasterizationScale (atom 627): the style group 0x8000
void Layer::SetRasterizationScale(float scale) {
    if (Assign(fields_.rasterizationScale, scale)) PropertyDidChange(kGroupStyle, true);
}

//@own: rasterizeInParentSpace: the style group
void Layer::SetRasterizeInParentSpace(bool inParentSpace) {
    if (Assign(fields_.rasterizeInParentSpace, inParentSpace)) PropertyDidChange(kGroupStyle, true);
}

//@own: rasterizationPrefersDisplayCompositing: the style group
void Layer::SetRasterizationPrefersDisplayCompositing(bool prefers) {
    if (Assign(fields_.rasterizationPrefersDisplayCompositing, prefers)) PropertyDidChange(kGroupStyle, true);
}

//@own: preloadsCache: the style group
void Layer::SetPreloadsCache(bool preloads) {
    if (Assign(fields_.preloadsCache, preloads)) PropertyDidChange(kGroupStyle, true);
}

//@own: createsCompositingGroup (atom 167): the style group
void Layer::SetCreatesCompositingGroup(bool creates) {
    if (Assign(fields_.createsCompositingGroup, creates)) PropertyDidChange(kGroupStyle, true);
}

//@own: contentsGravity (atom 146): the style group
void Layer::SetContentsGravity(int gravity) {
    if (Assign(fields_.contentsGravity, gravity)) PropertyDidChange(kGroupStyle, true);
}

//@own: minificationFilter (atom 552): the style group
void Layer::SetMinificationFilter(unsigned filter) {
    if (Assign(fields_.minificationFilter, static_cast<int>(filter))) PropertyDidChange(kGroupStyle, true);
}

//@own: magnificationFilter (atom 533): the style group
void Layer::SetMagnificationFilter(unsigned filter) {
    if (Assign(fields_.magnificationFilter, static_cast<int>(filter))) PropertyDidChange(kGroupStyle, true);
}

//@own: borderWidth: the style group
void Layer::SetBorderWidth(float width) {
    if (Assign(fields_.borderWidth, width)) PropertyDidChange(kGroupStyle, true);
}

//@own: borderColor: the style group
void Layer::SetBorderColor(const float premultiplied[4]) {
    if (AssignAll(fields_.borderColor, premultiplied)) PropertyDidChange(kGroupStyle, true);
}

//@own: borderOffset: the style group
void Layer::SetBorderOffset(float offset) {
    if (Assign(fields_.borderOffset, offset)) PropertyDidChange(kGroupStyle, true);
}

//@own: borderPathIsBounds (atom 78, flags B bit 16): group 0x2000
void Layer::SetBorderPathIsBounds(bool isBounds) {
    if (Assign(fields_.borderPathIsBounds, isBounds)) PropertyDidChange(kGroupShadowFields, true);
}

//@own: shadowOpacity (atom 679): group 0x2000, kept as a byte
void Layer::SetShadowOpacity(float opacity) {
    if (Assign(fields_.shadowOpacity, static_cast<std::uint8_t>(std::lround(std::clamp(opacity, 0.0f, 1.0f) * 255.0f)))) PropertyDidChange(kGroupShadowFields, true);
}

//@own: shadowColor (atom 673): group 0x2000
void Layer::SetShadowColor(const float premultiplied[4]) {
    if (AssignAll(fields_.shadowColor, premultiplied)) PropertyDidChange(kGroupShadowFields, true);
}

//@own: shadowOffset (atom 678): group 0x2000
void Layer::SetShadowOffset(float x, float y) {
    const float offset[2] = {x, y};
    if (AssignAll(fields_.shadowOffset, offset)) PropertyDidChange(kGroupShadowFields, true);
}

//@own: shadowRadius (atom 682): group 0x2000
void Layer::SetShadowRadius(float radius) {
    if (Assign(fields_.shadowRadius, radius)) PropertyDidChange(kGroupShadowFields, true);
}

//@own: shadowPathIsBounds: group 0x2000
void Layer::SetShadowPathIsBounds(bool isBounds) {
    if (Assign(fields_.shadowPathIsBounds, isBounds)) PropertyDidChange(kGroupShadowFields, true);
}

//@own: contentsCenter: group 0x20000, the rectangle kept as min and max
void Layer::SetContentsCenter(const Material::Filter::Rect& unit) {
    fields_.hasContentsCenter = true;
    fields_.contentsCenter[0] = unit.x, fields_.contentsCenter[1] = unit.y;
    fields_.contentsCenter[2] = unit.x + unit.w, fields_.contentsCenter[3] = unit.y + unit.h;
    PropertyDidChange(kGroupContentsCenter, true);
}

//@own: literalContentsCenter (flags B bit 19): the style group
void Layer::SetLiteralContentsCenter(bool literal) {
    if (Assign(fields_.literalContentsCenter, literal)) PropertyDidChange(kGroupStyle, true);
}

//@own: minificationFilter and magnificationFilter (atoms 552, 533): the style group
void Layer::SetContentsFilters(int minification, int magnification) {
    const bool minified = Assign(fields_.minificationFilter, minification), magnified = Assign(fields_.magnificationFilter, magnification);
    if (minified || magnified) PropertyDidChange(kGroupStyle, true);
}

//@own: filters (atom 266): group 0x200, separated (UpdaterPasses26B131.md, the property switch)
void Layer::SetFilters(FilterList filters) {
    fields_.filters = std::move(filters);
    PropertyDidChange(kGroupFilters, true);
}

// The record built under commit flag 0x10000 (CASDFLayer's 0x18e072970, CASDFElementLayer's 0x18de2d0ec).
//@re D QuartzCore -[CASDFLayer _copyRenderLayer:layerFlags:commitFlags:]
void Layer::SetSdfLayer(const Material::Filter::SdfLayer& record, bool mergeElements, bool experimentalCulling) {
    fields_.subclass = kSubclassSdfLayer;
    fields_.sdf = record;
    fields_.mergeElements = mergeElements;
    fields_.experimentalCulling = experimentalCulling;
    PropertyDidChange(kGroupSubclass, true);
}

//@own: allowsGroupBlending (the style group): the render layer's +48 bit 5 (KeyFillHighlightLayer26B131.md)
void Layer::SetAllowsGroupBlending(bool allows) {
    if (Assign(fields_.allowsGroupBlending, allows)) PropertyDidChange(kGroupStyle, true);
}

//@re D QuartzCore -[CALayer setGain:]
void Layer::SetGain(float gain) {
    if (Assign(fields_.gain, gain)) PropertyDidChange(kGroupStyle, true);
}

// -[CASDFGradientEffect configureLayer:transaction:] (TintGroup26B131.md, "The fill's and the gradient's layer records"):
// the Gradient at +0x18, the colour map cache at +0x20 cleared.
//@re D QuartzCore -[CASDFGradientEffect configureLayer:transaction:]
void Layer::SetSdfGradient(const Material::Tint::Gradient& gradient) {
    auto record = std::make_shared<SdfGradientRecord>();
    record->gradient = gradient;
    if (gradient.locations) record->locations = *gradient.locations;
    for (const Material::Tint::GradientStop& stop : gradient.stops)
        record->colours.insert(record->colours.end(), {stop.red, stop.green, stop.blue, stop.alpha, stop.headroom});
    record->view.count = record->locations.size();
    record->view.stops = record->locations.empty() ? nullptr : record->locations.data();
    record->view.edge = record->colours.data();
    Material::Filter::set_effect_gradient(fields_.sdf, &record->view);
    fields_.gradient = std::move(record);
    PropertyDidChange(kGroupSubclass, true);
}

//@re D QuartzCore -[CASDFElementLayer _copyRenderLayer:layerFlags:commitFlags:]
void Layer::SetSdfElement(const SdfElement& element) {
    fields_.subclass = kSubclassSdfElement;
    fields_.element = element;
    PropertyDidChange(kGroupSubclass, true);
}

//@re D QuartzCore -[CABackdropLayer _copyRenderLayer:layerFlags:commitFlags:]
void Layer::SetBackdrop(const BackdropRecord& record) {
    fields_.subclass = kSubclassBackdrop;
    fields_.backdrop = record;
    PropertyDidChange(kGroupSubclass, true);
}

//@own: name (atom 561): the default group 0x8000 (UpdaterPasses26B131.md, the property switch)
void Layer::SetName(std::string name) {
    fields_.name = std::move(name);
    PropertyDidChange(kGroupStyle, true);
}

//@own: backgroundFilters (atom 65): group 0x400 (UpdaterPasses26B131.md, the property switch)
void Layer::SetBackgroundFilters(FilterList filters) {
    fields_.backgroundFilters = std::move(filters);
    PropertyDidChange(kGroupBackgroundFilters, true);
}

//@own: compositingFilter (atom 126): group 0x800 (UpdaterPasses26B131.md, the property switch)
void Layer::SetCompositingFilter(std::shared_ptr<const Filter> filter) {
    fields_.compositingFilter = std::move(filter);
    PropertyDidChange(kGroupCompositingFilter, true);
}

//@own: contentsMultiplyColor (atom 149): the style group
void Layer::SetContentsMultiplyColor(float r, float g, float b, float a) {
    const float color[4] = {r, g, b, a};
    if (AssignAll(fields_.contentsMultiplyColor, color)) PropertyDidChange(kGroupStyle, true);
}

//@own: mask (atom 536): group 4; the mask layer is the owner's and leaves any owner it had
void Layer::SetMask(Layer* mask) {
    if (mask_ == mask) return;
    if (mask_ != nullptr) mask_->maskOwner_ = nullptr;
    if (mask != nullptr) {
        mask->RemoveFromSuperlayer();
        if (mask->maskOwner_ != nullptr) {
            mask->maskOwner_->mask_ = nullptr;
            mask->maskOwner_->PropertyDidChange(kGroupMask, true);
        }
        mask->maskOwner_ = this;
    }
    mask_ = mask;
    PropertyDidChange(kGroupMask, true);
}

//@own: invertsMask (atom 483): group 4
void Layer::SetInvertsMask(bool inverts) {
    if (Assign(fields_.invertsMask, inverts)) PropertyDidChange(kGroupMask, true);
}

//@own: sublayers (atom 730): group 2 on the parent; the child leaves the superlayer it had
void Layer::AddSublayer(Layer* child) { InsertSublayer(child, sublayers_.size()); }

// A child that is there already changes nothing.
//@re D QuartzCore CA::Layer::insert_sublayer
void Layer::InsertSublayer(Layer* child, std::size_t index) {
    if (child->parent_ == this && index < sublayers_.size() && sublayers_[index] == child) return;
    child->RemoveFromSuperlayer();
    index = std::min(index, sublayers_.size());
    sublayers_.insert(sublayers_.begin() + static_cast<std::ptrdiff_t>(index), child);
    child->parent_ = this;
    PropertyDidChange(kGroupSublayers, true);
}

//@own: sublayers (atom 730): group 2 on the parent it leaves
void Layer::RemoveFromSuperlayer() {
    if (parent_ == nullptr) return;
    Layer* p = parent_;
    std::erase(p->sublayers_, this);
    parent_ = nullptr;
    p->PropertyDidChange(kGroupSublayers, true);
}

//@own: the context of one window (one process: no lock, no encoder)
LayerContext::LayerContext() = default;

//@own: the tree nodes left on the handles go with the context
LayerContext::~LayerContext() {
    for (auto& [id, handle] : handles_) {
        if (handle->node != nullptr) {
            handle->node->handle = nullptr;
            ReleaseNode(handle->node);
            handle->node = nullptr;
        }
    }
}

//@own: the handle of a layer committed before, or none
Handle* LayerContext::HandleOf(const Layer& layer) const {
    auto it = handles_.find(layer.id_);
    return it == handles_.end() ? nullptr : it->second.get();
}

//@own: the sample update_backdrop_luma left on the layer's state, in place of the message CABackdropDidChangeLuma gets
std::optional<float> LayerContext::BackdropLuma(const Layer& layer, std::uint32_t* samples) const {
    const Handle* const handle = HandleOf(layer);
    if (handle == nullptr || handle->node == nullptr || !handle->node->backdrop) return std::nullopt;
    if (samples != nullptr) *samples = handle->node->backdrop->lumaSamples;
    return handle->node->backdrop->luma;
}

//@own: the root layer's handle
Handle* LayerContext::RootHandle() const { return root_ != nullptr ? HandleOf(*root_) : nullptr; }

//@re D QuartzCore __ZN2CA6Render7Context13lookup_handleEmjbPj
Handle& LayerContext::LookupHandle(const Layer& layer) {
    std::unique_ptr<Handle>& slot = handles_[layer.id_];
    if (!slot) {
        slot = std::make_unique<Handle>();
        slot->context = this;
        layer.deletions_.push_back(deleted_);
    }
    return *slot;
}

// commit_if_needed: a layer with neither thread flag 8 nor 0x10 that was committed before is skipped with its
// subtree; otherwise its sublayers and its mask first, then the block for it (_copyRenderLayer and set_object). The
// commit flags are the dirty mask & 0x1E1FFFFF with 1 for a contents change when the layer changed (0 otherwise), the
// visible bit, and 0x20000000 for a descendant. After the block thread flag 8 zeroes the dirty mask and the thread
// flags keep & 0xFDDFBBE7 with 0x4000.
//@re D QuartzCore __ZN2CA5Layer16commit_if_neededEPNS_11TransactionEU13block_pointerFvPS0_jjE
void LayerContext::CommitIfNeeded(Layer& layer, bool visible) {
    if ((layer.threadFlags_ & 0x18u) == 0 && layer.hasSequence_) return;
    for (Layer* child : layer.sublayers_) CommitIfNeeded(*child, visible);
    if (layer.mask_ != nullptr) CommitIfNeeded(*layer.mask_, visible);
    layer.hasSequence_ = true;

    std::uint32_t commitFlags = 0;
    auto object = std::make_shared<RenderLayer>();
    if ((layer.threadFlags_ & 8u) != 0) {
        commitFlags = layer.dirty_ & 0x1E1FFFFFu;
        if ((layer.threadFlags_ & 0x400u) != 0) commitFlags |= kGroupContents;
        // The groups filled follow the commit flags bit by bit.
        object->fields = layer.fields_;
        if ((commitFlags & kGroupSublayers) != 0)
            for (Layer* child : layer.sublayers_) object->sublayers.push_back(&LookupHandle(*child));
        if ((commitFlags & kGroupMask) != 0 && layer.mask_ != nullptr) object->mask = &LookupHandle(*layer.mask_);
    }
    if (visible) commitFlags |= kGroupVisible;
    if ((layer.threadFlags_ & 0x10u) != 0) commitFlags |= kGroupDescendant;
    SetObject(LookupHandle(layer), std::move(object), commitFlags);

    if ((layer.threadFlags_ & 8u) != 0) layer.dirty_ = 0;
    layer.threadFlags_ = (layer.threadFlags_ & 0xFDDFBBE7u) | 0x4000u;
}

// The sublayer comparison of set_object under commit flag 2: Myers' greedy shortest edit over the old and new arrays,
// compared by handle, after their common prefix; no comparison when both are longer than 1024 or when no path is found
// within min(N + M, 128) edits (both give bits 0, 1 and 3). A deletion wins a tie. Each removed sublayer's last bounds
// are invalidated at once; each added sublayer's handle gets bit 1. Returns the bits for the parent's handle.
//@re D QuartzCore __ZN2CA6Render7Context10set_objectEmjPNS0_6ObjectEj
std::uint64_t LayerContext::CompareSublayers(const std::vector<Handle*>& oldList, const std::vector<Handle*>& newList) {
    const std::int64_t n = static_cast<std::int64_t>(oldList.size()), m = static_cast<std::int64_t>(newList.size());
    std::int64_t p = 0;
    while (p < n && p < m && oldList[static_cast<std::size_t>(p)] == newList[static_cast<std::size_t>(p)]) ++p;
    if (p == n && p == m) return 0;
    if (std::max(n, m) >= 0x401) return 0xB;
    const std::int64_t cap = std::min<std::int64_t>(n + m, 128);

    struct Edit {
        std::int64_t prev;
        bool deletion;
        std::int64_t index;
    };
    std::vector<Edit> edits;
    // The diagonal i = n + (y - x); V the furthest x on it, -1 when it is not reached.
    std::vector<std::int64_t> v(static_cast<std::size_t>(n + m + 1), -1), trace(static_cast<std::size_t>(n + m + 1), -1);
    v[static_cast<std::size_t>(n)] = p;
    std::int64_t last = -1;
    bool found = false;
    for (std::int64_t d = 1; d <= cap && !found; ++d) {
        std::vector<std::int64_t> nv = v, nt = trace;
        for (std::int64_t i = n - d; i <= std::min(n + m, n + d); i += 2) {
            if (i < 0) continue;
            const std::int64_t k = i - n;
            const std::size_t up = static_cast<std::size_t>(i + 1), down = static_cast<std::size_t>(i - 1);
            const bool canDelete = i + 1 <= n + m && v[up] >= 0 && v[up] < n && v[up] + 1 + k <= m;
            const bool canInsert = i - 1 >= 0 && v[down] >= 0 && v[down] + k <= m && v[down] + k - 1 < m;
            if (!canDelete && !canInsert) continue;
            bool deletion;
            if (i == n - d) deletion = true;
            else if (i == n + d) deletion = false;
            else deletion = canDelete && (!canInsert || v[up] >= v[down]);
            if (deletion && !canDelete) deletion = false;
            if (!deletion && !canInsert) deletion = true;
            std::int64_t x = deletion ? v[up] + 1 : v[down];
            const std::int64_t prev = deletion ? trace[up] : trace[down];
            edits.push_back({prev, deletion, deletion ? x - 1 : x + k - 1});
            std::int64_t y = x + k;
            while (x < n && y < m && oldList[static_cast<std::size_t>(x)] == newList[static_cast<std::size_t>(y)]) ++x, ++y;
            nv[static_cast<std::size_t>(i)] = x;
            nt[static_cast<std::size_t>(i)] = static_cast<std::int64_t>(edits.size()) - 1;
            if (x == n && y == m) {
                last = nt[static_cast<std::size_t>(i)];
                found = true;
                break;
            }
        }
        v.swap(nv);
        trace.swap(nt);
    }
    if (!found) return 0xB;
    std::vector<const Edit*> script;
    for (std::int64_t e = last; e >= 0; e = edits[static_cast<std::size_t>(e)].prev) script.push_back(&edits[static_cast<std::size_t>(e)]);
    for (auto it = script.rbegin(); it != script.rend(); ++it) {
        if ((*it)->deletion) {
            Invalidate(oldList[static_cast<std::size_t>((*it)->index)]->reached);
            removed_.Unite(oldList[static_cast<std::size_t>((*it)->index)]->reached);
        } else if (Handle* h = newList[static_cast<std::size_t>((*it)->index)]; h != nullptr) {
            h->flags[0] |= 2;
        }
    }
    return 0;
}

// set_object for a layer: the completion from the layer it replaces, the parents of the sublayers and the mask, the
// tree node released, the update flags from the commit flags and the sublayer comparison, the layer made current.
//@re D QuartzCore __ZN2CA6Render7Context10set_objectEmjPNS0_6ObjectEj
void LayerContext::SetObject(Handle& handle, std::shared_ptr<RenderLayer> object, std::uint32_t commitFlags) {
    const std::shared_ptr<const RenderLayer> old = handle.current;
    if (old) CopyProperties(*object, *old, commitFlags);
    if ((commitFlags & kGroupSublayers) != 0) {
        if (old)
            for (Handle* s : old->sublayers)
                if (s->parent == &handle) s->parent = nullptr;
        for (Handle* s : object->sublayers) s->parent = &handle;
    }
    if ((commitFlags & kGroupMask) != 0) {
        if (old && old->mask != nullptr && old->mask->parent == &handle) old->mask->parent = nullptr;
        if (object->mask != nullptr) object->mask->parent = &handle;
    }
    if (TreeNode* node = handle.node; node != nullptr) {
        node->handle = nullptr;
        handle.node = nullptr;
        ReleaseNode(node);
    }
    std::uint64_t flags = UpdateFlagsFor(commitFlags);
    // A contents change in part (RU "A contents change in part", UpdaterFilters §5): a commit of the contents alone with a texture
    // dirty shape marks bits 2 and 4 and no invalidation of the bounds (masks see no bit); the old contents' dirty shape that no
    // update has taken yet is united into the new. Any other commit that carries contents drops the shape.
    //NOT VERIFIED: the old dirty shape's consumption and the union's invalid case (an infinite shape), UpdaterFilters26B131 §5
    if ((commitFlags & kGroupContents) != 0) {
        if ((commitFlags & 0x101FFFF9u) == kGroupContents && !object->fields.contentsDirty.empty()) {
            if (old && (handle.flags[0] & 0x10) != 0)
                object->fields.contentsDirty.insert(object->fields.contentsDirty.end(), old->fields.contentsDirty.begin(),
                                                    old->fields.contentsDirty.end());
            flags = 0x100000000014ull | ((commitFlags & kGroupDescendant) != 0 ? 1ull << 61 : 0);
        } else {
            object->fields.contentsDirty.clear();
        }
    }
    if ((commitFlags & kGroupSublayers) != 0 && ((handle.flags[0] | flags) & 3) != 3) {
        static const std::vector<Handle*> none;
        flags |= CompareSublayers(old ? old->sublayers : none, object->sublayers);
    }
    handle.flags[0] |= flags;
    handle.current = std::move(object);
}

// Handle::set_update_flags: the flags & 0x200000000000003F with bit 44 into the handle; each parent by id gets
// 0x100000000020 (and bit 61 when given) until one already has them.
//@re D QuartzCore __ZN2CA6Render6Handle16set_update_flagsEo
void SetUpdateFlags(Handle& handle, std::uint64_t flags) {
    const std::uint64_t kept = flags & 0x200000000000003Full;
    handle.flags[0] |= kept | (1ull << 44);
    const std::uint64_t up = 0x100000000020ull | (kept & (1ull << 61));
    for (Handle* p = handle.parent; p != nullptr && (p->flags[0] & up) != up; p = p->parent) p->flags[0] |= up;
}

//@own: the transaction's commit, from the context's root (CA::Context::commit_transaction's layer walk)
void LayerContext::Commit() {
    if (root_ != nullptr) CommitIfNeeded(*root_, true);
    if (!deleted_->empty()) DeleteHandles();
}

// After the commits, whose sublayer comparison takes the last bounds of what was removed. A handle that a committed layer still lists
// (its superlayer is out of the tree and has not been committed since) waits for the commit that drops it.
//@own: the handles of the layers that went, in place of the delete commands a transaction encodes
void LayerContext::DeleteHandles() {
    std::vector<std::uint64_t> ids;
    ids.swap(*deleted_);
    std::vector<std::unique_ptr<Handle>> gone;
    std::erase_if(ids, [this](std::uint64_t id) { return !handles_.contains(id); });
    for (const std::uint64_t id : ids) {
        const auto it = handles_.find(id);
        gone.push_back(std::move(it->second));
        handles_.erase(it);
    }
    std::unordered_set<const Handle*> listed;
    for (const auto& [id, handle] : handles_) {
        if (!handle->current) continue;
        listed.insert(handle->current->sublayers.begin(), handle->current->sublayers.end());
        if (handle->current->mask != nullptr) listed.insert(handle->current->mask);
    }
    // A handle kept keeps what it lists.
    for (bool again = true; again;) {
        again = false;
        for (std::size_t i = 0; i < gone.size(); ++i) {
            if (!gone[i] || !listed.contains(gone[i].get())) continue;
            if (gone[i]->current) {
                listed.insert(gone[i]->current->sublayers.begin(), gone[i]->current->sublayers.end());
                if (gone[i]->current->mask != nullptr) listed.insert(gone[i]->current->mask);
            }
            deleted_->push_back(ids[i]);
            handles_.emplace(ids[i], std::move(gone[i]));
            again = true;
        }
    }
    for (const std::unique_ptr<Handle>& handle : gone) {
        if (!handle) continue;
        if (handle->current) {
            for (Handle* s : handle->current->sublayers)
                if (s->parent == handle.get()) s->parent = nullptr;
            if (Handle* const mask = handle->current->mask; mask != nullptr && mask->parent == handle.get()) mask->parent = nullptr;
        }
        if (TreeNode* const node = handle->node; node != nullptr) {
            node->handle = nullptr;
            handle->node = nullptr;
            ReleaseNode(node);
        }
    }
}

// Context::invalidate: an empty rectangle is ignored; the rectangle is united into the dirty shape, and once the shape
// has 65 in its length word (A: 64 rectangles, U9) it is dropped for its bounds, which further rectangles grow.
//@re D QuartzCore __ZN2CA6Render7Context10invalidateERKNS_6BoundsEmb
void LayerContext::Invalidate(const Bounds& rect) {
    if (rect.w <= 0 || rect.h <= 0) return;
    if (collapsed_) {
        Region grown(dirty_.GetBounds());
        grown.Unite(rect);
        dirty_ = Region(grown.GetBounds());
        return;
    }
    dirty_.Unite(rect);
    if (dirty_.Count() > 64) {
        dirty_ = Region(dirty_.GetBounds());
        collapsed_ = true;
    }
}

//@own: what the sublayers that went covered, then none
Region LayerContext::TakeRemoved() {
    Region out;
    out.Unite(removed_);
    removed_ = Region();
    return out;
}

//@re D QuartzCore __ZN2CA6Render7Context15copy_dirty_shapeEv
Region LayerContext::TakeDirty() {
    Region out;
    out.Unite(dirty_);
    dirty_ = Region();
    collapsed_ = false;
    return out;
}

// Copies from the old layer every group whose bit is clear (RU §Commit to render, the groups by the fields each
// copies).
//@re D QuartzCore __ZN2CA6Render5Layer15copy_propertiesEPS1_j
void CopyProperties(RenderLayer& to, const RenderLayer& old, std::uint32_t flags) {
    LayerFields& t = to.fields;
    const LayerFields& o = old.fields;
    if ((flags & kGroupContents) == 0) {
        t.contents = o.contents;
        t.contentsWidth = o.contentsWidth;
        t.contentsHeight = o.contentsHeight;
        t.contentsDirty.clear();   // the texture's dirty shape is carried by the commit of the contents alone (set_object)
    }
    if ((flags & kGroupSublayers) == 0) to.sublayers = old.sublayers;
    if ((flags & kGroupMask) == 0) {
        to.mask = old.mask;
        t.invertsMask = o.invertsMask;
    }
    if ((flags & kGroupPosition) == 0) {
        t.opacity = o.opacity;
        t.hidden = o.hidden;
        t.position[0] = o.position[0];
        t.position[1] = o.position[1];
    }
    if ((flags & kGroupBounds) == 0) {
        t.bounds = o.bounds;
        t.contentsScale = o.contentsScale;
        t.anchorPoint[0] = o.anchorPoint[0];
        t.anchorPoint[1] = o.anchorPoint[1];
        t.masksToBounds = o.masksToBounds;
        t.contentsOpaque = o.contentsOpaque;
    }
    if ((flags & kGroupTransform) == 0) t.transform = o.transform;
    if ((flags & kGroupContentsRect) == 0) std::copy(o.contentsRect, o.contentsRect + 4, t.contentsRect);
    if ((flags & kGroupShadowFields) == 0) {
        t.borderPathIsBounds = o.borderPathIsBounds;
        t.shadowOpacity = o.shadowOpacity;
        std::copy(o.shadowColor, o.shadowColor + 4, t.shadowColor);
        t.shadowOffset[0] = o.shadowOffset[0], t.shadowOffset[1] = o.shadowOffset[1];
        t.shadowRadius = o.shadowRadius;
        t.shadowPathIsBounds = o.shadowPathIsBounds;
    }
    if ((flags & kGroupContentsCenter) == 0) {
        t.hasContentsCenter = o.hasContentsCenter;
        std::copy(o.contentsCenter, o.contentsCenter + 4, t.contentsCenter);
    }
    if ((flags & kGroupStyle) == 0) {
        std::copy(o.backgroundColor, o.backgroundColor + 5, t.backgroundColor);
        t.cornerRadius = o.cornerRadius;
        t.maskedCorners = o.maskedCorners;
        t.cornerCurve = o.cornerCurve;
        t.gain = o.gain;
        t.edgeAntialiasingMask = o.edgeAntialiasingMask;
        t.allowsEdgeAntialiasing = o.allowsEdgeAntialiasing;
        t.allowsGroupOpacity = o.allowsGroupOpacity;
        t.createsCompositingGroup = o.createsCompositingGroup;
        t.allowsGroupBlending = o.allowsGroupBlending;
        t.contentsGravity = o.contentsGravity;
        t.minificationFilter = o.minificationFilter;
        t.magnificationFilter = o.magnificationFilter;
        t.minificationFilterBias = o.minificationFilterBias;
        std::copy(o.contentsMultiplyColor, o.contentsMultiplyColor + 4, t.contentsMultiplyColor);
        t.contentsAlignsToPixels = o.contentsAlignsToPixels;
        t.borderWidth = o.borderWidth;
        std::copy(o.borderColor, o.borderColor + 4, t.borderColor);
        t.borderOffset = o.borderOffset;
        t.literalContentsCenter = o.literalContentsCenter;
        t.shouldRasterize = o.shouldRasterize;
        t.rasterizeInParentSpace = o.rasterizeInParentSpace;
        t.rasterizationPrefersDisplayCompositing = o.rasterizationPrefersDisplayCompositing;
        t.preloadsCache = o.preloadsCache;
        t.rasterizationScale = o.rasterizationScale;
        t.name = o.name;
    }
    if ((flags & kGroupFilters) == 0) t.filters = o.filters;
    if ((flags & kGroupBackgroundFilters) == 0) t.backgroundFilters = o.backgroundFilters;
    if ((flags & kGroupCompositingFilter) == 0) t.compositingFilter = o.compositingFilter;
    if ((flags & kGroupSubclass) == 0) {
        t.subclass = o.subclass;
        t.sdf = o.sdf;
        t.gradient = o.gradient;
        t.mergeElements = o.mergeElements;
        t.experimentalCulling = o.experimentalCulling;
        t.element = o.element;
        t.backdrop = o.backdrop;
    }
}

// The id counter prepare_layer_image increments inline (CA::Render::next_cache_id's static, 0x18dd880bc).
//@re D QuartzCore __ZN2CA3OGL19prepare_layer_imageERNS0_8RendererEPNS0_5LayerERKNS0_6GstateE
std::uint32_t NextCacheId() {
    static std::atomic<std::uint32_t> counter {0};
    return counter.fetch_add(1) + 1;
}

// The update flags from the commit flags (set_object, constants at 0x18dd6d388..0x18dd6d540): always 0x100000000004;
// any group but sublayers and mask adds both invalidations of the bounds; bit 3 for 0x5FE78, bit 4 for 0xBF3D3,
// bit 28 for 0xFFFFB; the mask bits 0, 1, 3; the sublayers bit 3; a descendant bit 61.
//@re D QuartzCore __ZN2CA6Render7Context10set_objectEmjPNS0_6ObjectEj
std::uint64_t UpdateFlagsFor(std::uint32_t commitFlags) {
    std::uint64_t f = 0x100000000004ull;
    if ((commitFlags & 0x101FFFF9u) != 0) f |= 0x100000000007ull;
    if ((commitFlags & 0x5FE78u) != 0) f |= 0x8;
    if ((commitFlags & 0xBF3D3u) != 0) f |= 0x10;
    if ((commitFlags & 0xFFFFBu) != 0) f |= 0x10000000;
    if ((commitFlags & kGroupMask) != 0) f |= 0xB;
    if ((commitFlags & kGroupSublayers) != 0) f |= 0x8;
    if ((commitFlags & kGroupDescendant) != 0) f |= 1ull << 61;
    return f;
}

} // namespace Glassier::Render
