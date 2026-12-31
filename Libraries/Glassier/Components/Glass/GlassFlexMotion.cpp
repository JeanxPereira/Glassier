#include <Glassier/Components/GlassFlexMotion.h>

#include <Glassier/Window/Flex.h>

#include <algorithm>
#include <cmath>

namespace Glassier::Components {

namespace {

// The spring pair when the view has no positive size or reduce motion is on (`FMOV V0.2D, #0.5` into self+42, self+43).
//@re D SwiftUICore FlexCoreInteractionModifier.FlexValue.updateFlexEffect
constexpr double GateSpring = 0.5;

// VelocityIntegrator's fields as setupIntegrator leaves them: minimum distance 0 (+16), at most 5 samples (+24), a minimum
// interval 0.005 s (+32, 0x3F647AE147AE147B), no averaging (+40), no maximum age (+48); each filter EMAFilter(0.3,
// 0x3FD3333333333333).
//@re D SwiftUICore FlexCoreInteractionModifier.FlexValue.ResolvedMovement.setupIntegrator
constexpr std::size_t MaxSamples = 5;

//@re D SwiftUICore FlexCoreInteractionModifier.FlexValue.ResolvedMovement.setupIntegrator
constexpr double MinInterval = 0.005;

//@re D SwiftUICore FlexCoreInteractionModifier.FlexValue.ResolvedMovement.setupIntegrator
constexpr double FilterAlpha = 0.3;

// The sign of `v` on 1 (BSL of 1.0 and v under the mask 0x7FFFFFFFFFFFFFFF).
//@re D SwiftUICore FlexCoreInteractionModifier.FlexValue.applyMovement
double SignOf(double v) {
    return std::copysign(1.0, v);
}

} // namespace

//@re D SwiftUICore FlexCoreInteractionModifier.FlexValue.ResolvedSpec.value.getter
GlassFlexParameterSet GlassFlexResolvedSet(const GlassFlexSettings& settings, FlexPointer pointer) {
    return pointer == FlexPointer::Mouse ? settings.cursor : settings.touch;
}

//@re D SwiftUICore FlexCoreInteractionModifier.FlexValue.Observing.value.getter
bool GlassFlexObserving(const GlassFlexConfiguration& configuration, bool gestureActive) {
    if (!configuration.movementSource || !configuration.flex) return false;
    // The activation byte (+9): 0 is taken as 2.
    const FlexActivation activation =
        configuration.activation == FlexActivation::Automatic ? FlexActivation::UponInteraction : configuration.activation;
    if (activation == FlexActivation::AlwaysActive) return true;
    if (activation == FlexActivation::UponInteraction) return gestureActive;
    return false;
}

//@re D SwiftUICore FlexCoreInteractionModifier.FlexValue.applyInteraction
GlassFlexTransform GlassFlexApplyInteraction(const GlassFlexParameterSet& set, const GlassFlexConfiguration& configuration,
                                             Point translation, Point inView, Size size) {
    GlassFlexTransform target;
    if (configuration.lift) {
        const double m = std::max(size.width, size.height);
        target.scaleX = target.scaleY = (m + set.liftScalePoints) / m;
    }
    if (!configuration.flex) return target;
    const double threshold = set.scaleDistanceThreshold;
    auto stretch = [threshold](double d, double o) {
        if (d == 0.0 || !(threshold > 0.0)) return 0.0;
        return (std::abs(d) - std::abs(o)) / threshold + std::abs(o) / (4.0 * threshold);
    };
    const double sx = stretch(translation.x, inView.x);
    target.scaleX += sx;
    target.scaleY -= sx;
    target.translateX += size.width * (translation.x >= 0.0 ? sx : -sx);
    const double sy = stretch(translation.y, inView.y);
    target.scaleY += sy;
    target.scaleX -= sy;
    target.translateY += size.height * (translation.y >= 0.0 ? sy : -sy);
    return target;
}

//@re D SwiftUICore FlexInteraction.Settings.ParameterSet.movementFlexRange(in:of:)
GlassFlexRange GlassFlexMovementRange(const GlassFlexParameterSet& set, bool vertical, Size size) {
    const double dimension = vertical ? size.height : size.width;
    const double points = set.movementScalePoints;
    double lower = set.movementMinScale;
    if (lower <= (dimension - points) / dimension) lower = (dimension - points) / dimension;
    double upper = (dimension + points) / dimension;
    if (upper >= set.movementMaxScale) upper = set.movementMaxScale;
    if (upper < lower) upper = lower;
    return {lower, upper};
}

//@re D SwiftUICore CGFloat.softClamp(in:)
double GlassFlexSoftClamp(double value, double lower, double upper) {
    const double third = (upper - lower) / 3.0;
    if (value >= lower) {
        if (upper >= value) return value;
        const double far = upper + third;
        return upper + (far - upper) * std::tanh((value - upper) / (far - upper) * 0.55 + 0.0);
    }
    const double far = lower - third;
    return far + (lower - far) * (std::tanh((value - far) / (lower - far) * 0.55 + -0.55) + 1.0);
}

//@re D SwiftUICore FlexCoreInteractionModifier.FlexValue.applyMovement
void GlassFlexApplyMovement(GlassFlexTransform& target, const GlassFlexParameterSet& set, const GlassFlexMovement& movement, Size size) {
    const double nx = movement.acceleration.x / set.movementNormalizationFactor;
    const double ny = movement.acceleration.y / set.movementNormalizationFactor;
    const GlassFlexRange x = GlassFlexMovementRange(set, false, size);
    const GlassFlexRange y = GlassFlexMovementRange(set, true, size);
    if (nx != 0.0 && !std::isnan(nx)) {
        const double along = GlassFlexSoftClamp(nx * (x.upper + -1.0) + 1.0, x.lower, x.upper);
        target.scaleX = target.scaleX + (along + -1.0);
        target.translateX = target.translateX + size.width * ((1.0 - along) * 0.5) * SignOf(movement.velocity.x);
        const double across = GlassFlexSoftClamp(nx * (y.lower + -1.0) + 1.0, y.lower, y.upper);
        target.scaleY = target.scaleY + (across + -1.0);
    }
    if (ny != 0.0 && !std::isnan(ny)) {
        const double along = GlassFlexSoftClamp(ny * (y.upper + -1.0) + 1.0, y.lower, y.upper);
        target.scaleY = target.scaleY + (along + -1.0);
        target.translateY = target.translateY + size.height * ((1.0 - along) * 0.5) * SignOf(movement.velocity.y);
        const double across = GlassFlexSoftClamp(ny * (x.lower + -1.0) + 1.0, x.lower, x.upper);
        target.scaleX = target.scaleX + (across + -1.0);
    }
}

// (1 - alpha) * value + alpha * input; the first input is taken as it is.
//@re D SwiftUICore EMAFilter.update(_:timestamp:)
Point FlexVelocityIntegrator::Ema::Update(Point input) {
    if (!value) {
        value = input;
        return input;
    }
    value = Point{value->x * (1.0 - FilterAlpha) + input.x * FilterAlpha, value->y * (1.0 - FilterAlpha) + input.y * FilterAlpha};
    return *value;
}

// Not averaging: the velocity is the filtered step over the time since the last sample; the acceleration the change of the
// velocity's magnitude (setupIntegrator's closure, vabsq_f64) over the same time. Only the last sample is read; the running sum
// of the steps over the window (+200, +208) feeds the averaging mode alone and is not kept.
//@re D SwiftUICore specialized VelocityIntegrator.addSample(_:timestamp:)
void FlexVelocityIntegrator::AddSample(Point position, double time) {
    Point lastPosition{};
    Point lastVelocity{};
    double lastTime = 0.0;
    if (!samples_.empty()) {
        const Sample& last = samples_.back();
        if (time - last.time < MinInterval) return;
        lastPosition = last.position;
        lastVelocity = last.velocity;
        lastTime = last.time;
    }
    Sample sample{time, position_.Update(position), {}, {}, {}};
    if (lastPosition.y != 0.0 || lastPosition.x != 0.0 || lastTime != 0.0) {
        sample.delta = {sample.position.x - lastPosition.x, sample.position.y - lastPosition.y};
        const double step = time - lastTime;
        if (step > 0.0) {
            sample.velocity = velocity_.Update({1.0 / step * sample.delta.x, 1.0 / step * sample.delta.y});
            const double inverse = 1.0 / step;
            sample.acceleration = acceleration_.Update({inverse * (std::abs(sample.velocity.x) - std::abs(lastVelocity.x)),
                                                        inverse * (std::abs(sample.velocity.y) - std::abs(lastVelocity.y))});
        }
    }
    samples_.push_back(sample);
    if (samples_.size() > MaxSamples) samples_.erase(samples_.begin());
}

//@re D SwiftUICore specialized VelocityIntegrator.velocity.getter
Point FlexVelocityIntegrator::Velocity() const {
    return samples_.empty() ? Point{} : samples_.back().velocity;
}

//@re D SwiftUICore specialized VelocityIntegrator.acceleration.getter
Point FlexVelocityIntegrator::Acceleration() const {
    return samples_.empty() ? Point{} : samples_.back().acceleration;
}

//@re D SwiftUICore specialized VelocityIntegrator.reset()
void FlexVelocityIntegrator::Reset() {
    samples_.clear();
    position_.value.reset();
    velocity_.value.reset();
    acceleration_.value.reset();
}

// The four springs start at rest on the identity (x = 1, 1, 0, 0).
//@re D SwiftUICore FlexCoreInteractionModifier.FlexValue._makeView
GlassFlexState::GlassFlexState(const GlassFlexSettings& settings, Size size, const GlassFlexConfiguration& configuration, FlexPointer pointer)
    : settings_(settings), size_(size), configuration_(configuration), pointer_(pointer),
      springs_{{Runtime::Spring({GateSpring, GateSpring}, 1.0), Runtime::Spring({GateSpring, GateSpring}, 1.0),
                Runtime::Spring({GateSpring, GateSpring}, 0.0), Runtime::Spring({GateSpring, GateSpring}, 0.0)}} {
    Retarget();
}

//@own: the host hands the settings again when the view's size changes (the ResolvedSpec rule re-runs Settings.init on a new size)
void GlassFlexState::SetSettings(const GlassFlexSettings& settings, Size size) {
    settings_ = settings;
    size_ = size;
    Retarget();
}

//@own: the configuration of the modifier changes (the slider knob's activation and sources follow its state)
void GlassFlexState::SetConfiguration(const GlassFlexConfiguration& configuration) {
    configuration_ = configuration;
    Retarget();
}

//@own: the long press begins at once at the pointer (FlexInteraction.md, the gesture); the host decides which presses reach it (FlexPointerRouter)
void GlassFlexState::Begin(Point pointer, const Rect& frame) {
    if (!enabled_) return;
    held_ = true;
    start_ = pointer;
    location_ = pointer;
    frame_ = frame;
    Retarget();
}

//@own: the drag follows the pointer wherever it is; the long press tolerates unlimited movement (FlexInteraction.md)
void GlassFlexState::Drag(Point pointer) {
    if (!held_) return;
    location_ = pointer;
    Retarget();
}

//@re D SwiftUICore FlexCoreInteractionModifier.FlexValue.updateFlexEffect
void GlassFlexState::End() {
    held_ = false;
    Retarget();
}

//@re D SwiftUICore FlexCoreInteractionModifier.FlexEffectModifier.body(content:)
void GlassFlexState::SetEnabled(bool enabled) {
    enabled_ = enabled;
    if (!enabled_) End();
}

//@re D SwiftUICore FlexCoreInteractionModifier.FlexValue.updateFlexEffect
void GlassFlexState::SetReduceMotion(bool reduceMotion) {
    reduceMotion_ = reduceMotion;
    Retarget();
}

//@own: the host clock moves the four springs (FluidSpringAnimation.animate runs to the frame's time)
void GlassFlexState::Advance(double seconds) {
    if (!(seconds > 0.0)) return;
    now_ += seconds;
    for (Runtime::Spring& spring : springs_) spring.Advance(seconds);
}

// ResolvedMovement.updateValue: while observed, one sample of the origin at the time of the update and the output (acceleration,
// velocity); when observing stops, the integrator is reset and the output is zero. The host's frames are the updates (seam
// FlexMovementSampling: SwiftUI's rule runs on its graph's updates, which the host clock stands for).
//@re D SwiftUICore FlexCoreInteractionModifier.FlexValue.ResolvedMovement.updateValue
void GlassFlexState::Update(Point origin) {
    if (Observing()) {
        observed_ = true;
        integrator_.AddSample(origin, now_);
        movement_ = {integrator_.Acceleration(), integrator_.Velocity()};
    } else {
        if (observed_) {
            integrator_.Reset();
            observed_ = false;
        }
        movement_ = {};
    }
    Retarget();
}

//@re D SwiftUICore FlexCoreInteractionModifier.FlexEffectModifier.body(content:)
GlassFlexTransform GlassFlexState::Transform() const {
    if (!enabled_) return {};
    return {springs_[0].Value(), springs_[1].Value(), springs_[2].Value(), springs_[3].Value()};
}

//@own: the targets of the four springs
GlassFlexTransform GlassFlexState::Target() const {
    return {springs_[0].Target(), springs_[1].Target(), springs_[2].Target(), springs_[3].Target()};
}

//@re D SwiftUICore FlexCoreInteractionModifier.FlexValue.updateFlexEffect
Runtime::SpringParameters GlassFlexState::Parameters() const {
    if (!(size_.width > 0.0) || !(size_.height > 0.0) || reduceMotion_) return {GateSpring, GateSpring};
    const GlassFlexParameterSet set = GlassFlexResolvedSet(settings_, pointer_);
    return {set.scaleSpringResponse, set.scaleSpringDamping};
}

//@own: the movement of the last frame
GlassFlexMovement GlassFlexState::Movement() const {
    return movement_;
}

//@re D SwiftUICore FlexCoreInteractionModifier.FlexValue.Observing.value.getter
bool GlassFlexState::Observing() const {
    return GlassFlexObserving(configuration_, held_);
}

//@own: whether any spring is unsettled or the movement is still observed moving
bool GlassFlexState::NeedsFrame() const {
    const bool moving = movement_.acceleration.x != 0.0 || movement_.acceleration.y != 0.0;
    return moving || std::any_of(springs_.begin(), springs_.end(), [](const Runtime::Spring& spring) { return !spring.Settled(); });
}

// The identity; with a positive size and no reduce motion, the interaction while the gesture is active and the interaction
// source on, then the movement when it is non-zero (the menu variant's pulse is not ported); the springs take the set's pair.
//@re D SwiftUICore FlexCoreInteractionModifier.FlexValue.updateFlexEffect
void GlassFlexState::Retarget() {
    GlassFlexTransform target;
    const Runtime::SpringParameters parameters = Parameters();
    if (size_.width > 0.0 && size_.height > 0.0 && !reduceMotion_) {
        const GlassFlexParameterSet set = GlassFlexResolvedSet(settings_, pointer_);
        if (held_ && configuration_.interactionSource) {
            const Point translation{location_.x - start_.x, location_.y - start_.y};
            const Point pressInView{start_.x - frame_.x, start_.y - frame_.y};
            const Point inView = Window::FlexInViewPart(pressInView, translation, size_);
            target = GlassFlexApplyInteraction(set, configuration_, translation, inView, size_);
        }
        if (movement_.acceleration.x != 0.0 || movement_.acceleration.y != 0.0) GlassFlexApplyMovement(target, set, movement_, size_);
    }
    const double values[4] = {target.scaleX, target.scaleY, target.translateX, target.translateY};
    for (std::size_t i = 0; i < springs_.size(); ++i) {
        springs_[i].SetParameters(parameters);
        springs_[i].SetTarget(values[i]);
    }
}

} // namespace Glassier::Components
