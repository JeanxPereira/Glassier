#pragma once

#include <Glassier/Components/FlexPointerRouting.h>
#include <Glassier/Components/GlassFlexMotion.h>
#include <Glassier/Material/Glow.h>
#include <Glassier/Runtime/Input.h>
#include <Glassier/Types.h>

#include <optional>

// What `.interactive()` adds to one glass over time: the flex of its shape and the glow under the pointer, by the routing read in
// FlexPointerRouting.h and Material/Glow.
namespace Glassier::Components {

class GlassInteraction {
public:
    // A pointer event and the glass's frame, both in the space of the glass's owner. A press is the owner's to let through: the one that
    // arms it.
    void Pointer(Runtime::PointerPhase phase, Point point, const Rect& glass);
    // What presses it: a finger has settings of its own. The Mac's pointer until told.
    void SetPointer(FlexPointer pointer);
    // The frame at `time`: the glass at `frame` in the body, the owner's origin there, and the flex's settings (none: not interactive).
    void Step(const std::optional<GlassFlexSettings>& settings, const Rect& frame, Point owner, double time);
    GlassFlexTransform Flex() const { return flexNow_; }
    Material::Glow::GlowValues Glow() const { return glowNow_; }
    bool NeedsFrame() const { return busy_; }

private:
    FlexPointer pointer_ = FlexPointer::Mouse;
    FlexPointerRouter router_;
    FlexMovementSampler sampler_;
    std::optional<GlassFlexState> flex_;
    std::optional<Material::Glow::GlowState> glow_;
    GlassFlexTransform flexNow_{};
    Material::Glow::GlowValues glowNow_{};
    std::optional<double> clock_;
    bool busy_ = false;
};

} // namespace Glassier::Components
