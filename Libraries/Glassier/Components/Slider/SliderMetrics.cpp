#include <Glassier/Components/SliderMetrics.h>

#include <cstddef>

namespace Glassier::Components {

namespace {

//@own: a size class as the tables' index
std::size_t IndexOf(MacSizeClass sizeClass) {
    return static_cast<std::size_t>(sizeClass);
}

} // namespace

//@re D DesignLibrary sub_195E16058
double SliderBreadth(MacSizeClass sizeClass, bool hasTickMarks) {
    // By the MacSizeClass byte and whether the tick marks array is empty (judged, CrossSize.txt): mini 12 / 16 with ticks,
    // small 14 / 18, medium 16, large and extra large 20, the compatibility sizes 11 / 13, 12 / 16, 14 / 18.
    switch (sizeClass) {
    case MacSizeClass::Mini: return hasTickMarks ? 16.0 : 12.0;
    case MacSizeClass::Small: return hasTickMarks ? 18.0 : 14.0;
    case MacSizeClass::Medium: return 16.0;
    case MacSizeClass::Large:
    case MacSizeClass::XLarge: return 20.0;
    case MacSizeClass::MiniCompatibility: return hasTickMarks ? 13.0 : 11.0;
    case MacSizeClass::SmallCompatibility: return hasTickMarks ? 16.0 : 12.0;
    case MacSizeClass::MediumCompatibility: return hasTickMarks ? 18.0 : 14.0;
    }
    return 16.0; // an unknown byte above 7 takes the last case's table, not reachable from MacSizeClassOf
}

//@re D DesignLibrary sub_195E15F00
double SliderKnobLength(MacSizeClass sizeClass, bool hasTickMarks, bool squareKnob) {
    // The square knob (the byte at +49) runs the breadth's own table; the capsule knob is narrower with tick marks (judged,
    // KnobLength.txt): mini 16 / 8, small 18 / 10, medium 20, large and extra large 24, the compatibility sizes 13 / 7, 16 / 8,
    // 18 / 10.
    if (squareKnob) return SliderBreadth(sizeClass, hasTickMarks);
    switch (sizeClass) {
    case MacSizeClass::Mini: return hasTickMarks ? 8.0 : 16.0;
    case MacSizeClass::Small: return hasTickMarks ? 10.0 : 18.0;
    case MacSizeClass::Medium: return 20.0;
    case MacSizeClass::Large:
    case MacSizeClass::XLarge: return 24.0;
    case MacSizeClass::MiniCompatibility: return hasTickMarks ? 7.0 : 13.0;
    case MacSizeClass::SmallCompatibility: return hasTickMarks ? 8.0 : 16.0;
    case MacSizeClass::MediumCompatibility: return hasTickMarks ? 10.0 : 18.0;
    }
    return 20.0; // as above
}

//@re D DesignLibrary sub_195E1623C
double SliderTrackThickness(MacSizeClass sizeClass) {
    return SliderTrackThicknesses[IndexOf(sizeClass)];
}

//@re D DesignLibrary sub_195E13C14
double SliderEdgePadding(MacSizeClass sizeClass, bool zeroed) {
    if (zeroed) return 0.0;
    return (SliderEdgeOuterLengths[IndexOf(sizeClass)] - SliderEdgeInnerLengths[IndexOf(sizeClass)]) * 0.5;
}

//@re D DesignLibrary DesignLibrary.MacLinearSliderTickMarks.body_getter
double SliderTickMarksOffset(MacSizeClass sizeClass) {
    const double sum = SliderTickHalfLengths[IndexOf(sizeClass)] + SliderTickGaps[IndexOf(sizeClass)];
    return sum + 1.0;
}

//@re D DesignLibrary sub_195F8CCA4
double SliderKnobCenter(double value, double length, double knobLength) {
    // UnitPositionLayout places the knob's centre at the unit position of the bounds BaseSlider's closure (sub_195E14998) pads by
    // half the knob's length on both ends of the axis.
    const double half = knobLength * 0.5;
    const double travel = length - half - half;
    return half + value * travel;
}

//@re D DesignLibrary sub_195E190B0
double SliderFillKnobShare(double p, double knobLength) {
    // v27 = k * (1 - p) / 0.02, the whole knob below 0.98; k * p / 0.02 at or below 0.02.
    double share = 1.0 - p;
    share = knobLength * share;
    share = share / 0.02;
    if (p < 0.98) share = knobLength;
    if (p <= 0.02) {
        double low = knobLength * p;
        low = low / 0.02;
        return low;
    }
    return share;
}

//@re D DesignLibrary sub_195E190B0
double SliderFillPosition(double p, double length, double knobLength) {
    const double share = SliderFillKnobShare(p, knobLength);
    const double half = share * 0.5;
    double travel = length - share;
    travel = p * travel;
    return half + travel;
}

//@re D DesignLibrary sub_195E190B0
SliderFillSpan SliderFill(double value, double neutralValue, double length, double knobLength) {
    const double lower = neutralValue >= value ? value : neutralValue;
    const double upper = value > neutralValue ? value : neutralValue;
    const double from = SliderFillPosition(lower, length, knobLength);
    const double to = SliderFillPosition(upper, length, knobLength);
    // The child is placed at its centre, (from + to) / 2, proposed the span.
    const double sum = from + to;
    return {sum * 0.5, to - from};
}

//@re D DesignLibrary sub_195E549F8
double SliderValueAt(double position, double offset, double length, double knobLength) {
    double value = 1.0;
    const double travel = length - knobLength;
    if (travel > 0.0) {
        const double shifted = position + offset;
        const double start = knobLength * -0.5;
        value = (shifted + start) / travel;
    }
    const double upper = value <= 1.0 ? value : 1.0;
    return upper <= 0.0 ? 0.0 : upper;
}

} // namespace Glassier::Components
