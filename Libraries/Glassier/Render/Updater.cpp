#include <Glassier/Render/Layer.h>
#include "Render/Primitives.h"
#include "Render/Tree.h"
#include "Render/Update.h"
#include "Updater.h"

#include "Render/Shadow.h"

#include <algorithm>
#include <bit>
#include <cstring>
#include <stdexcept>
#include <cmath>

// The two passes of CA::Render::Updater over a committed tree (UP §The two passes), as far as a stage 2 layer reaches
// them: no animation, transition, flattening, hosted or separated context, shadow, replicator, portal or image queue.

namespace Glassier::Render {

namespace {

constexpr std::array<double, 16> kIdentity {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};

// The clamp of a rectangle on the target (0xC1BFFFFFFF000000 and 0x41C0000000000000 in prepare_layer).
constexpr double kLow = -536870911.0, kHigh = 536870912.0;

//@own: first `f`, then `g` (row vectors: f * g)
Planar Then(const Planar& f, const Planar& g) {
    if (!f.Projects() && !g.Projects())
        return {f.a * g.a + f.b * g.c, f.a * g.b + f.b * g.d, f.c * g.a + f.d * g.c, f.c * g.b + f.d * g.d,
                f.tx * g.a + f.ty * g.c + g.tx, f.tx * g.b + f.ty * g.d + g.ty};
    return {f.a * g.a + f.b * g.c + f.px * g.tx,   f.a * g.b + f.b * g.d + f.px * g.ty,   f.c * g.a + f.d * g.c + f.py * g.tx,
            f.c * g.b + f.d * g.d + f.py * g.ty,   f.tx * g.a + f.ty * g.c + f.pw * g.tx, f.tx * g.b + f.ty * g.d + f.pw * g.ty,
            f.a * g.px + f.b * g.py + f.px * g.pw, f.c * g.px + f.d * g.py + f.py * g.pw, f.tx * g.px + f.ty * g.py + f.pw * g.pw};
}

//@own: the bounding rectangle of a rectangle's four corners through the matrix (CA::Rect::apply_transform)
Rect Apply(const Planar& m, const Rect& r) {
    if (r.w <= 0.0 || r.h <= 0.0) return {};
    const double xs[4] = {r.x, r.x + r.w, r.x, r.x + r.w}, ys[4] = {r.y, r.y, r.y + r.h, r.y + r.h};
    double x0 = INFINITY, y0 = INFINITY, x1 = -INFINITY, y1 = -INFINITY;
    for (int i = 0; i < 4; ++i) {
        double x = xs[i] * m.a + ys[i] * m.c + m.tx, y = xs[i] * m.b + ys[i] * m.d + m.ty;
        if (m.Projects()) {
            const double w = xs[i] * m.px + ys[i] * m.py + m.pw;
            if (!(w > 1e-6)) return {-0x1p29, -0x1p29, 0x1p30, 0x1p30};   // a corner behind the eye: everywhere
            x /= w, y /= w;
        }
        x0 = std::min(x0, x), y0 = std::min(y0, y), x1 = std::max(x1, x), y1 = std::max(y1, y);
    }
    return {x0, y0, x1 - x0, y1 - y0};
}

//@own: the node's frame transform on the plane (the matrix without its row and column of z, or the translation)
Planar FrameOf(const TreeNode& node) {
    if (node.matrix) {
        const auto& m = *node.matrix;
        return {m[0], m[1], m[4], m[5], m[12], m[13], m[3], m[7], m[15]};
    }
    return {1, 0, 0, 1, node.translation[0], node.translation[1]};
}

// LayerShapes::union_bounds: a rectangle with a side not positive is ignored; into an empty one it is copied; else the
// two are united by their corners.
//@re D QuartzCore __ZN2CA6Render7Updater11LayerShapes12union_boundsERKNS_4RectEb
void UnionBounds(Rect& into, const Rect& r) {
    if (!(r.w > 0.0) || !(r.h > 0.0)) return;
    if (!(into.w > 0.0) || !(into.h > 0.0)) {
        into = r;
        return;
    }
    const double x0 = std::min(into.x, r.x), y0 = std::min(into.y, r.y);
    const double x1 = std::max(into.x + into.w, r.x + r.w), y1 = std::max(into.y + into.h, r.y + r.h);
    into = {x0, y0, x1 - x0, y1 - y0};
}

// Bounds::set_exterior: floor of the origin, ceiling of the far edge, both clamped; zero for a side zero or NaN.
//@re D QuartzCore __ZN2CA6Bounds12set_exteriorERKNS_4RectE
Bounds Exterior(const Rect& r) {
    if (!(r.w != 0.0) || !(r.h != 0.0) || std::isnan(r.w) || std::isnan(r.h)) return {};
    const double x0 = std::floor(std::max(r.x, kLow)), y0 = std::floor(std::max(r.y, kLow));
    const double x1 = std::ceil(std::min(r.x + r.w, kHigh)), y1 = std::ceil(std::min(r.y + r.h, kHigh));
    return {static_cast<std::int32_t>(x0), static_cast<std::int32_t>(y0), static_cast<std::int32_t>(x1 - x0),
            static_cast<std::int32_t>(y1 - y0)};
}

// The interior rounding union_opaque_rect and prepare_layer_mask use: ceiling of the origin, floor of the far edge,
// zero when empty or NaN.
//@re D QuartzCore __ZN2CA6Render7Updater17union_opaque_rectERNS1_11GlobalStateERNS1_10LocalStateERNS1_11LayerShapesERKNS_4RectE
Bounds Interior(const Rect& r) {
    if (!(r.w > 0.0) || !(r.h > 0.0)) return {};
    const double x0 = std::ceil(r.x), y0 = std::ceil(r.y), x1 = std::floor(r.x + r.w), y1 = std::floor(r.y + r.h);
    if (x1 <= x0 || y1 <= y0) return {};
    return {static_cast<std::int32_t>(x0), static_cast<std::int32_t>(y0), static_cast<std::int32_t>(x1 - x0),
            static_cast<std::int32_t>(y1 - y0)};
}

//@own: origin the larger, far edge the smaller; a side zeroed when either is empty (the clips' intersection)
Rect Meet(const Rect& a, const Rect& b) {
    if (!(a.w > 0.0) || !(a.h > 0.0) || !(b.w > 0.0) || !(b.h > 0.0)) return {a.x, a.y, 0.0, 0.0};
    const double x0 = std::max(a.x, b.x), y0 = std::max(a.y, b.y);
    const double x1 = std::min(a.x + a.w, b.x + b.w), y1 = std::min(a.y + a.h, b.y + b.h);
    if (x1 <= x0 || y1 <= y0) return {x0, y0, 0.0, 0.0};
    return {x0, y0, x1 - x0, y1 - y0};
}

//@own: the integer form of Meet
Bounds Meet(const Bounds& a, const Bounds& b) {
    if (a.w <= 0 || a.h <= 0 || b.w <= 0 || b.h <= 0) return {a.x, a.y, 0, 0};
    const std::int32_t x0 = std::max(a.x, b.x), y0 = std::max(a.y, b.y);
    const std::int32_t x1 = std::min(a.x + a.w, b.x + b.w), y1 = std::min(a.y + a.h, b.y + b.h);
    if (x1 <= x0 || y1 <= y0) return {x0, y0, 0, 0};
    return {x0, y0, x1 - x0, y1 - y0};
}

//@own: whether `outer` has positive sides and holds `inner` (CA::BoundsImpl::contains over doubles)
bool Holds(const Rect& outer, const Rect& inner) {
    return outer.w > 0.0 && outer.h > 0.0 && outer.x <= inner.x && outer.y <= inner.y &&
           outer.x + outer.w >= inner.x + inner.w && outer.y + outer.h >= inner.y + inner.h;
}

// The root's clip is not read; the clamp domain clips nothing.
//@own: the clip a root starts from (both clips the whole clamp domain)
LayerShapes RootShapes() {
    LayerShapes s;
    s.clip = {kLow, kLow, kHigh - kLow, kHigh - kLow};
    s.clipInterior = Exterior(s.clip);
    return s;
}

} // namespace

//@re D QuartzCore __ZN2CA6Render18LayerNodeAllocator10alloc_nodeEv
TreeNode* AllocNode() { return new TreeNode(); }

// delete_node: the handle's +40 cleared; the sublayer nodes and the mask node lose the reference this node held.
//@re D QuartzCore __ZN2CA6Render9LayerNode11delete_nodeEPS1_
void ReleaseNode(TreeNode* node) {
    if (node == nullptr || --node->refs > 0) return;
    if (node->handle != nullptr && node->handle->node == node) node->handle->node = nullptr;
    for (TreeNode* child : node->sublayers) ReleaseNode(child);
    ReleaseNode(node->mask);
    delete node;
}

// update_frame_transform without a given matrix and with no flip: compute_frame_offset when the layer's transform is
// the identity (position less the bounds' origin and the anchor's offset), else compute_frame_transform (the transform
// moved by the anchor's offset, then by the position, then by the bounds' origin). The node's bit 0 is the parent's
// (geometryFlipped is not a Glassier property).
//@re D QuartzCore __ZN2CA6Render9LayerNode22update_frame_transformEPNS_4Vec2IdEEPKNS_4Mat4IdEE
void UpdateFrameTransform(TreeNode& node) {
    const LayerFields& f = node.layer->fields;
    const double ax = f.anchorPoint[0] * f.bounds.w, ay = f.anchorPoint[1] * f.bounds.h;
    const std::uint64_t parentBit = node.parent != nullptr ? node.parent->flags & 1u : 0u;
    node.flags = (node.flags & ~std::uint64_t {1}) | parentBit;
    if (f.transform == kIdentity) {
        node.matrix.reset();
        node.translation[0] = f.position[0] - (f.bounds.x + ax);
        node.translation[1] = f.position[1] - (f.bounds.y + ay);
        node.translation[2] = 0.0;
        return;
    }
    std::array<double, 16> m = f.transform;
    for (int c = 0; c < 4; ++c) m[12 + c] -= m[c] * ax + m[4 + c] * ay;
    for (int r = 0; r < 4; ++r) {
        m[r * 4 + 0] += f.position[0] * m[r * 4 + 3];
        m[r * 4 + 1] += f.position[1] * m[r * 4 + 3];
    }
    if (f.bounds.x != 0.0 || f.bounds.y != 0.0)
        for (int c = 0; c < 4; ++c) m[12 + c] -= m[c] * f.bounds.x + m[4 + c] * f.bounds.y;
    node.matrix = m;
}

// layer_node: a new node when the handle has none or the handle's layer is not this one; the handle's node reused when
// it has one reference or waits in the old list (0x800), marked 4 on a new parent and claimed from the old list;
// otherwise a new node replaces it on the handle (0x40, handle bit 2).
//@re D QuartzCore __ZN2CA6Render7Updater10layer_nodeEPKNS0_5LayerERKNS1_11GlobalStateERKNS1_11LocalState0ERb
TreeNode* Updater::LayerNode(Handle& handle, TreeNode* parent, bool& claimed) {
    claimed = false;
    TreeNode* node = handle.node;
    if (node != nullptr && (node->refs == 1 || (node->flags & 0x800) != 0)) {
        if (node->parent != parent) {
            handle.flags[0] |= 4;
            node->flags |= 4;
        }
        if ((node->flags & 0x800) != 0) {
            node->flags &= ~std::uint64_t {0x800};
            node->parent = nullptr;
            claimed = true;
        }
        return node;
    }
    if (node != nullptr) {
        node->handle = nullptr;
        handle.node = nullptr;
        ReleaseNode(node);
    }
    node = AllocNode();
    node->flags |= 0x40;
    node->handle = &handle;
    handle.node = node;
    handle.flags[0] |= 4;
    return node;
}

// prepare_sublayer0: the node parented; the parent hands every child walk bit 3 (a plain parent); the first pass; a
// node still parented takes the parent's bit 9 and is appended to its list (one more reference unless claimed).
//@re D QuartzCore __ZN2CA6Render7Updater17prepare_sublayer0ERNS1_11GlobalStateERNS1_11LocalState0EPKNS0_5LayerE
void Updater::PrepareSublayer0(LocalState0& parentLocal, Handle& handle) {
    bool claimed = false;
    TreeNode* node = LayerNode(handle, parentLocal.node, claimed);
    node->parent = parentLocal.node;
    node->flags &= ~std::uint64_t {0x80000000};
    PrepareLayer0(*node, handle, parentLocal, parentLocal.walk[0] & 8u);
    if (node->parent != nullptr) {
        node->flags = (node->flags & ~std::uint64_t {0x380}) | (parentLocal.node->flags & 0x200);
        parentLocal.node->flags |= node->flags & 0x40000000000ull;
        parentLocal.node->sublayers.push_back(node);
        if (!claimed) ++node->refs;
    } else if (claimed) {
        ReleaseNode(node);
    }
}

// The first pass (prepare_layer0): the walk flags, the gate, the node's flags, layer, frame transform and colour word,
// the sublayers (the old list moved aside) and the mask, the contents, then the report to the parent.
//@re D QuartzCore __ZN2CA6Render7Updater14prepare_layer0ERNS1_11GlobalStateEPNS0_9LayerNodeEPKNS0_5LayerERNS1_11LocalState0Eo
void Updater::PrepareLayer0(TreeNode& node, Handle& handle, LocalState0& parentLocal, std::uint64_t handed) {
    if (parentLocal.node != nullptr) node.flags |= parentLocal.node->flags & 0x800C000000ull;
    std::uint64_t walk = handle.flags[0] | handed;
    const std::shared_ptr<const RenderLayer>& layer = handle.current;
    if (node.layer != layer) walk |= 4;

    LocalState0 local;
    local.node = &node;
    bool full = false;
    if ((walk & 0x8000000008007FBCull) != 0 || node.layer != layer) {
        full = true;
        node.flags &= 0xFFFFFBDEFD7FFFFFull;
        if ((node.flags & 0x40) == 0) walk &= ~std::uint64_t {0x78000};
        local.walk[0] = walk;
        node.layer = layer;
        UpdateFrameTransform(node);

        // The colour word: the opacity in four bytes, 0 when hidden (and +312 not written), 0 under a parent of colour 0.
        const LayerFields& f = layer->fields;
        if (f.hidden) {
            node.colour = 0;
        } else {
            std::uint32_t c = static_cast<std::uint32_t>(f.opacity) * 0x01010101u;
            if (node.parent != nullptr && node.parent->colour == 0) c = 0;
            node.colour = c;
            node.colourZero = c == 0;
        }

        // The sublayers: the old list aside (a node only it holds is deleted, the others marked 0x800), each sublayer
        // through prepare_sublayer0, the nodes left unclaimed released.
        std::vector<TreeNode*> old;
        old.swap(node.sublayers);
        std::erase_if(old, [](TreeNode* n) {
            if (n->refs < 2) {
                ReleaseNode(n);
                return true;
            }
            n->flags |= 0x800;
            return false;
        });
        for (Handle* s : layer->sublayers) PrepareSublayer0(local, *s);
        MarkFilterSources(node, f);
        for (TreeNode* n : old) {
            if ((n->flags & 0x800) != 0) {
                n->flags &= ~std::uint64_t {0x800};
                ReleaseNode(n);
            }
        }

        // The mask: the old mask node marked, the mask layer's node prepared with walk bit 3 alone.
        if (node.mask != nullptr) node.mask->flags |= 0x800;
        TreeNode* oldMask = node.mask;
        node.mask = nullptr;
        if (layer->mask != nullptr) {
            bool claimed = false;
            TreeNode* m = LayerNode(*layer->mask, &node, claimed);
            m->parent = &node;
            PrepareLayer0(*m, *layer->mask, local, 8);
            if (!claimed && m != oldMask) ++m->refs;
            node.mask = m;
        }
        if (oldMask != nullptr && oldMask != node.mask) {
            oldMask->flags &= ~std::uint64_t {0x800};
            ReleaseNode(oldMask);
        } else if (oldMask != nullptr) {
            oldMask->flags &= ~std::uint64_t {0x800};
        }
        node.contents = f.contents;
        walk = local.walk[0];
    }

    // LABEL_2190: the old bounds invalidated under bit 0 unless the parent's walk still has it; the handle's flags
    // rewritten; the report to the parent.
    if ((walk & 1) != 0) {
        walk &= ~std::uint64_t {1};
        parentLocal.bits |= 0x80;
        if ((parentLocal.walk[0] & 1) == 0) Invalidate(handle.reached, node);
    }
    // The rasterization's seed (handle+84, STR W10, [X25,#0x54] at 0x18dec8d40): the update's, when the layer or its subtree
    // has walk bit 4 (a descendant's report, or a commit of a group the cache holds), or bit 3 while it has both
    // shouldRasterize and rasterizeInParentSpace (Layer+40 & 0x220000000000000).
    if ((walk & 0x10) != 0 ||
        ((walk & 8) != 0 && layer->fields.shouldRasterize && layer->fields.rasterizeInParentSpace))
        handle.cacheSeed = update_.Seed();
    std::uint64_t stored = walk;
    if (full) {
        const std::uint64_t k = (node.flags & 0x40) != 0 ? 0x6F1FC9FFF3F8007Full : 0x6F1FC9FFF3FF807Full;
        stored = (walk & k) | local.report[0];
    }
    handle.flags[0] = stored;
    handle.flags[1] = full ? local.report[1] : handle.flags[1];
    std::uint64_t report = stored;
    if ((stored & 0x8000000008007F80ull) != 0) report |= 1ull << 13;
    if ((stored & 0x300) != 0) report |= 1ull << 14;
    if ((stored & 6) != 0) report |= 0x20;
    if ((stored & (1ull << 41)) != 0) report |= 1ull << 42;
    if ((stored & 0x28000) != 0) report |= 1ull << 17;
    parentLocal.report[0] |= report & 0x140004066020ull;
    if ((stored & 0x12) != 0) parentLocal.walk[0] |= 0x10;
}

// The source sublayers' mark (prepare_layer0, 0x18dec80c0..0x18dec81c4; SdfOnTree26B131.md, the match): for each of the
// layer's filters, enabled or not, with an input 462, every direct sublayer whose name has the same bytes gets bit 37,
// and 0x8000000000 with it for variableBlur (type 0x307). The loop's gate ([frame+0x190] bit 0, [frame+0x4C]) is unread
// and taken as passing.
//@re D QuartzCore __ZN2CA6Render7Updater14prepare_layer0ERNS1_11GlobalStateEPNS0_9LayerNodeEPKNS0_5LayerERNS1_11LocalState0Eo
void Updater::MarkFilterSources(TreeNode& node, const LayerFields& f) {
    for (const std::shared_ptr<const Filter>& filter : f.filters) {
        if ((filter->flags & Filter::kSourceSublayer) == 0 || filter->sourceSublayerName.empty()) continue;
        for (TreeNode* child : node.sublayers) {
            const std::string& name = child->layer->fields.name;
            if (name.empty() || name != filter->sourceSublayerName) continue;
            child->flags |= kNodeFilterSource;
            if (filter->type == 0x307) child->flags |= 0xA000000000ull;
        }
    }
}

// update_handle, once per handle and update: the old bounds invalidated under bit 0, the seed stored, the flags kept
// at +144, & 0x90F03E000C3FFF83 left, the bounds zeroed.
//@re D QuartzCore __ZN2CA6Render7Updater13update_handleEPNS0_6UpdateEPNS0_6HandleEPNS0_7ContextEj
void Updater::UpdateHandle(Handle& handle) {
    if (handle.visitedSeed == update_.Seed()) return;
    if ((handle.flags[0] & 1) != 0 && handle.node != nullptr) Invalidate(handle.reached, *handle.node);
    handle.visitedSeed = update_.Seed();
    handle.flagsAtVisit[0] = handle.flags[0];
    handle.flagsAtVisit[1] = handle.flags[1];
    handle.flags[0] &= 0x90F03E000C3FFF83ull;
    handle.lastBounds = handle.reached = {};
}

// prepare_layer_mask under masksToBounds: the double clip the layer's bounds on the target, the integer clip their
// interior (a rounded layer's inscribed rectangle, corner_clipped_layer_bounds, is unread: no integer clip then, which
// draws more and changes no pixel), both met with the parent's; otherwise the parent's clips. A mask layer's node is
// prepared into shapes of its own; the double clip meets its rectangle and the integer clip its opaque shape (the
// whole shape's bounds when it is one rectangle), neither for invertsMask, where the integer clip is zeroed.
//@re D QuartzCore __ZN2CA6Render7Updater18prepare_layer_maskERNS1_11GlobalStateERNS1_10LocalStateERKNS1_11LayerShapesERS6_
void Updater::PrepareLayerMask(LocalState& local, TreeNode& node, const LayerShapes& parent, LayerShapes& shapes) {
    const LayerFields& f = node.layer->fields;
    shapes.clip = parent.clip;
    shapes.clipInterior = parent.clipInterior;
    if (f.masksToBounds) {
        const Rect onTarget = Apply(local.toTarget, f.bounds);
        double radius = f.cornerRadius;
        if (std::isnan(radius)) radius = std::min(f.bounds.w, f.bounds.h) * 0.5;
        if (f.maskedCorners == 0) radius = 0.0;
        shapes.clip = Meet(onTarget, parent.clip);
        shapes.clipInterior = Meet(radius > 0.0 || !local.toTarget.Rectilinear() ? Bounds {} : Interior(onTarget), parent.clipInterior);
    }
    if (node.mask != nullptr) {
        LayerShapes maskShapes;
        maskShapes.clip = shapes.clip;
        maskShapes.clipInterior = shapes.clipInterior;
        maskShapes.tracking = true;
        std::uint64_t ignored[2] {};
        PrepareLayer(local, *node.mask, maskShapes, ignored);
        if (f.invertsMask) {
            shapes.clipInterior = {};
        } else {
            shapes.clip = Meet(shapes.clip, maskShapes.rect);
            const Region& opaque = node.mask->opaque;
            shapes.clipInterior = opaque.Count() == 1 ? Meet(shapes.clipInterior, opaque.GetBounds()) : Bounds {};
        }
    }
}

// The SDFOp an SDF layer pushes (0x18ded11d4..0x18ded1230): its inner padding, at least 1; the offset only for a shadow.
//@re D QuartzCore __ZN2CA6Render7Updater13prepare_layerERNS1_11GlobalStateERNS1_10LocalStateEPNS0_9LayerNodeERNS1_11LayerShapesERo
static double SdfGrow(const Material::Filter::SdfLayer& record) {
    float offset[2];
    std::memcpy(offset, record.effect + 4, sizeof offset);
    if (record.effect_type == Material::Filter::SdfLayer::kShadow && (offset[0] != 0.0f || offset[1] != 0.0f))
        throw std::logic_error("NOT VERIFIED: the SDFOp's offset of a shadow effect");
    return std::max(static_cast<double>(Material::Filter::sdf_padding(record).inner), 1.0);
}

// SDFOp::apply (0x18decdd68): the rectangle united with itself grown by the padding on every side.
//@re D QuartzCore __ZN2CA6Render7Updater5SDFOp5applyERNS_4RectE
static Rect Grown(const Rect& r, double p) { return {r.x - p, r.y - p, r.w + p + p, r.h + p + p}; }

//@own: a rectangle on the target taken back through its map; a rectilinear one by division, a turned one as the matrix Rect::unapply_transform inverts
static Rect Unapply(const Planar& m, const Rect& r) {
    if (m.b != 0.0 || m.c != 0.0 || m.Projects()) {
        Material::Filter::Transform matrix;
        matrix.flags = Material::Filter::Transform::kMatrix;
        matrix.m[0] = m.a, matrix.m[1] = m.b, matrix.m[4] = m.c, matrix.m[5] = m.d, matrix.m[10] = 1.0, matrix.m[15] = m.pw;
        matrix.m[3] = m.px, matrix.m[7] = m.py;
        matrix.m[12] = m.tx, matrix.m[13] = m.ty;
        Material::Filter::Rect through {r.x, r.y, r.w, r.h};
        through.unapply_transform(matrix);
        return {through.x, through.y, through.w, through.h};
    }
    if (m.a == 0.0 || m.d == 0.0) return {};
    const double x0 = (r.x - m.tx) / m.a, x1 = (r.x + r.w - m.tx) / m.a, y0 = (r.y - m.ty) / m.d, y1 = (r.y + r.h - m.ty) / m.d;
    return {std::min(x0, x1), std::min(y0, y1), std::fabs(x1 - x0), std::fabs(y1 - y0)};
}

// The layer's own shapes through its FilterOps, the first filter first: a subclass that maps domains (a gaussianBlur)
// grows the rectangle in the layer's space and insets the opaque shape by its reach (GaussianBlurFilter::opaque_shape);
// any other filter keeps the rectangle and drops the opaque shape. Every enabled filter but 113 reports 0x20C00000.
//@re D QuartzCore __ZN2CA6Render7Updater8FilterOp10map_boundsERNS1_11LayerShapesEb
void Updater::MapFilters(LocalState& local, const LayerFields& fields, LayerShapes& shapes) {
    for (const std::shared_ptr<const Filter>& filter : fields.filters) {
        if ((filter->flags & 0x40100u) != 0x100u) continue;
        local.filtersAbove = true;
        if (filter->type != 113) local.report[0] |= 0x20C00000ull;
        FilterRecord record;
        record.filter = filter.get();
        if (filter->type == Filter::kGlassBackground || filter->type == Filter::kGlassForeground) {
            // identity_DOD is 0, so the op keeps the filter and apply_filter runs its DOD; opaque_shape is empty.
            if (shapes.rect.w > 0.0 && shapes.rect.h > 0.0)
                shapes.rect = Apply(local.toTarget, FilterDod(record, fields, Unapply(local.toTarget, shapes.rect)));
            shapes.opaque = Region();
            continue;
        }
        const bool variable = filter->type == Filter::kVariableBlur;
        if (filter->type != Filter::kGaussianBlur && !variable) {
            shapes.opaque = Region();
            continue;
        }
        if (shapes.rect.w > 0.0 && shapes.rect.h > 0.0)
            shapes.rect = Apply(local.toTarget, FilterDod(record, fields, Unapply(local.toTarget, shapes.rect)));
        if (shapes.opaque.Empty()) continue;
        if (shapes.opaque.Count() != 1) throw std::logic_error("NOT VERIFIED: a blur's opaque shape of several rectangles");
        const Bounds b = shapes.opaque.GetBounds();
        Rect inner = Unapply(local.toTarget, {double(b.x), double(b.y), double(b.w), double(b.h)});
        // A variableBlur's (0x18deb8b2c): nothing under inputFade, not inset under inputNormalizeEdges, met with the layer's bounds.
        const double g = variable && filter->values.get_int_key("inputNormalizeEdges", 0) != 0 ? 0.0 : BlurReach(*filter);
        inner.x += g, inner.y += g, inner.w -= g + g, inner.h -= g + g;   // 0x18deb80a4
        if (variable) inner = filter->values.get_int_key("inputFade", 0) != 0 ? Rect {} : Meet(inner, fields.bounds);
        shapes.opaque = Region();
        if (inner.w > 0.0 && inner.h > 0.0 && local.toTarget.Rectilinear()) shapes.opaque.Unite(Interior(Apply(local.toTarget, inner)));
    }
}

// What a change inside `bounds` changes on the target: each layer around it with filters makes more of them, and one with a shadow has the shadow of
// what is in it there too.
//@re D QuartzCore __ZN2CA6Render7Updater16apply_shapes_opsEPNS1_13LayerShapesOpERNS_4RectE
Bounds Updater::Reached(const LocalState& local, const Bounds& bounds) const {
    Rect rect{double(bounds.x), double(bounds.y), double(bounds.w), double(bounds.h)};
    for (const LocalState::Op* op = local.ops; op != nullptr && rect.w > 0.0 && rect.h > 0.0; op = op->around) {
        for (const std::shared_ptr<const Filter>& filter : op->fields->filters) {
            if ((filter->flags & 0x40100u) != 0x100u) continue;
            const unsigned type = filter->type;
            if (type != Filter::kGlassBackground && type != Filter::kGlassForeground && type != Filter::kGaussianBlur && type != Filter::kVariableBlur) continue;
            FilterRecord record;
            record.filter = filter.get();
            UnionBounds(rect, Apply(op->toTarget, FilterDod(record, *op->fields, Unapply(op->toTarget, rect))));
        }
        if (!HasShadow(*op->fields)) continue;
        Rect shadow = Unapply(op->toTarget, rect);
        const double grow = op->fields->shadowRadius * 2.8;
        shadow.x += op->fields->shadowOffset[0] - grow, shadow.y += op->fields->shadowOffset[1] - grow, shadow.w += grow * 2.0, shadow.h += grow * 2.0;
        UnionBounds(rect, Apply(op->toTarget, shadow));
    }
    rect.x = std::max(rect.x, kLow), rect.y = std::max(rect.y, kLow);
    rect.w = std::min(rect.w, kHigh - rect.x), rect.h = std::min(rect.h, kHigh - rect.y);
    return Exterior(rect);
}

// Context::invalidate of a layer's bounds, paired with Update::invalidate_backdrops for the records made so far.
//@re D QuartzCore __ZN2CA6Render6Update20invalidate_backdropsERKNS_6BoundsEPNS0_13BackdropStateEjm
void Updater::Invalidate(const Bounds& b, const TreeNode& node) {
    context_.Invalidate(b);
    update_.InvalidateBackdrops(b, node.backdrop.get());
}

// A contents change in part (the lambda 0x18dece9d8, once per rectangle of the texture's dirty shape): the rectangle outset by a
// texel, in the layer through the texture's transform, met with the layer's rectangle, mapped through each FilterOp of the local
// state's chain, met with the clip, rounded out and invalidated with the backdrops (UpdaterFilters26B131 §5).
//NOT VERIFIED: the texture's transform of a contents dirty rectangle (apply_transform at 0x18dece9d8) is taken as the texels' scaling into the placed rectangle, and the rectangle it is met with as the placed one, UpdaterFilters26B131 §5
//@re D QuartzCore __ZN2CA6Render7Updater13prepare_layerERNS1_11GlobalStateERNS1_10LocalStateEPNS0_9LayerNodeERNS1_11LayerShapesERo
void Updater::InvalidateContentsDirty(const LocalState& local, const LayerShapes& shapes, const LayerFields& f, const Rect& placed,
                                      const TreeNode& node) {
    if (local.filtersAbove)
        throw std::logic_error("NOT VERIFIED: an ancestor FilterOp::map_rect for a contents dirty rectangle, UpdaterFilters26B131 §5 step 4");
    const bool whole = f.contentsRect[0] == 0.0f && f.contentsRect[1] == 0.0f && f.contentsRect[2] == 1.0f && f.contentsRect[3] == 1.0f;
    if (!whole || f.contentsWidth <= 0 || f.contentsHeight <= 0)
        throw std::logic_error("NOT VERIFIED: the texture's transform of a contents dirty rectangle over a cropped image, UpdaterFilters26B131 §5 step 2");
    const double sx = placed.w / f.contentsWidth, sy = placed.h / f.contentsHeight;
    for (const Bounds& d : f.contentsDirty) {
        const Rect texels {double(d.x) - 1.0, double(d.y) - 1.0, double(d.w) + 2.0, double(d.h) + 2.0};
        const Rect inLayer {placed.x + texels.x * sx, placed.y + texels.y * sy, texels.w * sx, texels.h * sy};
        const Rect mapped = Meet(Apply(local.toTarget, Meet(inLayer, placed)), shapes.clip);
        if (!(mapped.w > 0.0) || !(mapped.h > 0.0)) continue;
        Invalidate(Exterior(mapped), node);
    }
}

// The record and the stamp (prepare_layer ~6440-6620): node+112 the next order; the state's rectangle the backdrop's
// bounds on the target; the interval updateRate - 0.0005, not below 0; the state stamped with the update's seed when
// the time since its last capture reaches it; bits 2 and 46 into the children's report, so the layer and its
// ancestors are prepared in every update. A second record of one group finds the group's entry, drops its invalid shape and
// zeroes the bounds of the records before it (~6583-6600): what lies between the two is not in the capture, which the rearmost
// makes. The group's rectangle is the union of its items'; items of different rectangles are not ported.
//@re D QuartzCore __ZN2CA6Render7Updater13prepare_layerERNS1_11GlobalStateERNS1_10LocalStateEPNS0_9LayerNodeERNS1_11LayerShapesERo
void Updater::RecordBackdrop(TreeNode& node, LocalState& local, const LayerFields& f) {
    const BackdropRecord& r = f.backdrop;
    const Bounds rect = Exterior(Apply(local.toTarget, BackdropBounds(f)));
    for (BackdropEntry& other : update_.backdrops_) {
        if (other.node == &node) return;
        if (!r.groupName.empty() && other.node->layer->fields.backdrop.groupName == r.groupName) {
            const Bounds& had = other.node->backdrop->rect;
            if (had.x != rect.x || had.y != rect.y || had.w != rect.w || had.h != rect.h)
                throw std::logic_error("NOT VERIFIED: backdrop layers of one group with rectangles of their own");
            node.backdrop = other.node->backdrop;
            other.shape = Region(), other.invalid = {};
        } else if (other.node->backdrop == node.backdrop) {
            node.backdrop = std::make_shared<BackdropState>();   // the group it was of is another now
        }
    }
    node.order = ++update_.order_;
    BackdropState& st = *node.backdrop;
    st.rect = rect;
    BackdropEntry e;
    e.node = &node;
    e.order = node.order & 0x7FFFFFF;
    e.windowServerAware = (r.flags & BackdropRecord::kWindowServerAware) != 0;
    e.captureOnly = (r.flags & BackdropRecord::kCaptureOnly) != 0;
    e.enabled = (r.flags & BackdropRecord::kEnabled) != 0;
    e.zoom = r.zoom;
    e.scale = r.scale;
    e.opaque = update_.Opaque();
    // The FilterOps of the record's chain (FilterOp::map_bounds -> apply_filter: back into the layer's space, the
    // filter's DOD, forward again; BackdropCapture26B131.md R12), the enabled filters first to last as MapFilters
    // takes them: the glass filters and the blurs grow it, the others keep it.
    // A reduced capture's texel is of all the pixels it covers, and is drawn up as far as the texel beside it.
    e.mapInvalid = [toTarget = local.toTarget, &f](const Bounds& invalid) {
        const double texels = f.backdrop.scale > 0.0f && f.backdrop.scale < 1.0f ? std::ceil(2.0 / static_cast<double>(f.backdrop.scale)) : 0.0;
        Rect r {invalid.x - texels, invalid.y - texels, invalid.w + 2.0 * texels, invalid.h + 2.0 * texels};
        for (const std::shared_ptr<const Filter>& filter : f.filters) {
            if ((filter->flags & 0x40100u) != 0x100u) continue;
            if (filter->type != Filter::kGlassBackground && filter->type != Filter::kGlassForeground && filter->type != Filter::kGaussianBlur &&
                filter->type != Filter::kVariableBlur)
                continue;
            FilterRecord record;
            record.filter = filter.get();
            r = Apply(toTarget, FilterDod(record, f, Unapply(toTarget, r)));
        }
        return Exterior(r);
    };
    e.interval = std::max(static_cast<float>(static_cast<double>(r.updateRate) + std::bit_cast<double>(0xBF40624DD2F1A9FCull)), 0.0f);
    const double since = std::max(update_.Time() - st.lastCapture, 0.0);
    if (since >= static_cast<double>(e.interval)) st.stamp = update_.Seed();
    update_.backdrops_.push_back(e);
    local.report[0] |= 0x400000000004ull;
}

//@own: an opaque rectangle into the shapes (union_opaque_rect: its interior)
static void UnionOpaqueRect(LayerShapes& shapes, const Rect& r) {
    if (!shapes.tracking) return;
    shapes.opaque.Unite(Interior(r));
}

// The second pass (Updater::prepare_layer): the flags and the gate; on the full path the node's flags, update_handle,
// the transform to the target, the clip and mask, the layer's own rectangles (contents; background), the sublayers
// front to back, the culling, the bounds on the target, the opaque shape; on the clean path the last bounds and the
// opaque shape as they were; then the end both paths share.
//@re D QuartzCore __ZN2CA6Render7Updater13prepare_layerERNS1_11GlobalStateERNS1_10LocalStateEPNS0_9LayerNodeERNS1_11LayerShapesERo
void Updater::PrepareLayer(LocalState& parentLocal, TreeNode& node, LayerShapes& parentShapes, std::uint64_t out[2]) {
    Handle* handle = node.handle;
    std::uint64_t flags[2] {0x1000003Cull, 0};
    if (handle != nullptr) {
        const bool visited = handle->visitedSeed == update_.Seed();
        flags[0] = visited ? handle->flagsAtVisit[0] : handle->flags[0];
        flags[1] = visited ? handle->flagsAtVisit[1] : handle->flags[1];
        if ((handle->flags[0] & 0x40) != 0) flags[0] |= parentLocal.walk[0] & 0x20;
    }
    flags[0] |= parentLocal.walk[0] & 8;

    LocalState local;
    local.walk[0] = flags[0];
    local.walk[1] = flags[1];
    const LayerFields& f = node.layer->fields;

    if ((flags[0] & 0x3C) == 0 && (flags[1] & 4) == 0) {
        // The clean path: the node keeps every field.
        if ((node.flags & 0x10) == 0 && handle != nullptr) {
            const Bounds& b = handle->lastBounds;
            UnionBounds(parentShapes.rect, {double(b.x), double(b.y), double(b.w), double(b.h)});
        }
        update_.AddOpaqueShape(node.opaque);
        if (parentShapes.tracking) parentShapes.opaque.Unite(node.opaque);
        // add_background_filters_ on the clean path too (0x18decf9f0, before depth_sort_sublayers): a blend-mode child marks its parent
        // (0x4000) again, which the parent's full path cleared (UpdaterPasses26B131.md, node bit 14 on a re-prepared parent).
        if (f.compositingFilter && (f.compositingFilter->flags & Filter::kEnabled) != 0 && node.parent != nullptr && node.colour != 0) {
            const unsigned type = f.compositingFilter->type;
            if (Filter::IsBlendMode(type)) node.parent->flags |= 0x4000;
        }
    } else {
        node.flags &= 0xFFFFCEB7EFA20BEFull;
        if ((node.flags & 0x40) == 0) local.walk[0] &= ~std::uint64_t {0x78000};
        // Walk bit 28 (a commit's 0xFFFFB): where the layer was, against the backdrops recorded so far. The first pass's own invalidation of it
        // comes before this update has a record.
        if (handle != nullptr && (flags[0] & 0x10000000) != 0) update_.InvalidateBackdrops(handle->reached, node.backdrop.get());
        if (handle != nullptr) UpdateHandle(*handle);
        node.opaque = Region();
        local.toTarget = Then(FrameOf(node), parentLocal.toTarget);

        local.sdfGrow = parentLocal.sdfGrow;
        local.filtersAbove = parentLocal.filtersAbove;
        LocalState::Op op{parentLocal.ops, &f, local.toTarget};
        local.ops = !f.filters.empty() || HasShadow(f) ? &op : parentLocal.ops;
        if (f.subclass == kSubclassSdfLayer) local.sdfGrow = SdfGrow(f.sdf);
        LayerShapes shapes;
        PrepareLayerMask(local, node, parentShapes, shapes);
        const Rect& dc = shapes.clip;
        node.maskRect = Exterior(dc);
        // A filter's source sublayer (bit 37) is never drawn itself: local +0xB1 |= 0x12 (0x18ded22f0), and bit 1 keeps its opaque shape
        // out of its parent's and the update's.
        shapes.tracking = (node.colour & 0xFF) == 0xFF && (node.flags & kNodeFilterSource) == 0;

        if (node.colour == 0) {
            node.flags |= 0x10;   // culled: nothing of it reaches the target
        } else {
            // The contents' rectangle (prepare_layer_contents), opaque for contentsOpaque with the multiply alpha 1.
            if (f.contents != nullptr) {
                const Rect placed = ContentsPlacement(f.bounds, f.contentsWidth, f.contentsHeight, f.contentsScale,
                                                      f.contentsRect, static_cast<unsigned>(f.contentsGravity));
                Rect r = Apply(local.toTarget, placed);
                if (f.contentsOpaque && f.contentsMultiplyColor[3] >= 1.0f && local.toTarget.Rectilinear()) UnionOpaqueRect(shapes, r);
                if (f.contentsAlignsToPixels && r.w > 0.0 && r.h > 0.0 && std::isfinite(r.w) && std::isfinite(r.h)) {
                    r.x -= 0.5, r.y -= 0.5, r.w += 1.0, r.h += 1.0;
                }
                UnionBounds(shapes.rect, r);
                if (!f.contentsDirty.empty() && (flags[0] & 0x13) == 0x10)
                    InvalidateContentsDirty(local, shapes, f, placed, node);
            }
            // The background: the bounds on the target when any colour component is not 0; opaque at alpha 1 and no
            // corner radius (the inscribed rectangle of a rounded one is unread: none, which draws more).
            const float* bg = f.backgroundColor;
            if (bg[0] != 0.0f || bg[1] != 0.0f || bg[2] != 0.0f || bg[3] != 0.0f) {
                const Rect r = Apply(local.toTarget, f.bounds);
                if (bg[3] == 1.0f && f.cornerRadius == 0.0 && local.toTarget.Rectilinear()) UnionOpaqueRect(shapes, r);
                UnionBounds(shapes.rect, r);
            }
            // An enabled backdrop: its bounds, drawn with or without a colour of its own (the visitor sets Layer+32 0x4000, a content part;
            // render_background draws the capture before the colour, BackdropCapture26B131.md, the menu material's section).
            if (f.subclass == kSubclassBackdrop && (f.backdrop.flags & BackdropRecord::kEnabled) != 0)
                UnionBounds(shapes.rect, Apply(local.toTarget, BackdropBounds(f)));
            // A border: the bounds outset by a positive borderOffset, as LayerNode::compute_dod has it (the Updater's own
            // reading of a border's rectangle is open).
            if (f.borderWidth > 0.001f && (f.borderColor[0] != 0.0f || f.borderColor[1] != 0.0f || f.borderColor[2] != 0.0f || f.borderColor[3] != 0.0f)) {
                Rect b = f.bounds;
                const double grow = f.borderOffset > 0.0f ? static_cast<double>(f.borderOffset) : 0.0;
                b.x -= grow, b.y -= grow, b.w += grow * 2.0, b.h += grow * 2.0;
                UnionBounds(shapes.rect, Apply(local.toTarget, b));
            }
            // ShadowOp::apply_shadow (0x18ddb066c): the bounds outset by 2.8 shadowRadius, moved by the offset, united.
            if (HasShadow(f)) UnionBounds(shapes.rect, Apply(local.toTarget, ShadowExtent(f)));
            // An SDF element: its bounds (SDFElementLayer::get_bounds), no opaque rectangle.
            if (f.subclass == kSubclassSdfElement) UnionBounds(shapes.rect, Apply(local.toTarget, f.bounds));
            if (local.sdfGrow > 0.0) {
                if (shapes.rect.w > 0.0 && shapes.rect.h > 0.0) UnionBounds(shapes.rect, Grown(shapes.rect, local.sdfGrow));
                shapes.opaque = Region();
            }
            node.chainBounds = Exterior(shapes.rect);
            if (!f.filters.empty()) MapFilters(local, f, shapes);
            // add_background_filters_ (0x18ded9f28) for the enabled compositing filter (ext +88): a blend mode
            // (Filter::is_blend_mode, compositing_dod 5) reports 0x20C00000 and sets the parent node's 0x4000
            // (TintGroup26B131.md R12). destIn (189, compositing_dod 5) marks the parent unconditionally; plusDarker (597) and the
            // backdrop-aware matrix (61), lighten (508) and darken (182) are dod 4 (R4 stage 4): the parent only while the layer's colour word is not 0, no
            // 0x200000000 (affects_destination_opaqueness 0), and the layer's opaque shape dropped.
            if (f.compositingFilter && (f.compositingFilter->flags & Filter::kEnabled) != 0) {
                const unsigned type = f.compositingFilter->type;
                // plusL (599) and plusLIgnoreAlpha (600) answer as plusDarker: is_blend_mode, compositing_dod 4, no destination opaqueness.
                // destOut (191) is dod 3: the parent while the colour word is not 0, the opaque shape dropped (DestOutCompositing26B131.md).
                // clearIcon (180) and screen (660) answer as plusDarker too.
                if (!Filter::IsBlendMode(type))
                    throw std::logic_error("NOT VERIFIED: a compositing filter the Updater's predicates were not read for");
                local.report[0] |= 0x20C00000ull;
                const bool lessDod = type != Filter::kDestIn;
                if (node.parent != nullptr && (!lessDod || node.colour != 0)) node.parent->flags |= 0x4000;
                if (lessDod) shapes.opaque = Region();
            }
            // The sublayers front to back; the layer's own opaque shape set aside while they unite theirs.
            Region own;
            own.Unite(shapes.opaque);
            shapes.opaque = Region();
            // The sublayers inherit the ops this layer pushed (the local op list at [X19,#0x1B0]): their rectangles reach this
            // one's through its filters' map_bounds, as its own did (~3477), so they are gathered apart and mapped the same.
            const bool mapsSublayers = !f.filters.empty() && (node.flags & 0x10) == 0;
            const Rect ownRect = shapes.rect;
            if (mapsSublayers) shapes.rect = {};
            for (auto it = node.sublayers.rbegin(); it != node.sublayers.rend(); ++it) PrepareLayer(local, **it, shapes, local.report);
            if (mapsSublayers) {
                // A blur insets one opaque rectangle (GaussianBlurFilter::opaque_shape); the sublayers' shape of several is not
                // read for it and is dropped, which only draws more of what is under it.
                if (shapes.opaque.Count() > 1) shapes.opaque = Region();
                if (shapes.rect.w > 0.0 && shapes.rect.h > 0.0) MapFilters(local, f, shapes);
                UnionBounds(shapes.rect, ownRect);
            }
            shapes.opaque.Unite(own);

            if (!(shapes.rect.w > 0.0) || !(shapes.rect.h > 0.0) || !(dc.w > 0.0) || !(dc.h > 0.0) || Meet(dc, shapes.rect).w <= 0.0)
                node.flags |= 0x10;
        }

        if ((node.flags & 0x10) != 0) {
            node.boundsOnTarget = {};
        } else {
            Rect clamped = shapes.rect;
            clamped.x = std::max(clamped.x, kLow);
            clamped.y = std::max(clamped.y, kLow);
            clamped.w = std::min(clamped.w, kHigh - clamped.x);
            clamped.h = std::min(clamped.h, kHigh - clamped.y);
            Bounds b = Exterior(clamped);
            // The edge antialiasing outset: a fractional rectangle of a layer that antialiases an edge.
            const bool fractional = double(b.x) != clamped.x || double(b.y) != clamped.y || double(b.w) != clamped.w ||
                                    double(b.h) != clamped.h;
            if (f.allowsEdgeAntialiasing && (f.edgeAntialiasingMask & 0xF) != 0 && fractional && (node.flags & 0x100) == 0 &&
                std::max(b.w, b.h) <= 1073741822 && std::min(b.w, b.h) >= 1) {
                b = {b.x - 1, b.y - 1, b.w + 2, b.h + 2};
            }
            if (!Holds(dc, clamped)) b = Meet(b, Exterior(dc));
            // Less the opaque shape of the layers in front, when it meets the bounds (the layer is occluded).
            if (parentShapes.opaque.Intersects(b)) {
                Region left(b);
                left.Subtract(parentShapes.opaque);
                b = left.GetBounds();
                local.report[0] |= 0x40;
            }
            if (handle != nullptr && b.w > 0 && b.h > 0) {
                Region u(handle->lastBounds);
                u.Unite(b);
                handle->lastBounds = u.GetBounds();
                handle->reached = parentLocal.ops != nullptr ? Reached(parentLocal, handle->lastBounds) : handle->lastBounds;
            }
            node.boundsOnTarget = b;
            if (std::min(b.w, b.h) <= 0) node.flags |= 0x10;

            // The opaque shape: met with the integer clip, into the parent's and the update's, kept on the node.
            shapes.opaque.Intersect(shapes.clipInterior);
            if (parentShapes.tracking) parentShapes.opaque.Unite(shapes.opaque);
            update_.AddOpaqueShape(shapes.opaque);
            node.opaque = shapes.opaque;
            UnionBounds(parentShapes.rect, {double(b.x), double(b.y), double(b.w), double(b.h)});
        }
        // node+112: the records made so far (prepare_layer ~6440-6534), the record's own order for a backdrop.
        node.order = update_.order_;
        if (f.subclass == kSubclassBackdrop) {
            if (!node.backdrop) node.backdrop = std::make_shared<BackdropState>();
            if ((node.flags & 0x10) == 0) RecordBackdrop(node, local, f);
        } else {
            node.backdrop.reset();
        }
        flags[0] = local.walk[0];
    }

    // The end: under bit 1 the new bounds invalidated unless the parent's walk has it; the children's report into the
    // handle; the report to the parent; the node's bits to the parent node.
    if (handle != nullptr) {
        if ((handle->flags[0] & 2) != 0 && handle->current == node.layer) {
            handle->flags[0] &= ~std::uint64_t {2};
            if ((parentLocal.walk[0] & 2) == 0) Invalidate(handle->reached, node);
        }
        handle->flags[0] |= local.report[0];
        handle->flags[1] |= local.report[1];
    }
    std::uint64_t word = local.report[0];
    if ((word & 0x3F) != 0) word |= 0x20;
    word |= (word << 1) & 0x15480000000ull;
    out[0] |= word & 0x4F0FC15583C06020ull;
    if (node.parent != nullptr) node.parent->flags |= node.flags & 0x114010481400ull;
}

// add_context: the root's node taken again (unlinked, 0x40; a new one with handle bit 2 when it has none), the first
// pass with walk bit 3 when the update's bounds differ from the context's last, the second pass, the root listed, the
// uncovered shape, the context's dirty shape united into the damage.
//@re D QuartzCore __ZN2CA6Render6Update11add_contextEPNS0_7ContextEPNS0_5LayerEPKNS_9TransformE
void Updater::AddContext() {
    Layer* rootLayer = context_.Root();
    Handle* handle = rootLayer != nullptr ? context_.HandleOf(*rootLayer) : nullptr;
    if (handle == nullptr || !handle->current) return;
    const Bounds b = update_.GetBounds();
    std::uint64_t handed = 0;
    const Bounds& last = context_.lastUpdateBounds_;
    if (b.x != last.x || b.y != last.y || b.w != last.w || b.h != last.h) handed = 8;
    context_.lastUpdateBounds_ = b;
    TreeNode* root = handle->node;
    if (root == nullptr) {
        root = AllocNode();
        root->handle = handle;
        handle->node = root;
        handle->flags[0] |= 4;
    }
    root->flags |= 0x40;
    root->parent = nullptr;
    LocalState0 top;
    PrepareLayer0(*root, *handle, top, handed);

    LocalState local;
    LayerShapes shapes = RootShapes();
    shapes.tracking = true;
    std::uint64_t out[2] {};
    const std::uint32_t rootOrder = update_.order_;   // the records this context makes come after it
    PrepareLayer(local, *root, shapes, out);
    update_.roots_.push_back(root);

    update_.uncovered_ = Region(b);
    update_.uncovered_.Subtract(root->opaque);
    // add_context (0x18dd71ef0 ~2609-2648): each record's state rectangle (+112) united back into the uncovered shape when the record
    // is not fulfilled (bit 30) and comes after the root's order, so a capture rectangle is cleared before any layer draws unless a
    // layer hides it whole. fullfill_backdrops is not taken here: no record is fulfilled.
    for (const BackdropEntry& e : update_.backdrops_)
        if (e.order > rootOrder) update_.uncovered_.Unite(e.node->backdrop->rect);
    update_.InvalidateUnder(context_.TakeRemoved());
    update_.damage_.Unite(context_.TakeDirty());
}

} // namespace Glassier::Render
