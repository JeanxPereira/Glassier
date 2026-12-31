#pragma once

#include <Glassier/Runtime/View.h>
#include <Glassier/Types.h>

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

// SwiftUI's Gauge on macOS 27.2.1 (26B131): where a value is between two others (Notes\SwiftUI\Gauge26B131.md). The bar styles are
// NSLevelIndicator's and NSProgressIndicator's; the others are drawn in one ink, the tint or a gradient.
//
// Open seams: GaugeCapShadow (the shadow of a closed ring's end on its start).
namespace Glassier::Components {

// gaugeStyle: a bar filled up to the value between its labels, a thinner one, a line with a dot at the value, an open ring with a dot, and a
// ring that closes as the value grows.
enum class GaugeStyle : std::uint8_t { LinearCapacity, AccessoryLinearCapacity, AccessoryLinear, AccessoryCircular, AccessoryCircularCapacity };

struct GaugeOptions {
    GaugeStyle style = GaugeStyle::LinearCapacity;
    double minimum = 0.0, maximum = 1.0;
    std::string label = {}, currentValueLabel = {}, minimumValueLabel = {}, maximumValueLabel = {};
    // The colours along the line or the ring, evenly apart, in place of the tint; not a bar's.
    std::vector<Color> gradient = {};
};
Runtime::Element Gauge(double value, GaugeOptions options = {});

// A ring's or a line's picture: white where `colors` is empty, premultiplied. The line is a capsule along its middle.
struct GaugeInk {
    double width = 0.0, height = 0.0;   // in points
    bool ring = false;
    double value = 0.0;                 // 0 to 1
    double gap = 0.0;                   // an open ring's, in radians, at its bottom; 0 for a closed one
    bool marker = false;                // a dot at the value with the ink cleared around it, instead of the ink up to the value
    bool mirrored = false;
    std::vector<Color> colors = {};
    bool operator==(const GaugeInk&) const = default;
};
Image DrawGaugeInk(const GaugeInk& ink, double scale);

} // namespace Glassier::Components
