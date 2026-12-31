#pragma once

// CA::Render::Update (port map U1-U4, U8, U10): one frame's record. add_context walks the committed tree in two passes
// (the Updater), leaving tree nodes on the handles and the damage: the union of each changed layer's old and new
// bounds on the target, a removed sublayer's last bounds, the driver's rectangles.

#include <Glassier/Render/DrawRecords.h>
#include <Glassier/Render/Region.h>

#include <cstdint>
#include <functional>
#include <vector>

namespace Glassier::Render {

class LayerContext;
struct TreeNode;

// CA::Render::Update::Backdrop (136 bytes): a prepared backdrop layer's record in this update.
struct BackdropEntry {
    TreeNode* node = nullptr;          // +8
    Bounds invalid;                    // +24..+39: the invalid bounds on this record
    std::uint32_t order = 0;           // +124 bits 0..26
    bool windowServerAware = false;    // +124 bit 27
    bool captureOnly = false;          // +124 bit 28
    bool enabled = false;              // +124 bit 29
    float interval = 0.0f;             // +132
    float zoom = 0.0f;                 // +128
    float scale = 1.0f;                // the group's scale (group+120)
    Region shape;                      // the update's entry for the group: its invalid shape in this update
    Region opaque;                     // +40: the update's opaque shape when the record was made (the layers in front)
    // +96: the op chain prepare_layer copied into the record, as apply_shapes_ops runs it on the invalid bounds (the
    // layer's FilterOps through their DOD, on the target).
    std::function<Bounds(const Bounds&)> mapInvalid;
};

class Update {
public:
    // The update's bounds on the destination; seed 0 takes the counter's next value.
    explicit Update(const Bounds& bounds, std::uint32_t seed = 0);
    ~Update();
    Update(const Update&) = delete;
    Update& operator=(const Update&) = delete;

    // add_context: the root's node taken again, the two passes, the context's dirty shape united into the damage.
    void AddContext(LayerContext& context);
    // added_all_contexts: the damage met with the update's bounds.
    void AddedAllContexts();
    // -[CARenderer addUpdateRect:]: a rectangle united into the damage.
    void Invalidate(const Bounds& rect);

    // -[CARenderer beginFrameAtTime:timeStamp:] / view_draw: the host's frame time (update+64), which the backdrops' intervals
    // are measured against and NextTime is asked from. A finite NextTime asks the host for a frame at the next vsync.
    void SetTime(double t) { time_ = t; }
    // view_draw's shape_union (0x18de7d4a4): the pending damage of the drawable drawn into united into the update's damage,
    // stored back at update+16.
    void UniteDamage(const Region& pending) { damage_.Unite(pending); }
    // The damage in fewer rectangles (Region::Join), after everything was united into it.
    void JoinDamage(std::int64_t waste) { damage_.Join(waste); }
    double Time() const { return time_; }
    // The earliest time a throttled backdrop wants drawing (update+72); infinity when none.
    double NextTime() const { return nextTime_; }
    // The records of the backdrops prepared in this update, oldest first.
    const std::vector<BackdropEntry>& Backdrops() const { return backdrops_; }
    // invalidate_backdrops(Bounds): a layer's bounds invalidate the records made so far but those of its own state.
    void InvalidateBackdrops(const Bounds& rect, const struct BackdropState* own);

    // What changed under the window (the window server's layers): a change behind every record. Between AddContext and AddedAllContexts.
    void InvalidateUnder(const Region& shape);

    const Region& Damage() const { return damage_; }
    const Region& Uncovered() const { return uncovered_; }
    const Bounds& GetBounds() const { return bounds_; }
    std::uint32_t Seed() const { return seed_; }
    const std::vector<TreeNode*>& Roots() const { return roots_; }

    // The opaque shape of the layers prepared so far (Update::add_opaque_shape).
    void AddOpaqueShape(const Region& shape) { opaque_.Unite(shape); }
    const Region& Opaque() const { return opaque_; }
    // finalize_backdrop_invalidations: per record, oldest (frontmost) first, the united shapes where a backdrop's stale
    // capture lies under the opaque layers in front of it, which prepare_layers_roi gives back to the layers behind.
    const std::vector<Region>& BackdropClips() const { return backdropClips_; }

private:
    friend class Updater;
    Bounds bounds_;                    // +184
    Region uncovered_;                 // +8
    Region damage_;                    // +16
    Region opaque_;
    std::uint32_t seed_ = 0;           // +240
    std::vector<TreeNode*> roots_;     // +224
    double time_ = 0.0;                // +64
    double nextTime_ = 1.0 / 0.0;      // +72
    std::uint32_t order_ = 0;          // +552
    std::vector<BackdropEntry> backdrops_;   // +544
    std::vector<Region> backdropClips_;      // +600

    void FinalizeBackdropInvalidations();

    void InvalidateBackdrops(const Region& shape, std::size_t from);
    void AddBackdropInvalidations();
};

} // namespace Glassier::Render
