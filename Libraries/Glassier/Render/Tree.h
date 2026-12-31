#pragma once

// CA::Render::LayerNode, the tree node (port map U4, U13, K1; UP §Tree node fields): kept on the handle between
// updates, rebuilt by the first pass, given its target geometry by the second.

#include <Glassier/Render/Layer.h>
#include <Glassier/Render/Region.h>

#include <array>
#include <cstdint>
#include <memory>
#include <optional>
#include <vector>

namespace Glassier::Render {

// Tree node flag bit 37: the node is the source sublayer a filter of its parent names (inputSourceSublayerName).
inline constexpr std::uint64_t kNodeFilterSource = 0x2000000000ull;

// CA::Render::BackdropState (node+288) with its BackdropGroup (state+104) for a group of one layer: the stamp, the
// capture's time, the rectangle on the target, the group's invalid shape (BackdropCapture26B131.md).
struct BackdropState {
    std::uint32_t stamp = 0;       // +168: the seed of the last update whose interval had elapsed
    bool missed = false;           // +172: an invalidation came while the state was not stamped
    double lastCapture = 0.0;      // +176: the update's time of the last copy
    Bounds rect;                   // +128: the backdrop's rectangle on the target
    Bounds groupRect;              // group+688: the rectangle the group was last prepared with
    bool prepared = false;         // the group has been prepared once (its rectangle is known)
    Region invalid;                // group+720: where the capture is stale
    double lumaTime = 0.0;         // +144: the next luma sample's time
    std::uint32_t lumaCount = 0;   // +152: the capture counted at the last sample
    // The last sample as the client gets it (CABackdropDidChangeLuma), and how many came.
    std::optional<float> luma;
    std::uint32_t lumaSamples = 0;
};

struct TreeNode {
    std::int32_t refs = 1;                         // +16
    std::uint64_t flags = 4;                       // +24 (U13)
    std::shared_ptr<const RenderLayer> layer;      // +32: the layer drawn
    Handle* handle = nullptr;                      // +40
    Texture* contents = nullptr;                   // +48
    std::optional<std::array<double, 16>> matrix;  // +56: the frame transform when it is not a translation
    double translation[3] {};                      // +64..+80
    TreeNode* parent = nullptr;                    // +88: 0 = not in this update's tree
    std::vector<TreeNode*> sublayers;              // +96 / +104
    std::uint32_t order = 0;                       // +112
    std::uint32_t colour = 0;                      // +116: the colour word
    TreeNode* mask = nullptr;                      // +128
    Rect subtreeRect;                              // +160: in the layer's space
    Bounds boundsOnTarget;                         // +176
    Bounds maskRect;                               // +216
    Bounds chainBounds;                            // +192: the shapes' rectangle through the op chain, rounded out
    Region opaque;                                 // +240
    bool colourZero = false;                       // +312
    std::shared_ptr<BackdropState> backdrop;       // +288: a backdrop layer's state
};

// LayerNodeAllocator::alloc_node: refs 1, flags 4, the lists empty.
TreeNode* AllocNode();
// The node loses a reference; at none, delete_node: the handle's +40 cleared, the sublayers and mask released.
void ReleaseNode(TreeNode* node);

} // namespace Glassier::Render
