#pragma once

#include <Glassier/Components/GlassButtonMetrics.h>

#include <array>

// The numbers of DesignLibrary's macOS linear slider (26B131). SwiftUI's Slider on macOS under Solarium is unbridged
// (MacUnbridgedSlider.evaluate, SwiftUI 0x19abe9dd4: not the Touch Bar, Solarium on, neither ForceUnbridgedSliders nor
// ForceBridgedSliders set, and the defaults key "com.apple.SwiftUI.MacUnbridgedSlider" absent or true), so it builds
// DesignLibrarySlider (SwiftUI 0x19abe42c0) -> DesignLibrary.CustomizableSlider -> DesignLibrary.Slider -> MacLinearSlider
// (body 0x195e1366c) -> BaseSlider (body 0x195e13cf4), whose content (sub_195E14998) is a ZStack of
//
//   MacLinearSliderTrack (body 0x195e16114, sub_195E1623C): ZStack {
//       MacControlFill<Capsule(.continuous)>(kind 3, idle, unfilled).frame(height: TrackThickness)
//       MacLinearSliderTrackFillLayout(value, neutralValue, knobLength) { MacControlFill(kind 3, state, filled) }
//           .frame(height: TrackThickness) }
//   MacLinearSliderTickMarks (when there are tick marks)
//   MacLinearSliderKnob(state, knob size) placed by UnitPositionLayout(axis, value) inside .padding(.horizontal, knob / 2)
//
// framed to the slider's breadth across the axis. Every table is indexed by the slider's MacSizeClass (the environment value
// the glass button reads, MacSizeClassOf). Notes: DesignLibrary\GlassSlider.md.
namespace Glassier::Components {

// The track's thickness across the axis: qword_195F9B090, the frame of both MacControlFill capsules in sub_195E1623C.
//@re D DesignLibrary sub_195E1623C
inline constexpr std::array<double, 8> SliderTrackThicknesses{4.0, 4.0, 6.0, 6.0, 6.0, 3.0, 4.0, 4.0};

// MacLinearSlider's edge padding is (dbl_195F9B010 - dbl_195F9B050) / 2 (sub_195E13C14).
//@re D DesignLibrary sub_195E13C14
inline constexpr std::array<double, 8> SliderEdgeOuterLengths{16.0, 20.0, 24.0, 28.0, 36.0, 13.0, 16.0, 20.0};
//@re D DesignLibrary sub_195E13C14
inline constexpr std::array<double, 8> SliderEdgeInnerLengths{4.0, 4.0, 6.0, 6.0, 6.0, 3.0, 4.0, 4.0};

// MacLinearSliderTickMarks.body (0x195e16854) offsets its row from the track by dbl_195F9B0D0 + dbl_195F9B110 + 1.
//@re D DesignLibrary DesignLibrary.MacLinearSliderTickMarks.body_getter
inline constexpr std::array<double, 8> SliderTickHalfLengths{2.0, 2.0, 3.0, 3.0, 3.0, 1.5, 2.0, 2.0};
//@re D DesignLibrary DesignLibrary.MacLinearSliderTickMarks.body_getter
inline constexpr std::array<double, 8> SliderTickGaps{2.0, 3.0, 3.0, 3.0, 3.0, 2.0, 2.0, 3.0};

// MacLinearSliderKnob.body (0x195e18154) frames the knob at its size times this when the state is pressed or deeply pressed
// and an environment flag (read through sub_195DB86FC, its key not identified) is false, then frames it back to its size.
//@re D DesignLibrary DesignLibrary.MacLinearSliderKnob.body_getter
inline constexpr double SliderKnobPressedScale = 1.25;

// The slider's breadth across the axis (sub_195E16058): BaseSlider's frame, the knob's breadth.
double SliderBreadth(MacSizeClass sizeClass, bool hasTickMarks);

// The knob's length along the axis (sub_195E15F00); a square knob (DesignLibrary.Slider's useSquareKnob) takes the breadth.
double SliderKnobLength(MacSizeClass sizeClass, bool hasTickMarks, bool squareKnob = false);

// The track's thickness.
double SliderTrackThickness(MacSizeClass sizeClass);

// MacLinearSlider's leading and trailing padding, 0 when its byte at +64 is set (sub_195E13C14). MacLinearSlider.body applies it
// only when an environment flag (sub_195DBA8FC on the field at +100 of its metadata) is set; that key is not identified.
double SliderEdgePadding(MacSizeClass sizeClass, bool zeroed = false);

// The distance MacLinearSliderTickMarks offsets its row by, across the axis.
double SliderTickMarksOffset(MacSizeClass sizeClass);

// The knob's centre along a length (UnitPositionLayout inside the knob's half-length padding): knob / 2 + value * (length - knob).
double SliderKnobCenter(double value, double length, double knobLength);

// MacLinearSliderTrackFillLayout (sub_195E190B0): the knob's share of the length at a fraction p, the whole knob between 0.02
// and 0.98, shrinking linearly to zero at either end.
double SliderFillKnobShare(double p, double knobLength);

// The fill's position at a fraction p: share / 2 + p * (length - share).
double SliderFillPosition(double p, double length, double knobLength);

// The filled span along the axis, from the lower of value and neutral to the higher: its centre (where the layout places the
// fill) and its length (the fill's proposed length).
struct SliderFillSpan {
    double center;
    double length;
};
SliderFillSpan SliderFill(double value, double neutralValue, double length, double knobLength);

// The value a drag gives (SliderGestureState's update, sub_195E549F8): clamp((position + offset - knob / 2) / (length - knob),
// 0, 1), and 1 when the length does not exceed the knob.
double SliderValueAt(double position, double offset, double length, double knobLength);

} // namespace Glassier::Components
