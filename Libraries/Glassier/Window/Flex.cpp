#include <Glassier/Window/Flex.h>

#include <algorithm>
#include <bit>
#include <cmath>

namespace Glassier::Window {

namespace {

//@re D SwiftUICore FlexInteraction.Settings.windowControl
constexpr double AssociatedDimension = 14.0;

//@re D SwiftUICore FlexInteraction.Settings.windowControl
constexpr double LiftScalePoints = 2.0;

// The bytes 0x40ADE34C49BA5E35 of the high half of 0x1913941C0, 3825.649 in the note's rounding.
//@re D SwiftUICore FlexInteraction.Settings.windowControl
constexpr double ScaleDistanceThreshold = std::bit_cast<double>(0x40ADE34C49BA5E35ull);

//@re D SwiftUICore FlexInteraction.Settings.windowControl
constexpr double ScaleSpringResponse = 0.355;

//@re D SwiftUICore FlexInteraction.Settings.windowControl
constexpr double ScaleSpringDamping = 0.4;

// The spring pair when the size is not positive or reduce motion is on.
//@re D SwiftUICore FlexValue.updateFlexEffect
constexpr double ReduceMotionResponse = 0.5;

//@re D SwiftUICore FlexValue.updateFlexEffect
constexpr double ReduceMotionDamping = 0.5;

} // namespace

//@re D SwiftUICore FlexInteraction.Settings.windowControl
Size FlexViewSize() { return {AssociatedDimension, AssociatedDimension}; }

//@re D SwiftUICore ResolvedLocalGesture.value
Point FlexInViewPart(Point pressInView, Point translation, Size size) {
    const double qx = std::clamp(pressInView.x + translation.x, 0.0, size.width);
    const double qy = std::clamp(pressInView.y + translation.y, 0.0, size.height);
    return {qx - pressInView.x, qy - pressInView.y};
}

//@re D SwiftUICore applyInteraction
double FlexLiftScale(Size size) {
    const double m = std::max(size.width, size.height);
    return (m + LiftScalePoints) / m;
}

// Beyond the view edge a point of drag counts 1 / T, inside it a quarter of that.
//@re D SwiftUICore applyInteraction
double FlexStretch(double translation, double inView) {
    if (translation == 0.0 || !(ScaleDistanceThreshold > 0.0)) return 0.0;
    const double d = std::abs(translation);
    const double o = std::abs(inView);
    return (d - o) / ScaleDistanceThreshold + o / (4.0 * ScaleDistanceThreshold);
}

//@re D SwiftUICore FlexValue.updateFlexEffect
TrafficLightTransform FlexTarget(bool gestureActive, Point translation, Point inView, Size size, bool reduceMotion) {
    TrafficLightTransform target; // (1, 1, 0, 0)
    if (!(size.width > 0.0 && size.height > 0.0) || reduceMotion || !gestureActive) return target;
    // Lift assigns both scales; the flex of each axis then adds to its own scale, subtracts from the other.
    target.scaleX = target.scaleY = FlexLiftScale(size);
    const double sx = FlexStretch(translation.x, inView.x);
    target.scaleX += sx;
    target.scaleY -= sx;
    target.translateX += size.width * (translation.x >= 0.0 ? sx : -sx);
    const double sy = FlexStretch(translation.y, inView.y);
    target.scaleY += sy;
    target.scaleX -= sy;
    target.translateY += size.height * (translation.y >= 0.0 ? sy : -sy);
    return target;
}

//@re D SwiftUICore FlexValue.updateFlexEffect
Runtime::SpringParameters FlexSpringParameters(bool reduceMotion) {
    if (reduceMotion) return {ReduceMotionResponse, ReduceMotionDamping};
    return {ScaleSpringResponse, ScaleSpringDamping};
}

//@re D SwiftUICore FlexValue._makeView
FlexState::FlexState()
    : springs_{{Runtime::Spring(FlexSpringParameters(false), 1.0), Runtime::Spring(FlexSpringParameters(false), 1.0),
                Runtime::Spring(FlexSpringParameters(false), 0.0), Runtime::Spring(FlexSpringParameters(false), 0.0)}} {}

//@own: the gesture starts at the pointer event's position in untransformed window coordinates; how pointer events reach the gesture and whether it sees transformed coordinates are Open in FlexInteraction.md
void FlexState::Begin(Point pointer, const Rect& frame) {
    if (!enabled_) return;
    held_ = true;
    start_ = pointer;
    pointer_ = pointer;
    frame_ = frame;
    Retarget();
}

//@own: the drag follows the pointer wherever it is, the frame included or not; the note's long press tolerates unlimited movement, and what a leave does to the gesture is not read (Open: how pointer events reach the gesture)
void FlexState::Drag(Point pointer) {
    if (!held_) return;
    pointer_ = pointer;
    Retarget();
}

//@re D SwiftUICore FlexValue.updateFlexEffect
void FlexState::End() {
    held_ = false;
    Retarget();
}

//@re D SwiftUICore FlexEffectModifier.body
void FlexState::SetEnabled(bool enabled) {
    enabled_ = enabled;
    if (!enabled_) End();
}

//@re D SwiftUICore FlexValue.updateFlexEffect
void FlexState::SetReduceMotion(bool reduceMotion) {
    reduceMotion_ = reduceMotion;
    Retarget();
}

//@own: moves the four springs on
void FlexState::Advance(double seconds) {
    for (Runtime::Spring& spring : springs_) spring.Advance(seconds);
}

//@re D SwiftUICore FlexEffectModifier.body
TrafficLightTransform FlexState::Transform() const {
    if (!enabled_) return {};
    return {springs_[0].Value(), springs_[1].Value(), springs_[2].Value(), springs_[3].Value()};
}

//@own: the targets of the four springs
TrafficLightTransform FlexState::Target() const {
    return {springs_[0].Target(), springs_[1].Target(), springs_[2].Target(), springs_[3].Target()};
}

//@own: whether any spring is unsettled
bool FlexState::NeedsFrame() const {
    return std::any_of(springs_.begin(), springs_.end(), [](const Runtime::Spring& spring) { return !spring.Settled(); });
}

//@re D SwiftUICore FlexValue.updateFlexEffect
void FlexState::Retarget() {
    const Size size = FlexViewSize();
    const Point translation{pointer_.x - start_.x, pointer_.y - start_.y};
    const Point pressInView{start_.x - frame_.x, start_.y - frame_.y};
    const Point inView = FlexInViewPart(pressInView, translation, size);
    const TrafficLightTransform target = FlexTarget(held_, translation, inView, size, reduceMotion_);
    const Runtime::SpringParameters parameters = FlexSpringParameters(reduceMotion_);
    const double values[4] = {target.scaleX, target.scaleY, target.translateX, target.translateY};
    for (std::size_t i = 0; i < 4; ++i) {
        springs_[i].SetParameters(parameters);
        springs_[i].SetTarget(values[i]);
    }
}

} // namespace Glassier::Window
