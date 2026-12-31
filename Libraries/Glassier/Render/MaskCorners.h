#pragma once

// CA::OGL::MaskCorners: a rounded clip cut with no mask surface (Glassier-Evidence Notes/QuartzCore/NinePartRect26B131.md
// §MaskCorners). Begin saves the target under the rounded corners; the layer then draws with square ones; Finish puts
// back what lies outside the curve. Corner contents and cornerRadii are not layers' fields here yet.

#include <Glassier/Material/Transform.h>
#include <Glassier/Render/Region.h>
#include <Glassier/Render/Types.h>

#include <cstdint>

namespace Glassier::Render {

class Frame;

// What begin reads of the node, its layer and its gstate.
struct RoundedClip {
    Material::Filter::Rect bounds;                          // Layer+72
    const Material::Filter::Transform* transform = nullptr; // node+80
    double radius = 0.0;                                    // Ext+256, resolved
    std::uint8_t maskedCorners = 15;                        // Layer+42 & 0xF
    std::uint8_t curve = 0;                                 // Layer+44 & 3
    Bounds clip;                                            // the gstate's clip bounds
};

class MaskCorners {
public:
    explicit MaskCorners(Frame& frame) : frame_(frame) {}
    MaskCorners(const MaskCorners&) = delete;
    MaskCorners& operator=(const MaskCorners&) = delete;

    void Begin(const RoundedClip& clip);
    // Each corner put back inside `clip`, the region the drawing between was clipped to.
    void Finish(const Region& clip);
    // Corner `i` (0 min-x min-y, 1 max-x min-y, 2 min-x max-y, 3 max-x max-y) is not cut.
    bool Skipped(int i) const { return skipped_[i]; }

private:
    Frame& frame_;
    std::int32_t size_[2] {};          // +0
    float offsets_[4][2] {};           // +8
    float origins_[4][2] {};           // +40
    Bounds boxes_[4];                  // +104
    float parameters_[2] {};           // +168
    float share_[2] {};                // +176: r / reach
    bool skipped_[4] {true, true, true, true};   // +184
    Surface* saved_ = nullptr;         // +192
    std::uint8_t curve_ = 0;           // +244 bits 0..1
};

} // namespace Glassier::Render
