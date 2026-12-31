#include <Glassier/Components/ScrollIndicator.h>

#include <Glassier/Components/HierarchicalColors.h>

#include <algorithm>

namespace Glassier::Components {

// -[NSScrollerImp _effectiveKnobColor] (0x18b03bdf4): an explicit knobColor, else NSColor.secondaryLabelColor for knob styles 0 and 3.
//@re D AppKit -[NSScrollerImp _effectiveKnobColor]
Color ScrollIndicatorKnobColor(Appearance appearance) {
    return HierarchicalColor(HierarchicalLevel::Secondary, appearance);
}

//@re D AppKit -[NSScrollerImp _rectForPart:metrics:]
ScrollIndicatorKnob ScrollIndicatorOf(const ScrollIndicatorInput& input) {
    ScrollIndicatorKnob knob;
    const double scrollable = input.content - input.viewport;
    const double scroller = input.viewport - input.marginTop - input.marginBottom;
    const double end = kScrollerTrackEndInset + kScrollerKnobEndInset;
    const double track = scroller - end * 2.0;
    if (scrollable <= 0.0 || track <= 0.0) return knob;
    knob.visible = true;
    knob.length = std::min(std::max(track * input.viewport / input.content, kScrollerKnobMinLength), track);
    const double fraction = std::clamp(input.offset / scrollable, 0.0, 1.0);
    knob.y = input.marginTop + end + fraction * (track - knob.length);
    knob.width = kScrollerContractedWidth;
    knob.rightInset = kScrollerSideInset;
    return knob;
}

//@re D AppKit -[NSScrollerImpPair _updateOverlayScrollersStateWithReason:forcingVisibilityForHorizontalKnob:verticalKnob:]
void ScrollIndicatorFade::Scrolled(double now) {
    armed_ = true;
    last_ = now;
}

//@re D AppKit -[NSScrollerImpPair _beginHideOverlayScrollers]
void ScrollIndicatorFade::SetGesture(bool down, double now) {
    gesture_ = down;
    if (!down && armed_) last_ = now;
}

//@re D AppKit -[NSOverlayScrollerImp setOverlayScrollerState:forceImmediately:]
double ScrollIndicatorFade::Alpha(double now) const {
    if (!armed_ || gesture_) return 1.0;
    const double faded = (now - (last_ + kScrollerHideDelay)) / kScrollerHideDuration;
    return 1.0 - std::clamp(faded, 0.0, 1.0);
}

//@own: whether the hide is still waiting or running after `now`
bool ScrollIndicatorFade::Animating(double now) const {
    if (!armed_) return false;
    return gesture_ || now < last_ + kScrollerHideDelay + kScrollerHideDuration;
}

//@own: the hide running at `now`
bool ScrollIndicatorFade::Fading(double now) const {
    return !gesture_ && Animating(now) && now >= last_ + kScrollerHideDelay;
}

//@own: the hide's time as Alpha takes it, from `now`
std::optional<double> ScrollIndicatorFade::HideIn(double now) const {
    if (!armed_ || gesture_ || now >= last_ + kScrollerHideDelay) return std::nullopt;
    return last_ + kScrollerHideDelay - now;
}

} // namespace Glassier::Components
