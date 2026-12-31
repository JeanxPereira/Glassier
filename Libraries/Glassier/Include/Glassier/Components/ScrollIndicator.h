#pragma once

// The knob of a vertical scroll indicator (M3's Liquid Glass preview), NSScroller's overlay style under Liquid Glass
// (NSSolariumEnabled), AppKit 26B131. The card's ScrollView sets contentMargins(.top, 52, for: .scrollIndicators) and
// contentMargins(.bottom, 16, for: .scrollIndicators) (AppearancePreferencesFramework 0x2612e1b90, 0x2612e1c30): the scroller the
// indicator is is the viewport less those margins. What is read, in -[NSScrollerImp _rectForPart:metrics:] (0x18b03c0dc):
//   the track      the scroller's height less 2 * (trackEndInset + knobEndInset): 3 (-[NSScrollerImp trackEndInset] 0x18a463310) and 0
//                  (-[NSOverlayScrollerImp knobEndInset] 0x18a46340c) under Liquid Glass (1 and 1 otherwise, not carried);
//   the knob       length = max(track * knobProportion, knobMinLength 26 (-[NSRegularOverlayScrollerImp knobMinLength] 0x18a463434)),
//                  its top = the end inset + doubleValue * (track - length), doubleValue the offset over the scrollable distance;
//   its thickness  the track width: 6 contracted (+[NSRegularOverlayScrollerImp _contractedTrackWidth] 0x18b03d90c), 11 expanded
//                  (-[NSRegularOverlayScrollerImp _expandedTrackWidth] 0x18a4633e4, with the pointer over the scroller), at the scroller's
//                  right less trackSideInset (3, -[NSScrollerImp trackSideInset] 0x18b03c09c).
// And its fade, -[NSScrollerImpPair _updateOverlayScrollersStateWithReason:forcingVisibilityForHorizontalKnob:verticalKnob:] (0x18a5b74e8),
// -[NSScrollerImpPair _beginHideOverlayScrollers] (0x18a5bdfa4), -[NSOverlayScrollerImp setOverlayScrollerState:forceImmediately:] (0x18b03cef0):
// a scroll shows the knob at once (alpha 1 with duration 0) and schedules the hide NSOverlayScrollerHideDelay (0.5 s) later; the hide does nothing
// while a gesture is in progress (the scroll gesture's end schedules it again), and fades the knob to 0 over NSOverlayScrollerHideDuration (0.25 s).
// What is not, each named where it is taken:
//   ScrollIndicatorFlash       the scrollers flash when the window orders in or a scroll view appears (-[NSScrollerImpPair flashScrollers], the pulse's
//                              fade in is NSOverlayScrollerPulseFadeInDuration 0.5 s): its hold is not read; the knob is shown until the first scroll
//                              has come and gone.
//   ScrollIndicatorFadeCurve   the fade runs in an NSAnimationContext with only a duration set: its timing function is not read; it is linear here.
//   ScrollIndicatorExpand      the knob's expansion to 11 under the pointer (_animateExpansion 0x18b03d7bc, NSScrollerRolloverAnimationDuration
//                              0.125 s after NSScrollerRolloverDelay 0.05 s; its curve unread) and the track it then shows are not carried: 6 wide.
//   ScrollIndicatorDrag        dragging the knob is NSScroller's tracking, not read.
//   ScrollIndicatorPixels      the rectangle is rounded to the backing pixels (NSIntegralRectWithOptions 0x33): not carried.
// The knob is a plain layer under Liquid Glass (-[NSScrollerImp displayLayer:] 0x18a514990): a continuous pill filled with
// _effectiveKnobColor (ScrollIndicatorKnobColor), no border. In a glass context (_isInGlassContext 0x18b03bf54) it takes the appearance's
// colorVibrancyFilterForHierarchicalColor: (ScrollIndicatorVibrancy: its recipe is not read, the colour is drawn plain).
#include <Glassier/Types.h>

#include <optional>

namespace Glassier::Components {

inline constexpr double kScrollerTrackEndInset = 3.0;
inline constexpr double kScrollerKnobEndInset = 0.0;
inline constexpr double kScrollerKnobMinLength = 26.0;
inline constexpr double kScrollerContractedWidth = 6.0;
inline constexpr double kScrollerSideInset = 3.0;
inline constexpr double kScrollerHideDelay = 0.5;
inline constexpr double kScrollerHideDuration = 0.25;

// What the indicator needs: the viewport's and the content's heights, the scroll offset, the two margins (all in points).
struct ScrollIndicatorInput {
    double viewport = 0.0;
    double content = 0.0;
    double offset = 0.0;
    double marginTop = 0.0;
    double marginBottom = 0.0;
};

// The knob in the viewport's coordinates: its top and its length, its thickness and the gap between its edge and the viewport's;
// not visible when the content fits.
struct ScrollIndicatorKnob {
    bool visible = false;
    double y = 0.0;
    double length = 0.0;
    double width = 0.0;
    double rightInset = 0.0;
};

ScrollIndicatorKnob ScrollIndicatorOf(const ScrollIndicatorInput& input);
// The knob's colour with no knobColor set and the default knob style: the dynamic secondaryLabelColor.
Color ScrollIndicatorKnobColor(Appearance appearance);

// The knob's alpha over time.
class ScrollIndicatorFade {
public:
    // The content scrolled at `now`: the knob is shown and the hide is scheduled 0.5 s on.
    void Scrolled(double now);
    // The fingers touched (true) or lifted (false) at `now`; the lift schedules the hide.
    void SetGesture(bool down, double now);
    // 1 shown, 0 hidden, linear between over the hide's 0.25 s.
    double Alpha(double now) const;
    // Whether the alpha is still to change after `now` (a hide waiting or running), so the frames go on.
    bool Animating(double now) const;
    // Whether the alpha changes from one frame to the next at `now`: not while the hide waits, HideIn is when it begins.
    bool Fading(double now) const;
    // The seconds from `now` to the hide; none when none waits.
    std::optional<double> HideIn(double now) const;

private:
    bool armed_ = false; // a scroll has come
    bool gesture_ = false;
    double last_ = 0.0;
};

} // namespace Glassier::Components
