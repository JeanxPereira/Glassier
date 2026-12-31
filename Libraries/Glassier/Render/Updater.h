#pragma once

// The Updater's two passes (port map U3, U4; UP §The two passes) and the records they carry.

#include <Glassier/Render/Layer.h>
#include <Glassier/Render/Region.h>
#include "Render/Tree.h"
#include "Render/Update.h"

#include <cstdint>

namespace Glassier::Render {

// A map of the plane, a perspective too (a layer turned out of it): x' = (x a + y c + tx) / w, y' = (x b + y d + ty) / w, w = x px + y py + pw.
struct Planar {
    double a = 1, b = 0, c = 0, d = 1, tx = 0, ty = 0, px = 0, py = 0, pw = 1;

    bool Projects() const { return px != 0.0 || py != 0.0 || pw != 1.0; }
    // Upright rectangles stay upright rectangles.
    bool Rectilinear() const { return !Projects() && ((b == 0.0 && c == 0.0) || (a == 0.0 && d == 0.0)); }
};

// LayerShapes: what a layer and its subtree cover on the target, with the clips handed down.
struct LayerShapes {
    Rect rect;              // +0: the bounds on the target
    Region opaque;          // +56: the opaque shape
    bool tracking = false;  // +56 not 0: the opaque shape is kept
    Rect clip;              // +96: the double clip
    Bounds clipInterior;    // +128: the integer clip
};

// LocalState0: the first pass's state for the children.
struct LocalState0 {
    TreeNode* node = nullptr;
    std::uint64_t walk[2] {};     // +80
    std::uint64_t report[2] {};   // +96
    std::uint32_t bits = 0;       // +168
};

// LocalState: the second pass's state for the children.
struct LocalState {
    // The layers around it whose filters or shadow reach past what is in them (the FilterOps and the ShadowOps of the list at +0x1B0), innermost first.
    struct Op {
        const Op* around = nullptr;
        const LayerFields* fields = nullptr;
        Planar toTarget;
    };
    const Op* ops = nullptr;
    Planar toTarget;              // +8
    bool filtersAbove = false;    // an ancestor has an enabled FilterOp: the chain a contents dirty rectangle is mapped through
    double sdfGrow = 0.0;         // +0x1B0: the SDFOp the layers under an SDF layer inherit (max(inner, 1)), 0 for none
    std::uint64_t walk[2] {};     // +64
    std::uint64_t report[2] {};   // +80
};

class Updater {
public:
    Updater(Update& update, LayerContext& context) : update_(update), context_(context) {}
    void AddContext();

private:
    TreeNode* LayerNode(Handle& handle, TreeNode* parent, bool& claimed);
    void PrepareSublayer0(LocalState0& parentLocal, Handle& handle);
    void Invalidate(const Bounds& b, const TreeNode& node);
    void RecordBackdrop(TreeNode& node, LocalState& local, const LayerFields& fields);
    void MarkFilterSources(TreeNode& node, const LayerFields& fields);
    void PrepareLayer0(TreeNode& node, Handle& handle, LocalState0& parentLocal, std::uint64_t handed);
    void UpdateHandle(Handle& handle);
    void PrepareLayerMask(LocalState& local, TreeNode& node, const LayerShapes& parent, LayerShapes& shapes);
    void InvalidateContentsDirty(const LocalState& local, const LayerShapes& shapes, const LayerFields& fields, const Rect& placed,
                                 const TreeNode& node);
    Bounds Reached(const LocalState& local, const Bounds& bounds) const;
    void MapFilters(LocalState& local, const LayerFields& fields, LayerShapes& shapes);
    void PrepareLayer(LocalState& parentLocal, TreeNode& node, LayerShapes& parentShapes, std::uint64_t out[2]);

    Update& update_;
    LayerContext& context_;
};

void UpdateFrameTransform(TreeNode& node);

} // namespace Glassier::Render
