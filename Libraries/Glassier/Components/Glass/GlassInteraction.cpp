#include <Glassier/Components/GlassInteraction.h>

#include <algorithm>

namespace Glassier::Components {

//@own: the flex begins again with the settings of another pointer
void GlassInteraction::SetPointer(FlexPointer pointer) {
    if (pointer == pointer_) return;
    pointer_ = pointer;
    router_ = FlexPointerRouter(), flex_.reset();
}

//@own: one pointer event through the flex's router to its long press
void GlassInteraction::Pointer(Runtime::PointerPhase phase, Point point, const Rect& glass) {
    if (!flex_) return;
    using Phase = Runtime::PointerPhase;
    using Kind = FlexPointerEvent::Kind;
    FlexPointerEvent routed;
    routed.location = point, routed.pointer = pointer_;
    routed.kind = phase == Phase::Down ? Kind::Down : phase == Phase::Up ? Kind::Up : phase == Phase::Leave || phase == Phase::Cancel ? Kind::Cancel : Kind::Move;
    FlexApplyStep(*flex_, router_.OnPointer(routed, glass), glass);
}

// GlassFlexState and GlowState at rest are not run on over an idle gap: the first frame after it draws the press at its start.
//@own: the flex and the glow run on to `time`, the movement sampled from the glass's place, the glow given the gesture in the glass's space
void GlassInteraction::Step(const std::optional<GlassFlexSettings>& settings, const Rect& frame, Point owner, double time) {
    const double step = clock_ && busy_ ? std::max(0.0, time - *clock_) : 0.0;
    clock_ = time;
    if (!settings) {
        flex_.reset(), glow_.reset();
        router_ = FlexPointerRouter(), sampler_ = FlexMovementSampler();
        flexNow_ = {}, glowNow_ = {}, busy_ = false;
        return;
    }
    const Size size{frame.width, frame.height};
    if (!flex_) flex_.emplace(*settings, size, GlassFlexConfiguration{}, pointer_);
    if (!glow_) glow_.emplace();
    flex_->Advance(step), glow_->Advance(step);
    flex_->SetSettings(*settings, size);
    const Point origin{frame.x, frame.y};
    if (sampler_.Sample(time, origin, flex_->Observing()).action != FlexMovementUpdate::Action::None) flex_->Update(origin);
    const GlassFlexParameterSet set = GlassFlexResolvedSet(*settings, pointer_);
    const Point inOwner{frame.x - owner.x, frame.y - owner.y};
    Material::Glow::GlowInput input;
    input.gestureActive = flex_->Held();
    input.location = {flex_->Location().x - inOwner.x, flex_->Location().y - inOwner.y};
    input.start = {flex_->Start().x - inOwner.x, flex_->Start().y - inOwner.y};
    input.size = size;
    input.bigGlowOpacity = set.bigGlowOpacity;
    input.littleGlowOpacity = set.littleGlowOpacity;
    input.littleGlowDissipationDistance = set.littleGlowDissipationDistance;
    glow_->Update(input);
    flexNow_ = flex_->Transform(), glowNow_ = glow_->Values();
    busy_ = flex_->Held() || flex_->NeedsFrame() || glowNow_.unstable;
}

} // namespace Glassier::Components
