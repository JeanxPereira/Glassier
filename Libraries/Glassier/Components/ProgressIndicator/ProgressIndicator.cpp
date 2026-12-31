#include <Glassier/Components/ProgressIndicator.h>

#include <Glassier/Material/ColorMap.h>

#include <algorithm>

namespace Glassier::Components {

namespace {

//@re D AppKit -[NSProgressIndicatorSolariumVisualProvider intrinsicContentSize]
bool SmallOrMini(ControlSize controlSize) {
    return controlSize == ControlSize::Small || controlSize == ControlSize::Mini;
}

} // namespace

//@re D AppKit -[NSProgressIndicatorSolariumVisualProvider intrinsicContentSize]
double ProgressBarIntrinsicHeight(ControlSize controlSize) {
    return SmallOrMini(controlSize) ? 12.0 : 20.0;
}

//@re D AppKit sub_18B3E4BE0
double ProgressBarHeight(ControlSize controlSize) {
    return SmallOrMini(controlSize) ? 6.0 : 8.0;
}

//@re D AppKit sub_18B3E3D70
Color ProgressTrackFill(Appearance appearance) {
    return appearance == Appearance::Dark ? Color{1.0f, 1.0f, 1.0f, 0.08f} : Color{0.0f, 0.0f, 0.0f, 0.06f};
}

//@re D AppKit sub_18B3E3D70
Color ProgressTrackBorder(Appearance appearance) {
    return appearance == Appearance::Dark ? Color{1.0f, 1.0f, 1.0f, 0.04f} : Color{0.0f, 0.0f, 0.0f, 0.07f};
}

//@re D QuartzCore CA::Render::Animation::map_time
double TimingFunctionAt(const std::array<double, 4>& points, double elapsed, double duration) {
    if (duration <= 0.0) return 1.0;
    const double x = std::clamp(elapsed / duration, 0.0, 1.0);
    return Material::Tint::EvaluateTimingFunction(points, x, 0.001 / duration);
}

//@re D AppKit sub_18B3E53B8
ProgressPillEnd ProgressPillEndFor(double progress, double barWidth, double barHeight) {
    const double w = progress * barWidth;
    if (w > barHeight) return {w, 1.0};
    return {barHeight, 0.6};
}

//@re D AppKit sub_18B3E4BE0
double ProgressPillX(double barHeight) { return barHeight * 0.5 + barHeight * -0.6; }

//@re D AppKit sub_18B3E46C4
ProgressPillAnimation ProgressRetarget(const ProgressPillAnimation* running, double previousProgress, double progress, double barWidth,
                                       double barHeight, double now) {
    return {running ? running->begin : now, ProgressPillEndFor(previousProgress, barWidth, barHeight),
            ProgressPillEndFor(progress, barWidth, barHeight)};
}

//@re D AppKit sub_18B3E53B8
ProgressPillEnd ProgressPillAt(const ProgressPillAnimation& animation, double now) {
    const double elapsed = now - animation.begin;
    const double eased = TimingFunctionAt(EaseInEaseOutPoints, elapsed, ProgressDeterminateDuration);
    const double linear = std::clamp(elapsed / ProgressDeterminateDuration, 0.0, 1.0);
    return {animation.from.width + (animation.to.width - animation.from.width) * eased,
            animation.from.scaleX + (animation.to.scaleX - animation.from.scaleX) * linear};
}

} // namespace Glassier::Components
